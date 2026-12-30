#!/usr/bin/env bash
# Copyright 2026 MetalSharp
# SPDX-License-Identifier: AGPL-3.0-only
#
# tests/framework/folders.sh: game folders that a person added, see host/folders.c: programs with names of their own share the folder's
# container, wherever they are opened from. run.sh starts it. MAST_FRAMEWORK names another package to test.
set -euo pipefail
cd "$(dirname "$0")/../.."
here=tests/framework out=$PWD/build/tests/folders
framework=${MAST_FRAMEWORK:-$PWD/build/mast.framework} mast=${MAST_FRAMEWORK:-$PWD/build/mast.framework}/Helpers/mast
rm -rf "$out" && mkdir -p "$out/containers" "$out/home/Downloads/Game" "$out/home/Library/Application Support/Some App" "$out/games/"{"My Game/bin","My Game/tools","My Game/inner","My Game 2",other}
game="$out/games/My Game" conf=$out/folders.conf
export MAST_CONTAINERS="$out/containers" MAST_TRANSLATIONS="$out/translations" MAST_CACHES="$out/caches" MAST_AUDIO=null MAST_CHOICES=none MAST_LOGS=none
failed=0
wrong() { echo "folders: $1"; failed=1; }
program() { # NAME FILE
  printf '1 VERSIONINFO\nBEGIN\n BLOCK "StringFileInfo"\n BEGIN\n  BLOCK "040904B0"\n  BEGIN\n   VALUE "CompanyName", "Mast Tests"\n   VALUE "ProductName", "%s"\n  END\n END\n BLOCK "VarFileInfo"\n BEGIN\n  VALUE "Translation", 0x409, 1200\n END\nEND\n' "$1" > "$out/one.rc"
  x86_64-w64-mingw32-windres "$out/one.rc" -o "$out/one.o"
  x86_64-w64-mingw32-gcc -O1 -Wall "$here/folder.c" "$out/one.o" -o "$2" -ladvapi32
}
program "Folder Launcher" "$game/Launcher.exe"
program "Folder Game" "$game/bin/Game.exe"
program "Folder Settings" "$game/tools/Settings.exe"
program "Folder Inner" "$game/inner/Inner.exe"
cp "$game/tools/Settings.exe" "$out/games/My Game 2/"
echo secret > "$out/games/other/secret.txt"
ln -s ../other "$game/link"
ln -s "$game" "$out/games/short"

container() { "$mast" inspect "$1" | sed -n 's/^container *//p'; }
# What a program says to its words has to have these lines.
says() { # LINES... -- mast's arguments
  local lines=(); while [ "$1" != -- ]; do lines+=("$1"); shift; done; shift
  (cd / && "$mast" run "$@") > "$out/said.txt" 2>&1 < /dev/null || true
  tr -d '\r' < "$out/said.txt" > "$out/lines.txt"
  for l in "${lines[@]}"; do grep -qxF -- "$l" "$out/lines.txt" || { wrong "no line “${l}” from: $*"; sed 's/^/    /' "$out/lines.txt"; }; done
}
is() { [ "$2" = "$3" ] || wrong "$1: $2, not $3"; }

# Without a record each has its own, as ever.
says 'put one: yes' 'is D:\Launcher.exe' -- "$game/Launcher.exe" put one
says 'get one: no' 'is D:\Settings.exe' -- "$game/tools/Settings.exe" get one
before=$(container "$game/tools/Settings.exe")
[ "$(container "$game/Launcher.exe")" != "$before" ] || wrong "two programs had one container before the folder was added"

A=0123456789abcdef0123456789abcdef B=fedcba9876543210fedcba9876543210
printf 'folders 1\nfolder %s\ncontainer %s\nprogram Launcher.exe\nprogram bin/Game.exe\nwork tools\nargument -first\nargument two words \nfuture thing\nprogram tools/Settings.exe\nwork .\n' "$game" $A > "$conf"
says 'put two: yes' 'is D:\Launcher.exe' -- "$game/Launcher.exe" put two
is "the container's name" "$("$mast" containers | sed -n "s/^$A  //p")" "My Game"
# Another product, in another folder: the same registry, and D: is the whole folder. Its own arguments come before those that it is started with.
says 'get two: yes' 'is D:\bin\Game.exe' 'in D:\tools' 'word -first' 'word two words ' -- "$game/bin/Game.exe" get two
says 'get two: yes' 'is D:\tools\Settings.exe' 'in D:\' -- "$game/tools/Settings.exe" get two
grep -q '^word' "$out/lines.txt" && wrong "one program got another's arguments"
# What a program starts gets no more than that program says.
says 'is D:\tools\Settings.exe' 'get two: yes' -- "$game/Launcher.exe" start 'D:\tools\Settings.exe' get two
# One that isn't listed is the folder's too. By a link, and in letters of another size, a folder is what it is.
says 'get two: yes' 'is D:\inner\Inner.exe' -- "$out/games/short/inner/Inner.exe" get two
sed "s|^folder .*|folder $out/games/MY GAME|" "$conf" > "$out/other.conf"
if [ -d "$out/games/MY GAME" ]; then cp "$out/other.conf" "$conf"; is "letters of another size" "$(container "$game/bin/Game.exe")" $A; fi
sed "s|^folder .*|folder $out/games/short|" "$out/other.conf" > "$conf"
is "a folder by a link" "$(container "$game/bin/Game.exe")" $A
# A folder whose name only begins alike is another one.
[ "$(container "$out/games/My Game 2/Settings.exe")" != $A ] || wrong "My Game 2 is taken for My Game"
# A container that is named counts, and D: is still the whole folder.
says 'get two: no' 'is D:\tools\Settings.exe' -- --container "$before" "$game/tools/Settings.exe" get two

