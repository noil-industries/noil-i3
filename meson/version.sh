#!/bin/sh
# Only use tags from this release line. Upstream i3 tags may also be present.
set -eu
cd "$1"
version=$2
if [ ! -e .git ] || ! command -v git >/dev/null; then
    printf '%s\n' "$version"
    exit 0
fi

description=$(git describe --match "$version" --dirty=+ --always)
case "$description" in
    "$version"|"$version"+|"$version"-*) printf '%s\n' "$description" ;;
    *) printf '%s-g%s\n' "$version" "$description" ;;
esac
