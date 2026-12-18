# Alpine validation

## Rendered gallery

Captured from the compiled Qt application on Xvfb. The [10-second loop](previews/alpine.gif) is an 800 × 450, 20 fps export of the labeled preview. The demo supplies scripted states and dot counts. No password is involved. Clock, display name and hardware indicators come from the running environment. The frame rate of the export is independent of the application's achievable display refresh rate.

| State | Capture |
| --- | --- |
| Wallpaper entrance | [Initial](previews/initial.jpg) |
| Resting clock | [Idle](previews/idle.jpg) |
| Clock lift and dimming | [Transition](previews/transition.jpg) |
| Focused field | [Entry](previews/entry.jpg) |
| Masking feedback | [Typing](previews/typing.jpg) |
| Pending response | [Checking](previews/checking.jpg) |
| Failed attempt | [Error](previews/error.jpg) |
| Confirmed | [Success](previews/success.jpg) |
| Dismissal | [Unlock](previews/unlock.jpg) |

Resized preview windows cover [1366 × 768](previews/1366x768.jpg), [1920 × 1080](previews/1920x1080.jpg), [2560 × 1440](previews/2560x1440.jpg), [3840 × 2160](previews/3840x2160.jpg), [ultrawide](previews/3440x1440.jpg) and [portrait](previews/1080x1920.jpg). The [two-monitor screenshot](previews/dual.jpg) comes from a guarded Xvfb session using a disposable PAM fixture. Its secondary clock stays at rest as the active monitor shows Caps Lock and password entry.

## Checks performed

* Rust 1.85, Qt 6.12.1, Linux-PAM 1.7.3 on Arch Linux. Cargo format, check, Clippy with warnings denied, five unit tests, release build and qmllint passed. Meson built the complete project. A clean temporary DESTDIR install supplied the executable, wallpaper, settings, i3 example and sample PAM policy under the share directory. The staged executable reported version 0.1.0. The existing i3 version and animation tests passed.
* Rust tests exercise invalid configuration, independent animation/clock preferences, wallpaper mapping, hit testing with a negative origin, input bounds, UTF-8 deletion, wiping, idle and submission gating.
* The private Xvfb test holds pointer and keyboard grabs before startup, checks the simulated inhibitor remains open, releases grabs in stages and checks the guard owns both. It changes RandR monitors, exercises Caps Lock, restarts a separate i3 instance via its own socket, kills the Qt child, kills the guard, and verifies grabs after recovery. The i3 process emitted a long-log-message diagnostic during restart. The restart command succeeded.
* Linux-PAM in a disposable service directory rejected wrong input and a correct input with account denial. Killing the PAM worker kept grabs active. A new attempt succeeded after a timeout, rapid typing, Backspace and submission. The tests sample grabs at checkpoints. They do not prove uninterrupted coverage.
* Visual checks included a second rendering run with default Qt graphics settings, software rendering, no animation, malformed TOML and a missing wallpaper. The missing file left the navy fallback visible.

## Measurements

In one debug integration run at 1280 × 720 with two virtual monitors and Qt software rendering, the simulated inhibitor closed 18.6 ms after the test released its last blocking grab. An earlier uncontended run measured 22.1 ms from launch to inhibitor closure. These are single local observations.

| Process | Resident memory, KiB |
| --- | ---: |
| Supervisor | 32,536 |
| Guard | 6,948 |
| Qt renderer | 78,824 |

RSS includes shared mappings. The three processes accumulated zero measurable CPU ticks across one three-second idle sample, using the user and system fields of Linux procfs. This short interval excludes the 30-second status refresh. It does not establish long-term CPU use, GPU consumption, battery life or 60 fps. The standalone release executable was 3,205,104 bytes with embedded wallpaper.

## Still open

The production PAM policy, host credentials, real logind sleep inhibitor, physical lid events, mixed-DPI hot-plug, multiple GPU drivers, account-specific authentication modules and adversarial security review remain unverified. See [security and release gates](SECURITY.md).

## Source map

| Paths | Purpose |
| --- | --- |
| Root `meson.build`, local `meson.build`, `build.rs`, `build.sh`, `Cargo.toml`, `Cargo.lock`, `.gitignore` | Build, dependencies and packaging |
| `src/main.rs`, `src/supervisor.rs`, `src/display.rs` | CLI, session lifecycle, backup, X11 input and outputs |
| `src/auth.rs`, `src/native.c`, `src/state.rs` | Secret storage, PAM worker, XKB adapter and transitions |
| `src/renderer.rs`, `src/quick.cpp`, `resources.qrc` | View process, Qt bridge and resources |
| `qml/Main.qml`, `qml/Alpine.qml`, `qml/Panel.qml`, `assets/alpine.png` | Monitor layout, preview, clock, status, prompt and wallpaper |
| `src/config.rs`, `config/lock.toml`, `config/i3.conf`, `pam/noili3-lock` | Configuration and opt-in integration examples |
| `tests/isolated.sh`, `tests/session.py`, `previews/` | Test fixture, Xvfb exercise and rendered captures |
| `README.md`, `SECURITY.md`, `VALIDATION.md` | Usage, security review and evidence |
