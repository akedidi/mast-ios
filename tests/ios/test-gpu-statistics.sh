#!/bin/sh
# SPDX-License-Identifier: AGPL-3.0-only
set -eu
cd "$(dirname "$0")/../.."
out=build/dev/gpu-statistics
mkdir -p "$out"
# Compile the actual wrappers without launching the UIKit application.
python3 - "$out/commit-hooks.inc" <<'PY'
from pathlib import Path
import sys
source = Path('ios/app/main.m').read_text()
start = source.index('static void (*commit_buffer)')
end = source.index('static void *put_before', start)
Path(sys.argv[1]).write_text(source[start:end])
PY
xcrun clang -fobjc-arc -fblocks -Wall -Werror -Wno-unused-function \
  -I "$out" tests/ios/gpu_statistics.m -framework Foundation -framework Metal -framework QuartzCore \
  -o "$out/gpu-statistics"
"$out/gpu-statistics"
sdk=$(xcrun --sdk iphoneos --show-sdk-path)
for source in ios/app/Statistics.m ios/app/main.m; do
  xcrun --sdk iphoneos clang -target arm64-apple-ios17.4 -fobjc-arc -fblocks \
    -isysroot "$sdk" -Wall -Werror -DMAST_APPLE_SDK -I . -c "$source" -o "$out/$(basename "$source" .m)-ios.o"
done

xcrun clang -fobjc-arc -fblocks -Wall -Werror tests/ios/gpu_statistics_metal4.m \
  -framework Foundation -framework Metal -framework QuartzCore -o "$out/metal4-smoke"
status=0
"$out/metal4-smoke" || status=$?
[ "$status" -eq 0 ] || [ "$status" -eq 77 ]
