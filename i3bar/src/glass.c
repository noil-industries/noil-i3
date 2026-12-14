/*
 * vim:ts=4:sw=4:expandtab
 *
 * i3bar - an xcb-based status- and ws-bar for i3
 * © 2010 Axel Wagner and contributors (see also: LICENSE)
 *
 * glass.c: The "liquid glass" look: a floating, rounded, frosted panel.
 *          See glass.h for an overview.
 *
 */
#include "common.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <xcb/xcb_aux.h>

/* Inner padding of the panel, in front of the logo and after the tray. */
static const int panel_padding_px = 8;
/* The logo: its offset from the panel padding, its size and the gap after it. */
static const int logo_offset_px = 4;
static const int logo_size_px = 18;
static const int logo_gap_px = 8;
/* Height of the pill-shaped buttons beyond the text height, and their radius. */
static const int pill_extra_px = 10;
static const int pill_radius_px = 9;
/* Extra vertical padding of the panel (on each side) in glass mode. */
static const int panel_vpad_px = 7;

/* Saturation boost of the blurred wallpaper, like backdrop-filter: saturate(). */
static const double backdrop_saturation = 1.85;

static bool enabled = false;
/* What the configuration asked for when the decision was made. */
static bool requested = false;
/* The height of the font, which determines the height of the buttons. */
static int font_height = 0;
/* Once windows were created with the glass geometry, it must not change. */
static bool decided = false;

static xcb_visualtype_t *win_visual = NULL;
static uint8_t win_depth = 0;
static xcb_visualtype_t *content_visual = NULL;

static xcb_atom_t wallpaper_atoms[2] = {XCB_NONE, XCB_NONE};

/* The wallpaper, fetched lazily and forgotten when it changes. */
static bool wallpaper_fetched = false;
static cairo_surface_t *wallpaper = NULL;

static xcb_atom_t intern_atom(const char *name) {
    xcb_intern_atom_reply_t *reply = xcb_intern_atom_reply(
        conn, xcb_intern_atom(conn, 0, strlen(name), name), NULL);
    if (reply == NULL) {
        return XCB_NONE;
    }
    const xcb_atom_t atom = reply->atom;
    free(reply);
    return atom;
}

void glass_init(xcb_visualtype_t *window_visual, uint8_t window_depth, bool font_is_pango,
                int new_font_height) {
    font_height = new_font_height;
    if (decided) {
        if (config.glass != requested) {
            ELOG("The glass setting of the bar can only change when i3bar is restarted.\n");
            requested = config.glass;
        }
        return;
    }

    win_visual = window_visual;
    win_depth = window_depth;
    enabled = false;

    /* The geometry of the bar windows depends on this decision. They are
     * created only after the configuration arrived, i.e. after this. */
    decided = true;
    requested = config.glass;

    if (!config.glass) {
        return;
    }

    if (!font_is_pango) {
        ELOG("glass: needs a Pango font (e.g. \"font pango:Inter 10\"), X core fonts "
             "cannot be drawn onto glass. Falling back to the classic look.\n");
        return;
    }

    content_visual = xcb_aux_find_visual_by_attrs(root_screen, -1, 32);
    if (content_visual == NULL) {
        ELOG("glass: the X server offers no 32-bit visual. Falling back to the classic look.\n");
        return;
    }

    wallpaper_atoms[0] = intern_atom("_XROOTPMAP_ID");
    wallpaper_atoms[1] = intern_atom("ESETROOT_PMAP_ID");

    /* Learn about new wallpapers. i3bar does not select any other events on
     * the root window. */
    const uint32_t mask = XCB_EVENT_MASK_PROPERTY_CHANGE;
    xcb_change_window_attributes(conn, root_screen->root, XCB_CW_EVENT_MASK, &mask);

    enabled = true;
    DLOG("glass: enabled (radius %d, margin %d/%d, blur %d)\n",
         config.glass_radius, config.glass_margin_vertical,
         config.glass_margin_horizontal, config.glass_blur);
}

bool glass_enabled(void) {
    return enabled;
}

int glass_offset_x(void) {
    return enabled ? logical_px(config.glass_margin_horizontal) : 0;
}

int glass_offset_y(void) {
    if (!enabled || config.position != POS_TOP) {
        return 0;
    }
    return logical_px(config.glass_margin_vertical);
}

