#!/usr/bin/env bash
# Copyright 2026 MetalSharp
# SPDX-License-Identifier: AGPL-3.0-only
#
# llvm.sh LLVM_SOURCE OUT: LLVM's static libraries for iOS, which Mullion's converter of shaders needs, into OUT, with no SDK of Apple's.
# LLVM_SOURCE is llvm-project of the version that Mullion's README names. LLVM, SYSROOT and LIBCXX are as for ios/build.sh's mullion.
set -euo pipefail
source=$(cd "$1" && pwd)
mkdir -p "$2"
out=$(cd "$2" && pwd)
if [ -n "${IOS_SDK:-}" ]; then
  common=(-G Ninja -DCMAKE_BUILD_TYPE=Release -DLLVM_TARGETS_TO_BUILD= -DLLVM_INCLUDE_TESTS=OFF -DLLVM_INCLUDE_BENCHMARKS=OFF
          -DLLVM_INCLUDE_EXAMPLES=OFF -DLLVM_INCLUDE_DOCS=OFF -DLLVM_ENABLE_ZLIB=OFF -DLLVM_ENABLE_ZSTD=OFF
          -DLLVM_ENABLE_LIBXML2=OFF -DLLVM_ENABLE_LIBEDIT=OFF -DLLVM_ENABLE_LIBPFM=OFF -DLLVM_ENABLE_RTTI=OFF)
  cmake -S "$source/llvm" -B "$out/tools" "${common[@]}" -DCMAKE_C_COMPILER="$(xcrun -f clang)" -DCMAKE_CXX_COMPILER="$(xcrun -f clang++)" \
    -DCMAKE_OSX_SYSROOT="$(xcrun --sdk macosx --show-sdk-path)"
  ninja -C "$out/tools" -j "${JOBS:-3}" llvm-min-tblgen llvm-tblgen
  cmake -S "$source/llvm" -B "$out" "${common[@]}" -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_ARCHITECTURES=arm64 \
    -DCMAKE_OSX_DEPLOYMENT_TARGET=17.4 -DCMAKE_OSX_SYSROOT="$IOS_SDK" -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY \
    -DCMAKE_C_COMPILER="$(xcrun -f clang)" -DCMAKE_CXX_COMPILER="$(xcrun -f clang++)" \
    -DLLVM_NATIVE_TOOL_DIR="$out/tools/bin" -DLLVM_HOST_TRIPLE=arm64-apple-ios17.4 \
    -DLLVM_BUILD_TOOLS=OFF -DLLVM_BUILD_UTILS=OFF -DLLVM_ENABLE_BACKTRACES=OFF -DLLVM_ENABLE_PIC=ON
  ninja -C "$out" -j "${JOBS:-3}" LLVMPasses LLVMBitReader LLVMBitWriter LLVMIRReader LLVMLinker LLVMSymbolize
  exit
fi
: "${LLVM:=/usr/lib/llvm-18/bin}" "${SYSROOT:?}" "${LIBCXX:?}"
flags="-nostdinc++ -include $LIBCXX/libcxx/include/__config_site -isystem $LIBCXX/libcxx/include -Wno-everything"
# The tools that write some of LLVM's sources, for this system.
cmake -G Ninja -S "$source/llvm" -B "$out/tools" -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER="$LLVM/clang" -DCMAKE_CXX_COMPILER="$LLVM/clang++" \
  -DLLVM_TARGETS_TO_BUILD= -DLLVM_INCLUDE_TESTS=OFF -DLLVM_INCLUDE_BENCHMARKS=OFF
ninja -C "$out/tools" llvm-min-tblgen llvm-tblgen
# Nothing is linked for iOS, and this has CMake try its questions without.
cmake -G Ninja -S "$source/llvm" -B "$out" -DCMAKE_BUILD_TYPE=Release -DCMAKE_SYSTEM_NAME=Darwin -DCMAKE_SYSTEM_PROCESSOR=arm64 \
  -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY -DCMAKE_OSX_SYSROOT= -DCMAKE_SYSROOT="$SYSROOT" \
  -DCMAKE_C_COMPILER="$LLVM/clang" -DCMAKE_CXX_COMPILER="$LLVM/clang++" -DCMAKE_C_COMPILER_TARGET=arm64-apple-ios17.4 -DCMAKE_CXX_COMPILER_TARGET=arm64-apple-ios17.4 \
  -DCMAKE_C_FLAGS="-mcpu=apple-a12" -DCMAKE_CXX_FLAGS="-mcpu=apple-a12 $flags" \
  -DCMAKE_AR="$LLVM/llvm-ar" -DCMAKE_RANLIB="$LLVM/llvm-ranlib" -DCMAKE_LIBTOOL="$LLVM/llvm-libtool-darwin" \
  -DLLVM_NATIVE_TOOL_DIR="$out/tools/bin" \
  -DLLVM_HOST_TRIPLE=arm64-apple-ios17.4 -DLLVM_TARGETS_TO_BUILD= -DLLVM_ENABLE_ZLIB=OFF -DLLVM_ENABLE_ZSTD=OFF -DLLVM_ENABLE_LIBXML2=OFF \
  -DLLVM_ENABLE_LIBEDIT=OFF -DLLVM_ENABLE_LIBPFM=OFF -DLLVM_INCLUDE_TESTS=OFF -DLLVM_INCLUDE_BENCHMARKS=OFF -DLLVM_INCLUDE_EXAMPLES=OFF -DLLVM_INCLUDE_DOCS=OFF \
  -DLLVM_BUILD_TOOLS=OFF -DLLVM_BUILD_UTILS=OFF -DLLVM_ENABLE_BACKTRACES=OFF -DLLVM_ENABLE_PIC=ON
ninja -C "$out" LLVMPasses LLVMBitReader LLVMBitWriter LLVMIRReader LLVMLinker LLVMSymbolize
