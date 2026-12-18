mod apps;
mod menu;
mod view;
use serde_json::{json, Value};
use std::{
    env,
    io::{BufRead, BufReader, Read, Write},
    os::unix::net::UnixStream,
    process::{Command, Stdio},
    sync::mpsc,
    thread,
};
use x11rb::{
    connection::{Connection, RequestConnection},
    protocol::{randr, xproto::*, Event},
    resource_manager::{self, Database},
    rust_connection::RustConnection as X,
    wrapper::ConnectionExt as _,
    COPY_DEPTH_FROM_PARENT,
};
type Result<T> = std::result::Result<T, Box<dyn std::error::Error>>;
fn send(mut s: &UnixStream, k: u32, data: &str) -> Result<()> {
    let mut buf = b"i3-ipc".to_vec();
    buf.extend((data.len() as u32).to_ne_bytes());
    buf.extend(k.to_ne_bytes());
    buf.extend(data.as_bytes());
    s.write_all(&buf)?;
    Ok(())
}
fn receive(mut s: &UnixStream) -> Result<(u32, Value)> {
    let mut header = [0; 14];
    s.read_exact(&mut header)?;
    let len = u32::from_ne_bytes(header[6..10].try_into()?);
    if &header[..6] != b"i3-ipc" || len > 64 * 1024 * 1024 {
        return Err("invalid IPC packet".into());
    }
    let mut data = vec![0; len as usize];
    s.read_exact(&mut data)?;
    Ok((
        u32::from_ne_bytes(header[10..].try_into()?),
        serde_json::from_slice(&data)?,
    ))
}
fn atom(x: &X, name: &str) -> Result<u32> {
    Ok(x.intern_atom(false, name.as_bytes())?.reply()?.atom)
}
// Honor explicit fractional scaling. For physical estimates use i3's
// threshold to avoid enlarging ordinary displays that report e.g. 100 DPI.
fn dpi_scale(resources: &Database, pixels: u16, mm: u16) -> f64 {
    let dpi = resources
        .get_string("Xft.dpi", "")
        .and_then(|s| s.trim().parse::<f64>().ok())
        .filter(|dpi| dpi.is_finite() && *dpi > 0.)
        .unwrap_or_else(|| {
            let physical = pixels as f64 * 25.4 / mm as f64;
            if mm > 0 && physical >= 120. {
                physical
            } else {
                96.
            }
        });
    (dpi / 96.).clamp(0.5, 4.)
}

