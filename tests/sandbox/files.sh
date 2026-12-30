#!/usr/bin/env bash
# Copyright 2026 MetalSharp
# SPDX-License-Identifier: AGPL-3.0-only
#
# tests/sandbox/files.sh: `mast run --sandbox` in both widths, see files.c, and the same without it, which shows that the test's
# questions are right. A bridge of the test's asks macOS itself, see native.m. A third time in the sandbox mast-host is a copy outside of
# the framework, as it is for a Mast in /Applications, see host/home.c, and a fourth time that copy is in a folder that the user granted.
# From such a copy a program also starts one of each kind that has a mast-host of its own, see kinds.c. MAST names another `mast`, ARM_TOOLS
# the bin folder of an llvm-mingw, for the ARM64 ones.
# `files.sh box` shows a message box and a choice of colours in the sandbox instead, which go away by themselves.
set -euo pipefail
cd "$(dirname "$0")/../.."
here=tests/sandbox out=$PWD/build/tests/sandbox-files
rm -rf "$out" && mkdir -p "$out"/{bridges/native,program,granted,secret}
export MAST_CONTAINERS="$out/containers" MAST_TRANSLATIONS="$out/translations" MAST_CACHES="$out/caches" MAST_AUDIO=null MAST_CHOICES=none MAST_LOGS=none
mast=${MAST:-$PWD/build/mast.framework/Helpers/mast}
codesign -d --extract-certificates="$out/certificate" "$(dirname "$mast")/../Libraries/libmast.dylib" 2>/dev/null || true
signer=$([ -s "$out/certificate0" ] && shasum "$out/certificate0" | cut -c1-40 || true)
clang -target "${TARGET:-arm64-apple-macos27.0}" -dynamiclib -O2 -Wall -Werror -fno-objc-arc -fvisibility=hidden -I include "$here/native.m" -framework AppKit -o "$out/bridges/native/libnative.dylib"
codesign --force --timestamp=none --sign "${signer:--}" "$out/bridges/native/libnative.dylib"
printf 'library libnative.dylib\ndll native.dll\norder 20\nnarrow native.dll\n' > "$out/bridges/native/bridge.conf"
cp LICENSE "$out/bridges/native/"
printf 'LIBRARY native.dll\nEXPORTS\nNativeRead\nNativeWrite\nNativeList\nNativeStart\nNativeSignal\nNativeMove\nNativeChange\nNativeApp\nNativeLooks\nNativeAnswer\n' > "$out/native-x86_64.def"
printf 'LIBRARY native.dll\nEXPORTS\nNativeRead@4\nNativeWrite@4\nNativeList@4\nNativeStart@4\nNativeSignal@4\nNativeMove@8\nNativeChange@8\nNativeApp@8\nNativeLooks@0\nNativeAnswer@0\n' > "$out/native-i686.def"
echo secret > "$out/secret/secret.txt"
echo granted > "$out/granted/granted.txt"
export MAST_BRIDGE_FOLDER="$out/bridges"
# Another process of this user's, which it may not touch.
sleep 300 & other=$!
trap 'kill $other 2>/dev/null || true' EXIT
failed=0
# A copy of the helpers with other things beside them. MAST_HOST_HOME says where, as in `run`.
beside() {
  (cd "$out/program" && MAST_HOST_HOME=$1 "$mast" run x86_64.exe child > /dev/null 2>&1) || true
  local copy; copy=$(ls -d "$1"/*)
  mkdir "$1/other"
  for at in "$copy/Helpers" "$copy" "$1/other"; do cp "$out/other" "$at/other"; done
}
printf 'int main(void) { return 0; }\n' | clang -target "${TARGET:-arm64-apple-macos27.0}" -x c - -o "$out/other"
for c in x86_64 i686; do
  $c-w64-mingw32-dlltool --kill-at -d "$out/native-$c.def" -l "$out/native-$c.a"
  $c-w64-mingw32-gcc -O2 -Wall -static "$here/files.c" "$out/native-$c.a" -o "$out/program/$c.exe" -lgdi32 -lcomdlg32
  # The container has its name from the first launch on.
  (cd "$out/program" && "$mast" run "$c.exe" child > /dev/null 2>&1) || true
  if [ $c = x86_64 ]; then beside "$out/apart"; beside "$out/granted/apart"; fi
  for how in open boxed apart inside; do
    [ "${1:-}" != box ] || [ $how != open ] || continue
    boxed=1 apart=0 home=
    case $how in open) boxed=0 ;; apart) apart=1 home=$out/apart ;; inside) apart=2 home=$out/granted/apart ;; esac
    id=$("$mast" inspect "$out/program/$c.exe" | sed -n 's/^ *container *//p')
    [ -s "$out/containers/$id/.mast.grants" ] || printf 'F\t%s\n' "$out/granted" > "$out/containers/$id/.mast.grants"
    (cd "$out/program" && { [ -z "$home" ] || export MAST_HOST_HOME="$home"; } && unset MAST_ALERT_LOG MAST_COLOR_ANSWER && perl -e 'alarm 90; exec { $ARGV[0] } @ARGV' "$mast" run $([ $boxed = 0 ] || echo --sandbox) --env BOXED=$boxed --env APART=$apart --env SECRET="$out/secret/secret.txt" --env GRANTED="$out/granted/granted.txt" \
      --env USERS_HOME="$HOME" --env OTHER_PROCESS=$other "$c.exe" ${1:+"$1"}) || failed=$((failed + 1))
  done
done
if [ "${1:-}" != box ]; then
  # A folder that the person added as one game, see host/folders.c: macOS lets its program read all of it, but not what lies beside it, also
  # not by a link in it, whichever folder the program starts in.
  game=$out/game id=0123456789abcdef0123456789abcdef
  mkdir -p "$game"/{bin,data}
  cp "$out/program/x86_64.exe" "$game/bin/Game.exe"
  cp "$out/granted/granted.txt" "$game/data/"
  ln -s ../secret "$game/link"
  printf 'folders 1\nfolder %s\ncontainer %s\nprogram bin/Game.exe\nwork link\n' "$game" $id > "$out/folders.conf"
  (cd / && "$mast" run "$game/bin/Game.exe" child > /dev/null 2>&1) || true
  printf 'F\t%s\n' "$out/granted" > "$out/containers/$id/.mast.grants"
  for boxed in 0 1; do
    (cd / && perl -e 'alarm 90; exec { $ARGV[0] } @ARGV' "$mast" run $([ $boxed = 0 ] || echo --sandbox) --env BOXED=$boxed --env APART=0 --env SECRET="$game/link/secret.txt" --env GRANTED="$game/data/granted.txt" \
      --env USERS_HOME="$HOME" --env OTHER_PROCESS=$other "$game/bin/Game.exe") || failed=$((failed + 1))
  done
fi
# The kinds, without the test's bridge and with it: whatever loads that has a mast-host of its own again.
if [ "${1:-}" != box ]; then
  at=$out/program/steamapps/common/kinds tools=${ARM_TOOLS:-$PWD/build/lab/arm/llvm/bin}
  mkdir -p "$at"
  x86_64-w64-mingw32-gcc -O1 -Wall "$here/kinds.c" -o "$out/program/kinds.exe"
  x86_64-w64-mingw32-gcc -O1 -Wall -mwindows "$here/kinds.c" -o "$at/game.exe"
  kinds=('D:\steamapps\common\kinds\game.exe')
  if [ "$(lipo -archs "$(dirname "$mast")/../Libraries/libmast.dylib")" = arm64 ] && [ -x "$tools/aarch64-w64-mingw32-clang" ]; then
    "$tools/aarch64-w64-mingw32-clang" -O1 -Wall "$here/kinds.c" -o "$out/program/arm.exe"
    "$tools/aarch64-w64-mingw32-clang" -O1 -Wall -mwindows "$here/kinds.c" -o "$at/arm.exe"
    kinds+=('D:\arm.exe' 'D:\steamapps\common\kinds\arm.exe')
  else echo "no ARM64 programs: this build has none, or no compiler for them"; fi
  for with in none its; do
    said=$(cd "$out/program" && { [ $with = its ] || unset MAST_BRIDGE_FOLDER; } && MAST_HOST_HOME=$out/apart perl -e 'alarm 90; exec @ARGV' "$mast" run --sandbox kinds.exe "${kinds[@]}" 2>&1) || failed=$((failed + 1))
    echo "$said"
  done
fi
[ "$failed" = 0 ] && echo "sandbox: passed" || { echo "sandbox: $failed runs failed"; exit 1; }
