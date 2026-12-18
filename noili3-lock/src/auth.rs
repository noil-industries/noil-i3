use crate::Result;
use std::{
    ffi::{CStr, CString},
    io::Read,
    os::fd::AsRawFd,
    os::unix::net::UnixStream,
    time::Instant,
};

extern "C" {
    fn verify_user(user: *const libc::c_char, secret: *const libc::c_char) -> i32;
    fn reload_keyboard() -> i32;
    fn translate_key(code: u32, mods: u32, out: *mut libc::c_char, size: usize) -> u32;
    fn layout_name(mods: u32) -> *const libc::c_char;
}

pub fn identity() -> Result<(CString, String)> {
    // Copy passwd fields before another NSS call can overwrite them.
    unsafe {
        let p = libc::getpwuid(libc::getuid())
            .as_ref()
            .ok_or("unknown uid")?;
        let name = CStr::from_ptr(p.pw_name).to_owned();
        let gecos = CStr::from_ptr(p.pw_gecos).to_string_lossy();
        let display = gecos
            .split(',')
            .next()
            .filter(|s| !s.is_empty())
            .map(str::to_owned)
            .unwrap_or_else(|| name.to_string_lossy().into_owned());
        Ok((name, display))
    }
}

pub fn reload() -> bool {
    unsafe { reload_keyboard() != 0 }
}
pub fn layout(mask: u16) -> String {
    // layout names are owned by the current single-threaded XKB keymap.
    unsafe {
        let name = layout_name(mask.into());
        if name.is_null() {
            String::new()
        } else {
            CStr::from_ptr(name).to_string_lossy().into_owned()
        }
    }
}

pub enum Action {
    Ignore,
    Edit,
    Cancel,
    Submit,
}

pub struct Secret {
    bytes: Box<[u8; 512]>,
    len: usize,
}

fn wipe(bytes: &mut [u8]) {
    // Volatile writes must survive optimization even immediately before free.
    for b in bytes {
        unsafe { std::ptr::write_volatile(b, 0) }
    }
}

impl Secret {
    pub fn new() -> Result<Self> {
        let bytes = Box::new([0u8; 512]);
        if unsafe { libc::mlock(bytes.as_ptr().cast(), bytes.len()) } != 0 {
            return Err(std::io::Error::last_os_error().into());
        }
        Ok(Self { bytes, len: 0 })
    }
    pub fn clear(&mut self) {
        wipe(&mut self.bytes[..]);
        self.len = 0;
    }
    pub fn dots(&self) -> usize {
        std::str::from_utf8(&self.bytes[..self.len]).map_or(0, |s| s.chars().count().min(15))
    }
    pub fn key(&mut self, code: u8, mods: u16) -> Action {
        let mut buf = [0u8; 32];
        // XKB produces a NUL-terminated string into the fixed scratch buffer.
        let sym =
            unsafe { translate_key(code.into(), mods.into(), buf.as_mut_ptr().cast(), buf.len()) };
        let action = self.edit(sym, buf.split(|b| *b == 0).next().unwrap_or_default());
        wipe(&mut buf);
        action
    }
    fn edit(&mut self, sym: u32, text: &[u8]) -> Action {
        match sym {
            0xff1b => {
                self.clear();
                Action::Cancel
            }
            0xff0d | 0xff8d => Action::Submit,
            0xff08 => {
                while self.len > 0 {
                    self.len -= 1;
                    let b = self.bytes[self.len];
                    wipe(&mut self.bytes[self.len..=self.len]);
                    if b & 0xc0 != 0x80 {
                        break;
                    }
                }
                Action::Edit
            }
            _ if !text.is_empty()
                && std::str::from_utf8(text).is_ok_and(|s| !s.chars().any(char::is_control))
                && self.len + text.len() < self.bytes.len() =>
            {
                self.bytes[self.len..self.len + text.len()].copy_from_slice(text);
                self.len += text.len();
                Action::Edit
            }
            _ => Action::Ignore,
        }
    }
    pub fn start(&mut self, user: &CStr) -> Result<Attempt> {
        let (reader, writer) = UnixStream::pair()?;
        reader.set_nonblocking(true)?;
        // Only the single-threaded guard forks. No Qt objects or threads exist here.
        // The child gets a private COW copy. Never pass a password through IPC.
        let pid = unsafe { libc::fork() };
        if pid == 0 {
            unsafe {
                let fd = writer.as_raw_fd();
                libc::prctl(libc::PR_SET_PDEATHSIG, libc::SIGKILL);
                libc::signal(libc::SIGTERM, libc::SIG_DFL);
                libc::close_range(3, (fd - 1) as u32, 0);
                libc::close_range((fd + 1) as u32, u32::MAX, 0);
                let ok = libc::mlock(self.bytes.as_ptr().cast(), self.bytes.len()) == 0
                    && verify_user(user.as_ptr(), self.bytes.as_ptr().cast()) == 1;
                self.clear();
                if ok {
                    libc::write(fd, b"Y".as_ptr().cast(), 1);
                }
                libc::_exit(if ok { 0 } else { 1 });
            }
        }
        self.clear();
        if pid < 0 {
            return Err(std::io::Error::last_os_error().into());
        }
        Ok(Attempt {
            pid,
            reader,
            started: Instant::now(),
        })
    }
}
impl Drop for Secret {
    fn drop(&mut self) {
        self.clear();
        unsafe {
            libc::munlock(self.bytes.as_ptr().cast(), self.bytes.len());
        }
    }
}

pub struct Attempt {
    pid: i32,
    reader: UnixStream,
    started: Instant,
}
impl Attempt {
    pub fn result(&mut self) -> Option<bool> {
        let mut status = 0;
        // Only this guard reaps its own PAM worker.
        let p = unsafe { libc::waitpid(self.pid, &mut status, libc::WNOHANG) };
        if p == 0 {
            if self.started.elapsed().as_secs() >= 120 {
                unsafe {
                    libc::kill(self.pid, libc::SIGKILL);
                }
            }
            return None;
        }
        let mut byte = [0];
        Some(
            p == self.pid
                && status == 0
                && self.reader.read_exact(&mut byte).is_ok()
                && byte == *b"Y",
        )
    }
}

#[test]
fn edits_and_wipes() {
    let mut s = Secret::new().unwrap();
    s.edit(0, b"a");
    s.edit(0, "é".as_bytes());
    assert_eq!(s.dots(), 2);
    s.edit(0xff08, &[]);
    assert_eq!(s.dots(), 1);
    assert!(s.bytes[1..].iter().all(|b| *b == 0));
    for _ in 0..600 {
        s.edit(0, b"x");
    }
    assert_eq!(s.len, 511);
    s.edit(0xff1b, &[]);
    assert!(s.bytes.iter().all(|b| *b == 0));
}
