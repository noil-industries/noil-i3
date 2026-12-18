use serde_json::{json, Value};
use toml_edit::DocumentMut;

const DEFAULTS: &str = include_str!("../config/lock.toml");

fn parse(text: &str) -> Value {
    let defaults = DEFAULTS.parse::<DocumentMut>().expect("embedded defaults");
    let doc = text.parse::<DocumentMut>().unwrap_or_else(|err| {
        eprintln!("Invalid lock.toml, using defaults: {err}");
        DocumentMut::new()
    });
    let mut result = json!({});
    for (section, table) in defaults.iter() {
        for (key, default) in table.as_table().unwrap().iter() {
            let item = doc.get(section).and_then(|s| s.get(key)).unwrap_or(default);
            let output_key = if section == "animations" && key == "enabled" {
                "animations_enabled"
            } else {
                key
            };
            result[output_key] = if let Some(b) = default.as_bool() {
                json!(item.as_bool().unwrap_or(b))
            } else if let Some(n) = default.as_integer() {
                let (min, max) = match key {
                    "return_to_idle_seconds" => (5, 300),
                    "blur_radius" | "corner_radius" => (0, 28),
                    "transition_duration" => (100, 700),
                    _ => (0, 1500),
                };
                json!(item.as_integer().unwrap_or(n).clamp(min, max))
            } else if let Some(f) = default.as_float() {
                let v = item
                    .as_float()
                    .or_else(|| item.as_integer().map(|n| n as f64))
                    .filter(|n| n.is_finite())
                    .unwrap_or(f);
                json!(v.clamp(0., 1.))
            } else {
                let valid = item.as_str().filter(|s| match key {
                    "accent_color" => {
                        s.len() == 7
                            && s.starts_with('#')
                            && s[1..].bytes().all(|b| b.is_ascii_hexdigit())
                    }
                    "format" => matches!(*s, "12h" | "24h"),
                    "background_mode" => matches!(*s, "solid" | "cover" | "fit"),
                    "authentication_monitor" => matches!(*s, "active" | "primary"),
                    "font_weight" => matches!(*s, "Light" | "Normal" | "Medium"),
                    _ => !s.trim().is_empty() && s.len() < 4096,
                });
                json!(valid.or_else(|| default.as_str()).unwrap())
            };
        }
    }
    result["wallpapers"] = json!({});
    if let Some(table) = doc.get("wallpapers").and_then(|v| v.as_table()) {
        for (k, v) in table.iter() {
            if let Some(path) = v.as_str().filter(|s| s.starts_with('/')) {
                result["wallpapers"][k] = json!(path);
            }
        }
    }
    result
}

use std::{
    env, fs,
    io::Read,
    os::unix::fs::OpenOptionsExt,
    path::{Path, PathBuf},
};

// Reject FIFOs, devices and oversized configuration before building a view packet.
fn read_config(path: &Path) -> Option<String> {
    let file = fs::OpenOptions::new()
        .read(true)
        .custom_flags(libc::O_NONBLOCK | libc::O_NOCTTY)
        .open(path)
        .ok()?;
    if !file.metadata().ok()?.is_file() {
        return None;
    }
    let mut text = String::new();
    file.take(16385).read_to_string(&mut text).ok()?;
    (text.len() <= 16384).then_some(text)
}
#[derive(Default)]
pub struct Options {
    pub preview: bool,
    pub path: Option<PathBuf>,
    pub image: Option<PathBuf>,
    pub still: bool,
    pub sharp: bool,
}

impl Options {
    pub fn load(&self) -> Value {
        let home = PathBuf::from(env::var_os("HOME").unwrap_or_default());
        let path = self.path.clone().unwrap_or_else(|| {
            env::var_os("XDG_CONFIG_HOME")
                .map(PathBuf::from)
                .unwrap_or_else(|| home.join(".config"))
                .join("noili3/lock.toml")
        });
        let mut cfg = parse(&read_config(&path).unwrap_or_default());
        if cfg["wallpaper"] == "desktop" {
            cfg["wallpaper"] = json!(home.join("wallpaper/wallpaper.png").to_string_lossy());
        }
        if let Some(path) = &self.image {
            cfg["wallpaper"] = json!(std::path::absolute(path)
                .unwrap_or_else(|_| path.clone())
                .to_string_lossy());
            cfg["wallpapers"] = json!({});
        }
        if self.still {
            cfg["reduced_motion"] = json!(true);
        }
        if self.sharp {
            cfg["blur_enabled"] = json!(false);
        }
        cfg
    }
}
#[test]
fn defaults_and_bounds() {
    assert_eq!(parse("[bad")["accent_color"], "#409CFF");
    let cfg=parse("[appearance]\nblur_radius=-1\ndim_opacity=nan\naccent_color='bad'\n[behavior]\nreturn_to_idle_seconds=999");
    assert_eq!(cfg["blur_radius"], 0);
    assert_eq!(cfg["dim_opacity"], 0.12);
    assert_eq!(cfg["return_to_idle_seconds"], 300);
    assert_eq!(cfg["accent_color"], "#409CFF");
}

#[test]
fn settings_are_independent() {
    let c=parse("[clock]\nenabled=false\n[animations]\nenabled=true\n[wallpapers]\nleft='/tmp/left.png'\nright='https://invalid'");
    assert_eq!(c["enabled"], false);
    assert_eq!(c["animations_enabled"], true);
    assert_eq!(c["wallpapers"]["left"], "/tmp/left.png");
    assert!(c["wallpapers"].get("right").is_none());
}
