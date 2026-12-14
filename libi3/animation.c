/*
 * vim:ts=4:sw=4:expandtab
 *
 * i3 - an improved tiling window manager
 * © 2009 Michael Stapelberg and contributors (see also: LICENSE)
 *
 * animation.c: A small animation engine, see animation.h for an overview.
 *
 */
#include "animation.h"

#include "libi3.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define ANIM_PI 3.14159265358979323846

/* The longest time (in seconds) a single step can advance animations by. If the
 * host was blocked or suspended, animations continue instead of jumping. */
#define MAX_STEP 0.1

/* Springs never quite arrive. They are considered to be settled once they only
 * have this fraction of their initial amplitude left. */
#define SPRING_EPSILON 0.0005

#define MIN_DAMPING 0.05

struct named_curve {
    char *name;
    anim_curve_t curve;
    SLIST_ENTRY(named_curve) curves;
};

struct anim_config {
    char *name;
    anim_config_t *parent;

    /* Whether the fields below are set or inherited from the parent. */
    bool configured;
    bool enabled;
    double duration;
    struct named_curve *curve;

    SLIST_ENTRY(anim_config) configs;
};

TAILQ_HEAD(var_head, anim_var);

struct anim_manager {
    bool enabled;

    anim_frame_cb_t frame_cb;
    void *frame_cb_userdata;
    bool frames_requested;

    /* Animations use their own clock, which only advances while something is
     * moving and which neither jumps nor goes backwards. */
    double clock;
    double last_now;

    struct var_head active;
    struct var_head finished;

    SLIST_HEAD(curve_head, named_curve) curves;
    SLIST_HEAD(config_head, anim_config) configs;
};

/*******************************************************************************
 * Curves
 ******************************************************************************/

static double bezier_component(double s, double p0, double p1) {
    const double r = 1 - s;
    return 3 * r * r * s * p0 + 3 * r * s * s * p1 + s * s * s;
}

/*
 * Returns the y coordinate of the bezier curve at the given x coordinate.
 *
 */
static double bezier_at(const anim_curve_t *curve, double x) {
    if (x <= 0) {
        return 0;
    }
    if (x >= 1) {
        return 1;
    }

    /* Since the control points are within [0, 1], x(s) is monotonic and we can
     * simply bisect. 40 steps are more precise than we will ever need. */
    double low = 0, high = 1;
    for (int i = 0; i < 40; i++) {
        const double mid = (low + high) / 2;
        if (bezier_component(mid, curve->x0, curve->x1) < x) {
            low = mid;
        } else {
            high = mid;
        }
    }
    return bezier_component((low + high) / 2, curve->y0, curve->y1);
}

static double bezier_slope_at(const anim_curve_t *curve, double x) {
    const double h = 1e-3;
    const double low = fmax(x - h, 0);
    const double high = fmin(x + h, 1);
    return (bezier_at(curve, high) - bezier_at(curve, low)) / (high - low);
}

/*
 * Solves the equation of a damped spring with the angular frequency w for the
 * time t. Both x (the distance from the resting position) and v (the velocity)
 * contain the initial values and are overwritten with the result.
 *
 */
static void spring_solve(double damping, double w, double t, double *x, double *v) {
    const double x0 = *x;
    const double v0 = *v;

    if (fabs(damping - 1) < 1e-4) {
        /* critically damped */
        const double e = exp(-w * t);
        const double c = v0 + w * x0;
        *x = (x0 + c * t) * e;
        *v = (v0 - c * w * t) * e;
    } else if (damping < 1) {
        /* underdamped */
        const double decay = damping * w;
        const double wd = w * sqrt(1 - damping * damping);
        const double e = exp(-decay * t);
        const double b = (v0 + decay * x0) / wd;
        const double c = cos(wd * t);
        const double s = sin(wd * t);
        *x = e * (x0 * c + b * s);
        *v = e * ((b * wd - decay * x0) * c - (x0 * wd + decay * b) * s);
    } else {
        /* overdamped */
        const double s = w * sqrt(damping * damping - 1);
        const double r1 = -damping * w + s;
        const double r2 = -damping * w - s;
        const double c2 = (v0 - r1 * x0) / (r2 - r1);
        const double c1 = x0 - c2;
        *x = c1 * exp(r1 * t) + c2 * exp(r2 * t);
        *v = c1 * r1 * exp(r1 * t) + c2 * r2 * exp(r2 * t);
    }
}

