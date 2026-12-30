#!/usr/bin/env bash
# Copyright 2026 MetalSharp
# SPDX-License-Identifier: AGPL-3.0-only
#
# Build the pinned Schannel dependencies with Apple's SDK. Run
# third_party/fetch.sh gmp nettle libtasn1 gnutls first.
# Usage: bash ios/tls/build.sh OUTPUT [iphoneos|iphonesimulator]
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
sdk_name=${2:-iphoneos}
case "$sdk_name" in
  iphoneos) target=arm64-apple-ios17.4 ;;
  iphonesimulator) target=arm64-apple-ios17.4-simulator ;;
  *) echo "Unsupported SDK: $sdk_name" >&2; exit 2 ;;
esac

mkdir -p "${1:?output directory required}"
out=$(cd "$1" && pwd)
prefix=$out/prefix
sdk=$(xcrun --sdk "$sdk_name" --show-sdk-path)
mac_sdk=$(xcrun --sdk macosx --show-sdk-path)
src=$root/src
build=$("$src/gmp/config.guess")
printf '#!/usr/bin/env bash\nexec xcrun --sdk %q clang -target %q -isysroot %q "$@"\n' \
  "$sdk_name" "$target" "$sdk" > "$out/cc"
printf '#!/usr/bin/env bash\nexec xcrun --sdk macosx clang -isysroot %q "$@"\n' "$mac_sdk" > "$out/cc-for-build"
chmod +x "$out/cc" "$out/cc-for-build"
export CC="$out/cc" CC_FOR_BUILD="$out/cc-for-build"
export CPPFLAGS="-I$prefix/include" LDFLAGS="-L$prefix/lib -Wl,-headerpad_max_install_names"
export PKG_CONFIG_LIBDIR="$prefix/lib/pkgconfig" PKG_CONFIG_PATH= CFLAGS="-O2"
# Libtool selects a Darwin linker mode using this variable. The wrappers
# still select the actual iOS deployment target and the SDK for each compiler.
export MACOSX_DEPLOYMENT_TARGET=11.0

build_library() (
  local name=$1
  shift
  mkdir -p "$out/build/$name"
  cd "$out/build/$name"
  "$src/$name/configure" --build="$build" --host=aarch64-apple-darwin --prefix="$prefix" --disable-static --enable-shared "$@"
  make -j "${JOBS:-4}"
  make install
)
build_library gmp --with-pic CFLAGS="-O2 -std=gnu17"
build_library nettle --disable-documentation --disable-openssl
build_library libtasn1 --disable-doc
build_library gnutls --disable-doc --disable-tools --disable-tests --disable-cxx --disable-nls --disable-libdane --disable-full-test-suite \
  --with-included-unistring --without-p11-kit --without-idn --without-tpm --without-tpm2 --without-zlib --without-brotli --without-zstd

mkdir -p "$out/Frameworks" "$out/licences"
ln -sfn "$prefix/include" "$out/include"
for file in "$prefix"/lib/*.dylib; do
  [ ! -L "$file" ] || continue
  id=$(xcrun otool -D "$file" | sed -n '2p')
  name=${id##*/}
  [ -n "$name" ] || { echo "Missing install name in $file" >&2; exit 1; }
  image=$out/Frameworks/$name
  cp "$file" "$image"
  xcrun install_name_tool -id "@rpath/$name" "$image"
  while IFS= read -r dependency; do
    [ "$dependency" != "$id" ] || continue
    xcrun install_name_tool -change "$dependency" "@loader_path/${dependency##*/}" "$image"
  done < <(xcrun otool -L "$file" | sed -n '2,$s/^[[:blank:]]*\(.*\) (compatibility version.*$/\1/p' | grep -F "$prefix/lib/" || true)
  codesign --force --sign - "$image"
done
for name in gmp nettle libtasn1 gnutls; do
  cp -R "$root/third_party/licenses/$name" "$out/licences/"
done
test -f "$out/Frameworks/libgnutls.30.dylib"
