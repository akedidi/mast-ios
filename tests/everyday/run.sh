#!/usr/bin/env bash
# Copyright 2026 MetalSharp
# SPDX-License-Identifier: AGPL-3.0-only
#
# tests/everyday/run.sh: the XML reader and writers of xmllite.dll and the small DLLs that programs name and rarely call, in a 64-bit and a 32-bit
# program: also WebSocket's frames, the HTTP server, code pages and languages, controls in windows, and DLLs that are tables. The pictures of the documentation are read as XML by both xmllite.dll and Expat. MAST names another mast than
# build/mast.framework's.
set -euo pipefail
cd "$(dirname "$0")/../.."
here=$PWD/tests/everyday out=$PWD/build/tests/everyday
rm -rf "$out" && mkdir -p "$out"
mast=${MAST:-$PWD/build/mast.framework/Helpers/mast}
export MAST_TRANSLATIONS="$out/translations" MAST_CACHES="$out/caches" MAST_AUDIO=null MAST_LOGS=none MAST_CHOICES=none
one() {
  local bits=$1 at=$out/$1 failed=0 got gcc=x86_64-w64-mingw32-gcc
  [ "$bits" = 64 ] || gcc=i686-w64-mingw32-gcc
  export MAST_CONTAINERS="$at/containers"
  mkdir -p "$at"; cp assets/docs/*.svg "$at/"
  local all="small xml tables websocket httpapi mlang atl"
  for what in $all; do $gcc -O1 -Wall -Wno-cast-function-type "$here/$what.c" -o "$at/$what.exe" -lole32 -loleaut32 -lgdi32 -luuid -lws2_32; done
  for what in $all; do
    got=$( (cd "$at" && perl -e 'alarm 100; exec @ARGV' "$mast" run $what.exe) 2>&1 | tr -d '\r' | grep -v "isn't there yet" || true)
    if [[ $got == "$what: "*" checks, 0 failed" ]]; then echo "  $bits-bit $what: passed"; else printf '  %s-bit %s: FAILED\n%s\n' "$bits" "$what" "$got"; failed=1; fi
  done
  (cd "$at" && perl -e 'alarm 100; exec @ARGV' "$mast" run xml.exe ./*.svg > nodes 2>errors) || true
  if got=$(cd "$at" && python3 "$here/nodes.py" nodes ./*.svg 2>/dev/null); then echo "  $bits-bit files as Expat reads them: passed"; else printf '  %s-bit files: FAILED\n%s\n' "$bits" "$got"; failed=1; fi
  return $failed
}
one 64 > "$out/64.log" 2>&1 & first=$!
one 32 > "$out/32.log" 2>&1 & second=$!
answer=0
wait $first || answer=1
wait $second || answer=1
cat "$out/64.log" "$out/32.log"
[ $answer = 0 ] && echo "everyday DLLs: all passed" || echo "everyday DLLs: FAILED"
exit $answer
