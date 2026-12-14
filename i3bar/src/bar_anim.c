/*
 * vim:ts=4:sw=4:expandtab
 *
 * i3bar - an xcb-based status- and ws-bar for i3
 * © 2010 Axel Wagner and contributors (see also: LICENSE)
 *
 * bar_anim.c: Animates the workspace buttons
 *
 */
#include "bar_anim.h"

#include <ev.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FRAMES_PER_SECOND 60.0

static anim_manager_t *manager;
static ev_timer frame_timer;
static void (*render_frame)(void);

static SLIST_HEAD(bar_anim_head, bar_anim) bars = SLIST_HEAD_INITIALIZER(bars);

static void frame_timer_cb(struct ev_loop *loop, ev_timer *watcher, int revents) {
    anim_manager_tick(manager, ev_now(main_loop));
    render_frame();
}

/*
 * The timer only runs while something is moving, an idle bar does not wake up.
 *
 */
static void frames_needed_cb(bool needed, void *userdata) {
    if (needed) {
        ev_timer_set(&frame_timer, 1 / FRAMES_PER_SECOND, 1 / FRAMES_PER_SECOND);
        ev_timer_start(main_loop, &frame_timer);
    } else {
        ev_timer_stop(main_loop, &frame_timer);
    }
}

/*
 * Sets up the animations. This is the place to tweak how they feel.
 *
 */
void bar_anim_init(void (*callback)(void)) {
    render_frame = callback;
    ev_timer_init(&frame_timer, frame_timer_cb, 0, 0);
    manager = anim_manager_new(frames_needed_cb, NULL);

    anim_curve_add_bezier(manager, "smooth", 0.2, 0.8, 0.2, 1);
    anim_curve_add_spring(manager, "bouncy", 0.5);
    anim_curve_add_spring(manager, "soft", 0.8);

    /* Buttons which appear, disappear and make room for each other */
    anim_config_add(manager, "buttons", "global");
    anim_config_set(manager, "buttons", true, 0.35, "smooth");

    anim_config_add(manager, "colors", "global");
    anim_config_set(manager, "colors", true, 0.3, "linear");

    /* The highlight: the edge in the direction of movement rushes ahead, the
     * other one is dragged along. */
    anim_config_add(manager, "highlight", "global");
    anim_config_add(manager, "highlightLead", "highlight");
    anim_config_set(manager, "highlightLead", true, 0.4, "bouncy");
    anim_config_add(manager, "highlightTrail", "highlight");
    anim_config_set(manager, "highlightTrail", true, 1.0, "soft");
}

static bool same_color(color_t a, color_t b) {
    return a.red == b.red && a.green == b.green && a.blue == b.blue && a.alpha == b.alpha;
}

static void color_init(struct anim_color *color, color_t value) {
    double lab[4];
    anim_rgba_to_oklab((double[]){value.red, value.green, value.blue, value.alpha}, lab);
    anim_var_init(&(color->var), manager, "colors", 4, lab);
    color->goal = value;
}

static void color_set(struct anim_color *color, color_t goal) {
    if (!same_color(color->goal, goal)) {
        double lab[4];
        anim_rgba_to_oklab((double[]){goal.red, goal.green, goal.blue, goal.alpha}, lab);
        anim_var_set(&(color->var), lab, ev_now(main_loop));
    }
    color->goal = goal;
}

/*
 * Creates a color_t including its colorpixel, which is needed for X core fonts.
 *
 */
static color_t make_color(const double rgba[4]) {
    char hex[sizeof("#rrggbbaa")];
    snprintf(hex, sizeof(hex), "#%02x%02x%02x%02x",
             (unsigned int)lround(rgba[0] * 255) & 0xff, (unsigned int)lround(rgba[1] * 255) & 0xff,
             (unsigned int)lround(rgba[2] * 255) & 0xff, (unsigned int)lround(rgba[3] * 255) & 0xff);
    return draw_util_hex_to_color(hex);
}

