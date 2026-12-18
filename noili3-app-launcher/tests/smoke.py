"""Exercise the installed binary on a private X server with disposable desktop entries."""
import ctypes as c
import json
import os
from pathlib import Path
import subprocess as sp
import sys
import tempfile
import time


def wait_for(test):
    until = time.monotonic() + 5
    while time.monotonic() < until:
        if test():
            return
        time.sleep(0.05)
    raise AssertionError("Timed out waiting for launcher state")


def exercise(binary, home):
    env = dict(os.environ, HOME=str(home), XDG_CONFIG_HOME=str(home / "config"),
               XDG_DATA_HOME=str(home / "data"), XDG_STATE_HOME=str(home / "state"),
               XDG_RUNTIME_DIR=str(home), QT_QUICK_BACKEND="software",
               QT_FORCE_STDERR_LOGGING="1")
    env.pop("I3SOCK", None)
    apps = home / "data/applications"
    apps.mkdir(parents=True)
    state = home / "state/noili3/launcher.json"
    for app in ["Zebraquartz", "Zebrarunner", "Zebra", "Zebro"]:
        (apps / (app + ".desktop")).write_text(
            f"[Desktop Entry]\nType=Application\nName={app}\n"
            f"Exec=/usr/bin/touch {home}/{app}\n"
            f"NoDisplay={'true' if app == 'Zebra' else 'false'}\n")
    with sp.Popen(["Xvfb", "-displayfd", "1", "-screen", "0", "1366x768x24",
                   "-nolisten", "tcp"], stdout=sp.PIPE, text=True) as server:
        try:
            display = ":" + server.stdout.readline().strip()
            env["DISPLAY"] = display
            x = c.CDLL("libX11.so.6")
            xt = c.CDLL("libXtst.so.6")
            x.XOpenDisplay.restype = c.c_void_p
            d = c.c_void_p(x.XOpenDisplay(display.encode()))
            assert d.value

            def keys(*names):
                for name in names:
                    codes = [x.XKeysymToKeycode(d, x.XStringToKeysym(k.encode()))
                             for k in name.split("+")]
                    for code in codes:
                        xt.XTestFakeKeyEvent(d, code, 1, 0)
                    for code in reversed(codes):
                        xt.XTestFakeKeyEvent(d, code, 0, 0)
                    x.XFlush(d)
                    time.sleep(0.055)

            def command(arg):
                sp.run([binary, arg], env=env, check=True, timeout=3)

            def window_count():
                tree = sp.check_output(["xwininfo", "-root", "-tree"], env=env, text=True)
                return tree.count('("Noili3AppLauncher" "Noili3AppLauncher")')

            def pins():
                return json.loads(state.read_text())["favorites"] if state.exists() else []

            for restart in [False, True]:
                with sp.Popen([binary, "--show"], env=env, cwd=home) as owner:
                    try:
                        wait_for(lambda: window_count() == 1)
                        time.sleep(0.6)
                        if not restart:
                            command("--show")
                            assert window_count() == 1
                            keys("z", "b", "r", "q", "t", "z", "Control_L+p")
                            wait_for(state.exists)
                            original = pins()
                            command("--reload")
                            time.sleep(0.45)
                            keys("Control_L+p")
                            wait_for(lambda: ("Zebraquartz.desktop" in original) !=
                                     ("Zebraquartz.desktop" in pins()))
                            saved = pins()
                            for _ in range(6):
                                command("--toggle")
                            command("--hide")
                            time.sleep(0.35)
                            assert window_count() == 1
                        else:
                            assert pins() == saved
                            keys("z", "e", "b", "r", "a", "Down", "Return")
                            wait_for((home / "Zebrarunner").exists)
                            assert not (home / "Zebra").exists()
                    finally:
                        if owner.poll() is None:
                            owner.terminate()
            x.XCloseDisplay(d)
        finally:
            server.terminate()


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as directory:
        exercise(str(Path(sys.argv[1]).resolve()), Path(directory))
    print("X11 launcher smoke test passed")
