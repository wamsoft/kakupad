#!/bin/sh
# Compile the PocketJS UI (ui/) to data/kakupad.pkb and export the host profile
# (host/export/pocket_profile.h) from host/pocket.host.json.
#
# usage: tools/build_ui.sh [pocketjs checkout]   (default: ../pocketjs, as POCKETJS_DIR in local.mk)
# needs: bun. Based on mdyomu's tools/build_ui.sh (MIT, wamsoft).
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
pocketjs=$(cd "${1:-$root/../pocketjs}" && pwd)
ui="$root/ui"
out="$root/data/kakupad.pkb"

cd "$ui"
bun install --silent
# @pocketjs/framework is the PocketJS checkout itself (the npm release lacks the text measurer hook)
fw="$ui/node_modules/@pocketjs/framework"
if [ ! -e "$fw" ]; then
    mkdir -p "$(dirname "$fw")"
    case "$(uname -s)" in
        MINGW*|MSYS*|CYGWIN*) cmd //c mklink //J "$(cygpath -w "$fw")" "$(cygpath -w "$pocketjs")" > /dev/null ;;
        *) ln -s "$pocketjs" "$fw" ;;
    esac
fi
bun "$pocketjs/tools/pocket.ts" host export --config pocket.host.config.ts --out "$root/host/export"
# minify, or the bundle keeps local checkout paths in comments (they would end up in the .pkb)
POCKETJS_MINIFY=1 bun "$pocketjs/tools/pocket.ts" compile --config pocket.host.config.ts
built=$(ls "$ui"/dist/*.pkb 2>/dev/null | head -n 1)
if [ -z "$built" ]; then
    echo "no .pkb produced in $ui/dist" >&2
    exit 1
fi
mkdir -p "$root/data"
cp "$built" "$out"
echo "wrote $out"
