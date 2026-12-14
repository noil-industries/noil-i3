use super::*;
use noili3::cairo::{Format, ImageSurface};

#[derive(Default)]
pub struct App {
    pub class: String,
    windows: Vec<u32>,
    last: Option<u32>,
    pub focused: bool,
    pub urgent: bool,
    pub icon: Option<ImageSurface>,
}

impl App {
    pub fn target(&self) -> u32 {
        let index = self
            .windows
            .iter()
            .position(|id| Some(*id) == self.last)
            .unwrap_or(0);
        self.windows[(index + usize::from(self.focused)) % self.windows.len()]
    }

    pub fn fallback(&self) -> Option<&'static str> {
        match self.class.as_str() {
            "xterm" | "uxterm" | "alacritty" | "kitty" | "gnome-terminal" | "konsole" | "st" => {
                Some("terminal")
            }
            "firefox" | "chromium" | "google-chrome" | "brave-browser" => Some("web"),
            "nautilus" | "org.gnome.nautilus" | "thunar" | "dolphin" => Some("files"),
            "spotify" => Some("music"),
            "discord" | "slack" | "telegramdesktop" => Some("chat"),
            _ => None,
        }
    }
}

// Keep first-seen order even when i3 reorders containers on focus or move.
fn collect(node: &Value, apps: &mut Vec<App>) {
    if node["type"] == "dockarea" || node["name"] == "__i3" && node["type"] == "output" {
        return;
    }
    if let Some(id) = node["window"].as_u64().map(|id| id as u32) {
        let props = &node["window_properties"];
        let class = ["class", "instance"]
            .iter()
            .filter_map(|key| props[*key].as_str())
            .find(|s| !s.is_empty())
            .map(str::to_lowercase)
            .unwrap_or_else(|| format!("#{id}"));
        let app = match apps.iter_mut().find(|a| a.class == class) {
            Some(app) => app,
            None => {
                apps.push(App {
                    class,
                    ..Default::default()
                });
                apps.last_mut().unwrap()
            }
        };
        app.windows.push(id);
        if node["focused"] == true {
            app.focused = true;
            app.last = Some(id);
        }
        app.urgent |= node["urgent"] == true;
    }
    for key in ["nodes", "floating_nodes"] {
        if let Some(children) = node[key].as_array() {
            for child in children {
                collect(child, apps);
            }
        }
    }
}

pub fn update(apps: &mut Vec<App>, tree: &Value, x: &X, atom: u32) {
    let mut next = Vec::new();
    collect(tree, &mut next);
    next.sort_by_key(|a| {
        apps.iter()
            .position(|old| old.class == a.class)
            .unwrap_or(usize::MAX)
    });
    for app in &mut next {
        if let Some(old) = apps.iter_mut().find(|a| a.class == app.class) {
            app.windows.sort_by_key(|id| {
                old.windows
                    .iter()
                    .position(|w| w == id)
                    .unwrap_or(usize::MAX)
            });
            app.last = app.last.or(old.last.filter(|id| app.windows.contains(id)));
            if old.windows[0] == app.windows[0] {
                app.icon = old.icon.take();
                continue;
            }
        }
        let window = app.windows[0];
        // Some clients publish their icon after mapping.
        let _ = x.change_window_attributes(
            window,
            &ChangeWindowAttributesAux::new().event_mask(EventMask::PROPERTY_CHANGE),
        );
        app.icon = window_icon(x, window, atom);
    }
    *apps = next;
}

pub fn refresh_icon(apps: &mut [App], x: &X, window: u32, atom: u32) {
    if let Some(app) = apps.iter_mut().find(|a| a.windows[0] == window) {
        app.icon = window_icon(x, window, atom);
    }
}

fn window_icon(x: &X, window: u32, atom: u32) -> Option<ImageSurface> {
    let reply = x
        .get_property(false, window, atom, AtomEnum::CARDINAL, 0, 1024 * 1024)
        .ok()?
        .reply()
        .ok()?;
    let pixels = reply.value32()?.collect::<Vec<_>>();
    decode_icon(&pixels)
}

// _NET_WM_ICON stores a sequence of width, height and straight-alpha ARGB pixels.
// Prefer a 128px source for high DPI and bound allocations for malformed clients.
fn decode_icon(mut words: &[u32]) -> Option<ImageSurface> {
    let mut best = None;
    let mut score = u32::MAX;
    while let [w, h, rest @ ..] = words {
        let Some(len) = w.checked_mul(*h) else { break };
        if len as usize > rest.len() {
            break;
        }
        let (pixels, remaining) = rest.split_at(len as usize);
        words = remaining;
        let side = *w.max(h);
        if *w == 0 || *h == 0 || side > 512 {
            continue;
        }
        let rank = if side >= 128 { side - 128 } else { 512 - side };
        if rank < score {
            score = rank;
            best = Some((*w as i32, *h as i32, pixels));
        }
    }
    let (w, h, pixels) = best?;
    let mut data = Vec::with_capacity(pixels.len() * 4);
    for &p in pixels {
        let a = p >> 24;
        let channel = |shift: u32| (((p >> shift) & 255) * a + 127) / 255;
        let argb = a << 24 | channel(16) << 16 | channel(8) << 8 | channel(0);
        data.extend_from_slice(&argb.to_ne_bytes());
    }
    ImageSurface::create_for_data(data, Format::ARgb32, w, h, w * 4).ok()
}

#[cfg(test)]
mod tests {
    use super::*;
    use serde_json::json;

    #[test]
    fn group_across_workspaces_and_ignore_docks_and_hidden_scratchpad() {
        let mut apps = vec![];
        collect(
            &json!({"nodes":[
                {"type":"output","name":"__i3","nodes":[{"window":1}]},
                {"type":"dockarea","nodes":[{"window":2}]},
                {"type":"workspace","nodes":[{"window":3,"window_properties":{"class":"XTerm"},"urgent":true}]},
                {"type":"workspace","floating_nodes":[{"window":4,"window_properties":{"class":"xterm"},"focused":true}]}
            ]}),
            &mut apps,
        );
        assert_eq!(apps.len(), 1);
        let app = &mut apps[0];
        assert!(app.focused && app.urgent);
        assert_eq!(app.target(), 3);
        app.focused = false;
        assert_eq!(app.target(), 4);
    }

    #[test]
    fn malformed_icons_are_ignored() {
        for words in [&[u32::MAX, 3][..], &[1, 2, 0], &[0, 0], &[2]] {
            assert!(decode_icon(words).is_none());
        }
    }

    #[test]
    fn choose_larger_icon_and_premultiply_alpha() {
        let mut icon = decode_icon(&[1, 1, 0, 2, 1, 0x80ff0040, 0]).unwrap();
        assert_eq!(icon.width(), 2);
        assert_eq!(&icon.data().unwrap()[..4], &0x80800020u32.to_ne_bytes());
    }
}
