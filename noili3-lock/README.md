# NOIL i3 Lock · Alpine

**Experimental X11 locker.** The live guard accepts real input. The windowed preview only plays a scripted sequence and never calls PAM.

![Alpine Qt Quick preview](previews/alpine.gif)

## Build and preview

From this directory, use Rust/Cargo 1.85 or newer, a C11 and C++17 toolchain, binutils, pkg-config, Linux-PAM headers, XCB, libxkbcommon-x11, Qt 6.5+ Quick, Quick Effects, rcc, qmake6, the Qt XCB integration and Noto Sans. On Arch the main packages are `base-devel rust pam libxcb libxkbcommon-x11 qt6-base qt6-declarative noto-fonts`. Session integration uses `xss-lock`, logind and optionally `xorg-xset`.

```sh
cargo build --locked --release
target/release/noili3-lock --preview
QT_QUICK_BACKEND=software target/release/noili3-lock --preview --no-animation
```

Close the preview window to exit. It requests no keyboard focus and has no input field. Never type a password into a preview. Other applications may retain focus.

The root Meson project uses the same Cargo build via `build.sh`. From the repository root run these commands for an existing build, or omit `--reconfigure` for a fresh directory.

```sh
meson setup --reconfigure build
meson compile -C build noili3-lock
build/noili3-lock/noili3-lock --preview
```

A project install includes the binary in `bindir` and examples under `datadir/noili3-lock`. The QML and Alpine artwork are embedded. Meson leaves PAM and the selected session locker alone.

## Controls and appearance

Type to open the prompt. The first printable character counts. Return submits a nonempty password. Escape erases the buffer, Backspace erases a Unicode scalar, and a left click reveals the prompt. The arrow also submits. Motion alone only changes hover. A pending PAM request ignores further input.

Copy [lock.toml](config/lock.toml) to `$XDG_CONFIG_HOME/noili3/lock.toml` (normally `~/.config/noili3/lock.toml`) to customize new sessions. Missing, invalid and oversized files fall back to compiled defaults. The timeout always clears the password. No setting disables grabs or changes the PAM service.

| Option | Effect |
| --- | --- |
| `--preview` | Windowed, labeled loop without grabs or a PAM worker |
| `--config PATH` | Select a local TOML file |
| `--image PATH` | Override all wallpapers for this run |
| `--no-animation`, `--no-blur` | Disable motion or blur |
| `--help`, `--version` | Print usage or version and exit |

An empty wallpaper selects Alpine. Use `desktop` for the feh path in this repository's i3 config, or a local absolute path such as the existing NOIL lock image. Set per-monitor paths under `[wallpapers]` using RandR monitor names. The image modes are cover, fit and solid. A missing image leaves the opaque navy surface visible. Software mode skips blur. The bundled source is 1672 × 941, so larger screens upscale it.

The clock uses system time and localized date names. The first system battery and network interface link status refresh every 30 seconds. The bars indicate link availability only. The keyboard label comes from XKB. The monitor under the pointer at lock or layout change is active by default. Choose `primary` to use the primary monitor. The scene scales separately to each monitor's pixel geometry.

## Staged installation and rollback

Use a disposable Xorg VM or dedicated session with a separate recovery login. Review [SECURITY.md](SECURITY.md) first. Run the isolated tests below, then verify the actual PAM stack, physical displays and suspend/resume before considering deployment.

1. Install the compiled executable on the test system with `cargo install --locked --path .` as the session user, or use the staged Meson binary. Ensure the i3 session can find it. Never install it setuid.
2. Have the test system administrator review [pam/noili3-lock](pam/noili3-lock). It assumes an Arch-style system-auth policy with both auth and account rules. If appropriate, install it as a new root-owned, mode 0644 file at `/etc/pam.d/noili3-lock`. Preserve existing policies. Without this file, Alpine uses the Arch system-auth PAM service directly.
3. On the test system, verify manual locking and actual authentication before enabling autostart. A broken service may leave the session locked. Keep a trusted recovery login available.
4. Back up the i3 config. Replace the existing xss-lock line with the [i3 example](config/i3.conf) in that test session. Start a fresh session with one listener. The proposed shortcut is **Mod+Ctrl+L**. The example keeps Mod+L and Mod+Shift+L available for the existing focus and move commands. An optional xset line sets idle timeout. A power menu can invoke `loginctl lock-session` through this listener. This tree has no separate power-menu handler to patch.
5. Test manual locking, idle, lid close, suspend, wake and display changes. Check inhibitor timing with the real logind configuration. Do not deploy to a daily session until the remaining risks are addressed.

To roll back, restore the original i3 config and start a fresh session with the original i3lock listener. Confirm locking works. Remove only the test policy and executable you installed, restoring any prior versions. Never uninstall the active locker from a locked session.

## Validation

```sh
cargo fmt --check
cargo check --locked
cargo clippy --locked --all-targets -- -D warnings
cargo test --locked
/usr/lib/qt6/bin/qmllint qml/*.qml
tests/isolated.sh
```

The integration suite also needs Python 3, xvfb-run, Xvfb, xauth, XRandR, xwininfo, libXtst, ImageMagick 7, i3, i3-msg and Linux-PAM with pam_start_confdir, pam_exec, pam_permit and pam_deny. It builds a temporary copy bound to a private service directory. A randomized disposable token is used only there. Test captures go to the ignored `target/qa` directory. See [test results and gallery](VALIDATION.md).
