/*
 * vim:ts=4:sw=4:expandtab
 *
 * i3bar - an xcb-based status- and ws-bar for i3
 * © 2010 Axel Wagner and contributors (see also: LICENSE)
 *
 * bar_anim.c: Animates the workspace buttons
 *
 */
#pragma once

#include <config.h>

#include "animation.h"
#include "common.h"
#include "workspaces.h"

/* The colors of a button. */
struct button_colors {
    color_t fg;
    color_t bg;
    color_t border;
};

/* A color which fades to its new value when it changes. */
struct anim_color {
    anim_var_t var; /* in Oklab */
    color_t goal;
};

struct anim_colors {
    struct anim_color fg;
    struct anim_color bg;
    struct anim_color border;
};

/* What we currently display for a workspace. In contrast to i3_ws, this persists
 * when the workspaces are updated, and remains for a moment after the workspace
 * is gone so that the button can disappear smoothly. */
struct ws_button {
    uintptr_t id;
    int num;
    i3String *label;
    int label_width;
    bool closing;

    /* The width of the button when fully opened. */
    int full_width;

    anim_var_t x;
    anim_var_t w;
    struct anim_colors colors;

    TAILQ_ENTRY(ws_button) buttons;
};

TAILQ_HEAD(ws_button_head, ws_button);

/* The animated state of the bar on one output. */
struct bar_anim {
    char *output;

    /* Whether there is anything on display which could be animated. */
    bool initialized;
    struct ws_button_head buttons;

    /* The highlight below the label of the visible workspace. Its edges move
     * independently of each other, which makes it stretch. */
    bool highlight_shown;
    uintptr_t highlight_id;
    int highlight_num;
    anim_var_t left;
    anim_var_t right;
    struct anim_colors highlight;

    SLIST_ENTRY(bar_anim) bars;
};

/* Describes how a workspace button should look like once everything settled. */
struct ws_button_goal {
    const i3_ws *ws;
    int width;
    struct button_colors colors;
    /* The colors of the button itself if it is below the highlight. */
    struct button_colors below;
    /* Used internally by bar_anim_update(). */
    struct ws_button *button;
};

/**
 * Sets up the animations. The callback is called for each frame that needs to
 * be rendered.
 *
 */
void bar_anim_init(void (*render_frame)(void));

/**
 * Stops all animations and frees everything.
 *
 */
void bar_anim_free(void);

/**
 * Returns the state for the output with the given name, which is created if it
 * does not exist. The state does not belong to the i3_output because these are
 * recreated whenever an output changes.
 *
 */
struct bar_anim *bar_anim_get(const char *output);

/**
 * Animates the bar towards the given buttons (which are num in total). The first
 * one is placed at start_x and there are spacing pixels between them.
 *
 */
void bar_anim_update(struct bar_anim *bar, struct ws_button_goal *goals, int num,
                     int start_x, int spacing);

/**
 * Returns the colors which should be used for drawing right now.
 *
 */
struct button_colors bar_anim_colors(const struct anim_colors *colors);

/**
 * Mixes two colors: 0 results in a, 1 results in b.
 *
 */
color_t bar_anim_mix(color_t a, color_t b, double ratio);
