#!/bin/sh
set -eu
"$1" build --locked --release --manifest-path "$2" --target-dir "$3"
install -m755 "$3/release/i3bar" "$4"
