//! CPU glass compositor for tightly packed XRGB8888 scanlines.
pub use cairo;
use cairo::Context;
use std::f64::consts::PI;

// Separable rolling sums keep cost independent of the frost radius.
fn blur(data: &mut [u8], w: usize, r: usize) {
    let h = data.len() / 4 / w;
    let mut scratch = data.to_vec();
    for _ in 0..3 {
        for vertical in [false, true] {
            let (lines, n, step, pitch) = if vertical {
                (w, h, w * 4, 4)
            } else {
                (h, w, 4, w * 4)
            };
            for l in 0..lines {
                for c in 0..3 {
                    let base = l * pitch + c;
                    let sample = |i: usize| data[base + i.min(n - 1) * step] as usize;
                    let mut sum = sample(0) * r + (0..=r).map(sample).sum::<usize>();
                    for i in 0..n {
                        scratch[base + i * step] = ((sum + r) / (2 * r + 1)) as u8;
                        sum += sample(i + r + 1);
                        sum -= sample(i.saturating_sub(r));
                    }
                }
            }
            data.copy_from_slice(&scratch);
        }
    }
}

pub struct Panel {
    pub margin: usize,
    pub top: usize,
    pub height: usize,
    pub radius: usize,
    pub frost: usize,
}
impl Panel {
    /// Preserve the wallpaper outside the contour. Bend samples inward at the meniscus.
    pub fn render(&self, pixels: &mut [u8], width: usize) {
        if width == 0 || self.margin >= width / 2 || self.height == 0 {
            return;
        }
        let h = pixels.len() / 4 / width;
        if self.radius == 0 && self.margin == 0 && self.top == 0 && self.height == h {
            for dst in pixels.chunks_exact_mut(4) {
                dst.copy_from_slice(&[18, 17, 16, 255]);
            }
            return;
        }
        let mut fog = pixels.to_vec();
        if self.frost > 0 {
            blur(&mut fog, width, self.frost.min(96));
        }
        let half = (width - 2 * self.margin) as f32 / 2.;
        let b = self.height as f32 / 2.;
        let r = (self.radius as f32).min(b).min(half);
        for y in self.top..h.min(self.top.saturating_add(self.height)) {
            let dy = (y - self.top) as f32 + 0.5 - b;
            for x in self.margin..width - self.margin {
                let dx = x as f32 + 0.5 - width as f32 / 2.;
                let qx = dx.abs() - half + r;
                let qy = dy.abs() - b + r;
                let d = r - qx.max(qy).min(0.) - qx.max(0.).hypot(qy.max(0.));
                if d <= -0.5 {
                    continue;
                }
                let bend = (1. - d / b).clamp(0., 1.).powi(4);
                let sx = (x as f32 - dx.signum() * qx.max(0.) * bend * 0.45).round() as usize;
                let sy = (y as f32 - dy * bend * 0.52).round() as usize;
                let j = (sy.min(h - 1) * width + sx.min(width - 1)) * 4;
                let i = (y * width + x) * 4;
                let t = x as f32 / width as f32;
                let hue = (t * 10. + dy / b * 1.3).cos() * 0.5 + 0.5;
                let rim = (1.45 - d).clamp(0., 1.);
                let light = bend * if dy < 0. { 0.26 } else { 0.17 };
                // XRGB is stored in BGR order. Keep the middle dark even over white.
                let body = [54., 29., 26.];
                let sheen = (1. - dy / b) * 3.;
                let mean = (fog[j] as f32 + fog[j + 1] as f32 + fog[j + 2] as f32) / 3.;
                for c in 0..3 {
                    let edge = [255., 225. - 72. * hue, 122. + 114. * hue][c];
                    let backdrop = fog[j + c] as f32 * 1.25 - mean * 0.25;
                    let glass = body[c] + sheen + backdrop * 0.14 + light * edge;
                    let v = glass + (edge - glass) * rim * 0.86;
                    let old = pixels[i + c] as f32;
                    pixels[i + c] = (old + (v - old) * (d + 0.5).min(1.)) as u8;
                }
            }
        }
    }
}