int glass_window_height(int bar_height) {
    if (!enabled) {
        return bar_height;
    }
    return bar_height + logical_px(config.glass_margin_vertical);
}

int glass_content_width(const i3_output *output) {
    return MAX((int)output->rect.w - 2 * glass_offset_x(), 1);
}

int glass_leading_width(void) {
    if (!enabled) {
        return 0;
    }
    return logical_px(panel_padding_px + logo_offset_px + logo_size_px + logo_gap_px);
}

int glass_trailing_width(void) {
    return enabled ? logical_px(panel_padding_px) : 0;
}

int glass_default_padding(void) {
    return enabled ? 2 * logical_px(panel_vpad_px) : 0;
}

int glass_pill_height(int bar_height) {
    /* The text height plus some room, but never touching the panel edges. */
    return MAX(MIN(bar_height - 2 * logical_px(2), font_height + logical_px(pill_extra_px)), 1);
}

int glass_pill_y(int bar_height) {
    return (bar_height - glass_pill_height(bar_height)) / 2;
}

xcb_visualtype_t *glass_content_visual(void) {
    return content_visual;
}

/*
 * Adds a rounded rectangle to the current path.
 *
 */
static void rounded_rect(cairo_t *cr, double x, double y, double w, double h, double r) {
    r = fmax(0, fmin(r, fmin(w, h) / 2));
    cairo_new_sub_path(cr);
    cairo_arc(cr, x + w - r, y + r, r, -M_PI / 2, 0);
    cairo_arc(cr, x + w - r, y + h - r, r, 0, M_PI / 2);
    cairo_arc(cr, x + r, y + h - r, r, M_PI / 2, M_PI);
    cairo_arc(cr, x + r, y + r, r, M_PI, 3 * M_PI / 2);
    cairo_close_path(cr);
}

/*
 * Creates an X pixmap and a surface for it.
 *
 */
static void create_surface(surface_t *surface, xcb_drawable_t parent, uint8_t surface_depth,
                           xcb_visualtype_t *visual, int width, int height) {
    xcb_pixmap_t pixmap = xcb_generate_id(conn);
    xcb_create_pixmap(conn, surface_depth, pixmap, parent, width, height);
    draw_util_surface_init(conn, surface, pixmap, visual, width, height);
}

static void free_surface(surface_t *surface) {
    if (surface->id == XCB_NONE) {
        return;
    }
    draw_util_surface_free(conn, surface);
    xcb_free_pixmap(conn, surface->id);
    surface->id = XCB_NONE;
}

void glass_output_init(i3_output *output, int bar_height) {
    glass_output_free(output);
    if (!enabled) {
        return;
    }

    create_surface(&(output->content), output->bar.id, 32, content_visual,
                   output->rect.w, bar_height);
    create_surface(&(output->glass_raw), output->bar.id, win_depth, win_visual,
                   output->rect.w, glass_window_height(bar_height));
    output->glass_valid = false;
}

void glass_output_free(i3_output *output) {
    free_surface(&(output->content));
    free_surface(&(output->glass_raw));
    output->glass_valid = false;
}

void glass_invalidate_all(void) {
    if (wallpaper != NULL) {
        cairo_surface_destroy(wallpaper);
        wallpaper = NULL;
    }
    wallpaper_fetched = false;

    i3_output *output;
    SLIST_FOREACH (output, outputs, slist) {
        output->glass_valid = false;
    }
}

bool glass_is_wallpaper_change(xcb_window_t window, xcb_atom_t atom) {
    return enabled && window == root_screen->root && atom != XCB_NONE &&
           (atom == wallpaper_atoms[0] || atom == wallpaper_atoms[1]);
}

/*
 * Returns the wallpaper as published by the wallpaper setter, or NULL.
 *
 */
