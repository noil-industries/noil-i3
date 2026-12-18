mod application;
mod config;
mod ipc;
mod state;

use std::{
    env,
    ffi::{c_char, c_void, CStr, CString},
    os::fd::AsRawFd,
};
struct Bridge {
    state: state::State,
    response: CString,
}

// Only called from Qt's GUI thread. The response is borrowed until the next call.
// The worker owns its GIO objects and communicates through channels.
#[no_mangle]
unsafe extern "C" fn noil_call(
    bridge: &mut Bridge,
    op: *const c_char,
    arg: *const c_char,
    i: i32,
    to: i32,
) -> *const c_char {
    let command = CStr::from_ptr(op).to_string_lossy();
    let text = CStr::from_ptr(arg).to_string_lossy();
    let result = bridge.state.call(&command, &text, i as usize, to as usize);
    bridge.response = CString::new(result.to_string()).expect("JSON encodes NUL");
    bridge.response.as_ptr()
}
extern "C" {
    fn noil_run(state: *mut c_void, ipc: i32, events: i32) -> i32;
}

fn main() -> std::io::Result<()> {
    let args: Vec<_> = env::args().skip(1).collect();
    let cmd = match args.first().map(String::as_str).unwrap_or("--toggle") {
        "--version" => {
            println!("noili3-app-launcher {}", env!("CARGO_PKG_VERSION"));
            return Ok(());
        }
        "--help" => {
            println!(
                "noili3-app-launcher [--toggle | --show | --hide | --reload | --version | --help]"
            );
            return Ok(());
        }
        s @ ("--toggle" | "--show" | "--hide" | "--reload") if args.len() <= 1 => &s[2..],
        _ => {
            eprintln!("Invalid arguments. Use --help.");
            std::process::exit(2)
        }
    };
    let Some(instance) = ipc::connect(cmd)? else {
        return Ok(());
    };
    // Minimal i3 sessions may lack the Flatpak profile script.
    let dirs = env::var_os("XDG_DATA_DIRS")
        .filter(|s| !s.is_empty())
        .unwrap_or_else(|| "/usr/local/share:/usr/share".into());
    let mut paths: Vec<_> = env::split_paths(&dirs).collect();
    for path in [
        gio::glib::user_data_dir().join("flatpak/exports/share"),
        "/var/lib/flatpak/exports/share".into(),
    ] {
        if path.is_dir() && !paths.contains(&path) {
            paths.push(path);
        }
    }
    if let Ok(value) = env::join_paths(paths) {
        env::set_var("XDG_DATA_DIRS", value);
    }
    let mut bridge = Bridge {
        state: state::State::new()?,
        response: CString::default(),
    };
    let events = bridge.state.socket.as_raw_fd();
    // The bridge and both sockets outlive Qt and are never moved during exec().
    let status = unsafe {
        noil_run(
            std::ptr::addr_of_mut!(bridge).cast(),
            instance.socket.as_raw_fd(),
            events,
        )
    };
    if status != 0 {
        return Err(std::io::Error::other("Qt Quick initialization failed"));
    }
    Ok(())
}
