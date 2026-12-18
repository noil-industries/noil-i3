use crate::{
    application::{self, Entry},
    config,
};
use gio::glib;
use serde_json::{json, Value};
use std::{
    fs,
    os::unix::net::UnixDatagram,
    sync::mpsc::{self, Receiver, Sender},
};

pub enum Job {
    Discover,
    Geometry,
    Launch(String),
    Save(Value),
}
enum Event {
    Catalog(Value, Vec<Entry>),
    Area(Value),
    Launched(String),
    Error(String),
}

fn area() -> Value {
    std::process::Command::new("i3-msg")
        .args(["-t", "get_workspaces"])
        .output()
        .ok()
        .and_then(|o| serde_json::from_slice::<Vec<Value>>(&o.stdout).ok())
        .and_then(|a| a.into_iter().find(|w| w["focused"] == true))
        .map(|w| w["rect"].clone())
        .unwrap_or(json!({}))
}

fn path() -> std::path::PathBuf {
    glib::user_state_dir().join("noili3/launcher.json")
}
fn save(data: Value) -> std::io::Result<()> {
    let file = path();
    fs::create_dir_all(file.parent().unwrap())?;
    let tmp = file.with_extension(format!("{}.tmp", std::process::id()));
    fs::write(&tmp, data.to_string())?;
    fs::rename(tmp, file)
}

fn worker(rx: Receiver<Job>, tx: Sender<Event>, notify: UnixDatagram) {
    for job in rx {
        let event = match job {
            Job::Discover => {
                let cfg = config::load();
                let entries = application::discover(&cfg);
                Event::Catalog(cfg, entries)
            }
            Job::Geometry => Event::Area(area()),
            Job::Launch(id) => match application::launch(&id) {
                Ok(()) => Event::Launched(id),
                Err(e) => Event::Error(e),
            },
            Job::Save(data) => match save(data) {
                Ok(()) => continue,
                Err(e) => Event::Error(e.to_string()),
            },
        };
        if tx.send(event).is_err() || notify.send(&[1]).is_err() {
            break;
        }
    }
}

pub struct State {
    pub cfg: Value,
    pub socket: UnixDatagram,
    entries: Vec<Entry>,
    data: Value,
    jobs: Sender<Job>,
    events: Receiver<Event>,
}

impl State {
    pub fn new() -> std::io::Result<Self> {
        let (socket, notify) = UnixDatagram::pair()?;
        let (jobs, rx) = mpsc::channel();
        let (tx, events) = mpsc::channel();
        let data = fs::read(path())
            .ok()
            .and_then(|b| serde_json::from_slice::<Value>(&b).ok())
            .filter(|v| v.is_object())
            .unwrap_or(json!({}));
        std::thread::spawn(move || worker(rx, tx, notify));
        let state = Self {
            cfg: config::load(),
            entries: vec![],
            socket,
            data,
            jobs,
            events,
        };
        state.send(Job::Discover);
        Ok(state)
    }
    fn send(&self, job: Job) {
        let _ = self.jobs.send(job);
    }
    fn pins(&self) -> Vec<String> {
        self.data["favorites"]
            .as_array()
            .into_iter()
            .flatten()
            .filter_map(|s| s.as_str().map(str::to_owned))
            .collect()
    }
    fn indices(&self) -> Value {
        json!(self
            .pins()
            .iter()
            .filter_map(|id| self.entries.iter().position(|a| &a.id == id))
            .collect::<Vec<_>>())
    }
    fn event(&mut self) -> Value {
        let _ = self.socket.recv(&mut [0]);
        match self.events.try_recv() {
            Ok(Event::Catalog(cfg, apps)) => {
                self.entries = apps;
                self.cfg = cfg;
                if !self.data["favorites"].is_array() {
                    let ids = [
                        "firefox",
                        "org.mozilla.firefox",
                        "codium",
                        "code",
                        "xfce4-terminal",
                        "org.gnome.Nautilus",
                        "thunar",
                        "discord",
                        "spotify",
                        "kitty",
                        "floorp",
                        "org.remmina.Remmina",
                        "org.pulseaudio.pavucontrol",
                    ];
                    let mut pins: Vec<_> = ids
                        .iter()
                        .filter_map(|id| {
                            self.entries
                                .iter()
                                .find(|e| e.id == format!("{id}.desktop"))
                                .map(|e| e.id.clone())
                        })
                        .take(8)
                        .collect();
                    if pins.is_empty() {
                        pins.extend(self.entries.iter().take(5).map(|e| e.id.clone()));
                    }
                    self.data["favorites"] = json!(pins);
                }
                json!({"apps":self.entries.iter().map(|a| json!([a.label,a.icon])).collect::<Vec<_>>(),"pins":self.indices(),"config":self.cfg})
            }
            Ok(Event::Area(a)) => json!({"area":a}),
            Ok(Event::Launched(id)) => {
                if self.cfg["usage_ranking"] == true {
                    if !self.data["usage"].is_object() {
                        self.data["usage"] = json!({});
                    }
                    self.data["usage"][&id] = json!(self.data["usage"][&id]
                        .as_u64()
                        .unwrap_or(0)
                        .saturating_add(1));
                    self.send(Job::Save(self.data.clone()));
                }
                json!({"launched":true})
            }
            Ok(Event::Error(err)) => json!({"error":err}),
            Err(_) => Value::Null,
        }
    }

    pub fn call(&mut self, command: &str, arg: &str, i: usize, to: usize) -> Value {
        match command {
            "event" => return self.event(),
            "config" => return self.cfg.clone(),
            "geometry" => self.send(Job::Geometry),
            "reload" => self.send(Job::Discover),
            "search" => {
                return application::search(&self.entries, arg, &self.cfg, &self.data["usage"])
            }
            "launch" => {
                if let Some(app) = self.entries.get(i) {
                    self.send(Job::Launch(app.id.clone()));
                }
            }
            "pin" | "move" => {
                let Some(app) = self.entries.get(i) else {
                    return self.indices();
                };
                let mut ids = self.pins();
                let old = ids.iter().position(|id| *id == app.id);
                if let Some(pos) = old {
                    ids.remove(pos);
                }
                if command == "move" {
                    let Some(dest) = self.entries.get(to) else {
                        return self.indices();
                    };
                    if let Some(at) = ids.iter().position(|s| *s == dest.id) {
                        ids.insert(
                            at + usize::from(old.is_some_and(|p| p <= at)),
                            app.id.clone(),
                        );
                    } else {
                        return self.indices();
                    }
                } else if old.is_none() {
                    ids.push(app.id.clone());
                }
                self.data["favorites"] = json!(ids);
                self.send(Job::Save(self.data.clone()));
                return self.indices();
            }
            _ => {}
        }
        Value::Null
    }
}