static cairo_surface_t *get_wallpaper(void) {
    if (wallpaper_fetched) {
        return wallpaper;
    }
    wallpaper_fetched = true;

    for (size_t i = 0; i < sizeof(wallpaper_atoms) / sizeof(wallpaper_atoms[0]); i++) {
        if (wallpaper_atoms[i] == XCB_NONE) {
            continue;
        }
        xcb_get_property_reply_t *prop = xcb_get_property_reply(
            conn,
            xcb_get_property(conn, 0, root_screen->root, wallpaper_atoms[i], XCB_GET_PROPERTY_TYPE_ANY, 0, 1),
            NULL);
        if (prop == NULL) {
            continue;
        }
        xcb_pixmap_t pixmap = XCB_NONE;
        if (prop->format == 32 && xcb_get_property_value_length(prop) >= 4) {
            pixmap = *((xcb_pixmap_t *)xcb_get_property_value(prop));
        }
        free(prop);
        if (pixmap == XCB_NONE) {
            continue;
        }

        /* The pixmap may already be gone, and we can only read it with the
         * root visual if it has the root depth. */
        xcb_get_geometry_reply_t *geom = xcb_get_geometry_reply(
            conn, xcb_get_geometry(conn, pixmap), NULL);
        if (geom == NULL) {
            continue;
        }
        if (geom->depth == root_screen->root_depth && geom->width > 0 && geom->height > 0) {
            wallpaper = cairo_xcb_surface_create(conn, pixmap, get_visualtype(root_screen),
                                                 geom->width, geom->height);
            DLOG("glass: using wallpaper pixmap 0x%08x (%dx%d)\n", pixmap, geom->width, geom->height);
        }
        free(geom);
        if (wallpaper != NULL) {
            break;
        }
    }

    if (wallpaper == NULL) {
        DLOG("glass: no wallpaper published on the root window\n");
    }
    return wallpaper;
}

/*
 * One pass of a box blur with the given radius over all four channels, in
 * one direction. Pixels beyond the edges repeat the edge pixels.
 *
 */
static void box_blur_pass(const uint8_t *src, uint8_t *dst, int width, int height, int stride,
                          int radius, bool horizontal) {
    const int lines = horizontal ? height : width;
    const int length = horizontal ? width : height;
    const int step = horizontal ? 4 : stride;
    const int line_step = horizontal ? stride : 4;
    const uint32_t size = 2 * radius + 1;

    for (int line = 0; line < lines; line++) {
        const uint8_t *in = src + line * line_step;
        uint8_t *out = dst + line * line_step;

        for (int c = 0; c < 4; c++) {
            uint32_t sum = 0;
            for (int i = -radius; i <= radius; i++) {
                const int idx = MIN(MAX(i, 0), length - 1);
                sum += in[idx * step + c];
            }
            for (int i = 0; i < length; i++) {
                out[i * step + c] = (uint8_t)((sum + size / 2) / size);
                const int leaving = MAX(i - radius, 0);
                const int entering = MIN(i + radius + 1, length - 1);
                sum += in[entering * step + c];
                sum -= in[leaving * step + c];
            }
        }
    }
}

/*
 * Approximates a gaussian blur with the given standard deviation by three box
 * blurs (which is what browsers do for backdrop-filter: blur(), too).
 *
 */
static void gaussian_blur(cairo_surface_t *image, double sigma) {
    /* For n box blurs of width w: sigma² = n (w² - 1) / 12 */
    const int radius = (int)lround((sqrt(4 * sigma * sigma + 1) - 1) / 2);
    if (radius < 1) {
        return;
    }

    cairo_surface_flush(image);
    uint8_t *data = cairo_image_surface_get_data(image);
    const int width = cairo_image_surface_get_width(image);
    const int height = cairo_image_surface_get_height(image);
    const int stride = cairo_image_surface_get_stride(image);
    uint8_t *tmp = smalloc((size_t)stride * height);

    for (int pass = 0; pass < 3; pass++) {
        box_blur_pass(data, tmp, width, height, stride, radius, true);
        box_blur_pass(tmp, data, width, height, stride, radius, false);
    }

    free(tmp);
    cairo_surface_mark_dirty(image);
}

/*
 * Boosts the saturation of an opaque image.
 *
 */
