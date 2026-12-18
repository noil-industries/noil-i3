use gio::glib;
use serde_json::{json, Value};
use toml_edit::DocumentMut;

const DEFAULTS: &str = include_str!("../config/launcher.toml");

fn parse(text: &str) -> Value {
    let defaults = DEFAULTS.parse::<DocumentMut>().expect("embedded defaults");
    let doc = text.parse::<DocumentMut>().unwrap_or_else(|err| {
        eprintln!("Invalid launcher.toml, using defaults: {err}");
        DocumentMut::new()
    });
    let mut result = json!({});
    for (section, table) in defaults.iter() {
        for (key, default) in table.as_table().unwrap().iter() {
            let item = doc.get(section).and_then(|s| s.get(key)).unwrap_or(default);
            result[key] = if let Some(b) = default.as_bool() {
                json!(item.as_bool().unwrap_or(b))
            } else if let Some(n) = default.as_integer() {
                let (min, max) = match key {
                    "icon_size" => (32, 160),
                    "blur_radius" | "corner_radius" | "spacing" => (0, 96),
                    "stagger_delay" => (0, 50),
                    "horizontal_margin" => (0, 400),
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
            } else if key == "columns" {
                json!(item.as_integer().unwrap_or(0).clamp(0, 32))
            } else {
                let valid = item.as_str().filter(|s| match key {
                    "accent_color" => {
                        s.len() == 7
                            && s.starts_with('#')
                            && s[1..].bytes().all(|b| b.is_ascii_hexdigit())
                    }
                    "theme" => matches!(*s, "light" | "dark"),
                    _ => !s.trim().is_empty(),
                });
                json!(valid.or_else(|| default.as_str()).unwrap())
            };
        }
    }
    result
}

pub fn load() -> Value {
    let path = glib::user_config_dir().join("noili3/launcher.toml");
    parse(&std::fs::read_to_string(path).unwrap_or_default())
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn validates() {
        let c = parse("[appearance]\nicon_size=-90\naccent_color='blue'\n[layout]\ncolumns=7");
        assert_eq!(c["icon_size"], 32);
        assert_eq!(c["accent_color"], "#4A9EFF");
        assert_eq!(c["columns"], 7);
        assert_eq!(parse("[bad")["show_labels"], true);
    }
}
