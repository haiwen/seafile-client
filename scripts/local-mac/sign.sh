#!/bin/bash
# Ad hoc sign every nested Mach-O inside-out, then the app, then verify strictly.
# No identity, no hardened runtime: ad hoc libraries have no team id, so library validation would reject them.
set -euo pipefail
app=${1:?usage: sign.sh <app>}
sign() { codesign --force --sign - --timestamp=none "$@"; }

c="$app/Contents"
find "$c/Frameworks" "$c/PlugIns" -type f -name '*.dylib' -print0 | while IFS= read -r -d '' f; do sign "$f"; done
find "$c/Frameworks" -maxdepth 1 -name '*.framework' -print0 | while IFS= read -r -d '' fw; do
    sign "$fw/Versions/Current"
done
sign "$c/Resources/seaf-daemon"
sign "$app"

codesign --verify --deep --strict --verbose=1 "$app"