static void saturate(cairo_surface_t *image, double amount) {
    cairo_surface_flush(image);
    uint8_t *data = cairo_image_surface_get_data(image);
    const int width = cairo_image_surface_get_width(image);
    const int height = cairo_image_surface_get_height(image);
    const int stride = cairo_image_surface_get_stride(image);

    for (int y = 0; y < height; y++) {
        uint32_t *row = (uint32_t *)(data + y * stride);
        for (int x = 0; x < width; x++) {
            const uint32_t p = row[x];
            const double r = (p >> 16) & 0xff;
            const double g = (p >> 8) & 0xff;
            const double b = p & 0xff;
            const double alpha = (p >> 24) & 0xff;
            /* The channels are premultiplied: keep them within alpha. */
            const double luma = 0.2126 * r + 0.7152 * g + 0.0722 * b;
            const uint32_t nr = (uint32_t)lround(fmin(fmax(luma + (r - luma) * amount, 0), alpha));
            const uint32_t ng = (uint32_t)lround(fmin(fmax(luma + (g - luma) * amount, 0), alpha));
            const uint32_t nb = (uint32_t)lround(fmin(fmax(luma + (b - luma) * amount, 0), alpha));
            row[x] = (p & 0xff000000) | (nr << 16) | (ng << 8) | nb;
        }
    }
    cairo_surface_mark_dirty(image);
}

/*
 * The position of the bar window on the root window.
 *
 */
static void window_position(const i3_output *output, int bar_height, int *x, int *y) {
    *x = output->rect.x;
    if (config.position == POS_TOP) {
        *y = output->rect.y;
    } else {
        *y = output->rect.y + output->rect.h - glass_window_height(bar_height);
    }
}

/*
 * Renders the wallpaper with the frosted panel (but without tint) into the
 * output's glass_raw surface.
 *
 */
static void build_raw(i3_output *output, int bar_height) {
    surface_t *raw = &(output->glass_raw);
    cairo_t *cr = raw->cr;
    const int ox = glass_offset_x();
    const int oy = glass_offset_y();
    const int pw = glass_content_width(output);
    const int ph = bar_height;
    const double radius = logical_px(config.glass_radius);

    int wx, wy;
    window_position(output, bar_height, &wx, &wy);

    cairo_surface_t *wp = get_wallpaper();

    cairo_save(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    if (wp != NULL) {
        cairo_set_source_surface(cr, wp, -wx, -wy);
        cairo_pattern_set_extend(cairo_get_source(cr), CAIRO_EXTEND_PAD);
    } else if (win_depth == 32) {
        /* Let a compositor show (and possibly blur) what is behind. */
        cairo_set_source_rgba(cr, 0, 0, 0, 0);
    } else {
        cairo_set_source_rgb(cr, 0, 0, 0);
    }
    cairo_paint(cr);

    if (wp != NULL && config.glass_blur > 0) {
        const double sigma = logical_px(config.glass_blur);
        /* Three box blurs reach this far: sample real wallpaper there. */
        const int pad = (int)ceil(3 * sigma) + 1;
        const int iw = pw + 2 * pad;
        const int ih = ph + 2 * pad;
        cairo_surface_t *image = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, iw, ih);
        cairo_t *icr = cairo_create(image);
        cairo_set_operator(icr, CAIRO_OPERATOR_SOURCE);
        cairo_set_source_surface(icr, wp, -(wx + ox - pad), -(wy + oy - pad));
        cairo_pattern_set_extend(cairo_get_source(icr), CAIRO_EXTEND_PAD);
        cairo_paint(icr);
        cairo_destroy(icr);

        saturate(image, backdrop_saturation);
        gaussian_blur(image, sigma);

        rounded_rect(cr, ox, oy, pw, ph, radius);
        cairo_clip(cr);
        cairo_set_source_surface(cr, image, ox - pad, oy - pad);
        cairo_paint(cr);
        cairo_surface_destroy(image);
    }
    cairo_restore(cr);
    cairo_surface_flush(raw->surface);
}

/*
 * Paints the tint, the border and the specular highlights of the panel.
 *
 */
