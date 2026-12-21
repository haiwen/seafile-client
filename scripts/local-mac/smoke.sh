#!/bin/bash
# Prove relocatability without the GUI: move a private copy of the app somewhere new and let dyld
# load seaf-daemon's whole dependency tree. `seaf-daemon -v` exits during option parsing, before it
# reads any config; HOME points at the temp dir anyway so no real profile is reachable.
set -euo pipefail
app=${1:?usage: smoke.sh <app>}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

ditto "$app" "$tmp/moved/Seafile Client.app"
moved="$tmp/moved/Seafile Client.app"
codesign --verify --deep --strict "$moved"

mkdir -p "$tmp/home"
env -i HOME="$tmp/home" CFFIXED_USER_HOME="$tmp/home" PATH=/usr/bin:/bin \
    QT_QPA_PLATFORM=offscreen "$moved/Contents/MacOS/seafile-applet" --verify-bundle

set +e
out=$(env -i HOME="$tmp/home" PATH=/usr/bin:/bin "$moved/Contents/Resources/seaf-daemon" -v 2>&1)
rc=$?
set -e
if [ $rc -ne 1 ] || grep -qi dyld <<<"$out"; then
    echo "daemon smoke failed (rc=$rc): $out" >&2
    exit 1
fi
if [ -e "$tmp/home/.ccnet" ] && [ -n "$(ls -A "$tmp/home/.ccnet" | grep -v '^logs$')" ]; then
    echo "daemon smoke created profile data in temp HOME" >&2
    exit 1
fi
echo "smoke ok: relocated daemon loads all bundled deps"
