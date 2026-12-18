"""Called only by isolated.sh inside its private authenticated Xvfb."""
import ctypes as c
import os
from pathlib import Path
import random
import select
import signal
import subprocess as sp
import sys
import time

if not __debug__:
    raise RuntimeError("test safety checks require Python assertions")
tmp = Path(sys.argv[1])
# Match both the Xvfb display number and its private authorization file.
number = int(os.environ["DISPLAY"].removeprefix(":"))
server = Path("/proc",Path(f"/tmp/.X{number}-lock").read_text().strip())
assert (server/"comm").read_text().strip()=="Xvfb"
assert b"XAUTHORITY="+os.fsencode(os.environ["XAUTHORITY"]) in (server/"environ").read_bytes().split(b"\0")
x = c.CDLL("libX11.so.6")
xt = c.CDLL("libXtst.so.6")
x.XOpenDisplay.restype = c.c_void_p
display = c.c_void_p(x.XOpenDisplay(None))
assert display.value
root = x.XDefaultRootWindow(display)
def keys(*codes):
    for code in codes:
        for down in (1, 0):
            xt.XTestFakeKeyEvent(display,code,down,0)
    x.XSync(display,0)

def children(pid):
    return list(map(int,Path(f"/proc/{pid}/task/{pid}/children").read_text().split()))

def grabbed():
    assert x.XGrabKeyboard(display,root,0,1,1,0)==1
    assert x.XGrabPointer(display,root,0,0,1,1,0,0,0)==1

def randr(*args):
    sp.run(["xrandr", *args],check=True)

def capture(name):
    dest=Path("target","qa")
    dest.mkdir(parents=True,exist_ok=True)
    sp.run(["magick","import","-window","root",dest/(name+".png")],check=True)

randr("--setmonitor","left","640/165x720/194+0+0","none")
randr("--setmonitor","right","640/165x720/194+640+0","screen")
assert "Monitors: 2" in sp.check_output(["xrandr","--listmonitors"],text=True)
token=random.choices("asdf",k=8)
(tmp/"expected").write_text("".join(token))
codes=[38+"asdf".index(k) for k in token]
r,w=os.pipe()
assert x.XGrabKeyboard(display,root,0,1,1,0)==0
assert x.XGrabPointer(display,root,0,0,1,1,0,0,0)==0
start=time.monotonic()
(tmp/"lock.toml").write_text("[behavior]\nreturn_to_idle_seconds=5\n")
proc=sp.Popen([tmp/"build/debug/noili3-lock","--config",tmp/"lock.toml"],start_new_session=True,pass_fds=(w,),
              env=dict(os.environ,QT_QUICK_BACKEND="software",XSS_SLEEP_LOCK_FD=str(w)))
os.close(w)
try:
    assert not select.select([r],[],[],.25)[0]
    x.XUngrabPointer(display,0)
    x.XSync(display,0)
    assert not select.select([r],[],[],.25)[0]
    start=time.monotonic()
    x.XUngrabKeyboard(display,0)
    x.XSync(display,0)
    assert select.select([r],[],[],5)[0] and os.read(r,1)==b""
    print("ms after contention",round((time.monotonic()-start)*1000,1),flush=True)
    grabbed()
    time.sleep(1)
    print(sp.check_output(["xwininfo","-root","-tree"],text=True),flush=True)
    guard=children(proc.pid)[0]
    view=children(guard)[0]
    def usage(pids):
        ticks = sum(sum(map(int,Path(f"/proc/{pid}/stat").read_text().split()[13:15])) for pid in pids)
        rss = [int(Path(f"/proc/{pid}/statm").read_text().split()[1])*os.sysconf("SC_PAGE_SIZE")//1024 for pid in pids]
        return ticks,rss
    pids = [proc.pid,guard,view]
    initial,_ = usage(pids)
    time.sleep(3)
    ticks,rss = usage(pids)
    print("RSS KiB (supervisor, guard, Qt)",rss,"CPU seconds over 3s",(ticks-initial)/os.sysconf("SC_CLK_TCK"))
    keys(66,38,22,9,36)
    time.sleep(.55)
    capture("dual")
    keys(66,9)
    randr("--delmonitor","left")
    randr("--delmonitor","right")
    time.sleep(.5)
    grabbed()
    capture("single")
    # A fresh WM with its own IPC path and no autostart commands.
    socket=tmp/"i3.sock"
    config=tmp/"i3.conf"
    config.write_text(f"# i3 config file (v4)\nfont pango:monospace 9\nipc-socket {socket}\n")
    wm=sp.Popen(["i3","-c",config],env=dict(os.environ,HOME=str(tmp),XDG_RUNTIME_DIR=str(tmp),I3SOCK=str(socket)))
    try:
        time.sleep(.6)
        assert socket.is_socket()
        sp.run(["i3-msg","-s",socket,"restart"],check=True,timeout=4)
        time.sleep(.7)
        assert wm.poll() is None
        grabbed()
    finally:
        if wm.poll() is None:
            wm.terminate()
            wm.wait(timeout=4)
    keys(38,22,9,36)
    time.sleep(.5)
    os.kill(view,signal.SIGKILL)
    time.sleep(.3)
    grabbed()
    time.sleep(1)
    assert children(guard)[0]!=view
    os.kill(guard,signal.SIGKILL)
    time.sleep(1)
    assert children(proc.pid)[0]!=guard
    grabbed()
    capture("restarted")
    keys(38,36,36)
    time.sleep(1)
    grabbed()
    # Even the right token must fail under an account denial.
    service=tmp/"noili3-lock"
    policy=service.read_text()
    service.write_text(policy.replace("pam_permit","pam_deny"))
    keys(*codes,36)
    time.sleep(1.7)
    grabbed()
    service.write_text(policy)
    keys(*codes,36)
    time.sleep(.15)
    workers=children(children(proc.pid)[0])
    assert len(workers)==2
    os.kill(workers[-1],signal.SIGKILL)
    time.sleep(.6)
    grabbed()
    # Verify timeout erases a previous character, then submit with the pointer.
    keys(38,9,38)
    time.sleep(5.6)
    keys(*codes,38,22)
    time.sleep(.5)
    xt.XTestFakeMotionEvent(display,0,789,456,0)
    xt.XTestFakeButtonEvent(display,1,1,0)
    xt.XTestFakeButtonEvent(display,1,0,0)
    x.XSync(display,0)
    keys(36,38)
    assert proc.wait(timeout=6)==0
    print("guard, renderer, PAM and inhibitor checks passed")
finally:
    if proc.poll() is None:
        os.killpg(proc.pid,signal.SIGKILL)
        proc.wait()
