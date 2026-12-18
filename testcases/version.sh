#!/bin/sh
set -eu
script=$1
repo=$(mktemp -d)
trap 'rm -rf "$repo"' EXIT
cd "$repo"

check_version() {
    actual=$(sh "$script" "$repo" 0.1)
    if [ "$actual" != "$1" ]; then
        echo "Expected $1, got $actual" >&2
        exit 1
    fi
}

check_version 0.1
git init -q
git config user.name Test
git config user.email test@example.invalid
git config commit.gpgsign false
git config tag.gpgsign false
echo first > file
git add file
git commit -qm first
git tag -a 4.25 -m upstream
check_version "0.1-g$(git rev-parse --short HEAD)"
git tag -a 0.1 -m release
check_version 0.1
echo second > file
check_version 0.1+
git commit -qam second
check_version "0.1-1-g$(git rev-parse --short HEAD)"