pub fn rect(cr: &Context, x: f64, y: f64, w: f64, h: f64, r: f64) {
    let r = r.min(w / 2.).min(h / 2.);
    cr.new_sub_path();
    for (i, (a, b)) in [
        (x + w - r, y + r),
        (x + w - r, y + h - r),
        (x + r, y + h - r),
        (x + r, y + r),
    ]
    .iter()
    .enumerate()
    {
        let angle = (i as f64 - 1.) * PI / 2.;
        cr.arc(*a, *b, r, angle, angle + PI / 2.);
    }
    cr.close_path();
}
pub fn lens(
    cr: &Context,
    x: f64,
    y: f64,
    w: f64,
    h: f64,
    focused: bool,
    urgent: bool,
) -> Result<(), cairo::Error> {
    if !focused && !urgent {
        return Ok(());
    }
    rect(cr, x, y, w, h, 5.);
    if urgent {
        cr.set_source_rgba(0.8, 0.1, 0.24, 0.94);
    } else {
        cr.set_source_rgba(1., 1., 1., 0.18);
    }
    cr.fill()
}

/// Dock glyphs use a 36-unit square, centered on the pointer target.
pub fn icon(c: &Context, name: &str, x: f64, y: f64) -> Result<(), cairo::Error> {
    c.save()?;
    c.translate(x, y);
    c.new_path();
    c.set_line_width(2.2);
    c.set_line_cap(cairo::LineCap::Round);
    c.set_line_join(cairo::LineJoin::Round);
    c.set_source_rgb(1., 1., 1.);
    let line = |x, y, u, v| {
        c.move_to(x, y);
        c.line_to(u, v);
    };
    let dot = |x, y, r| {
        c.new_sub_path();
        c.arc(x, y, r, 0., 2. * PI);
    };
    match name {
        "tiles" => {
            c.rectangle(-20., -15., 15., 30.);
            for y in [-15., 2.] {
                c.rectangle(-2., y, 22., 13.);
            }
            c.fill()?;
        }
        "search" => {
            dot(-3., -3., 9.5);
            line(4., 4., 12., 12.);
        }
        "terminal" => {
            rect(c, -18., -16., 36., 24., 3.);
            line(-12., -10., -6., -5.);
            c.line_to(-12., 0.);
            line(-2., 0., 5., 0.);
            line(-3., 9., -3., 14.);
            line(3., 9., 3., 14.);
            line(-10., 15., 10., 15.);
        }
        "web" => {
            c.set_source_rgb(0.10, 0.58, 1.);
            dot(0., 0., 16.);
            c.save()?;
            c.scale(0.46, 1.);
            dot(0., 0., 16.);
            c.restore()?;
            line(-16., 0., 16., 0.);
            for sign in [-1., 1.] {
                c.move_to(-12., sign * 10.);
                c.curve_to(-6., sign * 5., 6., sign * 5., 12., sign * 10.);
            }
        }
        "files" => {
            c.set_source_rgb(0.96, 0.47, 0.08);
            rect(c, -18., -14., 15., 10., 3.);
            rect(c, -18., -11., 36., 25., 3.);
            c.fill()?;
            c.set_source_rgb(0.28, 0.15, 0.05);
            line(-18., -7., 18., -7.);
            c.stroke()?;
            c.set_source_rgb(1., 0.56, 0.12);
            rect(c, -18., -6., 36., 20., 3.);
            c.fill()?;
        }
        "music" => {
            c.set_source_rgb(0.09, 0.78, 0.34);
            dot(0., 0., 17.);
            c.fill()?;
            c.set_source_rgb(0.03, 0.06, 0.05);
            for i in 0..3 {
                let n = i as f64;
                let y = 6. * n - 6.;
                c.set_line_width(3.3 - n * 0.5);
                c.move_to(-11. + n, y);
                c.curve_to(-4., y - 2.8, 4., y - 2.5, 11. - n, y + 1.);
                c.stroke()?;
            }
        }
        "chat" => {
            c.set_source_rgb(0.64, 0.37, 1.);
            c.set_line_width(3.);
            c.move_to(-11., 10.);
            c.line_to(-14., 10.);
            c.arc(-14., 7., 3., PI / 2., PI);
            c.arc(-14., -11., 3., PI, 1.5 * PI);
            c.arc(14., -11., 3., 1.5 * PI, 2. * PI);
            c.arc(14., 7., 3., 0., PI / 2.);
            c.line_to(-4., 10.);
            c.line_to(-11., 16.);
            c.close_path();
            c.stroke()?;
            c.set_source_rgb(1., 1., 1.);
            for i in [-7., 0., 7.] {
                dot(i, -2., 2.);
            }
            c.fill()?;
        }
        "apps" => {
            for i in [-10., 0., 10.] {
                for j in [-10., 0., 10.] {
                    dot(i, j, 3.);
                }
            }
            c.fill()?;
        }
        "windows" => {
            rect(c, -9., -16., 27., 23., 2.);
            c.stroke()?;
            rect(c, -18., -7., 27., 23., 2.);
            c.set_source_rgb(0.06, 0.065, 0.07);
            c.fill_preserve()?;
            c.set_source_rgb(1., 1., 1.);
        }
        "wireless" | "wifi" => {
            c.set_line_cap(cairo::LineCap::Butt);
            c.set_line_width(4.);
            for r in [8., 15., 22.] {
                c.new_sub_path();
                c.arc(0., 11., r, -2.34, -0.80);
            }
            c.stroke()?;
            dot(0., 11., 2.5);
            c.fill()?;
        }
        "volume" | "pulseaudio" => {
            c.move_to(-15., -5.);
            for (a, b) in [(-9., -5.), (-3., -11.), (-3., 11.), (-9., 5.), (-15., 5.)] {
                c.line_to(a, b);
            }
            c.close_path();
            c.fill()?;
            c.set_line_width(3.);
            for r in [9., 16.] {
                c.new_sub_path();
                c.arc(-1., 0., r, -0.82, 0.82);
            }
        }
        "battery" => {
            rect(c, -20., -10., 38., 20., 3.);
            c.stroke()?;
            c.set_line_width(3.);
            line(21., -3., 21., 3.);
        }
        _ => {}
    }
    c.stroke()?;
    c.restore()
}

