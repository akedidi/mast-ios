#!/usr/bin/env bash
# Copyright 2026 MetalSharp
# SPDX-License-Identifier: AGPL-3.0-only
#
# ffmpeg.sh DAV1D FFMPEG OUT: dav1d and FFmpeg as static libraries for iOS into OUT. The first two are the folders
# of the sources that third_party/sources.txt names. The Apple SDK build enables VideoToolbox for H.264 and HEVC.
# LLVM and DARWIN are as for ios/build.sh, and there are meson, ninja, make and pkg-config.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
dav1d=$(cd "$1" && pwd) ffmpeg=$(cd "$2" && pwd)
mkdir -p "$3"
out=$(cd "$3" && pwd)
: "${LLVM:=/usr/lib/llvm-18/bin}" "${DARWIN:?}" "${JOBS:=$(getconf _NPROCESSORS_ONLN)}"
# What the configure scripts link their questions with: Apple's names, as they are on the Mac.
sdk=$out/sdk
host_cc=$LLVM/clang
host_flags=()
hardware=()
if [ -n "${IOS_SDK:-}" ]; then
  hardware=(--enable-videotoolbox --enable-hwaccel=h264_videotoolbox,hevc_videotoolbox)
  mac_sdk=$(xcrun --sdk macosx --show-sdk-path)
  host_flags=(--host-cflags="-isysroot $mac_sdk" --host-ldflags="-isysroot $mac_sdk")
  host_cc=$(xcrun --find clang)
  target=arm64-apple-ios17.4
  case "$IOS_SDK" in */iPhoneSimulator*.sdk) target+=-simulator;; esac
  printf '#!/usr/bin/env bash\nexec "%s" -target "%s" -mcpu=apple-a12 -isysroot "%s" "$@"\n' \
    "$host_cc" "$target" "$IOS_SDK" > "$out/cc"
else
mkdir -p "$sdk/usr/lib"
ln -sfn "$DARWIN/any-darwin-any" "$sdk/usr/include"
{ printf -- "--- !tapi-tbd\ntbd-version: 4\ntargets: [ arm64-ios ]\ninstall-name: '/usr/lib/libSystem.B.dylib'\nexports:\n  - targets: [ arm64-ios ]\n"
  printf "    symbols: [ %s ]\n...\n" "$(tr -s " ,[]'" '\n' < "$DARWIN/libSystem.tbd" | grep -E '^(_|dyld_stub)' | sort -u | sed "s/.*/'&'/" | paste -sd, -)"; } > "$sdk/usr/lib/libSystem.tbd"
for part in m pthread; do ln -sf libSystem.tbd "$sdk/usr/lib/lib$part.tbd"; done
printf '#!/usr/bin/env bash\nexec "%s/clang" -target arm64-apple-ios17.4 -mcpu=apple-a12 -isysroot "%s" --start-no-unused-arguments -mlinker-version=907 -fuse-ld=lld --end-no-unused-arguments "$@" -idirafter "%s" -idirafter "%s" -idirafter "%s"\n' \
  "$LLVM" "$sdk" "$here/include" "$here/../audio/include" "$here/../include" > "$out/cc"
fi
chmod +x "$out/cc"

printf "[binaries]\nc = '%s'\nar = '%s'\nstrip = 'true'\nnm = '%s'\n[host_machine]\nsystem = 'darwin'\ncpu_family = 'aarch64'\ncpu = 'arm64'\nendian = 'little'\n" \
  "$out/cc" "$LLVM/llvm-ar" "$LLVM/llvm-nm" > "$out/cross.ini"
rm -rf "$out/dav1d" "$out/ffmpeg"
meson setup "$out/dav1d" "$dav1d" --cross-file "$out/cross.ini" --default-library static --buildtype release -Denable_tools=false -Denable_tests=false \
  --prefix "$out" --libdir lib
ninja -C "$out/dav1d" -j "$JOBS" install

mkdir -p "$out/ffmpeg"
cd "$out/ffmpeg"
video=h264,hevc,vp8,vp9,av1,libdav1d,theora,mpeg1video,mpeg2video,mpeg4,mjpeg,bink,smacker
audio=aac_at,vorbis,opus,flac,mp1float,mp2float,mp3float,'pcm_*','adpcm_*',binkaudio_dct,binkaudio_rdft,smackaud
export PKG_CONFIG_LIBDIR=$out/lib/pkgconfig
"$ffmpeg/configure" --prefix="$out" --enable-cross-compile --target-os=darwin --arch=aarch64 --cc="$out/cc" --host-cc="$host_cc" --ar="$LLVM/llvm-ar" \
  --ranlib="$LLVM/llvm-ranlib" --nm="$LLVM/llvm-nm" --strip=true --extra-ldflags='-undefined dynamic_lookup' --enable-static --disable-shared --enable-pic \
  --disable-everything --disable-autodetect --disable-iconv --disable-programs --disable-doc --disable-debug --disable-network \
  --disable-avdevice --enable-pthreads --enable-audiotoolbox --enable-libdav1d \
  "${host_flags[@]}" \
  "${hardware[@]}" \
  --disable-arm-crc --disable-eor3 --pkg-config=pkg-config --pkg-config-flags=--static \
  --enable-decoder="$video,$audio" --disable-decoder='pcm_alaw_at,pcm_mulaw_at,adpcm_ima_qt_at' \
  --enable-demuxer=mov,matroska,avi,ogg,wav,mp3,aac,flac,mpegps,mpegts,mpegvideo,bink,binka,smacker,ivf \
  --enable-parser=aac,aac_latm,av1,flac,h264,hevc,mjpeg,mpeg4video,mpegaudio,mpegvideo,opus,vorbis,vp3,vp8,vp9 \
  --enable-bsf=null,extract_extradata,h264_mp4toannexb,hevc_mp4toannexb,aac_adtstoasc,mpeg4_unpack_bframes,vp9_superframe,vp9_superframe_split,av1_frame_merge,av1_frame_split \
  --enable-encoder=pcm_s16le,wrapped_avframe --enable-muxer=wav,null --enable-protocol=file \
  --enable-filter=yadif,aresample,scale,null,anull,format,aformat
make -j "$JOBS" install
mkdir -p "$out/licences"
cp "$dav1d/COPYING" "$out/licences/dav1d.txt"
cp "$ffmpeg/COPYING.LGPLv2.1" "$out/licences/ffmpeg.txt"
