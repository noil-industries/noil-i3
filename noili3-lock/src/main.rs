mod auth;
mod config;
mod display;
mod renderer;
mod state;
mod supervisor;
use auth::Action;
use config::Options;
use serde_json::json;
use state::{Phase::*, State};
use std::{env, ffi::CString, os::fd::AsRawFd, time::Duration};
use x11rb::{
    connection::Connection,
    protocol::{xproto::*, Event},
};
type Result<T> = std::result::Result<T, Box<dyn std::error::Error>>;
extern "C" {
    fn run_view(config: *const libc::c_char) -> i32;
}

fn main() -> Result<()> {
    let mut args = env::args().skip(1);
    let mut opts = Options::default();
    while let Some(arg) = args.next() {
        match arg.as_str() {
            "--help" => {
                println!("noili3-lock [--preview] [--image PATH] [--config PATH] [--no-animation] [--no-blur]");
                return Ok(());
            }
            "--version" => {
                println!("noili3-lock {}", env!("CARGO_PKG_VERSION"));
                return Ok(());
            }
            "--image" => opts.image = Some(args.next().ok_or("missing image")?.into()),
            "--config" => opts.path = Some(args.next().ok_or("missing config")?.into()),
            "--no-blur" => opts.sharp = true,
            "--no-animation" => opts.still = true,
            "--preview" => opts.preview = true,
            "--internal-view" => {
                if unsafe { libc::geteuid() } == 0 {
                    return Err("refusing root".into());
                }
                std::process::exit(unsafe { run_view(std::ptr::null()) });
            }
            _ => return Err("unknown option".into()),
        }
    }
    // Do not accept a stale inhibitor fd after X or Qt has opened files.
    let inhibit = env::var("XSS_SLEEP_LOCK_FD")
        .ok()
        .and_then(|v| v.parse::<i32>().ok())
        .filter(|fd| *fd >= 3 && unsafe { libc::fcntl(*fd, libc::F_GETFD) } >= 0);
    unsafe {
        if libc::geteuid() == 0 || libc::getuid() != libc::geteuid() {
            return Err("requires ordinary session uid".into());
        }
        let limit = libc::rlimit {
            rlim_cur: 0,
            rlim_max: 0,
        };
        if libc::setrlimit(libc::RLIMIT_CORE, &limit) != 0
            || libc::prctl(libc::PR_SET_DUMPABLE, 0) != 0
        {
            return Err("cannot disable dumps".into());
        }
    }
    if opts.preview {
        let mut cfg = opts.load();
        cfg["user"] = json!(auth::identity()?.1);
        let data = CString::new(cfg.to_string())?;
        std::process::exit(unsafe { run_view(data.as_ptr()) });
    }
    supervisor::run(&opts, inhibit)
}

fn lock(opts: &Options, link: &mut supervisor::Ready) -> Result<()> {
    let mut state = State::new()?;
    let (user, name) = auth::identity()?;
    if !auth::reload() {
        return Err("cannot initialize XKB".into());
    }
    let mut d = display::Display::connect()?;
    state.phase = SecuringSession;
    d.secure()?;
    link.covered(d.cover)?;
    state.phase = LockedIdle;
    let mut cfg = opts.load();
    cfg["user"] = json!(name);
    d.clock = cfg["enabled"] == true;
    d.primary = cfg["authentication_monitor"] == "primary";
    state.idle = Duration::from_secs(cfg["return_to_idle_seconds"].as_u64().unwrap_or(15));
    if cfg["reduced_motion"] == true || cfg["animations_enabled"] == false {
        state.motion = Duration::ZERO;
    } else {
        state.motion = Duration::from_millis(cfg["transition_duration"].as_u64().unwrap_or(380));
    }
    d.resize()?;
    let mut view = renderer::Renderer::new();
    let mut dirty = true;
    loop {
        let before = state.phase;
        state.tick();

        dirty |= before != state.phase;
        let data = || {
            json!({
                "parent": d.cover,
                "screen": d.geometry,
                "status": d.status(),
                "cfg": cfg,
                "phase": format!("{:?}",state.phase),
                "dots": state.secret.dots()
            })
        };
        view.update(data, dirty);
        if state.finished() {
            break;
        }
        dirty = false;
        let mut wait = true;
        for _ in 0..128 {
            let Some(event) = d.x.poll_for_event()? else {
                break;
            };
            wait = false;
            if !event.server_generated() {
                continue;
            }
            match event {
                Event::KeyPress(e) => {
                    d.mask = e.state.into();
                    if state.accepts() {
                        let action = state.secret.key(e.detail, d.mask);
                        state.apply(action, &user);
                    }
                    dirty = true;
                }
                Event::KeyRelease(_) => {
                    if let Ok(p) = d.x.query_pointer(d.root)?.reply() {
                        d.mask = p.mask.into();
                        dirty = true;
                    }
                }
                Event::ButtonPress(e) if e.detail == 1 => {
                    d.pointer = (e.root_x, e.root_y);
                    d.pressed =
                        d.arrow() && matches!(state.phase, PasswordEntry | AuthenticationFailed);
                    if state.accepts() {
                        state.apply(Action::Edit, &user);
                    }
                    dirty = true;
                }
                Event::ButtonRelease(e) if e.detail == 1 => {
                    d.pointer = (e.root_x, e.root_y);
                    if d.pressed && d.arrow() {
                        state.apply(Action::Submit, &user);
                    }
                    d.pressed = false;
                    dirty = true;
                }
                Event::MotionNotify(e) => {
                    let was = d.arrow();
                    d.pointer = (e.root_x, e.root_y);
                    dirty |= was != d.arrow();
                }
                Event::MappingNotify(_) => {
                    auth::reload();
                    dirty = true;
                }
                Event::ConfigureNotify(e) if e.window == d.root => {
                    d.resize()?;
                    link.resized();
                    dirty = true;
                }
                Event::RandrScreenChangeNotify(_) | Event::RandrNotify(_) => {
                    d.resize()?;
                    link.resized();
                    dirty = true;
                }
                Event::VisibilityNotify(e) if e.state != Visibility::UNOBSCURED => d.raise()?,
                Event::MapNotify(e) if e.window != d.cover => d.raise()?,
                Event::UnmapNotify(e) if e.window == d.cover => {
                    d.x.map_window(d.cover)?.check()?;
                    d.raise()?;
                }
                _ => {}
            }
        }
        if wait {
            let mut fds = [d.x.stream().as_raw_fd(), view.watcher()].map(|fd| libc::pollfd {
                fd,
                events: libc::POLLIN,
                revents: 0,
            });
            unsafe {
                libc::poll(fds.as_mut_ptr(), 2, state.timeout().min(view.timeout()));
            }
        }
    }
    view.stop();
    Ok(())
}