# Of folders in each other the innermost counts, wherever it stands in the file.
printf 'folder %s/inner\ncontainer %s\n' "$game" $B >> "$conf"
is "the inner folder" "$(container "$game/inner/Inner.exe")" $B
is "the outer folder" "$(container "$game/bin/Game.exe")" $A
printf 'folders 1\nfolder %s/inner\ncontainer %s\nfolder %s\ncontainer %s\n' "$game" $B "$game" $A > "$conf"
says 'get two: no' 'is D:\Inner.exe' -- "$game/inner/Inner.exe" get two
is "the outer folder, last in the file" "$(container "$game/bin/Game.exe")" $A
is "mast folders" "$("$mast" folders | head -1)" "$B  $game/inner"
# The function that a Mac app of a program asks.
cat > "$out/ask.c" <<'C'
#include <mast/mast.h>
#include <stdio.h>
int main(int c, char **v) { mast_container *it; mast_status r = mast_folder_container(v[1], &it); puts(r == MAST_OK ? mast_container_id(it) : r == MAST_NOT_FOUND ? "none" : "?"); return 0; }
C
clang -F "$(dirname "$framework")" -framework mast -Wl,-rpath,"$(dirname "$framework")" "$out/ask.c" -o "$out/ask"
is "mast_folder_container" "$("$out/ask" "$game/tools/Settings.exe")" $A
is "mast_folder_container of another" "$("$out/ask" "$out/games/My Game 2/Settings.exe")" none

# The whole folder can be read and written, in the sandbox too, and nothing beside it, also not by a link in it. tests/sandbox/files.sh asks
# macOS itself.
for box in "" --sandbox; do
  says 'read D:\Launcher.exe: yes' 'write D:\tools\new.txt: yes' 'read D:\link\secret.txt: no' 'write D:\link\new.txt: no' -- $box "$game/bin/Game.exe" read 'D:\Launcher.exe' write 'D:\tools\new.txt' read 'D:\link\secret.txt' write 'D:\link\new.txt'
done
[ ! -e "$out/games/other/new.txt" ] || wrong "it wrote beside the folder"
# With a program that needs its folder's name D: is the folder above, but not in the sandbox.
cp "$game/bin/Game.exe" "$game/MetaEditor64.exe"
printf 'folders 1\nfolder %s\ncontainer %s\nprogram bin/Game.exe\nwork tools\n' "$game" $A > "$conf"
says 'is D:\My Game\bin\Game.exe' 'in D:\My Game\tools' -- "$game/bin/Game.exe"
says 'is D:\bin\Game.exe' 'read D:\other\secret.txt: no' 'read D:\Launcher.exe: yes' -- --sandbox "$game/bin/Game.exe" read 'D:\other\secret.txt' read 'D:\Launcher.exe'
rm "$game/MetaEditor64.exe"

# Folders that hold more than a game aren't one, whatever the file says.
folder() { is "mast folders check $2" "$(HOME="$out/home" "$mast" folders check "$2" || true)" "$1"; }
for wide in / /Users /Volumes /System/Library/Fonts "$out" "$out/home" "$out/home/Downloads" "$out/home/Library" "$out/home/Library/Application Support/Some App"; do folder wide "$wide"; done
for v in /Volumes/*; do [ ! -d "$v" ] || folder wide "$v"; done
folder yes "$out/home/Downloads/Game"
folder yes "$game"
folder missing "$out/nowhere"
folder missing "$game/Launcher.exe"
folder container "$out/containers/$A"
printf 'folders 1\nfolder %s\ncontainer %s\n' "$out" $A > "$conf"
is "a program below a folder that is too wide" "$(container "$game/tools/Settings.exe")" "$before"
# Neither one with a container that isn't a program's, and then all is as it was before.
printf 'folders 1\nfolder %s\ncontainer shared\n' "$game" > "$conf"
is "a record with the container of add-ons" "$(container "$game/tools/Settings.exe")" "$before"
rm "$conf"
is "a folder that was taken out" "$(container "$game/tools/Settings.exe")" "$before"
says 'get one: yes' -- "$game/Launcher.exe" get one
[ $failed = 0 ] && echo "folders: passed" || exit 1
