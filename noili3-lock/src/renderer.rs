use crate::Result;
use serde_json::Value;
use std::{
    os::{
        fd::{AsRawFd, FromRawFd, OwnedFd},
        unix::net::UnixDatagram,
    },
    process::{Child, Command, Stdio},
    time::{Duration, Instant},
};

pub struct Renderer {
    child: Option<(Child, UnixDatagram)>,
    watcher: Option<OwnedFd>,
    retry: Instant,
    software: bool,
}
impl Renderer {
    pub fn new() -> Self {
        Self {
            child: None,
            watcher: None,
            retry: Instant::now(),
            software: false,
        }
    }
    fn spawn(&mut self) -> Result<()> {
        let (sender, receiver) = UnixDatagram::pair()?;
        sender.set_nonblocking(true)?;
        let mut cmd = Command::new(std::env::current_exe()?);
        if self.software {
            cmd.env("QT_QUICK_BACKEND", "software");
        }
        let child = cmd
            .arg("--internal-view")
            .stdin(Stdio::from(OwnedFd::from(receiver)))
            .spawn()?;
        // Linux pidfds wake poll when the renderer dies, including when idle.
        let fd = unsafe { libc::syscall(libc::SYS_pidfd_open, child.id(), 0) as i32 };
        self.watcher = (fd >= 0).then(|| unsafe { OwnedFd::from_raw_fd(fd) });
        self.child = Some((child, sender));
        Ok(())
    }
    pub fn watcher(&self) -> i32 {
        self.watcher.as_ref().map_or(-1, AsRawFd::as_raw_fd)
    }
    pub fn timeout(&self) -> i32 {
        if self.child.is_none() {
            return self
                .retry
                .saturating_duration_since(Instant::now())
                .as_millis() as i32;
        }
        if self.watcher.is_some() {
            i32::MAX
        } else {
            2000
        }
    }
    pub fn update(&mut self, data: impl FnOnce() -> Value, mut dirty: bool) {
        if let Some((child, _)) = &mut self.child {
            if child.try_wait().ok().flatten().is_some() {
                self.child = None;
                self.watcher = None;
                self.software = true;
                self.retry = Instant::now() + Duration::from_millis(250);
            }
        }
        if self.child.is_none() && Instant::now() >= self.retry {
            if self.spawn().is_err() {
                self.retry = Instant::now() + Duration::from_secs(2);
            }
            dirty = true;
        }
        if let Some((_, socket)) = &self.child {
            if dirty && socket.send(data().to_string().as_bytes()).is_err() {
                self.stop();
            }
        }
    }
    pub fn stop(&mut self) {
        self.watcher = None;
        if let Some((mut child, _)) = self.child.take() {
            let _ = child.kill();
            let _ = child.wait();
        }
    }
}
