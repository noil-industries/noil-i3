/*
 * vim:ts=4:sw=4:expandtab
 *
 * i3bar - an xcb-based status- and ws-bar for i3
 * © 2010 Axel Wagner and contributors (see also: LICENSE)
 *
 * glass.c: The "liquid glass" look: a floating, rounded, frosted panel.
 *
 * The panel is inset from the screen edges by a margin, so the bar window is
 * taller than the panel (bar_height) and wider than its content. Everything
 * the bar shows (workspace buttons, statusline, …) is drawn into a separate
 * content layer with an alpha channel, which is then composited onto the
 * frosted panel:
 *
 *   wallpaper ─┬──────────────────────────────── margins around the panel
 *              └─ saturate + gaussian blur ──┐
 *                                            ├─ panel (rounded rectangle)
 *   tint (bar background color) ─────────────┤
 *   border + specular top edge ──────────────┤
 *   content layer (buttons, statusline) ─────┘
 *
 * X11 clients cannot see what is behind their own window. The wallpaper is
 * taken from the root window pixmap which wallpaper setters (feh, nitrogen,
 * hsetroot, xwallpaper, …) publish in _XROOTPMAP_ID. As the bar is a dock and
 * no window can be below it, this is exactly what is behind the bar, and it
 * works without a compositor. When no wallpaper is published, the margins are
 * left transparent (with --transparency, so that a compositor shows and may
 * blur whatever is behind) or black.
 *
 */
#pragma once

#include <config.h>

#include <stdbool.h>

#include "libi3.h"

typedef struct i3_output i3_output;

/**
 * Decides whether the glass look is used. To be called whenever the
 * configuration was (re)loaded and the font is set, before bar_height is
 * computed. Once windows exist, the decision is not changed anymore, because
 * the window geometry depends on it.
 *
 */
void glass_init(xcb_visualtype_t *window_visual, uint8_t window_depth, bool font_is_pango,
                int font_height);

/**
 * Returns true if the bar is drawn as glass.
 *
 */
bool glass_enabled(void);

/**
 * Horizontal distance between the window edge and the panel.
 *
 */
int glass_offset_x(void);

/**
 * Vertical distance between the window edge and the panel.
 *
 */
int glass_offset_y(void);

/**
 * The height of the bar window: the panel (bar_height) plus the margin
 * towards the screen edge.
 *
 */
int glass_window_height(int bar_height);

/**
 * The width available for the content of the bar on the given output.
 *
 */
int glass_content_width(const i3_output *output);

/**
 * Space reserved in front of the workspace buttons (for the logo) and after
 * the statusline/tray, inside the panel.
 *
 */
int glass_leading_width(void);
int glass_trailing_width(void);

/**
 * The extra vertical padding of the bar in glass mode, which makes room for
 * the pill-shaped buttons.
 *
 */
int glass_default_padding(void);

/**
 * The vertical extent of the pill-shaped buttons within the panel.
 *
 */
int glass_pill_y(int bar_height);
int glass_pill_height(int bar_height);

/**
 * The 32-bit visual used for the content layers.
 *
 */
xcb_visualtype_t *glass_content_visual(void);

/**
 * Creates (or recreates) the glass surfaces of an output, once its bar window
 * exists. The panel itself is rendered on the next glass_compose(), which
 * also sets the window background to the empty panel so that tray icons with
 * a ParentRelative background blend in.
 *
 */
void glass_output_init(i3_output *output, int bar_height);

/**
 * Frees the glass surfaces of an output.
 *
 */
void glass_output_free(i3_output *output);

/**
 * Forgets the wallpaper and makes all panels be rebuilt on the next frame.
 *
 */
void glass_invalidate_all(void);

/**
 * Returns true if the given PropertyNotify event announces a new wallpaper.
 *
 */
bool glass_is_wallpaper_change(xcb_window_t window, xcb_atom_t atom);

/**
 * Composites the frosted panel with the given tint and the output's content
 * layer into the output's buffer. idle_tint (the regular bar background) is
 * used for the window background, which is visible behind tray icons.
 *
 */
void glass_compose(i3_output *output, color_t tint, color_t idle_tint, int bar_height);

/**
 * Draws a pill-shaped button background. lens draws the highlighted
 * (focused) variant, which has a vertical gradient, a specular top edge and a
 * soft shadow. capsule makes the ends fully round.
 *
 */
void glass_draw_pill(surface_t *surface, color_t bg, color_t border, double x, double w,
                     int bar_height, bool lens, bool capsule);

/**
 * Draws the small dot which marks an urgent workspace, centered at x.
 *
 */
void glass_draw_dot(surface_t *surface, color_t color, double x, int bar_height);

/**
 * Draws the outline of the capsule around the tray icons.
 *
 */
void glass_draw_outline(surface_t *surface, color_t color, double x, double w, int bar_height);

/**
 * Draws the tiling logo at the start of the panel.
 *
 */
void glass_draw_logo(surface_t *surface, color_t color, int x, int bar_height);