static struct named_curve *find_curve(anim_manager_t *manager, const char *name) {
    struct named_curve *curve;
    SLIST_FOREACH (curve, &(manager->curves), curves) {
        if (strcmp(curve->name, name) == 0) {
            return curve;
        }
    }
    return NULL;
}

static void store_curve(anim_manager_t *manager, const char *name, anim_curve_t curve) {
    struct named_curve *named = find_curve(manager, name);
    if (named == NULL) {
        named = scalloc(1, sizeof(struct named_curve));
        named->name = sstrdup(name);
        SLIST_INSERT_HEAD(&(manager->curves), named, curves);
    }
    named->curve = curve;
}

/*
 * Adds (or replaces) a cubic bezier curve.
 *
 */
bool anim_curve_add_bezier(anim_manager_t *manager, const char *name,
                           double x0, double y0, double x1, double y1) {
    /* Written such that NaN is rejected as well. */
    if (!(x0 >= 0 && x0 <= 1 && x1 >= 0 && x1 <= 1) || !isfinite(y0) || !isfinite(y1)) {
        return false;
    }
    store_curve(manager, name, (anim_curve_t){.type = ANIM_CURVE_BEZIER, .x0 = x0, .y0 = y0, .x1 = x1, .y1 = y1});
    return true;
}

/*
 * Adds (or replaces) a spring curve.
 *
 */
bool anim_curve_add_spring(anim_manager_t *manager, const char *name, double damping) {
    if (!isfinite(damping) || damping < MIN_DAMPING) {
        return false;
    }
    store_curve(manager, name, (anim_curve_t){.type = ANIM_CURVE_SPRING, .damping = damping});
    return true;
}

/*******************************************************************************
 * Configuration tree
 ******************************************************************************/

static anim_config_t *find_config(anim_manager_t *manager, const char *name) {
    anim_config_t *config;
    SLIST_FOREACH (config, &(manager->configs), configs) {
        if (strcmp(config->name, name) == 0) {
            return config;
        }
    }
    return NULL;
}

static anim_config_t *create_config(anim_manager_t *manager, const char *name, anim_config_t *parent) {
    anim_config_t *config = scalloc(1, sizeof(anim_config_t));
    config->name = sstrdup(name);
    config->parent = parent;
    SLIST_INSERT_HEAD(&(manager->configs), config, configs);
    return config;
}

/*
 * Returns the closest ancestor (or the node itself) which is configured. This
 * always succeeds because the root is configured.
 *
 */
static const anim_config_t *resolve_config(const anim_config_t *config) {
    while (!config->configured) {
        config = config->parent;
    }
    return config;
}

/*
 * Adds a node to the configuration tree.
 *
 */
bool anim_config_add(anim_manager_t *manager, const char *name, const char *parent) {
    anim_config_t *parent_config = find_config(manager, parent);
    if (parent_config == NULL || find_config(manager, name) != NULL) {
        return false;
    }
    create_config(manager, name, parent_config);
    return true;
}

/*
 * Configures a node.
 *
 */
bool anim_config_set(anim_manager_t *manager, const char *name, bool enabled,
                     double duration, const char *curve) {
    anim_config_t *config = find_config(manager, name);
    struct named_curve *named = find_curve(manager, curve);
    if (config == NULL || named == NULL || !isfinite(duration) || duration <= 0) {
        return false;
    }
    config->configured = true;
    config->enabled = enabled;
    config->duration = duration;
    config->curve = named;
    return true;
}

/*******************************************************************************
 * Manager
 ******************************************************************************/

/*
 * Creates an animation manager.
 *
 */