/*
 * On screens without true color, colors have to be allocated. We must not do
 * that for every intermediate color.
 *
 */
static bool can_mix_colors(void) {
    return root_screen->root_depth == 24 || root_screen->root_depth == 32;
}

static color_t color_get(const struct anim_color *color) {
    if (!anim_var_is_active(&(color->var)) || !can_mix_colors()) {
        return color->goal;
    }
    double rgba[4];
    anim_oklab_to_rgba(anim_var_get(&(color->var)), rgba);
    return make_color(rgba);
}

static void colors_init(struct anim_colors *colors, struct button_colors value) {
    color_init(&(colors->fg), value.fg);
    color_init(&(colors->bg), value.bg);
    color_init(&(colors->border), value.border);
}

static void colors_set(struct anim_colors *colors, struct button_colors goal) {
    color_set(&(colors->fg), goal.fg);
    color_set(&(colors->bg), goal.bg);
    color_set(&(colors->border), goal.border);
}

static void colors_destroy(struct anim_colors *colors) {
    anim_var_destroy(&(colors->fg.var));
    anim_var_destroy(&(colors->bg.var));
    anim_var_destroy(&(colors->border.var));
}

/*
 * Returns the colors which should be used for drawing right now.
 *
 */
struct button_colors bar_anim_colors(const struct anim_colors *colors) {
    return (struct button_colors){
        .fg = color_get(&(colors->fg)),
        .bg = color_get(&(colors->bg)),
        .border = color_get(&(colors->border)),
    };
}

/*
 * Mixes two colors.
 *
 */
color_t bar_anim_mix(color_t a, color_t b, double ratio) {
    if (ratio >= 1 || !can_mix_colors()) {
        return b;
    }
    if (ratio <= 0) {
        return a;
    }
    double lab_a[4], lab_b[4], rgba[4];
    anim_rgba_to_oklab((double[]){a.red, a.green, a.blue, a.alpha}, lab_a);
    anim_rgba_to_oklab((double[]){b.red, b.green, b.blue, b.alpha}, lab_b);
    for (int i = 0; i < 4; i++) {
        lab_a[i] += (lab_b[i] - lab_a[i]) * ratio;
    }
    anim_oklab_to_rgba(lab_a, rgba);
    return make_color(rgba);
}

static void button_free(struct bar_anim *bar, struct ws_button *button) {
    TAILQ_REMOVE(&(bar->buttons), button, buttons);
    anim_var_destroy(&(button->x));
    anim_var_destroy(&(button->w));
    colors_destroy(&(button->colors));
    I3STRING_FREE(button->label);
    free(button);
}

static void hide_highlight(struct bar_anim *bar) {
    if (bar->highlight_shown) {
        anim_var_destroy(&(bar->left));
        anim_var_destroy(&(bar->right));
        colors_destroy(&(bar->highlight));
        bar->highlight_shown = false;
    }
}

/*
 * Returns the state for the output with the given name.
 *
 */
struct bar_anim *bar_anim_get(const char *output) {
    struct bar_anim *bar;
    SLIST_FOREACH (bar, &bars, bars) {
        if (strcmp(bar->output, output) == 0) {
            return bar;
        }
    }

    bar = scalloc(1, sizeof(struct bar_anim));
    bar->output = sstrdup(output);
    TAILQ_INIT(&(bar->buttons));
    SLIST_INSERT_HEAD(&bars, bar, bars);
    return bar;
}

/*
 * Stops all animations and frees everything.
 *
 */
void bar_anim_free(void) {
    while (!SLIST_EMPTY(&bars)) {
        struct bar_anim *bar = SLIST_FIRST(&bars);
        SLIST_REMOVE_HEAD(&bars, bars);
        while (!TAILQ_EMPTY(&(bar->buttons))) {
            button_free(bar, TAILQ_FIRST(&(bar->buttons)));
        }
        hide_highlight(bar);
        free(bar->output);
        free(bar);
    }
    anim_manager_free(manager);
    manager = NULL;
}

