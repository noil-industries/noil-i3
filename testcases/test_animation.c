/*
 * vim:ts=4:sw=4:expandtab
 *
 * i3 - an improved tiling window manager
 * © 2009 Michael Stapelberg and contributors (see also: LICENSE)
 *
 * test_animation.c: Tests for libi3/animation.c. Does not need an X server.
 *
 */
#include "animation.h"
#include "libi3.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define FRAME (1.0 / 60)

/* Required by libi3. */
xcb_connection_t *conn;
xcb_screen_t *root_screen;

void verboselog(char *fmt, ...) {
}

void errorlog(char *fmt, ...) {
}

void debuglog(char *fmt, ...) {
}

static int failures = 0;

#define CHECK(...)                                                        \
    do {                                                                  \
        if (!(__VA_ARGS__)) {                                             \
            printf("not ok: %s:%d: %s\n", __FILE__, __LINE__, #__VA_ARGS__); \
            failures++;                                                   \
        }                                                                 \
    } while (0)

#define CHECK_NEAR(a, b, eps)                                                                \
    do {                                                                                     \
        const double a_ = (a), b_ = (b);                                                     \
        if (!(fabs(a_ - b_) <= (eps))) {                                                     \
            printf("not ok: %s:%d: %s = %g, expected %g\n", __FILE__, __LINE__, #a, a_, b_); \
            failures++;                                                                      \
        }                                                                                    \
    } while (0)

static bool frames_needed;
static int frame_cb_calls;

static void frame_cb(bool needed, void *userdata) {
    CHECK(needed != frames_needed);
    frames_needed = needed;
    frame_cb_calls++;
}

static anim_manager_t *setup(void) {
    frames_needed = false;
    frame_cb_calls = 0;
    anim_manager_t *mgr = anim_manager_new(frame_cb, NULL);
    CHECK(anim_curve_add_spring(mgr, "bouncy", 0.5));
    CHECK(anim_curve_add_spring(mgr, "critical", 1));
    CHECK(anim_curve_add_spring(mgr, "stiff", 2));
    CHECK(anim_config_set(mgr, "global", true, 0.5, "linear"));
    return mgr;
}

/* Runs until everything is settled, returns the time that took. */
static double settle(anim_manager_t *mgr, double *now) {
    const double begin = *now;
    while (anim_manager_tick(mgr, *now += FRAME)) {
        if (*now - begin > 60) {
            CHECK(!"settles at all");
            break;
        }
    }
    return *now - begin;
}

static void test_bezier(void) {
    anim_manager_t *mgr = setup();
    double now = 1000;
    anim_var_t var;
    CHECK(anim_var_init1(&var, mgr, "global", 10));

    CHECK(!anim_var_is_active(&var));
    anim_var_set1(&var, 20, now);
    CHECK(anim_var_is_active(&var));
    CHECK(frames_needed);
    CHECK_NEAR(anim_var_get1(&var), 10, 0);
    for (int i = 1; i < 5; i++) {
        anim_manager_tick(mgr, now + i * 0.1);
        CHECK_NEAR(anim_var_get1(&var), 10 + i * 2, 1e-6);
        /* Ticking twice at the same time has no effect. */
        anim_manager_tick(mgr, now + i * 0.1);
        CHECK_NEAR(anim_var_get1(&var), 10 + i * 2, 1e-6);
    }
    CHECK(anim_manager_tick(mgr, now + 0.49));
    CHECK(!anim_manager_tick(mgr, now + 0.51));
    CHECK(anim_var_get1(&var) == 20);
    CHECK(!frames_needed);
    CHECK(frame_cb_calls == 2);

    /* Reference values of CSS "ease" = cubic-bezier(0.25, 0.1, 0.25, 1). */
    CHECK(anim_curve_add_bezier(mgr, "ease", 0.25, 0.1, 0.25, 1));
    CHECK(anim_config_set(mgr, "global", true, 0.4, "ease"));
    now = 2000;
    anim_var_warp1(&var, 0);
    anim_var_set1(&var, 1, now);
    anim_manager_tick(mgr, now += 0.1);
    CHECK_NEAR(anim_var_get1(&var), 0.4085, 1e-3);
    anim_manager_tick(mgr, now += 0.1);
    CHECK_NEAR(anim_var_get1(&var), 0.8024, 1e-3);

    /* Overshooting */
    CHECK(anim_curve_add_bezier(mgr, "back", 0.05, 0.9, 0.1, 1.3));
    CHECK(anim_config_set(mgr, "global", true, 0.4, "back"));
    anim_var_warp1(&var, 0);
    anim_var_set1(&var, 1, now);
    double max = 0;
    while (anim_manager_tick(mgr, now += FRAME)) {
        max = fmax(max, anim_var_get1(&var));
    }
    CHECK(max > 1.01);
    CHECK(anim_var_get1(&var) == 1);

    anim_var_destroy(&var);
    anim_manager_free(mgr);
}

static void test_springs(void) {
    const char *names[] = {"bouncy", "critical", "stiff"};
    for (int i = 0; i < 3; i++) {
        anim_manager_t *mgr = setup();
        double now = 0;
        anim_var_t var;
        CHECK(anim_config_set(mgr, "global", true, 0.4, names[i]));
        CHECK(anim_var_init1(&var, mgr, "global", 0));
        anim_var_set1(&var, 100, now);

        /* Compare the closed form against a numerical integration. */
        const double damping = (double[]){0.5, 1, 2}[i];
        const double w = 2 * 3.14159265358979 / 0.4;
        double x = -100, v = 0, max = 0;
        while (anim_manager_tick(mgr, now += FRAME)) {
            const int steps = 20000;
            const double h = FRAME / steps;
            for (int s = 0; s < steps; s++) {
                v += h * (-w * w * x - 2 * damping * w * v);
                x += h * v;
            }
            CHECK_NEAR(anim_var_get1(&var), 100 + x, 0.05);
            max = fmax(max, anim_var_get1(&var));
        }
        CHECK(anim_var_get1(&var) == 100);
        /* The theoretical overshoot for a damping of 0.5 is 16.3%. */
        if (i == 0) {
            CHECK_NEAR(max, 116.3, 1);
        } else {
            CHECK(max <= 100);
        }
        CHECK(now < (double[]){1.2, 1, 4}[i]);
        CHECK(!frames_needed);
        anim_var_destroy(&var);
        anim_manager_free(mgr);
    }
}

static void test_retarget(void) {
    const char *names[] = {"linear", "bouncy", "critical", "stiff"};
    /* From every curve to every spring, neither position nor speed jump. */
    for (int from = 0; from < 4; from++) {
        for (int to = 1; to < 4; to++) {
            anim_manager_t *mgr = setup();
            double now = 50;
            anim_var_t var;
            CHECK(anim_config_set(mgr, "global", true, 0.5, names[from]));
            CHECK(anim_var_init1(&var, mgr, "global", 0));
            anim_var_set1(&var, 100, now);
            anim_manager_tick(mgr, now += 0.08);
            const double h = 1e-5;
            const double before = anim_var_get1(&var);
            anim_manager_tick(mgr, now += h);
            const double at = anim_var_get1(&var);
            CHECK(anim_config_set(mgr, "global", true, 0.5, names[to]));
            anim_var_set1(&var, -30, now);
            CHECK_NEAR(anim_var_get1(&var), at, 1e-9);
            anim_manager_tick(mgr, now += h);
            const double after = anim_var_get1(&var);
            CHECK_NEAR((after - at) / h, (at - before) / h, 1);
            settle(mgr, &now);
            CHECK(anim_var_get1(&var) == -30);
            anim_var_destroy(&var);
            anim_manager_free(mgr);
        }
    }

    /* Setting the same goal over and over again does not restart anything. */
    anim_manager_t *mgr = setup();
    double now = 0;
    anim_var_t var;
    CHECK(anim_var_init1(&var, mgr, "global", 0));
    anim_var_set1(&var, 1, now);
    for (int i = 0; i < 100; i++) {
        anim_manager_tick(mgr, now += 0.0051);
        anim_var_set1(&var, 1, now);
    }
    CHECK(!anim_var_is_active(&var));
    CHECK(anim_var_get1(&var) == 1);
    anim_var_destroy(&var);
    anim_manager_free(mgr);
}

static void test_clock(void) {
    anim_manager_t *mgr = setup();
    double now = 1e9;
    anim_var_t a, b;
    CHECK(anim_var_init1(&a, mgr, "global", 0));
    CHECK(anim_var_init1(&b, mgr, "global", 0));

    /* The time before the animation started does not count. */
    anim_manager_tick(mgr, now);
    now += 500;
    anim_var_set1(&a, 1, now);
    anim_manager_tick(mgr, now += 0.05);
    CHECK_NEAR(anim_var_get1(&a), 0.1, 1e-6);

    /* A second one which starts later does not disturb the first one. */
    now += 0.05;
    anim_var_set1(&b, 1, now);
    anim_manager_tick(mgr, now += 0.05);
    CHECK_NEAR(anim_var_get1(&a), 0.3, 1e-6);
    CHECK_NEAR(anim_var_get1(&b), 0.1, 1e-6);

    /* Hanging for a while continues the animation instead of skipping it. */
    anim_manager_tick(mgr, now += 10);
    CHECK_NEAR(anim_var_get1(&a), 0.5, 1e-6);

    /* Neither clocks going backwards nor broken ones cause trouble. */
    anim_manager_tick(mgr, now -= 3600);
    CHECK_NEAR(anim_var_get1(&a), 0.5, 1e-6);
    anim_manager_tick(mgr, NAN);
    anim_manager_tick(mgr, now += 0.05);
    CHECK_NEAR(anim_var_get1(&a), 0.6, 1e-6);
    CHECK(settle(mgr, &now) < 0.5);
    CHECK(anim_var_get1(&a) == 1 && anim_var_get1(&b) == 1);

    anim_var_destroy(&a);
    anim_var_destroy(&b);
    anim_manager_free(mgr);
}

static void test_config(void) {
    anim_manager_t *mgr = setup();
    double now = 0;
    anim_var_t var;
    CHECK(anim_config_add(mgr, "windows", "global"));
    CHECK(anim_config_add(mgr, "windowsIn", "windows"));
    CHECK(!anim_config_add(mgr, "windowsIn", "global"));
    CHECK(!anim_config_add(mgr, "foo", "nonexistent"));
    CHECK(anim_var_init1(&var, mgr, "windowsIn", 0));

    /* inherited from global */
    anim_var_set1(&var, 1, now);
    CHECK_NEAR(settle(mgr, &now), 0.5, 2 * FRAME);
    /* inherited from windows */
    CHECK(anim_config_set(mgr, "windows", true, 1, "linear"));
    anim_var_set1(&var, 2, now);
    CHECK_NEAR(settle(mgr, &now), 1, 2 * FRAME);
    /* its own */
    CHECK(anim_config_set(mgr, "windowsIn", true, 0.2, "linear"));
    anim_var_set1(&var, 3, now);
    CHECK_NEAR(settle(mgr, &now), 0.2, 2 * FRAME);

    /* Reconfiguring does not disturb a running animation. */
    anim_var_set1(&var, 4, now);
    anim_manager_tick(mgr, now += 0.05);
    CHECK(anim_curve_add_bezier(mgr, "linear", 1, 0, 1, 0));
    CHECK(anim_config_set(mgr, "windowsIn", true, 9, "bouncy"));
    anim_manager_tick(mgr, now += 0.05);
    CHECK_NEAR(anim_var_get1(&var), 3.5, 1e-6);

    /* disabled */
    CHECK(anim_config_set(mgr, "windowsIn", false, 1, "linear"));
    anim_var_set1(&var, 5, now);
    CHECK(anim_var_get1(&var) == 5 && !anim_var_is_active(&var) && !frames_needed);
    CHECK(anim_config_set(mgr, "windowsIn", true, 1, "linear"));
    anim_manager_set_enabled(mgr, false);
    anim_var_set1(&var, 6, now);
    CHECK(anim_var_get1(&var) == 6 && !anim_var_is_active(&var));

    /* invalid input */
    CHECK(!anim_config_set(mgr, "nonexistent", true, 1, "linear"));
    CHECK(!anim_config_set(mgr, "windows", true, 1, "nonexistent"));
    CHECK(!anim_config_set(mgr, "windows", true, 0, "linear"));
    CHECK(!anim_config_set(mgr, "windows", true, NAN, "linear"));
    CHECK(!anim_curve_add_bezier(mgr, "foo", -0.1, 0, 1, 1));
    CHECK(!anim_curve_add_bezier(mgr, "foo", 0, 0, 1.1, 1));
    CHECK(!anim_curve_add_bezier(mgr, "foo", NAN, 0, 1, 1));
    CHECK(!anim_curve_add_bezier(mgr, "foo", 0, INFINITY, 1, 1));
    CHECK(!anim_curve_add_spring(mgr, "foo", 0));
    CHECK(!anim_curve_add_spring(mgr, "foo", NAN));
    CHECK(!anim_var_set_config(&var, "nonexistent"));
    anim_var_set1(&var, NAN, now);
    CHECK(anim_var_get1(&var) == 6 && anim_var_goal1(&var) == 6);
    anim_var_t bad;
    CHECK(!anim_var_init1(&bad, mgr, "nonexistent", 0));
    CHECK(!anim_var_init(&bad, mgr, "global", ANIM_MAX_DIM + 1, (double[ANIM_MAX_DIM + 1]){0}));
    anim_var_destroy(&bad);

    anim_var_destroy(&var);
    anim_manager_free(mgr);
}

static void test_kick(void) {
    anim_manager_t *mgr = setup();
    double now = 0;
    anim_var_t var;
    CHECK(anim_var_init1(&var, mgr, "global", 7));
    CHECK(!anim_var_kick1(&var, 100, now)); /* not a spring */
    CHECK(!anim_var_is_active(&var));

    CHECK(anim_config_set(mgr, "global", true, 0.4, "bouncy"));
    CHECK(anim_var_kick1(&var, 100, now));
    double max = 7;
    while (anim_manager_tick(mgr, now += FRAME)) {
        max = fmax(max, anim_var_get1(&var));
    }
    CHECK(max > 8);
    CHECK(anim_var_get1(&var) == 7);
    CHECK(now < 2);

    anim_var_destroy(&var);
    anim_manager_free(mgr);
}

static int ends;

static void count_end(anim_var_t *var, void *userdata) {
    ends++;
}

static void free_both(anim_var_t *var, void *userdata) {
    anim_var_t *other = userdata;
    ends++;
    anim_var_destroy(other);
    free(other);
    anim_var_destroy(var);
    free(var);
}

static void go_back(anim_var_t *var, void *userdata) {
    double *now = userdata;
    if (++ends < 3) {
        anim_var_set1(var, anim_var_get1(var) == 0 ? 1 : 0, *now);
    }
}

static void test_callbacks(void) {
    anim_manager_t *mgr = setup();
    double now = 0;

    /* Destroying oneself and another one that finishes at the same time. */
    anim_var_t *a = smalloc(sizeof(anim_var_t));
    anim_var_t *b = smalloc(sizeof(anim_var_t));
    CHECK(anim_var_init1(a, mgr, "global", 0));
    CHECK(anim_var_init1(b, mgr, "global", 0));
    anim_var_on_end(a, free_both, b);
    anim_var_on_end(b, free_both, a);
    anim_var_set1(a, 1, now);
    anim_var_set1(b, 1, now);
    ends = 0;
    settle(mgr, &now);
    CHECK(ends == 1);
    CHECK(!frames_needed);

    /* Starting again from the callback keeps the frames coming. */
    anim_var_t var;
    CHECK(anim_var_init1(&var, mgr, "global", 0));
    anim_var_on_end(&var, go_back, &now);
    ends = 0;
    frame_cb_calls = 0;
    anim_var_set1(&var, 1, now);
    CHECK_NEAR(settle(mgr, &now), 1.5, 5 * FRAME);
    CHECK(ends == 3);
    CHECK(frame_cb_calls == 2);

    /* Not called when warping or destroying, but when disabled. */
    anim_var_on_end(&var, count_end, NULL);
    ends = 0;
    anim_var_set1(&var, 5, now);
    CHECK(frames_needed);
    anim_var_warp1(&var, 6);
    CHECK(ends == 0 && !frames_needed && anim_var_get1(&var) == 6);
    anim_manager_set_enabled(mgr, false);
    anim_var_set1(&var, 7, now);
    CHECK(ends == 1);
    anim_manager_set_enabled(mgr, true);
    anim_var_set1(&var, 8, now);
    CHECK(frames_needed);
    anim_var_destroy(&var);
    CHECK(ends == 1 && !frames_needed);
    anim_manager_free(mgr);
}

static void test_colors(void) {
    /* Everything survives the round trip with 8 bit per channel. */
    for (int r = 0; r < 256; r += 15) {
        for (int g = 0; g < 256; g += 15) {
            for (int b = 0; b < 256; b += 15) {
                const double in[4] = {r / 255.0, g / 255.0, b / 255.0, 0.5};
                double lab[4], out[4];
                anim_rgba_to_oklab(in, lab);
                anim_oklab_to_rgba(lab, out);
                CHECK(lround(out[0] * 255) == r && lround(out[1] * 255) == g && lround(out[2] * 255) == b);
                CHECK(out[3] == 0.5);
            }
        }
    }

    /* Reference value for pure red. */
    double lab[4];
    anim_rgba_to_oklab((double[]){1, 0, 0, 1}, lab);
    CHECK_NEAR(lab[0], 0.628, 1e-3);
    CHECK_NEAR(lab[1], 0.2249, 1e-3);
    CHECK_NEAR(lab[2], 0.1258, 1e-3);

    /* Overshooting results in valid colors. */
    double rgba[4];
    anim_oklab_to_rgba((double[]){1.2, 0.3, -0.3, 1.1}, rgba);
    for (int i = 0; i < 4; i++) {
        CHECK(rgba[i] >= 0 && rgba[i] <= 1);
    }
    anim_oklab_to_rgba((double[]){-0.2, 0, 0, -1}, rgba);
    for (int i = 0; i < 4; i++) {
        CHECK(rgba[i] == 0);
    }
}

int main(void) {
    test_bezier();
    test_springs();
    test_retarget();
    test_clock();
    test_config();
    test_kick();
    test_callbacks();
    test_colors();
    if (failures > 0) {
        printf("%d checks failed\n", failures);
        return 1;
    }
    printf("ok\n");
    return 0;
}