anim_manager_t *anim_manager_new(anim_frame_cb_t frame_cb, void *userdata) {
    anim_manager_t *manager = scalloc(1, sizeof(anim_manager_t));
    manager->enabled = true;
    manager->frame_cb = frame_cb;
    manager->frame_cb_userdata = userdata;
    TAILQ_INIT(&(manager->active));
    TAILQ_INIT(&(manager->finished));
    SLIST_INIT(&(manager->curves));
    SLIST_INIT(&(manager->configs));

    anim_curve_add_bezier(manager, "linear", 0, 0, 1, 1);
    anim_curve_add_bezier(manager, "default", 0, 0.75, 0.15, 1);
    create_config(manager, "global", NULL);
    anim_config_set(manager, "global", true, 0.4, "default");
    return manager;
}

/*
 * Frees the manager.
 *
 */
void anim_manager_free(anim_manager_t *manager) {
    if (manager == NULL) {
        return;
    }
    while (!SLIST_EMPTY(&(manager->configs))) {
        anim_config_t *config = SLIST_FIRST(&(manager->configs));
        SLIST_REMOVE_HEAD(&(manager->configs), configs);
        free(config->name);
        free(config);
    }
    while (!SLIST_EMPTY(&(manager->curves))) {
        struct named_curve *curve = SLIST_FIRST(&(manager->curves));
        SLIST_REMOVE_HEAD(&(manager->curves), curves);
        free(curve->name);
        free(curve);
    }
    free(manager);
}

/*
 * Master switch.
 *
 */
void anim_manager_set_enabled(anim_manager_t *manager, bool enabled) {
    manager->enabled = enabled;
}

/*
 * Tells the host to start or stop rendering frames, if that changed.
 *
 */
static void update_frame_request(anim_manager_t *manager) {
    const bool needed = !TAILQ_EMPTY(&(manager->active));
    if (needed == manager->frames_requested) {
        return;
    }
    manager->frames_requested = needed;
    if (manager->frame_cb != NULL) {
        manager->frame_cb(needed, manager->frame_cb_userdata);
    }
}

static void advance_clock(anim_manager_t *manager, double now) {
    if (!isfinite(now)) {
        return;
    }
    if (!TAILQ_EMPTY(&(manager->active))) {
        manager->clock += fmin(fmax(now - manager->last_now, 0), MAX_STEP);
    }
    manager->last_now = now;
}

/*******************************************************************************
 * Variables
 ******************************************************************************/

static void unlink_var(anim_var_t *var) {
    if (var->state == ANIM_ACTIVE) {
        TAILQ_REMOVE(&(var->manager->active), var, vars);
    } else if (var->state == ANIM_FINISHED) {
        TAILQ_REMOVE(&(var->manager->finished), var, vars);
    }
    var->state = ANIM_IDLE;
}

/*
 * Calculates value and velocity of an active variable at the current time.
 * Returns true if the animation is done.
 *
 */
static bool evaluate(const anim_var_t *var, double *value, double *velocity) {
    const double elapsed = var->manager->clock - var->begun;

    if (var->curve.type == ANIM_CURVE_BEZIER) {
        const double progress = fmin(elapsed / var->duration, 1);
        const double position = bezier_at(&(var->curve), progress);
        const double slope = bezier_slope_at(&(var->curve), progress) / var->duration;
        for (int i = 0; i < var->dim; i++) {
            const double distance = var->goal[i] - var->start[i];
            value[i] = var->start[i] + distance * position;
            velocity[i] = distance * slope;
        }
        return progress >= 1;
    }

    /* The energy of a damped spring never increases. Once it is negligible in
     * comparison to the initial energy, it will remain so. */
    const double w = 2 * ANIM_PI / var->duration;
    double initial_energy = 0;
    double energy = 0;
    for (int i = 0; i < var->dim; i++) {
        double x = var->start[i] - var->goal[i];
        double v = var->start_velocity[i];
        initial_energy += x * x + (v / w) * (v / w);
        spring_solve(var->curve.damping, w, elapsed, &x, &v);
        energy += x * x + (v / w) * (v / w);
        value[i] = var->goal[i] + x;
        velocity[i] = v;
    }
    return energy <= initial_energy * SPRING_EPSILON * SPRING_EPSILON;
}

/*
 * Starts an animation from the current value to var->goal. The velocity is the
 * one to start with.
 *
 */