/// Two easing curves stretch the leading edge and let the trailing edge catch up.
#[derive(Default)]
pub struct Selection {
    current: Option<[f64; 2]>,
    from: [f64; 2],
    target: [f64; 2],
    started: Option<std::time::Instant>,
}
impl Selection {
    pub fn moving(&self) -> bool {
        self.started.is_some()
    }
    pub fn step(&mut self, x: f64, width: f64) -> (f64, f64) {
        let goal = [x, x + width];
        if goal != self.target {
            self.from = self.current.unwrap_or(goal);
            self.started = self.current.map(|_| std::time::Instant::now());
            self.target = goal;
        }
        let t = self
            .started
            .map_or(1., |start| (start.elapsed().as_secs_f64() / 0.24).min(1.));
        if t >= 1. {
            self.started = None;
        }
        let mut edges = goal;
        for (i, edge) in edges.iter_mut().enumerate() {
            let lead = (goal[0] > self.from[0]) == (i == 1);
            *edge += (self.from[i] - *edge) * (1. - t).powi(if lead { 4 } else { 2 });
        }
        self.current = Some(edges);
        (edges[0], (edges[1] - edges[0]).max(1.))
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn frost_preserves_flat_colors_even_on_tiny_surfaces() {
        let mut pixels = [40, 98, 115, 255].repeat(6);
        let original = pixels.clone();
        blur(&mut pixels, 3, 96);
        assert_eq!(pixels, original);
    }
    #[test]
    fn panel_preserves_margins_and_symmetric_corners() {
        let mut pixels = [10, 20, 30, 255].repeat(48 * 24);
        let original = pixels.clone();
        Panel {
            top: 4,
            margin: 5,
            height: 20,
            radius: 10,
            frost: 4,
        }
        .render(&mut pixels, 48);
        for i in 0..48 * 24 {
            let (x, y) = (i % 48, i / 48);
            if y < 4 || !(5..43).contains(&x) || ([5, 42].contains(&x) && [4, 23].contains(&y)) {
                assert_eq!(pixels[i * 4..i * 4 + 4], original[i * 4..i * 4 + 4]);
            }
        }
        assert_ne!(pixels, original);
    }
    #[test]
    fn selection_settles_and_stops_ticking() {
        let mut selection = Selection::default();
        assert_eq!(selection.step(20., 30.), (20., 30.));
        assert!(!selection.moving());
        selection.step(90., 40.);
        assert!(selection.moving());
        selection.started = Some(std::time::Instant::now() - std::time::Duration::from_secs(1));
        assert_eq!(selection.step(90., 40.), (90., 40.));
        assert!(!selection.moving());
    }
}
