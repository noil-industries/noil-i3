noili3: A tiling window manager
===============================

noili3 is a tiling window manager for X11. It is a fork of the
[i3 window manager](https://i3wm.org/), version 4.25.

What's different from i3
------------------------

- **[Application launcher](noili3-app-launcher/README.md).** Press Alt+D or click the applications grid in
  i3bar to search installed desktop entries. Use the arrow keys to select
  an application, Enter to launch it and Ctrl+P to pin it. Escape clears
  the search first and closes the menu when the search is empty.
- **Experimental Alpine screen locker.** The default configs use
  `noili3-lock` with `xss-lock`. Review the [staged installation guide](noili3-lock/README.md#staged-installation-and-rollback)
  before switching lockers. Meson leaves PAM configuration to the administrator.
- **Animated workspace buttons in i3bar.** Buttons slide into place when
  workspaces are added, removed or reordered. Button colors fade smoothly
  instead of switching at once. The highlight slides over to the focused
  workspace with a slight bounce.
- **Its own config location.** noili3 reads its config from `noili3`
  directories instead of `i3` ones, so it doesn't clash with an i3 config on
  the same machine (see below).
- **Keymap fix for reconnecting keyboards.** noili3 reloads the keymap every
  time a keyboard is attached, so key bindings keep working when, for example,
  a Bluetooth keyboard reconnects with a different layout.

Configuration
-------------

noili3 uses the first config file it finds, in this order:

1. `~/.config/noili3/config` (or `$XDG_CONFIG_HOME/noili3/config`)
2. `~/.noili3/config`
3. `noili3/config` inside each directory listed in `$XDG_CONFIG_DIRS`
4. `<sysconfdir>/noili3/config`, which is `/usr/local/etc/noili3/config`
   with the default install prefix

To customize it, copy the default config into your home directory and edit
it:

```sh
mkdir -p ~/.config/noili3
cp /usr/local/etc/noili3/config ~/.config/noili3/config
```

The config file format is the same as i3's, so the
[i3 user's guide](https://i3wm.org/docs/userguide.html) applies.

Building and installing
-----------------------

See [DEPENDS](DEPENDS) for build requirements, including Rust, Qt Quick
and Linux-PAM for the new desktop tools.

```sh
meson setup build
ninja -C build
sudo ninja -C build install
```

The programs keep their i3 names (`i3`, `i3bar`, `i3-msg` and so on), so
noili3 replaces an i3 installed under the same prefix.

Versioning
----------

The project version in `meson.build` sets `NOIL_I3_VERSION`. Use `0.1` for
the first release, `0.1.1` for a bug fix and `0.2` for the next feature
release. Omit a zero patch number. Update `UPSTREAM_VERSION` separately
when changing the i3 base. It supplies the numeric IPC version fields.

After committing and testing a release, run `./release.sh` to create a
local annotated tag matching the project version. Rebuild with Ninja to
pick up the tag. A clean checkout of that tag reports, for example,

```text
noil-i3 version 0.1 (based on i3 4.25)
```

A build 15 commits later might report `0.1-15-g38781a6`. Before a matching
tag exists, Git builds use the shorter form `0.1-g38781a6`. A trailing
`+` means tracked files have local changes. Source archives without Git
metadata use the plain project version.

License
-------

noili3 is based on i3 by Michael Stapelberg and contributors, with
modifications by noil-industries. See [LICENSE](LICENSE) for the BSD
license and [i3bar/LICENSE](i3bar/LICENSE) for i3bar's license.
