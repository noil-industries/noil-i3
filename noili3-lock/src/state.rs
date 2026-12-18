use crate::auth::{Action, Attempt, Secret};
use std::{
    ffi::CStr,
    time::{Duration, Instant},
};

#[derive(Debug, PartialEq, Clone, Copy)]
pub enum Phase {
    Initializing,
    SecuringSession,
    LockedIdle,
    PasswordEntry,
    Authenticating,
    AuthenticationFailed,
    AuthenticationSucceeded,
    ReturningToIdle,
    Unlocking,
    Recovery,
}
use Phase::*;
pub struct State {
    pub phase: Phase,
    pub secret: Secret,
    attempt: Option<Attempt>,
    until: Option<Instant>,
    pub idle: Duration,
    pub motion: Duration,
}

impl State {
    pub fn new() -> crate::Result<Self> {
        Ok(Self {
            phase: Initializing,
            secret: Secret::new()?,
            attempt: None,
            until: None,
            idle: Duration::from_secs(15),
            motion: Duration::from_millis(380),
        })
    }
    pub fn accepts(&self) -> bool {
        matches!(
            self.phase,
            LockedIdle | PasswordEntry | ReturningToIdle | AuthenticationFailed
        )
    }
    pub fn apply(&mut self, action: Action, user: &CStr) {
        if !self.accepts() {
            return;
        }
        match action {
            Action::Ignore => (),
            Action::Cancel => {
                self.secret.clear();
                self.phase = ReturningToIdle;
                self.until = Some(Instant::now() + self.motion);
            }
            Action::Submit if self.secret.dots() > 0 => {
                self.until = None;
                match self.secret.start(user) {
                    Ok(worker) => {
                        self.attempt = Some(worker);
                        self.phase = Authenticating;
                    }
                    Err(_) => {
                        self.secret.clear();
                        self.phase = Recovery;
                        self.until = Some(Instant::now() + Duration::from_secs(1));
                    }
                }
            }
            _ => {
                self.phase = PasswordEntry;
                self.until = Some(Instant::now() + self.idle);
            }
        }
    }
    fn failed(&mut self) {
        self.phase = AuthenticationFailed;
        self.until = Some(Instant::now() + Duration::from_millis(1600));
    }
    pub fn tick(&mut self) {
        let now = Instant::now();
        if let Some(ok) = self.attempt.as_mut().and_then(Attempt::result) {
            self.attempt = None;
            if ok {
                self.phase = AuthenticationSucceeded;
                self.until = Some(now + self.motion + Duration::from_millis(200));
            } else {
                self.failed();
            }
        } else if self.until.is_some_and(|d| now >= d) {
            self.until = None;
            match self.phase {
                AuthenticationSucceeded => {
                    self.phase = Unlocking;
                    self.until = Some(now + self.motion);
                }
                AuthenticationFailed => {
                    self.phase = PasswordEntry;
                    self.until = Some(now + self.idle);
                }
                PasswordEntry => {
                    self.secret.clear();
                    self.phase = ReturningToIdle;
                    self.until = Some(now + self.motion);
                }
                Recovery | ReturningToIdle => self.phase = LockedIdle,
                _ => {}
            }
        }
    }
    pub fn finished(&self) -> bool {
        self.phase == Unlocking && self.until.is_none()
    }
    pub fn timeout(&self) -> i32 {
        if self.attempt.is_some() {
            return 25;
        }
        self.until.map_or(i32::MAX, |d| {
            d.saturating_duration_since(Instant::now())
                .as_millis()
                .min(i32::MAX as u128) as i32
        })
    }
}

#[test]
fn no_visual_unlock() {
    let mut state = State::new().unwrap();
    state.phase = LockedIdle;
    state.apply(Action::Submit, c"user");
    assert_eq!(state.phase, PasswordEntry);
    state.until = Some(Instant::now());
    state.tick();
    assert_eq!(state.phase, ReturningToIdle);
    state.phase = Authenticating;
    state.apply(Action::Cancel, c"user");
    assert_eq!(state.phase, Authenticating);
}