struct Dock {
    dpi_scale: f64,
    id: u32,
    w: u16,
    h: u16,
    p: noili3::Panel,
    base: Vec<u8>,
    hits: Vec<view::Hit>,
    selection: noili3::Selection,
}
fn uses_backdrop(cfg: &Value) -> bool {
    [
        "glass_margin_vertical",
        "glass_margin_horizontal",
        "glass_radius",
    ]
    .iter()
    .any(|key| cfg[*key].as_u64().unwrap_or(0) > 0)
}
fn docks(
    x: &X,
    screen: &Screen,
    cfg: &Value,
    outputs: &Value,
    id: &str,
    dpi_scale: f64,
) -> Result<Vec<Dock>> {
    let mut docks = vec![];
    if cfg["mode"] == "invisible" || (cfg["mode"] == "hide" && cfg["hidden_state"] != "show") {
        return Ok(docks);
    }
    let root = screen.root;
    let mut wallpaper = None;
    if uses_backdrop(cfg) {
        for key in ["_XROOTPMAP_ID", "ESETROOT_PMAP_ID"] {
            wallpaper = x
                .get_property(false, root, atom(x, key)?, AtomEnum::ANY, 0, 1)?
                .reply()?
                .value32()
                .and_then(|mut v| v.next());
            if wallpaper.is_some() {
                break;
            }
        }
    }
    for output in outputs.as_array().ok_or("invalid outputs")? {
        if output["active"] != true {
            continue;
        }
        let name = output["name"].as_str().unwrap_or("");
        if let Some(list) = cfg["outputs"].as_array() {
            if !list.is_empty()
                && !list.iter().any(|v| {
                    v == name
                        || v == "all"
                        || (v == "primary" && output["primary"] == true)
                        || (v == "nonprimary" && output["primary"] != true)
                })
            {
                continue;
            }
        }
        let r = &output["rect"];
        let w = r["width"].as_u64().unwrap_or(0) as u16;
        if w < 2 {
            continue;
        }
        let num = |k: &str, d: u64| {
            (cfg[k].as_u64().unwrap_or(d) as f64 * dpi_scale)
                .round()
                .min(512.) as usize
        };
        let height = if cfg["bar_height"].as_u64().unwrap_or(0) == 0 {
            (view::HEIGHT * dpi_scale).round() as usize
        } else {
            num("bar_height", 0).max(16)
        };
        let gap = num("glass_margin_vertical", 0);
        let h = (height + gap) as u16;
        let top = cfg["position"] == "top";
        let px = r["x"].as_i64().unwrap_or(0) as i16;
        let py = (r["y"].as_i64().unwrap_or(0)
            + if top {
                0
            } else {
                r["height"].as_i64().unwrap_or(0) - h as i64
            }) as i16;
        let p = noili3::Panel {
            height,
            top: if top { gap } else { 0 },
            margin: num("glass_margin_horizontal", 0).min(w as usize / 4),
            radius: num("glass_radius", 0),
            frost: num("glass_blur", 12),
        };
        let mut base = [47, 39, 36, 255].repeat(w as usize * h as usize);
        if let Some(pm) = wallpaper {
            if let Ok(img) = x
                .get_image(ImageFormat::Z_PIXMAP, pm, px, py, w, h, u32::MAX)?
                .reply()
            {
                if img.data.len() == base.len() {
                    base = img.data;
                }
            }
        }
        p.render(&mut base, w as usize);
        let win = x.generate_id()?;
        x.create_window(
            COPY_DEPTH_FROM_PARENT,
            win,
            root,
            px,
            py,
            w,
            h,
            0,
            WindowClass::INPUT_OUTPUT,
            0,
            &CreateWindowAux::new().event_mask(EventMask::EXPOSURE | EventMask::BUTTON_PRESS),
        )?
        .check()?;
        x.change_property8(
            PropMode::REPLACE,
            win,
            AtomEnum::WM_CLASS,
            AtomEnum::STRING,
            format!("{id}\0i3bar\0").as_bytes(),
        )?;
        x.change_property8(
            PropMode::REPLACE,
            win,
            AtomEnum::WM_NAME,
            AtomEnum::STRING,
            format!("i3bar on {name}").as_bytes(),
        )?;
        x.change_property32(
            PropMode::REPLACE,
            win,
            atom(x, "_NET_WM_WINDOW_TYPE")?,
            AtomEnum::ATOM,
            &[atom(x, "_NET_WM_WINDOW_TYPE_DOCK")?],
        )?;
        let mut strut = [0; 12];
        let i = if top { 2 } else { 3 };
        strut[i] = h as u32;
        strut[4 + i * 2] = px as u32;
        strut[5 + i * 2] = px as u32 + w as u32 - 1;
        x.change_property32(
            PropMode::REPLACE,
            win,
            atom(x, "_NET_WM_STRUT_PARTIAL")?,
            AtomEnum::CARDINAL,
            &strut,
        )?;
        x.map_window(win)?;
        docks.push(Dock {
            dpi_scale,
            id: win,
            w,
            h,
            p,
            base,
            hits: vec![],
            selection: Default::default(),
        });
    }
    x.flush()?;
    Ok(docks)
}
// A scaled popup can exceed the X11 request limit just like a wide dock.
fn upload(
    x: &X,
    window: u32,
    gc: u32,
    depth: u8,
    surface: &mut noili3::cairo::ImageSurface,
) -> Result<()> {
    let width = surface.width() as u16;
    let stride = width as usize * 4;
    let rows = (240000 / stride).max(1);
    for (i, data) in surface.data()?.chunks(stride * rows).enumerate() {
        x.put_image(
            ImageFormat::Z_PIXMAP,
            window,
            gc,
            width,
            (data.len() / stride) as u16,
            0,
            (i * rows) as i16,
            0,
            depth,
            data,
        )?;
    }
    Ok(())
}
enum Update {
    Frame,
    Ipc(u32, Value),
    X(Event),
    Blocks(Vec<Value>),
    Clicks,
    Stop,
}
fn main() -> Result<()> {
    let args: Vec<_> = env::args().skip(1).collect();
    if args == ["--status"] {
        use std::os::unix::process::CommandExt;
        // A here document supplies the bundled profile even in an uninstalled build.
        let script = format!(
            "exec i3status -c /dev/stdin <<'PROFILE'\n{}PROFILE\n",
            include_str!("../noili3-status.conf")
        );
        return Err(Command::new("sh").args(["-c", &script]).exec().into());
    }
    let arg = |key: &str| {
        args.iter().enumerate().find_map(|(i, a)| {
            if a == key {
                args.get(i + 1).cloned()
            } else {
                a.strip_prefix(&format!("{key}=")).map(String::from)
            }
        })
    };
    if args
        .iter()
        .any(|s| matches!(&**s, "-v" | "--version" | "-h" | "--help"))
    {
        println!(
            "noil-i3 i3bar {} [--bar_id ID] [--socket PATH]",
            option_env!("NOIL_I3_BUILD").unwrap_or(env!("CARGO_PKG_VERSION"))
        );
        return Ok(());
    }
    let path = arg("--socket")
        .or_else(|| arg("-s"))
        .or_else(|| env::var("I3SOCK").ok())
        .unwrap_or_else(|| {
            Command::new("i3")
                .arg("--get-socketpath")
                .output()
                .map(|o| String::from_utf8_lossy(&o.stdout).trim().to_owned())
                .unwrap_or_default()
        });
    let s = UnixStream::connect(path)?;
    let id = if let Some(id) = arg("--bar_id").or_else(|| arg("-b")) {
        id
    } else {
        send(&s, 6, "")?;
        receive(&s)?.1[0]
            .as_str()
            .ok_or("no configured bars")?
            .to_owned()
    };
    send(&s, 6, &id)?;
    let cfg = receive(&s)?.1;
    if cfg["id"] != id {
        return Err("unknown bar".into());
    }
    let (conn, index) = x11rb::connect(None)?;
    let x = std::sync::Arc::new(conn);
    let screen = &x.setup().roots[index];
    if screen.root_depth != 24 && screen.root_depth != 32 {
        return Err("requires XRGB8888".into());
    }
    let gc = x.generate_id()?;
    x.create_gc(gc, screen.root, &CreateGCAux::new())?;
    // RESOURCE_MANAGER always lives on screen zero. Subscribe before reading
    // the initial value so a concurrent xrdb update cannot be missed.
    let resource_root = x.setup().roots[0].root;
    let watch = ChangeWindowAttributesAux::new().event_mask(EventMask::PROPERTY_CHANGE);
    x.change_window_attributes(screen.root, &watch)?;
    if resource_root != screen.root {
        x.change_window_attributes(resource_root, &watch)?;
    }
    if x.extension_information(randr::X11_EXTENSION_NAME)?
        .is_some()
    {
        randr::select_input(&*x, screen.root, randr::NotifyMask::SCREEN_CHANGE)?.check()?;
    }
    let mut dimensions = (screen.height_in_pixels, screen.height_in_millimeters);
    let mut resources = resource_manager::new_from_default(&*x)?;
    let mut scale = dpi_scale(&resources, dimensions.0, dimensions.1);
    let refresh_scale = |scale: &mut f64, resources: &Database, (pixels, mm)| -> Result<()> {
        let next = dpi_scale(resources, pixels, mm);
        if next != *scale {
            *scale = next;
            // GET_OUTPUTS rebuilds the docks and their reserved space together.
            send(&s, 3, "")?;
        }
        Ok(())
    };
    let atoms = [atom(&x, "_XROOTPMAP_ID")?, atom(&x, "ESETROOT_PMAP_ID")?];
    send(
        &s,
        2,
        r#"["workspace","window","output","mode","barconfig_update","shutdown"]"#,
    )?;
    send(&s, 3, "")?;
    let icon_atom = atom(&x, "_NET_WM_ICON")?;
    let request_apps = || -> Result<()> {
        if cfg["workspace_buttons"] != false {
            send(&s, 4, "")?;
        }
        Ok(())
    };
    request_apps()?;
    let (tx, rx) = mpsc::sync_channel(64);
    let reader = s.try_clone()?;
    let t = tx.clone();
    thread::spawn(move || {
        while let Ok((k, v)) = receive(&reader) {
            if t.send(Update::Ipc(k, v)).is_err() {
                return;
            }
        }
        let _ = t.send(Update::Stop);
    });
    let display = x.clone();
    let t = tx.clone();
    thread::spawn(move || {
        while let Ok(e) = display.wait_for_event() {
            if t.send(Update::X(e)).is_err() {
                return;
            }
        }
        let _ = t.send(Update::Stop);
    });
    let mut child = None;
    if let Some(command) = cfg["status_command"].as_str() {
        let mut launcher = if command == "i3bar --status" {
            let mut cmd = Command::new(env::current_exe()?);
            cmd.arg("--status");
            cmd
        } else {
            let mut cmd = Command::new("sh");
            cmd.args(["-c", command]);
            cmd
        };
        let mut proc = launcher
            .stdout(Stdio::piped())
            .stdin(Stdio::piped())
            .spawn()?;
        let stdout = proc.stdout.take().unwrap();
        child = Some(proc);
        thread::spawn(move || {
            for line in BufReader::new(stdout)
                .lines()
                .map_while(std::result::Result::ok)
            {
                let line = line
                    .trim()
                    .trim_start_matches(',')
                    .trim()
                    .trim_end_matches(',');
                let line = if line.starts_with("[[") {
                    &line[1..]
                } else {
                    line
                };
                if line == "[" || line.is_empty() {
                    continue;
                }
                let update = match serde_json::from_str::<Value>(line) {
                    Ok(Value::Object(o)) if o.contains_key("version") => {
                        if o.get("click_events") == Some(&Value::Bool(true)) {
                            Update::Clicks
                        } else {
                            continue;
                        }
                    }
                    Ok(Value::Array(v)) => Update::Blocks(v),
                    _ => Update::Blocks(vec![json!({"full_text":line})]),
                };
                if tx.send(update).is_err() {
                    return;
                }
            }
        });
    }
    let mut bars: Vec<Dock> = vec![];
    let mut apps: Vec<apps::App> = vec![];
    let mut blocks = vec![];
    let mut mode = String::new();
    let mut clicks = false;
    let mut comma = "";
    let mut restart = false;
    let mut popup: Option<menu::Popup> = None;
    let mut dismiss_after_command = false;
    let top = cfg["position"] == "top";
    loop {
        let mut event = if bars.iter().any(|bar| bar.selection.moving()) {
            match rx.recv_timeout(std::time::Duration::from_millis(16)) {
                Ok(e) => e,
                Err(mpsc::RecvTimeoutError::Timeout) => Update::Frame,
                Err(_) => break,
            }
        } else if let Ok(e) = rx.recv() {
            e
        } else {
            break;
        };
        if dismiss_after_command && matches!(event, Update::Ipc(0, _)) {
            dismiss_after_command = false;
            if let Some(menu) = popup.take() {
                menu.close(&x)?;
            }
            event = Update::Frame;
        }
        if let (Some(menu), Update::X(e)) = (&mut popup, &event) {
            use menu::Choice;
            match menu.event(&x, e)? {
                Choice::Ignore => continue,
                Choice::Paint => {
                    menu.paint(&x, screen, gc)?;
                    continue;
                }
                Choice::Pass => {}
                // Keep the popup mapped until i3 has changed focus. An early
                // unmap sends EnterNotify to the previously focused client.
                Choice::Run(command) => {
                    if !dismiss_after_command {
                        send(&s, 0, command)?;
                        dismiss_after_command = true;
                    }
                    continue;
                }
                choice => {
                    let owner = menu.owner;
                    popup.take().unwrap().close(&x)?;
                    if let Choice::Submenu(i) = choice {
                        if let Some(b) = bars.iter().find(|b| b.id == owner) {
                            popup = menu::Popup::open(&x, screen, b, i, 8., top)?;
                        }
                    }
                    event = Update::Frame;
                }
            }
        }
        match event {
            Update::Frame => {}
            Update::Stop | Update::Ipc(0x80000006, _) => break,
            Update::Ipc(0x80000004, v) if v["id"] == id => {
                restart = true;
                break;
            }
            Update::Ipc(0x80000003, v)
                if matches!(v["change"].as_str(), Some("title" | "mark")) =>
            {
                continue
            }
            Update::Ipc(0x80000000 | 0x80000003, _) => {
                request_apps()?;
                continue;
            }
            Update::Ipc(0x80000001, _) => {
                send(&s, 3, "")?;
                request_apps()?;
                continue;
            }
            Update::Ipc(0x80000002, v) => {
                mode = match v["change"].as_str() {
                    Some("default") | None => "",
                    Some(m) => m,
                }
                .into();
            }
            Update::Ipc(3, v) => {
                if let Some(menu) = popup.take() {
                    menu.close(&x)?;
                }
                for b in bars.drain(..) {
                    x.destroy_window(b.id)?;
                }
                bars = docks(&x, screen, &cfg, &v, &id, scale)?;
            }
            Update::Ipc(4, tree) => apps::update(&mut apps, &tree, &x, icon_atom),
            Update::X(Event::PropertyNotify(e)) if e.atom == icon_atom => {
                apps::refresh_icon(&mut apps, &x, e.window, icon_atom);
            }
            Update::Blocks(v) => blocks = v,
            Update::Clicks => {
                if let Some(input) = child.as_mut().and_then(|p| p.stdin.as_mut()) {
                    writeln!(input, "[")?;
                    clicks = true;
                }
                continue;
            }
            Update::X(Event::PropertyNotify(e))
                if e.window == resource_root && e.atom == u32::from(AtomEnum::RESOURCE_MANAGER) =>
            {
                resources = resource_manager::new_from_default(&*x)?;
                refresh_scale(&mut scale, &resources, dimensions)?;
                continue;
            }
            Update::X(Event::RandrScreenChangeNotify(e)) => {
                dimensions = (e.height, e.mheight);
                refresh_scale(&mut scale, &resources, dimensions)?;
                continue;
            }
            Update::X(Event::PropertyNotify(e))
                if uses_backdrop(&cfg) && atoms.contains(&e.atom) =>
            {
                send(&s, 3, "")?;
                continue;
            }
            Update::X(Event::Expose(e)) if e.count == 0 => {}
            Update::X(Event::ButtonPress(e)) => {
                if let Some(b) = bars.iter().find(|b| b.id == e.event) {
                    let scale = b.p.height as f64 / view::HEIGHT;
                    let pos = (e.event_x as f64 - b.p.margin as f64) / scale;
                    if !(0.0..view::HEIGHT).contains(&((e.event_y as f64 - b.p.top as f64) / scale))
                    {
                        continue;
                    }
                    if let Some(view::Hit(a, z, action)) =
                        b.hits.iter().find(|hit| pos >= hit.0 && pos < hit.1)
                    {
                        match action {
                            view::Action::Command(cmd) if e.detail == 1 => send(&s, 0, cmd)?,
                            view::Action::Block(v)
                                if !clicks
                                    && v["name"] == "volume"
                                    && cfg["status_command"] == "i3bar --status" =>
                            {
                                let cmd=match e.detail{
                                    1=>"exec --no-startup-id wpctl set-mute @DEFAULT_AUDIO_SINK@ toggle",
                                    4=>"exec --no-startup-id wpctl set-volume -l 1 @DEFAULT_AUDIO_SINK@ 5%+",
                                    5=>"exec --no-startup-id wpctl set-volume @DEFAULT_AUDIO_SINK@ 5%-",
                                    _=>continue,
                                };
                                send(&s, 0, cmd)?;
                            }
                            view::Action::Menu(index) if e.detail == 1 => {
                                popup = menu::Popup::open(&x, screen, b, *index, *a, top)?;
                                x.clear_area(true, b.id, 0, 0, 0, 0)?;
                                x.flush()?;
                            }
                            view::Action::App(_) if matches!(e.detail, 4 | 5) => send(
                                &s,
                                0,
                                if e.detail == 4 {
                                    "workspace prev_on_output"
                                } else {
                                    "workspace next_on_output"
                                },
                            )?,
                            view::Action::App(window) if e.detail == 1 => {
                                send(&s, 0, &format!("[id={window}] focus"))?
                            }
                            view::Action::Block(v) if clicks => {
                                if let Some(input) = child.as_mut().and_then(|p| p.stdin.as_mut()) {
                                    let msg = json!({"name":v["name"],"instance":v["instance"],"button":e.detail,"x":e.root_x,"y":e.root_y,"relative_x":((pos-a)*scale) as i32,"relative_y":e.event_y,"width":((z-a)*scale) as i32,"height":b.p.height,"modifiers":[]});
                                    let _ = writeln!(input, "{comma}{msg}");
                                    comma = ",";
                                }
                            }
                            _ => {}
                        }
                    } else if matches!(e.detail, 4 | 5) {
                        send(
                            &s,
                            0,
                            if e.detail == 4 {
                                "workspace prev_on_output"
                            } else {
                                "workspace next_on_output"
                            },
                        )?
                    }
                }
                continue;
            }
            _ => continue,
        }
        for b in &mut bars {
            let (mut surface, hits) = view::draw(
                b.base.clone(),
                b.w.into(),
                b.h.into(),
                &b.p,
                &apps,
                &blocks,
                if cfg["binding_mode_indicator"] == false {
                    ""
                } else {
                    &mode
                },
                popup.as_ref().filter(|m| m.owner == b.id).map(|m| m.index),
                &mut b.selection,
            )?;
            b.hits = hits;
            upload(&x, b.id, gc, screen.root_depth, &mut surface)?;
        }
        x.flush()?;
    }
    if let Some(mut proc) = child {
        let _ = proc.kill();
        let _ = proc.wait();
    }
    if restart {
        use std::os::unix::process::CommandExt;
        return Err(Command::new(env::current_exe()?).args(args).exec().into());
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn explicit_dpi_overrides_screen_and_supports_fractional_scales() {
        for (value, expected) in [("96", 1.), ("108", 1.125), ("144.0", 1.5), ("192", 2.)] {
            let db = Database::new_from_data(format!("Xft.dpi: {value}\n").as_bytes());
            assert_eq!(dpi_scale(&db, 2160, 285), expected);
        }
    }

    #[test]
    fn invalid_or_missing_dpi_uses_screen_if_reliable() {
        for value in ["", "0", "-1", "NaN", "inf", "bad"] {
            let db = Database::new_from_data(format!("Xft.dpi: {value}\n").as_bytes());
            assert_eq!(dpi_scale(&db, 1920, 254), 2.);
            assert_eq!(dpi_scale(&db, 1000, 254), 1.);
            assert_eq!(dpi_scale(&db, 1080, 0), 1.);
        }
    }
}
