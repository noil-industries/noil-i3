// Keep a second, opaque X window below the guard on an independent connection.
// A crashed guard cannot report an authenticated exit. Recreate it under cover.
use crate::{lock, Options, Result};
use std::{
    env,
    io::{Read, Write},
    os::{fd::AsRawFd, unix::net::UnixStream},
    time::Duration,
};
use x11rb::{connection::Connection, protocol::xproto::*, rust_connection::RustConnection};

pub struct Ready(UnixStream);
impl Ready {
    pub fn resized(&self) {
        // Resizing the primary cover must never block on the backup.
        unsafe {
            libc::send(
                self.0.as_raw_fd(),
                b"R".as_ptr().cast(),
                1,
                libc::MSG_DONTWAIT | libc::MSG_NOSIGNAL,
            );
        }
    }
    pub fn covered(&mut self, window: Window) -> Result<()> {
        self.0.write_all(&window.to_ne_bytes())?;
        Ok(())
    }
}

fn backup(guard: Window) -> Result<(RustConnection, Window)> {
    let (x, index) = x11rb::connect(None)?;
    let s = &x.setup().roots[index];
    let id = x.generate_id()?;
    x.create_window(
        s.root_depth,
        id,
        s.root,
        0,
        0,
        s.width_in_pixels,
        s.height_in_pixels,
        0,
        WindowClass::INPUT_OUTPUT,
        s.root_visual,
        &CreateWindowAux::new()
            .override_redirect(1)
            .background_pixel(s.black_pixel),
    )?
    .check()?;
    x.configure_window(
        id,
        &ConfigureWindowAux::new()
            .sibling(guard)
            .stack_mode(StackMode::BELOW),
    )?
    .check()?;
    x.map_window(id)?.check()?;
    Ok((x, id))
}

// Follow root resizes even while the supervisor is blocked waiting for PAM.
// A broken backup must not cause the foreground guard to be torn down.
fn wait_for_guard(link: &mut UnixStream, shield: Option<&(RustConnection, Window)>) -> bool {
    let mut byte = [0];
    while link.read_exact(&mut byte).is_ok() {
        match byte[0] {
            b'U' => return true,
            b'R' => {
                if let Some((x, id)) = shield {
                    if let Ok(cookie) = x.get_geometry(x.setup().roots[0].root) {
                        if let Ok(g) = cookie.reply() {
                            let size = ConfigureWindowAux::new()
                                .width(u32::from(g.width))
                                .height(u32::from(g.height));
                            if let Ok(request) = x.configure_window(*id, &size) {
                                let _ = request.check();
                            }
                        }
                    }
                }
            }
            _ => return false,
        }
    }
    false
}

pub fn run(opts: &Options, mut inhibitor: Option<i32>) -> Result<()> {
    // No Qt application, X connection or other thread exists at first fork.
    // On restart close the inherited backup socket without flushing its buffers.
    let mut shield: Option<(RustConnection, Window)> = None;
    unsafe {
        for sig in [libc::SIGTERM, libc::SIGHUP, libc::SIGINT, libc::SIGQUIT] {
            libc::signal(sig, libc::SIG_IGN);
        }
    }
    loop {
        let (mut parent, child) = UnixStream::pair()?;
        let pid = unsafe { libc::fork() };
        if pid < 0 {
            return Err(std::io::Error::last_os_error().into());
        }
        if pid == 0 {
            drop(parent);
            if let Some((x, _)) = &shield {
                unsafe {
                    libc::close(x.stream().as_raw_fd());
                }
            }
            if let Some(fd) = inhibitor {
                unsafe {
                    libc::close(fd);
                }
            }
            env::remove_var("XSS_SLEEP_LOCK_FD");
            let mut link = Ready(child);
            let code = match lock(opts, &mut link) {
                Ok(()) if link.0.write_all(b"U").is_ok() => 0,
                Ok(()) => 1,
                Err(e) => {
                    eprintln!("NOIL guard: {e}");
                    1
                }
            };
            unsafe { libc::_exit(code) }
        }
        drop(child);
        let mut id = [0; 4];
        let ready = parent.read_exact(&mut id).is_ok();
        if ready {
            if let Some(fd) = inhibitor.take() {
                unsafe {
                    libc::close(fd);
                }
                env::remove_var("XSS_SLEEP_LOCK_FD");
            }
            match backup(u32::from_ne_bytes(id)) {
                Ok(pair) => shield = Some(pair),
                Err(e) => eprintln!("NOIL backup window unavailable: {e}"),
            }
        }
        let unlocked = ready && wait_for_guard(&mut parent, shield.as_ref());
        let mut status = 0;
        // The guard alone owns the authentication result.
        let reaped = unsafe { libc::waitpid(pid, &mut status, 0) };
        if unlocked && reaped == pid && status == 0 {
            return Ok(());
        }
        if !ready && shield.is_none() {
            return Err("guard startup failed".into());
        }
        eprintln!("NOIL guard stopped without authentication, recovering");
        if !ready {
            std::thread::sleep(Duration::from_millis(250));
        }
    }
}
