use gio::glib;
use std::{
    fs, io,
    os::unix::{fs::DirBuilderExt, io::AsRawFd, net::UnixDatagram},
    path::PathBuf,
};

pub struct Instance {
    pub socket: UnixDatagram,
    _lock: fs::File,
    path: PathBuf,
}
impl Drop for Instance {
    fn drop(&mut self) {
        let _ = fs::remove_file(&self.path);
    }
}

// The lock survives until the socket is unlinked. A crashed owner leaves a
// socket file, but never a locked inode. Each X display has its own instance.
pub fn connect(command: &str) -> io::Result<Option<Instance>> {
    let dir = glib::user_runtime_dir().join("noili3");
    fs::DirBuilder::new()
        .recursive(true)
        .mode(0o700)
        .create(&dir)?;
    let display = std::env::var("DISPLAY")
        .unwrap_or_default()
        .replace('/', "_");
    let path = dir.join(format!("launcher-{display}.sock"));
    let lock = fs::OpenOptions::new()
        .write(true)
        .create(true)
        .truncate(false)
        .open(path.with_extension("lock"))?;
    // SAFETY: lock owns this open fd for the duration of the call.
    if unsafe { libc::flock(lock.as_raw_fd(), libc::LOCK_EX | libc::LOCK_NB) } != 0 {
        let err = io::Error::last_os_error();
        if err.kind() != io::ErrorKind::WouldBlock {
            return Err(err);
        }
        let peer = UnixDatagram::unbound()?;
        for _ in 0..50 {
            if peer.send_to(command.as_bytes(), &path).is_ok() {
                return Ok(None);
            }
            std::thread::sleep(std::time::Duration::from_millis(4));
        }
        return Err(io::Error::new(
            io::ErrorKind::TimedOut,
            "launcher unavailable",
        ));
    }
    let _ = fs::remove_file(&path);
    if matches!(command, "hide" | "reload") {
        return Ok(None);
    }
    let socket = UnixDatagram::bind(&path)?;
    socket.set_nonblocking(true)?;
    Ok(Some(Instance {
        socket,
        _lock: lock,
        path,
    }))
}
