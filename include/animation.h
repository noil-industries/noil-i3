/*
 * vim:ts=4:sw=4:expandtab
 *
 * i3 - an improved tiling window manager
 * © 2009 Michael Stapelberg and contributors (see also: LICENSE)
 *
 * animation.h: A small animation engine, modelled after Hyprland's.
 *
 * The concepts are:
 *
 *  - Curves describe how a value moves. Bezier curves run for a fixed duration
 *    and may overshoot. Springs are physically simulated and keep their
 *    momentum when they are retargeted while moving.
 *
 *  - The configuration is a tree. A node which was not configured explicitly
 *    uses the settings of its closest configured ancestor, so that for example
 *    configuring "global" affects everything.
 *
 *  - Animated variables hold 1 to ANIM_MAX_DIM numbers. Setting a new goal
 *    makes them move there from wherever they currently are.
 *
 * The engine neither knows about X11 nor about an event loop. The host passes
 * in the current time and is told via a callback when it needs to render
 * frames, so that nothing runs while nothing is moving.
 *
 * Typical usage:
 *
 *   anim_manager_t *mgr = anim_manager_new(start_or_stop_frame_timer, NULL);
 *   anim_curve_add_spring(mgr, "bouncy", 0.6);
 *   anim_config_add(mgr, "windows", "global");
 *   anim_config_set(mgr, "windows", true, 0.4, "bouncy");
 *
 *   anim_var_t x;
 *   anim_var_init1(&x, mgr, "windows", 0);
 *   anim_var_set1(&x, 100, now);
 *
 *   // on every frame:
 *   anim_manager_tick(mgr, now);
 *   draw_at(anim_var_get1(&x));
 *
 */
#pragma once

#include <stdbool.h>

#include "queue.h"

/** The maximum amount of numbers in one animated variable. */
#define ANIM_MAX_DIM 4

typedef struct anim_manager anim_manager_t;
typedef struct anim_config anim_config_t;
typedef struct anim_var anim_var_t;

/** Called with true when the host has to start calling anim_manager_tick() for
 * every frame, and with false once it can stop doing so. */
typedef void (*anim_frame_cb_t)(bool needed, void *userdata);

/** Called when a variable has reached its goal. May freely use (and even
 * destroy) any variable, including the one which just finished. */
typedef void (*anim_end_cb_t)(anim_var_t *var, void *userdata);

typedef struct anim_curve {
    enum {
        ANIM_CURVE_BEZIER,
        ANIM_CURVE_SPRING,
    } type;
    /* Bezier: the two inner control points. */
    double x0, y0, x1, y1;
    /* Spring: 1 is critically damped, less than that is bouncy. */
    double damping;
} anim_curve_t;

/** An animated variable. All fields are private, use the functions below. The
 * struct must not be moved in memory while it is animating. */
struct anim_var {
    anim_manager_t *manager;
    anim_config_t *config;
    int dim;

    double value[ANIM_MAX_DIM];
    double goal[ANIM_MAX_DIM];

    /* The running animation. The curve is a copy so that reconfiguring does not
     * disturb animations which are already running. */
    anim_curve_t curve;
    double duration;
    double begun;
    double start[ANIM_MAX_DIM];
    double start_velocity[ANIM_MAX_DIM];

    enum {
        ANIM_IDLE,
        ANIM_ACTIVE,
        ANIM_FINISHED,
    } state;

    anim_end_cb_t on_end;
    void *on_end_userdata;

    TAILQ_ENTRY(anim_var) vars;
};

/**
 * Creates an animation manager with the curves "default" and "linear" and the
 * configuration root "global".
 *
 */
anim_manager_t *anim_manager_new(anim_frame_cb_t frame_cb, void *userdata);

/**
 * Frees the manager. All variables have to be destroyed before.
 *
 */
void anim_manager_free(anim_manager_t *manager);

/**
 * Master switch. While disabled, variables jump to their goal immediately.
 * Animations which are already running still finish.
 *
 */
void anim_manager_set_enabled(anim_manager_t *manager, bool enabled);

/**
 * Advances all running animations to the given time (in seconds, any epoch).
 * Returns true if there are animations which are still running.
 *
 */
