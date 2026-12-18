#!/bin/sh
# Create an annotated local release tag. Nothing is pushed.
set -eu
cd "$(dirname "$0")"
version=$(sed -n "s/^  version: '\([0-9.]*\)',$/\1/p" meson.build)
if [ -z "$version" ] || [ "$#" -ne 0 ]; then
    echo "Run ./release.sh without arguments after setting the project version in meson.build." >&2
    exit 1
fi
status=$(git status --porcelain)
if [ -n "$status" ]; then
    echo "Commit or set aside local changes before tagging noil-i3 $version." >&2
    exit 1
fi
git tag -a "$version" -m "noil-i3 $version"
