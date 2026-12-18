use super::*;
use noili3::{
    cairo::{Context, FontSlant, FontWeight, Format, ImageSurface},
    icon, lens,
};
pub enum Action {
    Menu(usize),
    Command(&'static str),
    App(u32),
    Block(Value),
}
pub struct Hit(pub f64, pub f64, pub Action);

pub fn label(c: &Context, s: &str, x: f64, bold: bool, size: f64) -> Result<f64> {
    c.select_font_face(
        "sans",
        FontSlant::Normal,
        if bold {
            FontWeight::Bold
        } else {
            FontWeight::Normal
        },
    );
    c.set_font_size(size);
    let w = c.text_extents(s)?.x_advance();
    if x.is_finite() {
        c.move_to(x, size * 0.36);
        c.show_text(s)?;
    }
    Ok(w)
}
pub const HEIGHT: f64 = 72.;
pub fn draw(
    data: Vec<u8>,
    w: i32,
    h: i32,
    p: &noili3::Panel,
    apps: &[apps::App],
    blocks: &[Value],
    mode: &str,
    active_menu: Option<usize>,
    selection: &mut noili3::Selection,
) -> Result<(ImageSurface, Vec<Hit>)> {
    let surface = ImageSurface::create_for_data(data, Format::Rgb24, w, h, w * 4)?;
    let c = Context::new(&surface)?;
    let mut hits = vec![];
    let scale = p.height as f64 / HEIGHT;
    c.translate(p.margin as f64, p.top as f64 + p.height as f64 / 2.);
    c.scale(scale, scale);
    let width = (w as f64 - 2. * p.margin as f64) / scale;
    c.rectangle(0., -HEIGHT / 2., width, HEIGHT);
    c.clip();
    let compact = width < 1160.;
    let narrow = width < 880.;
    let pitch = if narrow {
        46.
    } else if compact {
        54.
    } else {
        66.
    };
    let divider = |x| -> Result<()> {
        c.set_source_rgba(1., 1., 1., 0.76);
        c.rectangle(x, -16., 1., 32.);
        c.fill()?;
        Ok(())
    };
    let glyph = |name, x, y, factor| -> Result<()> {
        c.save()?;
        c.translate(x, y);
        c.scale(factor, factor);
        icon(&c, name, 0., 0.)?;
        c.restore()?;
        Ok(())
    };
    let logo = if compact { 31. } else { 61. };
    let mut left = logo + 28.;
    if active_menu.is_some() {
        lens(&c, logo - 27., -26., 54., 52., true, false)?;
    }
    glyph("tiles", logo, 0., if compact { 0.82 } else { 1. })?;
    c.set_source_rgb(1., 1., 1.);
    if !narrow {
        let start = logo + if compact { 32. } else { 40. };
        left = start + label(&c, "noil-i3", start, true, if compact { 22. } else { 26. })? + 22.;
    }
    hits.push(Hit(0., left, Action::Menu(menu::ALL)));
    if width >= 360. {
        divider(left)?;
        let search = left + if compact { 28. } else { 38. };
        glyph("search", search, 0., 1.)?;
        let mut end = search + 24.;
        if !compact {
            c.set_source_rgb(1., 1., 1.);
            end = search + 26. + label(&c, "Search", search + 26., true, 21.)? + 12.;
        }
        hits.push(Hit(
            left,
            end,
            Action::Command("exec --no-startup-id rofi -show combi -combi-modes window,drun,run"),
        ));
        left = end;
    }
    // Keep the launcher group centered independently of changing status text.
    let reserve = if narrow {
        left.max(110.)
    } else if compact {
        250.
    } else {
        360.
    };
    let slots = ((width - 2. * reserve) / pitch).floor().max(0.) as usize;
    let controls = if slots >= 3 { 2 } else { 0 };
    let count = apps.len().min(slots - controls);
    let active = apps.iter().position(|v| v.focused).unwrap_or(0);
    let first = active.saturating_sub(count / 2).min(apps.len() - count);
    let extra = if controls > 0 { pitch * 0.27 } else { 0. };
    let mut x = (width - (count + controls) as f64 * pitch - extra) / 2.;
    if count + controls == 0 {
        x = left;
    }
    let mut focus = None;
    for app in &apps[first..first + count] {
        let mid = x + pitch / 2.;
        let factor = if narrow { 0.82 } else { 1. };
        if app.focused {
            focus = Some(x);
            lens(&c, x + 2., -28., pitch - 4., 51., true, false)?;
        }
        if let Some(image) = &app.icon {
            c.save()?;
            c.translate(mid, -3.);
            let scale = 38. * factor / image.width().max(image.height()) as f64;
            c.scale(scale, scale);
            c.set_source_surface(
                image,
                -0.5 * image.width() as f64,
                -0.5 * image.height() as f64,
            )?;
            c.source().set_filter(noili3::cairo::Filter::Best);
            c.paint()?;
            c.restore()?;
        } else if let Some(art) = app.fallback() {
            glyph(art, mid, -3., factor)?;
        } else {
            let text = app
                .class
                .rsplit('.')
                .next()
                .unwrap_or("")
                .chars()
                .take(2)
                .collect::<String>()
                .to_uppercase();
            c.save()?;
            c.rectangle(x, -20., pitch, 40.);
            c.clip();
            c.set_source_rgb(1., 1., 1.);
            let len = label(&c, &text, f64::NAN, true, 17.)?;
            label(&c, &text, mid - len / 2., true, 17.)?;
            c.restore()?;
        }
        if app.urgent {
            c.set_source_rgb(1., 0.27, 0.24);
            c.arc(mid + 17., -19., 4., 0., std::f64::consts::TAU);
            c.fill()?;
        }
        hits.push(Hit(x, x + pitch, Action::App(app.target())));
        x += pitch;
    }
    if let Some(pos) = focus {
        let (l, w) = selection.step(pos + pitch * 0.12, pitch * 0.76);
        c.set_source_rgb(1., 1., 1.);
        noili3::rect(&c, l, 23., w, 4., 2.);
        c.fill()?;
    } else {
        *selection = Default::default();
    }
    if controls > 0 {
        glyph("apps", x + pitch / 2., -3., 1.)?;
        hits.push(Hit(
            x,
            x + pitch,
            Action::Command("exec --no-startup-id noili3-app-launcher --toggle"),
        ));
        x += pitch;
        divider(x + extra / 2.)?;
        x += extra;
        glyph(
            "windows",
            x + pitch / 2.,
            -3.,
            if narrow { 0.8 } else { 1. },
        )?;
        hits.push(Hit(
            x,
            x + pitch,
            Action::Command("exec --no-startup-id rofi -show window"),
        ));
        x += pitch;
    }
    let mut end = width - if compact { 14. } else { 49. };
    let font = if narrow {
        16.
    } else if compact {
        18.
    } else {
        22.
    };
    let spacing = if narrow {
        10.
    } else if compact {
        17.
    } else {
        32.
    };
    let factor = if narrow {
        0.65
    } else if compact {
        0.8
    } else {
        1.
    };
    for b in blocks.iter().rev() {
        let name = b["name"].as_str().unwrap_or("");
        let name = if name == "tztime" && b["instance"] == "date" {
            "date"
        } else {
            name
        };
        let has_icon = matches!(
            name,
            "battery" | "wifi" | "wireless" | "volume" | "pulseaudio"
        );
        let mut s = b["full_text"].as_str().unwrap_or("").replace('\0', "");
        if s.is_empty() {
            continue;
        }
        let symbol_only = matches!(
            (name, s.as_str()),
            ("wireless", "wifi") | ("volume", "sound")
        );
        if symbol_only {
            s.clear();
        }
        let mut size = label(&c, &s, f64::NAN, true, font)?;
        let pad = if symbol_only {
            36. * factor
        } else if has_icon {
            54. * factor
        } else {
            0.
        };
        if end - size - pad < x + 10. {
            if let Some(short) = b["short_text"].as_str() {
                s = short.replace('\0', "");
                size = label(&c, &s, f64::NAN, true, font)?;
            }
        }
        if end - size - pad < x + 10. {
            continue;
        }
        let start = end - size - pad;
        if b["urgent"] == true {
            lens(&c, start - 6., -12., end - start + 12., 24., false, true)?;
        }
        if has_icon {
            glyph(
                name,
                start + if name == "battery" { 21. } else { 18. } * factor,
                0.,
                factor,
            )?;
        }
        if name == "battery" {
            if let Some(n) = s
                .split('%')
                .next()
                .and_then(|v| v.split_whitespace().last())
                .and_then(|v| v.parse::<f64>().ok())
            {
                c.set_source_rgb(0.06, 0.76, 0.39);
                c.rectangle(
                    start + 4. * factor,
                    -7. * factor,
                    32. * factor * n.clamp(0., 100.) / 100.,
                    14. * factor,
                );
                c.fill()?;
            }
        }
        c.set_source_rgb(1., 1., 1.);
        if let Some(hex) = b["color"]
            .as_str()
            .and_then(|s| s.strip_prefix('#'))
            .and_then(|s| s.get(..6))
            .and_then(|s| u32::from_str_radix(s, 16).ok())
        {
            c.set_source_rgb(
                (hex >> 16) as f64 / 255.,
                ((hex >> 8) & 255) as f64 / 255.,
                (hex & 255) as f64 / 255.,
            );
        }
        label(&c, &s, end - size, true, font)?;
        hits.push(Hit(start, end, Action::Block(b.clone())));
        end = start - spacing;
    }
    if !mode.is_empty() && x + 25. + label(&c, mode, f64::NAN, true, 13.)? < end {
        c.set_source_rgb(1., 1., 1.);
        label(&c, mode, x + 12., true, 13.)?;
    }
    Ok((surface, hits))
}
