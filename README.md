noili3: A tiling window manager
===============================

noili3 is a tiling window manager for X11. It is a fork of the
[i3 window manager](https://i3wm.org/), version 4.25.

What's different from i3
------------------------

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

```sh
meson setup build
ninja -C build
sudo ninja -C build install
```

The programs keep their i3 names (`i3`, `i3bar`, `i3-msg` and so on), so
noili3 replaces an i3 installed under the same prefix.

License
-------

noili3 is based on i3 by Michael Stapelberg and contributors, with
modifications by noil-industries. See [LICENSE](LICENSE) for the BSD
license and [i3bar/LICENSE](i3bar/LICENSE) for i3bar's license.