static void start_animation(anim_var_t *var, const anim_config_t *config, const double *velocity) {
    anim_manager_t *manager = var->manager;

    unlink_var(var);
    var->curve = config->curve->curve;
    var->duration = config->duration;
    var->begun = manager->clock;
    memcpy(var->start, var->value, sizeof(var->start));
    memcpy(var->start_velocity, velocity, sizeof(var->start_velocity));
    var->state = ANIM_ACTIVE;
    TAILQ_INSERT_TAIL(&(manager->active), var, vars);
    update_frame_request(manager);
}

/*
 * Brings var->value up to date and returns the current velocity.
 *
 */
static void refresh(anim_var_t *var, double now, double velocity[ANIM_MAX_DIM]) {
    memset(velocity, 0, ANIM_MAX_DIM * sizeof(double));
    advance_clock(var->manager, now);
    if (var->state == ANIM_ACTIVE) {
        evaluate(var, var->value, velocity);
    }
}

/*
 * Advances all running animations to the given time.
 *
 */
bool anim_manager_tick(anim_manager_t *manager, double now) {
    advance_clock(manager, now);

    anim_var_t *var = TAILQ_FIRST(&(manager->active));
    while (var != NULL) {
        anim_var_t *next = TAILQ_NEXT(var, vars);
        double velocity[ANIM_MAX_DIM];
        if (evaluate(var, var->value, velocity)) {
            memcpy(var->value, var->goal, sizeof(var->value));
            TAILQ_REMOVE(&(manager->active), var, vars);
            TAILQ_INSERT_TAIL(&(manager->finished), var, vars);
            var->state = ANIM_FINISHED;
        }
        var = next;
    }

    /* Only call the callbacks now that we no longer iterate: they can start,
     * stop and destroy any variable. */
    while (!TAILQ_EMPTY(&(manager->finished))) {
        var = TAILQ_FIRST(&(manager->finished));
        unlink_var(var);
        if (var->on_end != NULL) {
            var->on_end(var, var->on_end_userdata);
        }
    }

    update_frame_request(manager);
    return !TAILQ_EMPTY(&(manager->active));
}

/*
 * Initializes a variable which rests at the given value.
 *
 */
bool anim_var_init(anim_var_t *var, anim_manager_t *manager, const char *config,
                   int dim, const double *value) {
    memset(var, 0, sizeof(anim_var_t));
    if (dim < 1 || dim > ANIM_MAX_DIM) {
        return false;
    }
    var->config = find_config(manager, config);
    if (var->config == NULL) {
        return false;
    }
    var->manager = manager;
    var->dim = dim;
    var->state = ANIM_IDLE;
    memcpy(var->value, value, dim * sizeof(double));
    memcpy(var->goal, value, dim * sizeof(double));
    return true;
}

bool anim_var_init1(anim_var_t *var, anim_manager_t *manager, const char *config, double value) {
    return anim_var_init(var, manager, config, 1, &value);
}

/*
 * Stops animating the variable.
 *
 */
void anim_var_destroy(anim_var_t *var) {
    if (var->manager == NULL) {
        return;
    }
    unlink_var(var);
    update_frame_request(var->manager);
    var->manager = NULL;
}

/*
 * Makes the variable use a different configuration node.
 *
 */
bool anim_var_set_config(anim_var_t *var, const char *config) {
    anim_config_t *found = find_config(var->manager, config);
    if (found == NULL) {
        return false;
    }
    var->config = found;
    return true;
}

/*
 * Sets the function which is called when the variable reaches its goal.
 *
 */
void anim_var_on_end(anim_var_t *var, anim_end_cb_t callback, void *userdata) {
    var->on_end = callback;
    var->on_end_userdata = userdata;
}

static bool all_finite(const double *values, int dim) {
    for (int i = 0; i < dim; i++) {
        if (!isfinite(values[i])) {
            return false;
        }
    }
    return true;
}

/*
 * Animates the variable from its current value to the given goal.
 *
 */
