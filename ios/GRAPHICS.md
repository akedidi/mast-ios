# External graphics bridges on iOS

This work does not complete graphics parity. Building an engine and exposing
its MBI table are separate from running an unmodified Windows application.

| Bridge | Current implementation and checks |
| --- | --- |
| Vulkan | Device and simulator MBI libraries build. A native simulator consumer creates a render pass and reads back 256 green pixels. Optional staging is connected to `ios/build.sh vulkan` and the app packaging path. Win32 surfaces, shader workloads and translated Windows execution still need validation. |
| OpenCL | Device and simulator runtime/MBI libraries build. The simulator exposes a platform and correctly returns no compatible device. Kernel compilation needs a matching iOS `MetalCLCompiler.framework`; a runtime-only build is rejected by the staging command. |
| Direct3D 3–9 | The optional DXVK/D7VK bridge stages alongside MetalVulkan and Mast DirectDraw. An interpreted x64 Windows fixture exercises the DirectDraw proxy, confirms that a second guest cannot claim Vulkan, and checks the clean failure of Direct3D 8 on the simulator GPU. Rendering needs a device with `imageCubeArray`. |
| OpenGL/GLU | WineMetalGL builds for arm64 iOS with Mast's Windows OpenGL, WGL and GLU interfaces. An interpreted x64 Windows program creates a WGL pbuffer, reads a green pixel and checks GLU projection on the simulator. Window presentation and iPhone rendering still need validation. |

## Builds

Run these from Mast's root. Put CMake, Ninja and Python in PATH, or supply the
builder's `--cmake` and `--ninja` options. No downloads happen in the builder.
Fetch the engine with `bash tools/engines.sh fetch metalvulkan`, then apply the
iOS patch with `git -C src/metalvulkan apply ../../ios/dev/patches/metalvulkan-ios-mbi.patch`.
Prepare its pinned MoltenVK sources with `bash scripts/fetch-sources.sh moltenvk`
from `src/metalvulkan`. For OpenCL, fetch `metalcl` the same way and apply
`ios/dev/patches/metalcl-ios-mbi.patch` in that engine's checkout.

```sh
python3 ios/tools/external-graphics.py vulkan
python3 ios/tools/external-graphics.py vulkan --simulator
python3 ios/tools/external-graphics.py vulkan --stage build/ios
```

`ios/build.sh vulkan` runs the last command with the usual build output. Then
`ios/build.sh app` packages that output. Staging supplies the Windows DLL
descriptor, native bridge and notices; it does not install or launch anything.
Only arm64 device binaries are accepted for staging. The builder validates
the Mach-O platform and MBI/lifecycle exports.

OpenCL's compiler must come from the matching MetalCL sources and target the
same SDK. See [MetalCL's iOS compiler build](../src/metalcl/docs/ios.md).
For the LLVM 23.1.7 toolchain, set `IPHONEOS_DEPLOYMENT_TARGET=17.4` for both
MetalCL build scripts. `build-toolchain-ios.sh` requires host `llvm-tblgen`
and `clang-tblgen` from the same LLVM sources in
`<work>/build/llvm-arm64/bin`. CMake can build just those two targets with
`LLVM_ENABLE_PROJECTS=clang`; the macOS toolchain release supplies the host
Clang and LLVM tools for building the kernel library.

```sh
python3 ios/tools/external-graphics.py opencl --runtime-only
python3 ios/tools/external-graphics.py opencl --simulator --runtime-only
python3 ios/tools/external-graphics.py opencl \
  --compiler-framework /path/to/MetalCLCompiler.framework --stage build/ios
```

The diagnostic runtime-only build cannot be staged. The staging tool verifies
the compiler's arm64 iOS platform and its `mcl_compiler_create` export. App
packaging keeps the framework directory intact, and the signing tool signs it
along with the bridge dylib. Run MetalCL's `mast-tests/opencl.exe` on a physical
device to verify kernel compilation and execution. The simulator can only
exercise platform enumeration.

For OpenGL, fetch the WineMetalGL base commit in `src/engines.lock`, import its
`src/engines/winemetalgl.bundle`, and apply
`ios/dev/patches/winemetalgl-ios-mbi.patch` on the bundle's Mast commit inside
`src/winemetalgl`. Then build or stage it as follows.

```sh
python3 ios/tools/external-graphics.py opengl --simulator
python3 ios/tools/external-graphics.py opengl --stage build/ios
```

The source is built with the iOS SDK. The bridge uses Mast's engine lifetime
hooks and keeps one copy per app launch. MSL 3.2 shaders require iOS 18.

The legacy target also needs Meson and a native glslang executable:

```sh
python3 ios/tools/external-graphics.py legacy --glslang /path/to/glslang
python3 ios/tools/external-graphics.py legacy --simulator --glslang /path/to/glslang
python3 ios/tools/external-graphics.py legacy --glslang /path/to/glslang --stage build/ios
```

The legacy build prepares the pinned DXVK dependencies and applies the
MetalVulkan DXBC patch. It uses Direct3D 9 as the backend of Direct3D 3–8.
Stage MetalVulkan and build Mast's DirectDraw bridge first. The app can
select DXVK/D7VK in a program's launch settings. Default priority keeps
Mullion for Direct3D 9 and Mast's own DirectDraw for 2D applications.

## Process ownership and acceptance limits

Each staged Vulkan or OpenCL bridge has one copy. `ios/ends.c` supplies the
lifecycle hooks. Until its resources can be fully released, the bridge returns
zero from `mast_engine_end`. Once that copy is spent, reopen Mast before using
that bridge again. Additional copies require isolation of Objective-C classes
and global state.

DXVK requests MetalVulkan and DirectDraw through the host during attachment.
This gives it the same provider instances as Windows imports in that guest.
DXVK and MetalVulkan each have one copy per app launch. Reopen Mast after a
guest has used either provider.

The iOS build disables MoltenVK's private Metal API and does not call the
macOS-only shader-cache relocation function. The simulator uses the same weak
MetalFX declarations as the engine's existing iOS build script: no MetalFX
implementation is supplied, and feature checks must report it unavailable.

The native tests are in the outer workspace's `tests/ios_engine_bridge.mm` and
`tests/ios_legacy_bridge.cpp`. They do not test translated guest pointers,
Win32 window presentation, controller input, games, or the 32-bit port.
