#!/bin/sh
set -eu
NOIL_I3_BUILD=$(sed -n 's/^#define NOIL_I3_BUILD "\(.*\)"$/\1/p' "$5")
export NOIL_I3_BUILD
"$1" build --locked --release --manifest-path "$2" --target-dir "$3"
install -m755 "$3/release/i3bar" "$4"