static void draw_panel(cairo_t *cr, double x, double y, double w, double h, double radius, color_t tint) {
    const double line = logical_px(1);

    cairo_save(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);

    rounded_rect(cr, x, y, w, h, radius);
    cairo_set_source_rgba(cr, tint.red, tint.green, tint.blue, tint.alpha);
    cairo_fill(cr);

    /* Everything else is drawn inside the panel only. */
    rounded_rect(cr, x, y, w, h, radius);
    cairo_clip(cr);

    /* The border, which is brightest at the top, where the light comes
     * from, and catches a little light again at the bottom edge. */
    rounded_rect(cr, x + line / 2, y + line / 2, w - line, h - line, radius - line / 2);
    cairo_pattern_t *glow = cairo_pattern_create_linear(0, y, 0, y + h);
    cairo_pattern_add_color_stop_rgba(glow, 0.0, 1, 1, 1, 0.45);
    cairo_pattern_add_color_stop_rgba(glow, 0.35, 1, 1, 1, 0.22);
    cairo_pattern_add_color_stop_rgba(glow, 0.65, 1, 1, 1, 0.16);
    cairo_pattern_add_color_stop_rgba(glow, 1.0, 1, 1, 1, 0.22);
    cairo_set_source(cr, glow);
    cairo_set_line_width(cr, line);
    cairo_stroke(cr);
    cairo_pattern_destroy(glow);

    /* The specular edge: a crisp, bright line just inside the top border,
     * fading out towards the rounded corners. */
    cairo_pattern_t *specular = cairo_pattern_create_linear(x, 0, x + w, 0);
    const double fade = fmin(0.5, (radius * 1.5) / fmax(w, 1));
    cairo_pattern_add_color_stop_rgba(specular, 0.0, 1, 1, 1, 0);
    cairo_pattern_add_color_stop_rgba(specular, fade, 1, 1, 1, 0.45);
    cairo_pattern_add_color_stop_rgba(specular, 1 - fade, 1, 1, 1, 0.45);
    cairo_pattern_add_color_stop_rgba(specular, 1.0, 1, 1, 1, 0);
    cairo_rectangle(cr, x + radius / 2, y + line, w - radius, line);
    cairo_set_source(cr, specular);
    cairo_fill(cr);
    cairo_pattern_destroy(specular);

    cairo_restore(cr);
}

/*
 * Sets the bar window's background to the empty panel, so that tray icons
 * with a ParentRelative background (and exposed areas, before the next
 * frame) look right.
 *
 */
