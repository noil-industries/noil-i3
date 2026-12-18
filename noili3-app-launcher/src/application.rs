use gio::{prelude::*, AppInfo, DesktopAppInfo};
use serde_json::{json, Value};

pub struct Entry {
    pub id: String,
    pub label: String,
    pub icon: String,
    name: String,
    fields: String,
}

pub fn discover(cfg: &Value) -> Vec<Entry> {
    let mut apps: Vec<_> = AppInfo::all()
        .into_iter()
        .filter(|a| a.should_show())
        .filter_map(|a| a.downcast::<DesktopAppInfo>().ok())
        .filter_map(|app| {
            let id = app.id()?.to_string();
            let label = app.name().to_string();
            let mut fields = format!(
                "{} {}",
                app.executable().display(),
                app.generic_name().unwrap_or_default()
            );
            if cfg["search_descriptions"] == true {
                fields.push_str(&format!(" {}", app.description().unwrap_or_default()));
            }
            if cfg["search_keywords"] == true {
                for k in app.keywords() {
                    fields.push(' ');
                    fields.push_str(&k);
                }
            }
            Some(Entry {
                id,
                icon: app.string("Icon").unwrap_or_default().to_string(),
                name: label.to_lowercase(),
                label,
                fields: fields.to_lowercase(),
            })
        })
        .collect();
    apps.sort_by(|a, b| a.name.cmp(&b.name).then(a.id.cmp(&b.id)));
    apps
}

pub fn launch(id: &str) -> Result<(), String> {
    let app = DesktopAppInfo::new(id).ok_or("Application no longer installed")?;
    app.launch(&[], None::<&gio::AppLaunchContext>)
        .map_err(|e| e.to_string())
}

fn score(name: &str, fields: &str, word: &str, fuzzy: bool) -> Option<usize> {
    if name == word {
        return Some(0);
    }
    if name.starts_with(word) {
        return Some(1);
    }
    if name.contains(word) {
        return Some(2);
    }
    if fields.contains(word) {
        return Some(3);
    }
    if !fuzzy || word.len() < 2 {
        return None;
    }
    let mut chars = name.chars();
    let mut gaps = 0;
    for ch in word.chars() {
        gaps += chars.position(|c| c == ch)?;
    }
    Some(4 + gaps)
}

pub fn search(apps: &[Entry], query: &str, cfg: &Value, usage: &Value) -> Value {
    let query = query.trim().to_lowercase();
    let words: Vec<_> = query.split_whitespace().collect();
    let mut result: Vec<_> = apps
        .iter()
        .enumerate()
        .filter_map(|(i, a)| {
            let cost: usize = words
                .iter()
                .map(|word| score(&a.name, &a.fields, word, cfg["fuzzy_matching"] == true))
                .sum::<Option<_>>()?;
            let count = if cfg["usage_ranking"] == true {
                usage[&a.id].as_u64().unwrap_or(0)
            } else {
                0
            };
            Some((
                !query.is_empty() && a.name != query,
                cost,
                std::cmp::Reverse(count),
                i,
            ))
        })
        .collect();
    result.sort_unstable();
    json!(result.into_iter().map(|r| r.3).collect::<Vec<_>>())
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn ranking() {
        let s = |name: &str| score(name, "", "term", true);
        assert!(s("term") < s("terminal") && s("terminal") < s("xterm"));
        assert_eq!(score("firefox", "", "ffx", true), Some(8));
        assert!(score("firefox", "", "ffx", false).is_none());
        assert_eq!(score("firefox", "browser", "browser", false), Some(3));
    }
    #[test]
    fn multiword() {
        let apps = [Entry {
            id: "demo".into(),
            label: "Demo".into(),
            icon: String::new(),
            name: "demo".into(),
            fields: "browser".into(),
        }];
        assert_eq!(
            search(&apps, "  DEMO  brows", &Value::Null, &Value::Null),
            json!([0])
        );
        assert_eq!(
            search(&apps, "demo mail", &Value::Null, &Value::Null),
            json!([])
        );
    }
}