static bool is_button_of(const struct ws_button *button, const i3_ws *ws) {
    if (button->id != 0 || ws->id != 0) {
        return button->id == ws->id;
    }
    /* A custom workspace_command does not necessarily provide IDs. */
    return strcmp(i3string_as_utf8(button->label), i3string_as_utf8(ws->name)) == 0;
}

/*
 * Returns the button of the workspace among those which are marked as closing.
 * A custom workspace_command can send duplicates, each needs its own button.
 *
 */
static struct ws_button *find_unclaimed_button(struct bar_anim *bar, const i3_ws *ws) {
    struct ws_button *button;
    TAILQ_FOREACH (button, &(bar->buttons), buttons) {
        if (button->closing && is_button_of(button, ws)) {
            return button;
        }
    }
    return NULL;
}

/*
 * Returns the button after the given one, or the first one for NULL.
 *
 */
static struct ws_button *next_button(struct bar_anim *bar, struct ws_button *button) {
    return button == NULL ? TAILQ_FIRST(&(bar->buttons)) : TAILQ_NEXT(button, buttons);
}

static void insert_button(struct bar_anim *bar, struct ws_button *after, struct ws_button *button) {
    if (after == NULL) {
        TAILQ_INSERT_HEAD(&(bar->buttons), button, buttons);
    } else {
        TAILQ_INSERT_AFTER(&(bar->buttons), after, button, buttons);
    }
}

/*
 * Creates a button for a new workspace after the button prev (can be NULL). It
 * opens up right where the previous button currently ends.
 *
 */
static struct ws_button *create_button(struct bar_anim *bar, struct ws_button *prev,
                                       const struct ws_button_goal *goal, int start_x, int spacing) {
    /* If this takes the place of workspaces which are just disappearing, sort
     * it in, so that it comes from the side the user would expect. */
    struct ws_button *next;
    while ((next = next_button(bar, prev)) != NULL && next->closing &&
           (goal->ws->num == -1 || goal->ws->num > next->num)) {
        prev = next;
    }

    double x = start_x;
    if (prev != NULL) {
        x = anim_var_get1(&(prev->x)) + anim_var_get1(&(prev->w)) + spacing;
    }

    struct ws_button *button = scalloc(1, sizeof(struct ws_button));
    button->id = goal->ws->id;
    anim_var_init1(&(button->x), manager, "buttons", x);
    anim_var_init1(&(button->w), manager, "buttons", 0);
    colors_init(&(button->colors), goal->below);
    insert_button(bar, prev, button);
    return button;
}

static void update_label(struct ws_button *button, const i3_ws *ws) {
    button->num = ws->num;
    button->label_width = ws->name_width;
    if (button->label == NULL ||
        i3string_is_markup(button->label) != i3string_is_markup(ws->name) ||
        strcmp(i3string_as_utf8(button->label), i3string_as_utf8(ws->name)) != 0) {
        I3STRING_FREE(button->label);
        button->label = i3string_copy(ws->name);
    }
}

/*
 * Moves the highlight to the workspace of the given goal.
 *
 */
static void update_highlight(struct bar_anim *bar, const struct ws_button_goal *goal, int x) {
    const double now = ev_now(main_loop);
    const double left = x;
    const double right = x + goal->width;

    if (!bar->highlight_shown) {
        anim_var_init1(&(bar->left), manager, "highlightTrail", left);
        anim_var_init1(&(bar->right), manager, "highlightLead", right);
        colors_init(&(bar->highlight), goal->colors);
        bar->highlight_shown = true;
        bar->highlight_id = goal->ws->id;
        bar->highlight_num = goal->ws->num;
        return;
    }

    const bool switched = (bar->highlight_id != goal->ws->id || bar->highlight_num != goal->ws->num);
    const double old_left = anim_var_goal1(&(bar->left));
    const double old_right = anim_var_goal1(&(bar->right));
    bar->highlight_id = goal->ws->id;
    bar->highlight_num = goal->ws->num;
    colors_set(&(bar->highlight), goal->colors);

    if (old_left != left || old_right != right) {
        const double center = (anim_var_get1(&(bar->left)) + anim_var_get1(&(bar->right))) / 2;
        const bool to_the_right = (left + right) / 2 >= center;
        anim_var_set_config(&(bar->left), to_the_right ? "highlightTrail" : "highlightLead");
        anim_var_set_config(&(bar->right), to_the_right ? "highlightLead" : "highlightTrail");
        anim_var_set1(&(bar->left), left, now);
        anim_var_set1(&(bar->right), right, now);
    } else if (switched) {
        /* When leaving an empty workspace, the new one often takes its exact
         * place. Give some feedback nevertheless. */
        anim_var_set_config(&(bar->right), "highlightLead");
        anim_var_kick1(&(bar->right), goal->width * 12, now);
    }
}