static void set_window_background(i3_output *output, color_t tint, int bar_height) {
    const int height = glass_window_height(bar_height);
    surface_t background;
    create_surface(&background, output->bar.id, win_depth, win_visual, output->rect.w, height);

    cairo_t *cr = background.cr;
    cairo_save(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_surface(cr, output->glass_raw.surface, 0, 0);
    cairo_paint(cr);
    cairo_restore(cr);
    draw_panel(cr, glass_offset_x(), glass_offset_y(), glass_content_width(output), bar_height,
               logical_px(config.glass_radius), tint);
    cairo_surface_flush(background.surface);

    xcb_change_window_attributes(conn, output->bar.id, XCB_CW_BACK_PIXMAP,
                                 (uint32_t[]){background.id});
    /* The server keeps the pixmap alive as long as it is the background. */
    free_surface(&background);
}

void glass_compose(i3_output *output, color_t tint, color_t idle_tint, int bar_height) {
    if (!enabled || output->glass_raw.id == XCB_NONE || output->content.id == XCB_NONE) {
        return;
    }

    if (!output->glass_valid) {
        build_raw(output, bar_height);
        set_window_background(output, idle_tint, bar_height);
        output->glass_valid = true;
    }

    const double ox = glass_offset_x();
    const double oy = glass_offset_y();
    const double pw = glass_content_width(output);
    const double radius = logical_px(config.glass_radius);
    cairo_t *cr = output->buffer.cr;

    cairo_save(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_surface(cr, output->glass_raw.surface, 0, 0);
    cairo_paint(cr);
    cairo_restore(cr);

    draw_panel(cr, ox, oy, pw, bar_height, radius, tint);

    cairo_surface_flush(output->content.surface);
    cairo_save(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
    rounded_rect(cr, ox, oy, pw, bar_height, radius);
    cairo_clip(cr);
    cairo_set_source_surface(cr, output->content.surface, ox, oy);
    cairo_paint(cr);
    cairo_restore(cr);

    CAIRO_SURFACE_FLUSH(output->buffer.surface);
}

void glass_draw_pill(surface_t *surface, color_t bg, color_t border, double x, double w,
                     int bar_height, bool lens, bool capsule) {
    if (w <= 0) {
        return;
    }
    cairo_t *cr = surface->cr;
    const double line = logical_px(1);
    const double y = glass_pill_y(bar_height);
    const double h = glass_pill_height(bar_height);
    const double radius = capsule ? h / 2 : fmin(logical_px(pill_radius_px), h / 2);

    cairo_save(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);

    if (lens) {
        /* A soft shadow below the lens, which lifts it off the panel. */
        for (int i = 3; i >= 1; i--) {
            const double spread = logical_px(i);
            rounded_rect(cr, x - spread, y - spread + logical_px(2), w + 2 * spread, h + 2 * spread, radius + spread);
            /* Fades with the lens while its color is animated. */
            cairo_set_source_rgba(cr, 0, 0, 0, 0.06 * fmin(1, bg.alpha * 4));
            cairo_fill(cr);
        }

        /* The body: brighter at the top, like curved glass catching light. */
        cairo_pattern_t *body = cairo_pattern_create_linear(0, y, 0, y + h);
        cairo_pattern_add_color_stop_rgba(body, 0, bg.red, bg.green, bg.blue, fmin(1, bg.alpha * 1.35));
        cairo_pattern_add_color_stop_rgba(body, 1, bg.red, bg.green, bg.blue, bg.alpha * 0.55);
        rounded_rect(cr, x, y, w, h, radius);
        cairo_set_source(cr, body);
        cairo_fill(cr);
        cairo_pattern_destroy(body);
    } else {
        rounded_rect(cr, x, y, w, h, radius);
        cairo_set_source_rgba(cr, bg.red, bg.green, bg.blue, bg.alpha);
        cairo_fill(cr);
    }

    if (border.alpha > 0 && w > 2 * line) {
        rounded_rect(cr, x + line / 2, y + line / 2, w - line, h - line, radius - line / 2);
        cairo_set_source_rgba(cr, border.red, border.green, border.blue, border.alpha);
        cairo_set_line_width(cr, line);
        cairo_stroke(cr);
    }

    if (lens && w > 2 * radius) {
        /* The specular highlight just inside the top edge. */
        cairo_rectangle(cr, x + radius * 0.75, y + line, w - radius * 1.5, line);
        cairo_set_source_rgba(cr, 1, 1, 1, fmin(0.7, 0.35 + bg.alpha));
        cairo_fill(cr);
    }

    cairo_restore(cr);
    CAIRO_SURFACE_FLUSH(surface->surface);
}

void glass_draw_dot(surface_t *surface, color_t color, double x, int bar_height) {
    cairo_t *cr = surface->cr;
    cairo_save(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
    cairo_arc(cr, x, bar_height / 2.0, logical_px(3), 0, 2 * M_PI);
    cairo_set_source_rgba(cr, color.red, color.green, color.blue, color.alpha);
    cairo_fill(cr);
    cairo_restore(cr);
    CAIRO_SURFACE_FLUSH(surface->surface);
}

void glass_draw_outline(surface_t *surface, color_t color, double x, double w, int bar_height) {
    if (w <= 0) {
        return;
    }
    cairo_t *cr = surface->cr;
    const double line = logical_px(1);
    const double y = glass_pill_y(bar_height);
    const double h = glass_pill_height(bar_height);
    const double radius = fmin(logical_px(pill_radius_px), h / 2);

    cairo_save(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
    rounded_rect(cr, x + line / 2, y + line / 2, w - line, h - line, radius - line / 2);
    cairo_set_source_rgba(cr, color.red, color.green, color.blue, color.alpha);
    cairo_set_line_width(cr, line);
    cairo_stroke(cr);
    cairo_restore(cr);
    CAIRO_SURFACE_FLUSH(surface->surface);
}

void glass_draw_logo(surface_t *surface, color_t color, int x, int bar_height) {
    cairo_t *cr = surface->cr;
    const double size = logical_px(logo_size_px);
    /* The logo is drawn on a 24×24 grid, like the icon in the concept. */
    const double unit = size / 24.0;
    const double left = x + logical_px(panel_padding_px + logo_offset_px);
    const double top = (bar_height - size) / 2.0;

    cairo_save(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
    cairo_set_source_rgba(cr, color.red, color.green, color.blue, color.alpha);
    cairo_set_line_width(cr, 2 * unit);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    rounded_rect(cr, left + 3 * unit, top + 3 * unit, 8 * unit, 18 * unit, 2 * unit);
    rounded_rect(cr, left + 13 * unit, top + 3 * unit, 8 * unit, 8 * unit, 2 * unit);
    rounded_rect(cr, left + 13 * unit, top + 13 * unit, 8 * unit, 8 * unit, 2 * unit);
    cairo_stroke(cr);
    cairo_restore(cr);
    CAIRO_SURFACE_FLUSH(surface->surface);
}
