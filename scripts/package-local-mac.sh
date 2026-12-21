#!/bin/bash
# Package locally built arm64 binaries into a relocatable, ad hoc signed Seafile Client.app.
# Usage: scripts/package-local-mac.sh <seafile-applet> <seaf-daemon> <output .app>
# Never installs, never launches the GUI, never touches ~/.ccnet or ~/Seafile.
set -euo pipefail

if [ $# -ne 3 ]; then
    echo "usage: $0 <seafile-applet> <seaf-daemon> <output.app>" >&2
    exit 2
fi
applet=$1 daemon=$2 app=$3
case "$app" in *.app) ;; *) echo "output must end in .app: $app" >&2; exit 2 ;; esac
for t in otool install_name_tool codesign lipo python3; do
    command -v "$t" >/dev/null || { echo "missing tool: $t (install Xcode command line tools)" >&2; exit 2; }
done

here=$(cd "$(dirname "$0")/local-mac" && pwd)
# Workspace root (parent of the source checkout): no bundled file may link back into it.
workspace=$(cd "$here/../../.." && pwd)

python3 -I "$here/bundle.py" build "$applet" "$daemon" "$app"
"$here/sign.sh" "$app"
python3 -I "$here/bundle.py" verify "$app" "$workspace"
"$here/smoke.sh" "$app"
echo "OK: $app"