void anim_var_set(anim_var_t *var, const double *goal, double now) {
    bool differs = false;
    for (int i = 0; i < var->dim; i++) {
        differs |= (goal[i] != var->goal[i]);
    }
    if (!differs || !all_finite(goal, var->dim)) {
        return;
    }

    const anim_config_t *config = resolve_config(var->config);
    if (!var->manager->enabled || !config->enabled) {
        anim_var_warp(var, goal);
        if (var->on_end != NULL) {
            var->on_end(var, var->on_end_userdata);
        }
        return;
    }

    double velocity[ANIM_MAX_DIM];
    refresh(var, now, velocity);
    memcpy(var->goal, goal, var->dim * sizeof(double));
    start_animation(var, config, velocity);
}

void anim_var_set1(anim_var_t *var, double goal, double now) {
    anim_var_set(var, &goal, now);
}

/*
 * Sets value and goal immediately.
 *
 */
void anim_var_warp(anim_var_t *var, const double *value) {
    if (!all_finite(value, var->dim)) {
        return;
    }
    memcpy(var->value, value, var->dim * sizeof(double));
    memcpy(var->goal, value, var->dim * sizeof(double));
    unlink_var(var);
    update_frame_request(var->manager);
}

void anim_var_warp1(anim_var_t *var, double value) {
    anim_var_warp(var, &value);
}

/*
 * Pushes the variable with the given velocity.
 *
 */
bool anim_var_kick(anim_var_t *var, const double *velocity, double now) {
    const anim_config_t *config = resolve_config(var->config);
    if (!var->manager->enabled || !config->enabled ||
        config->curve->curve.type != ANIM_CURVE_SPRING ||
        !all_finite(velocity, var->dim)) {
        return false;
    }

    double total[ANIM_MAX_DIM];
    refresh(var, now, total);
    for (int i = 0; i < var->dim; i++) {
        total[i] += velocity[i];
    }
    start_animation(var, config, total);
    return true;
}

bool anim_var_kick1(anim_var_t *var, double velocity, double now) {
    return anim_var_kick(var, &velocity, now);
}

const double *anim_var_get(const anim_var_t *var) {
    return var->value;
}

double anim_var_get1(const anim_var_t *var) {
    return var->value[0];
}

const double *anim_var_goal(const anim_var_t *var) {
    return var->goal;
}

double anim_var_goal1(const anim_var_t *var) {
    return var->goal[0];
}

bool anim_var_is_active(const anim_var_t *var) {
    return var->state == ANIM_ACTIVE;
}

/*******************************************************************************
 * Colors, see https://bottosson.github.io/posts/oklab/
 ******************************************************************************/

static double srgb_to_linear(double c) {
    return c <= 0.04045 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4);
}

static double linear_to_srgb(double c) {
    return c <= 0.0031308 ? c * 12.92 : 1.055 * pow(c, 1 / 2.4) - 0.055;
}

static double clamp01(double c) {
    return fmin(fmax(c, 0), 1);
}

/*
 * Converts an sRGB color with alpha to Oklab.
 *
 */
void anim_rgba_to_oklab(const double rgba[4], double lab[4]) {
    const double r = srgb_to_linear(rgba[0]);
    const double g = srgb_to_linear(rgba[1]);
    const double b = srgb_to_linear(rgba[2]);

    const double l = cbrt(0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b);
    const double m = cbrt(0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b);
    const double s = cbrt(0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b);

    lab[0] = 0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s;
    lab[1] = 1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s;
    lab[2] = 0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s;
    lab[3] = rgba[3];
}

/*
 * Converts an Oklab color to sRGB, clamping it to valid colors.
 *
 */
void anim_oklab_to_rgba(const double lab[4], double rgba[4]) {
    double l = lab[0] + 0.3963377774 * lab[1] + 0.2158037573 * lab[2];
    double m = lab[0] - 0.1055613458 * lab[1] - 0.0638541728 * lab[2];
    double s = lab[0] - 0.0894841775 * lab[1] - 1.2914855480 * lab[2];
    l = l * l * l;
    m = m * m * m;
    s = s * s * s;

    rgba[0] = clamp01(linear_to_srgb(4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s));
    rgba[1] = clamp01(linear_to_srgb(-1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s));
    rgba[2] = clamp01(linear_to_srgb(-0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s));
    rgba[3] = clamp01(lab[3]);
}