bool anim_manager_tick(anim_manager_t *manager, double now);

/**
 * Adds (or replaces) a cubic bezier curve from (0, 0) to (1, 1) with the given
 * inner control points, just like in CSS or Hyprland. The x coordinates must be
 * within [0, 1]. The y coordinates can exceed that in order to overshoot.
 * Returns false if the parameters are invalid.
 *
 */
bool anim_curve_add_bezier(anim_manager_t *manager, const char *name,
                           double x0, double y0, double x1, double y1);

/**
 * Adds (or replaces) a spring curve. A damping of 1 reaches the goal as fast as
 * possible without overshooting, lower values (at least 0.05) are bouncier.
 * Returns false if the parameters are invalid.
 *
 */
bool anim_curve_add_spring(anim_manager_t *manager, const char *name, double damping);

/**
 * Adds a node to the configuration tree, which inherits everything from its
 * parent until anim_config_set() is called for it. Returns false if the parent
 * does not exist or if the name is taken.
 *
 */
bool anim_config_add(anim_manager_t *manager, const char *name, const char *parent);

/**
 * Configures a node. For bezier curves, duration is how long the animation
 * takes. For springs, it is the period of the undamped spring, i.e. roughly how
 * long the movement is perceived to take. Both are in seconds.
 * Returns false (and changes nothing) if the node or the curve does not exist
 * or if the duration is invalid.
 *
 */
bool anim_config_set(anim_manager_t *manager, const char *name, bool enabled,
                     double duration, const char *curve);

/**
 * Initializes a variable with dim numbers, which rests at the given value.
 * Returns false if there is no such configuration node or dim is invalid.
 *
 */
bool anim_var_init(anim_var_t *var, anim_manager_t *manager, const char *config,
                   int dim, const double *value);
bool anim_var_init1(anim_var_t *var, anim_manager_t *manager, const char *config, double value);

/**
 * Stops animating the variable without calling its end callback. Must be called
 * before its memory is released.
 *
 */
void anim_var_destroy(anim_var_t *var);

/**
 * Makes the variable use a different configuration node from the next
 * anim_var_set() on. Returns false if there is no such node.
 *
 */
bool anim_var_set_config(anim_var_t *var, const char *config);

/**
 * Sets the function which is called when the variable reaches its goal. It is
 * called from within anim_manager_tick(), or from within anim_var_set() if
 * animations are disabled.
 *
 */
void anim_var_on_end(anim_var_t *var, anim_end_cb_t callback, void *userdata);

/**
 * Animates the variable from its current value to the given goal. Does nothing
 * if this already is the goal, so it is fine to call this on every redraw.
 * Goals which are not finite numbers are ignored.
 *
 */
void anim_var_set(anim_var_t *var, const double *goal, double now);
void anim_var_set1(anim_var_t *var, double goal, double now);

/**
 * Sets value and goal immediately, without animating and without calling the
 * end callback.
 *
 */
void anim_var_warp(anim_var_t *var, const double *value);
void anim_var_warp1(anim_var_t *var, double value);

/**
 * Pushes the variable with the given velocity (in units per second), after
 * which it swings back to its goal. This only works for variables which are
 * configured to use a spring, false is returned for all others.
 *
 */
bool anim_var_kick(anim_var_t *var, const double *velocity, double now);
bool anim_var_kick1(anim_var_t *var, double velocity, double now);

/** Returns the current value(s). */
const double *anim_var_get(const anim_var_t *var);
double anim_var_get1(const anim_var_t *var);

/** Returns the value(s) the variable is heading to. */
const double *anim_var_goal(const anim_var_t *var);
double anim_var_goal1(const anim_var_t *var);

/** Returns true while the variable is moving. */
bool anim_var_is_active(const anim_var_t *var);

/**
 * Converts sRGB colors with alpha (each in [0, 1]) to and from Oklab. Colors
 * should be animated in Oklab because it is perceptually uniform, so fading
 * does not go through muddy or too dark intermediate colors.
 * anim_oklab_to_rgba() clamps to valid colors, so curves may overshoot.
 *
 */
void anim_rgba_to_oklab(const double rgba[4], double lab[4]);
void anim_oklab_to_rgba(const double lab[4], double rgba[4]);
