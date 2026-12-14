# noil-i3 bottom bar

The noil-i3 bottom bar brings desktop menus, app launchers, running
applications, and system status together at the bottom of the screen.
Written in Rust, it uses Cairo to draw icons and communicates with i3
through IPC.

## Running applications

The center of each bar shows one icon per X11 application class across
all workspaces and outputs. Click to focus the last active window of that
app. Click again to cycle through its windows. The underline follows focus
and a red dot indicates urgency. Scroll over an app to switch workspaces.

Icons come from the window’s `_NET_WM_ICON` property. Apps without an icon
use a built-in glyph or a short class label. Hidden scratchpad windows
and docks are excluded. When space runs out, the bar keeps the focused
app in view. The window switcher opens the full list via rofi.
Set `workspace_buttons no` to hide the running applications.

## Live DPI scaling

The bar reads `Xft.dpi` at startup and watches X11 resource changes while
it runs. To try 150% scaling in the current session, run

```sh
printf 'Xft.dpi: 144\n' | xrdb -merge
```

Use 96 for 100% or 192 for 200%. To keep the setting across logins, add
`Xft.dpi: 144` to `~/.Xresources` and load it at login. The setting applies
to all outputs and can also affect other X applications.

The bar scales its configured height, glass margins, icons, text and menus
from a 96 DPI baseline, within 50% to 400%. Without a valid setting it
uses the X screen's physical DPI estimate for displays reporting at least
120 DPI and 100% otherwise. The existing background listeners handle
changes without polling or restarting the status command.
