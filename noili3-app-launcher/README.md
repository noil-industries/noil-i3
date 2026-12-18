# NOIL i3 App Launcher

The launcher opens on the focused i3 workspace. The default layout keeps the
dock visible. Press Alt+D or click the applications grid on i3bar to toggle it.

## Build and install

Use Rust and Cargo 1.85 or later, a C++17 compiler, binutils, pkg-config, GLib
2.72+ with GIO, libxcb, Cairo, librsvg and Qt 6.5+ with Qt Quick, QML, Quick
Controls Basic, Quick Effects and the XCB platform plugin. The Qt development
tools must provide qmake6, moc and rcc. On Arch the main Qt packages are
qt6-base and qt6-declarative. An installed icon theme, AdwaitaLegacy and the
Qt SVG plugin improve icon coverage. The launcher has an SVG fallback.

From the repository root, use the existing build directory or initialize
one with `meson setup build`. The project build installs the executable
alongside i3bar.

```sh
meson compile -C build noili3-app-launcher i3bar
meson install -C build
```

To install only the launcher for the current user, run the following from
the directory containing this README. Make sure the Cargo bin directory is
on the window manager's PATH.

```sh
cargo install --locked --path .
cfg="${XDG_CONFIG_HOME:-$HOME/.config}/noili3"
mkdir -p "$cfg"
test -e "$cfg/launcher.toml" || cp config/launcher.toml "$cfg/"
```

QML is embedded in the binary. Installed Qt runtime modules are still
required. Keep only one launcher shortcut in the active i3 config. The
default modifier is Mod1 (Alt).

```i3
bindsym $mod+d exec --no-startup-id noili3-app-launcher --toggle
```

Use `i3-msg reload` after changing an existing configuration. The updated
applications grid action requires the newly built i3bar to be running.

## Controls

| Input | Action |
| --- | --- |
| Type, Ctrl+F, Ctrl+Backspace | Search, select the query, delete a word |
| Arrows, Home, End, Page Up or Page Down | Navigate |
| Tab or Shift+Tab | Switch between favorites and results |
| Ctrl+P or right click | Toggle a favorite or open its menu |
| Drag a favorite | Change its position |
| Wheel or touchpad | Scroll the list under the pointer |
| Enter or click | Launch the selected entry |
| Escape | Clear the query, then dismiss |
| Alt+D | Toggle the launcher |

The default command is `--toggle`. Use `--show` or `--hide` for an explicit
state, `--reload` to refresh settings and installed apps, and `--version`
or `--help` for CLI information. Commands use a private Unix datagram
socket and a file lock per X display. Hidden instances exit after 60 seconds.

## Settings and privacy

The defaults in [launcher.toml](config/launcher.toml) are compiled in.
Edit `$XDG_CONFIG_HOME/noili3/launcher.toml` (normally
`~/.config/noili3/launcher.toml`). An invalid file falls back to defaults.
Use `noili3-app-launcher --reload` after editing. Geometry and background
changes take effect on the next open. Renderer changes require a new
process. For a single software-rendered run, set
`QT_QUICK_BACKEND=software` before starting a fresh instance.

Use a positive integer for fixed columns or "auto" for responsive sizing.
Set reduced_motion to true to skip transitions. Set background_opacity to
1 and background_blur to false for an opaque launcher. The backdrop is a
snapshot of the current workspace, including visible windows. It stays in
memory and is cleared on dismissal. Software rendering uses a downsampled
snapshot in place of a shader effect.

The initial favorites are selected from installed desktop IDs. Changes
are stored under `$XDG_STATE_HOME/noili3/launcher.json` (normally
`~/.local/state/noili3/launcher.json`). Usage ranking is off by default.
When enabled it stores local counts of successful launches to break ties.
Queries are not logged. The optional `NOIL_TRACE=1` diagnostic writes
frame swap times in microseconds to the Qt log.

## Architecture and tests

Rust owns discovery, indexing, ranking, persistence, i3 geometry queries
and instance management. A worker performs GIO discovery and launching,
i3 IPC and state writes. A C ABI connects Rust to the Qt Quick host in
`src/quick.cpp`. The host exposes two QAbstractListModel instances backed
by one catalog. Searches transfer ranked indices. Qt emits row changes
for QML animations. Qt handles the X11 window, input, screen capture,
asynchronous icon provider and scene graph.

Run these commands from this directory. The smoke test requires Python 3,
Xvfb, xwininfo, libX11, libXtst and /usr/bin/touch. It uses a disposable
home and X display. Use the qmllint executable from the same Qt installation
as qmake6.

```sh
cargo fmt --check
cargo test --locked
cargo clippy --locked --all-targets -- -D warnings
qmllint qml/*.qml
cargo build --locked --release
python3 tests/smoke.py target/release/noili3-app-launcher
```
