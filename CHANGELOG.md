# noil-i3 changelog

## 0.2 (2026-12-19)

### Application launcher

- Press Alt+D in the default configuration or click the applications grid
  in i3bar to open the [launcher](noili3-app-launcher/README.md) on the
  focused workspace. Type to search installed applications, press Enter
  to launch one, or use Ctrl+P to pin it. Drag favorites to reorder them.
- To update an existing config, replace the dmenu shortcut with
  `bindsym $mod+d exec --no-startup-id noili3-app-launcher --toggle`.

### Experimental Alpine screen locker

- The supplied configs now start `noili3-lock` through `xss-lock` in place
  of i3lock. Mod+Ctrl+L requests a session lock through logind.
- **Keep your existing locker until you have tested Alpine in a separate
  session.** Meson does not install a PAM policy. Review the
  [setup and recovery instructions](noili3-lock/README.md#staged-installation-and-rollback)
  and [known risks](noili3-lock/SECURITY.md) before switching.

### Building

Both new programs build with the project. They require Rust and Cargo
1.85+, a C++17 compiler and Qt 6.5+ with Qt Quick. See
[DEPENDS](DEPENDS) for the additional libraries and tools.

## 0.1 (2026-12-18)

Initial release of noil-i3, an X11 tiling window manager based on i3 4.25.

### Switching from i3

- The executables keep their i3 names. Installing noil-i3 under the same
  prefix as i3 replaces those binaries.
- noil-i3 uses the i3 configuration format and looks in its own directories.
  To reuse your existing settings, copy your i3 config to
  `~/.config/noili3/config` or `$XDG_CONFIG_HOME/noili3/config` if you set
  `XDG_CONFIG_HOME`. See the [configuration search order](README.md#configuration).

### Desktop bar

- The [Rust i3bar](i3bar/README.md) brings together application launchers,
  desktop menus, running applications, and system status.
- The bar groups windows by application across workspaces and displays.
  Click an icon to focus the application, click again to cycle through its
  windows, or scroll over it to switch workspaces on that display.
- The bar adjusts its size, icons, text, and menus when `Xft.dpi` changes.

### Keyboard shortcuts

- Reload the keymap when a keyboard connects so shortcuts use the current
  layout, including after a Bluetooth keyboard reconnects.

### Version reporting

- `i3 --version` shows the noil-i3 build and its upstream i3 base.
  The IPC `GET_VERSION` reply includes both in `human_readable` and keeps
  the numeric fields at `4.25.0` for compatibility with i3 clients.
