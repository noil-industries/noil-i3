#!/bin/sh
# Compile a disposable copy against a private Linux-PAM service directory.
# No test authentication options are linked into the real executable.
set -eu
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cp -r src assets qml config Cargo.* build.rs resources.qrc "$tmp/"
sed -i "s|pam_start(service, user, \&conv, \&handle)|pam_start_confdir(\"noili3-lock\", user, \&conv, \"$tmp\", \&handle)|" "$tmp/src/native.c"
grep -q pam_start_confdir "$tmp/src/native.c"
cat >"$tmp/check" <<'PY'
#!/usr/bin/python
import sys, pathlib, time
time.sleep(.35)
expected=pathlib.Path(__file__).with_name("expected").read_bytes()
sys.exit(0 if sys.stdin.buffer.read().rstrip(b"\0")==expected else 1)
PY
chmod 700 "$tmp/check"
printf 'auth required pam_exec.so quiet expose_authtok %s/check\naccount required pam_permit.so\n' "$tmp" >"$tmp/noili3-lock"
cargo build --locked --manifest-path "$tmp/Cargo.toml" --target-dir "$tmp/build"
xvfb-run -a -s "-screen 0 1280x720x24 -nolisten tcp" python tests/session.py "$tmp"