/*
 * Animates the bar towards the given buttons.
 *
 */
void bar_anim_update(struct bar_anim *bar, struct ws_button_goal *goals, int num,
                     int start_x, int spacing) {
    if (num == 0) {
        /* There always is a workspace on an output, so we just do not know them
         * yet (see got_output_reply). Keep the state until we do. */
        return;
    }

    const double now = ev_now(main_loop);
    struct ws_button *button;

    TAILQ_FOREACH (button, &(bar->buttons), buttons) {
        button->closing = true;
    }
    for (int i = 0; i < num; i++) {
        goals[i].button = find_unclaimed_button(bar, goals[i].ws);
        if (goals[i].button != NULL) {
            goals[i].button->closing = false;
        }
    }

    /* Make the order of the buttons match the order of the workspaces. */
    struct ws_button *prev = NULL;
    const struct ws_button_goal *highlighted = NULL;
    int highlighted_x = 0;
    int x = start_x;
    for (int i = 0; i < num; i++) {
        const struct ws_button_goal *goal = &goals[i];
        button = goal->button;
        if (button == NULL) {
            button = create_button(bar, prev, goal, start_x, spacing);
        } else {
            struct ws_button *expected = next_button(bar, prev);
            while (expected != NULL && expected != button && expected->closing) {
                expected = next_button(bar, expected);
            }
            if (expected != button) {
                TAILQ_REMOVE(&(bar->buttons), button, buttons);
                insert_button(bar, prev, button);
            }
        }
        prev = button;

        update_label(button, goal->ws);
        button->full_width = goal->width;

        if (goal->ws->visible && (highlighted == NULL || goal->ws->focused)) {
            highlighted = goal;
            highlighted_x = x;
        }
        x += goal->width + spacing;
    }

    /* Now that we know the highlighted workspace and the order, set the goals. */
    x = start_x;
    int i = 0;
    struct ws_button *next;
    for (button = TAILQ_FIRST(&(bar->buttons)); button != NULL; button = next) {
        next = TAILQ_NEXT(button, buttons);

        if (button->closing) {
            /* Shrink to nothing while the next button moves to this place. */
            anim_var_set1(&(button->x), x, now);
            anim_var_set1(&(button->w), 0, now);
            if (!anim_var_is_active(&(button->w))) {
                button_free(bar, button);
            }
            continue;
        }

        const struct ws_button_goal *goal = &goals[i++];
        struct button_colors colors = goal->colors;
        if (goal == highlighted) {
            colors.bg = goal->below.bg;
            colors.border = goal->below.border;
        }

        if (bar->initialized) {
            anim_var_set1(&(button->x), x, now);
            anim_var_set1(&(button->w), goal->width, now);
            colors_set(&(button->colors), colors);
        } else {
            /* Do not animate the very first time. */
            anim_var_warp1(&(button->x), x);
            anim_var_warp1(&(button->w), goal->width);
            colors_destroy(&(button->colors));
            colors_init(&(button->colors), colors);
        }
        x += goal->width + spacing;
    }
    bar->initialized = true;

    if (highlighted != NULL) {
        update_highlight(bar, highlighted, highlighted_x);
    } else {
        hide_highlight(bar);
    }
}
