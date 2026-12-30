# Mast iOS development preview

**0.1.0-ios-beta.1** — development sources on the `main` branch of [akedidi/mast-ios](https://github.com/akedidi/mast-ios), a fork of [metalsharp/mast](https://github.com/metalsharp/mast). Pins: [sources.json](sources.json). Results and limits: [VALIDATION.md](VALIDATION.md).

The quick Rust-generated core is for local experiments only. A distributable runtime requires a Rattle build, full validation and the applicable licences. No IPA, signing identity, provisioning profile, SDK, game or private device report is distributed here.

## Requirements

Apple silicon Mac, full Xcode with the iOS SDK and Metal tools, Rust with `aarch64-apple-ios`, LLVM 23 tools (`clang`, `clang++`, `lld`, `llvm-ar`, `llvm-nm`, `llvm-objcopy`, `llvm-ranlib`), Python 3.9+, CMake/Ninja. Validation used Xcode/iOS 27.3; the deployment target is 17.4. Device GPU and memory requirements depend on the program.

Use a checkout path **without spaces**: some upstream Ninja/shell rules assume this. Use your own Apple team and bundle identifier.

## Prepare and build

Run these commands from `ios/dev`, after cloning with `--recurse-submodules`:

```sh
rustup target add aarch64-apple-ios
python3 scripts/prepare_dev.py --download --mullion
python3 ../tools/resources.py --download
python3 scripts/build_ios.py --parts readers host resources copies --llvm /path/to/llvm/bin
python3 scripts/build_ios.py --skip-core --parts input audio net ddraw drawing gdiplus services --llvm /path/to/llvm/bin
```

Preparation verifies the official Mast 1.0.3 developer archive checksum, copies only its instruction/data tables, fetches pinned Mullion through Mast's engine bundle and applies the separate iOS patch. An existing archive can be supplied with `--archive /path/to/Mast-1.0.3-dev-arm64.tar.gz` instead of `--download`.

For Direct3D, extract the LLVM 23.1.6 source archive named in `sources.json` into `dependencies/llvm-project-23.1.6.src` and obtain Apple's [metal-cpp headers](https://developer.apple.com/metal/cpp/). The graphics build compiles LLVM and libc++ for iOS and takes substantial time/storage:

```sh
python3 scripts/build_graphics.py --llvm /path/to/llvm/bin --metal-cpp /path/to/metal-cpp --cmake-bin /path/to/cmake-and-ninja/bin
python3 -m venv .build-tools
.build-tools/bin/python -m pip install meson==1.11.2 ninja==1.13.2 pkgconf==2.4.3.post2
python3 scripts/build_media.py --llvm /path/to/llvm/bin
python3 scripts/build_ios.py --skip-core --parts app --llvm /path/to/llvm/bin
```

To add the Vulkan bridge, follow [the iOS graphics instructions](../GRAPHICS.md) before assembling the app.

Schannel uses the same GnuTLS provider as Mast on macOS. Build its pinned
libraries with the iOS SDK, then rebuild the host and its copies with
`GNUTLS_BUILT` pointing to that output.

```sh
(
  cd ../..
  bash third_party/fetch.sh gmp nettle libtasn1 gnutls
  bash ios/tls/build.sh build/ios-gnutls iphoneos
)
GNUTLS_BUILT="$(cd ../../build/ios-gnutls && pwd)" \
  python3 scripts/build_ios.py --skip-core --parts host copies app --llvm /path/to/llvm/bin
```

The media bridge is needed by Control. The app is assembled in the repository's `build/ios/Payload/Mast.app`. Complete the needed bridges before launching it.

## Local framework

After building the app, run `python3 scripts/package_framework.py` from this
directory. It produces the arm64 iOS XCFramework, the matching bridge and
Windows support resources, a development IPA and a guide under `artifacts/`.
The SDK build links the native UIKit services through the public
`NativeServices.h` header. These are local development outputs.

## Optional FSR4 resources

The source tree includes the native API provider and the modified WinMac preparation scripts, with their notices under `ports/`. Models and prebuilt runtimes are not included. Obtain a compatible prepared runtime separately and retain its upstream licences:

```sh
python3 scripts/build_fsr4_ios.py --runtime /path/to/prepared/fsr4-runtime --stage-resources
python3 scripts/build_graphics.py --llvm /path/to/llvm/bin --metal-cpp /path/to/metal-cpp --cmake-bin /path/to/cmake-and-ninja/bin --link-only
```

FSR4 requires iOS 26+, Apple9+ and compatible temporal game inputs. MetalFX generation requires the iOS 27+ path. The exact runtime preparation and a full clean build of this advanced path still need independent verification. The app can use other profiles when these optional resources are absent.

## Sign with your own account

Connect/unlock your development iPhone, enable Developer Mode, configure your account in Xcode, and obtain the explicit device identifier with `xcrun devicectl list devices`:

```sh
python3 scripts/sign_ios.py --device YOUR_DEVICE_ID --team YOUR_TEAM_ID --bundle io.github.yourname.mastios --increased-memory-limit
xcrun devicectl device install app --device YOUR_DEVICE_ID ../../build/ios/Payload/Mast.app
```

The script verifies that the provisioning profile actually grants Memory+. Availability for another account/device is not promised. Extended Virtual Addressing is separate. JIT needs the documented Mast debugger assistance after a full app restart; `scripts/lldb_jit.py` implements that protocol for local testing.

Install over the same bundle identifier to preserve its container. **Do not uninstall an app whose documents or game files you want to keep.** A different bundle identifier creates a separate container.

## Enable JIT with the Mac debugger

Keep the iPhone connected, unlocked and in Developer Mode. Use the same device and bundle identifiers used for installation. From `ios/dev`, launch Mast suspended so the debugger can attach:

```sh
xcrun devicectl device process launch --device YOUR_DEVICE_ID --start-stopped --json-output /tmp/mast-ios-launch.json io.github.yourname.mastios
```

Read `result.process.processIdentifier` in `/tmp/mast-ios-launch.json`; this is `YOUR_PROCESS_ID` below. Start LLDB with the executable you just built:

```sh
xcrun lldb --no-lldbinit ../../build/ios/Payload/Mast.app/Mast
```

At the LLDB prompt, substitute your device identifier, process ID and the absolute path to this checkout:

```text
device select YOUR_DEVICE_ID
device process attach -p YOUR_PROCESS_ID
command script import /absolute/path/to/mast-ios/ios/dev/scripts/lldb_jit.py
mast-enable-jit
```

The helper continues the process, handles Mast’s documented debugger requests and detaches after the memory request. If the library opens before a request occurs, select and launch your program on the phone while the helper waits. Keep the debugger running until it reports `debugger detached after memory request`. An unexpected breakpoint or exception is an error, not proof that JIT is enabled. A full app restart requires this procedure again.

This Mac-assisted workflow is the documented development route. No standalone, Mac-free JIT installation method has been validated for this fork. For automated validation programs, the test launcher below performs the launch/attach sequence with `--jit`.

## Tests

```sh
python3 scripts/check_launcher_catalog.py
python3 scripts/test_ios_file_changes.py
python3 scripts/test_framegen_pacing.py
python3 scripts/check_localization.py
python3 scripts/test_adaptive_ui.py
xcrun clang -Wall -Wextra -Werror -I ../app ../app/FrontendPad.c tests/ios_frontend_pad.c -o /tmp/mast-pad-checks
/tmp/mast-pad-checks
```

Pour reproduire les sept phases Windows sur un simulateur iOS démarré,
indiquer les archives de son moteur arm64 et leurs ressources assemblées.

```sh
python3 scripts/test_windows_ios_services.py --simulator SIMULATOR_UUID \
  --llvm /path/to/llvm-mingw/bin --build-dir /path/to/simulator-build \
  --resources /path/to/MastResources --with-network --with-folders
```

Les tests des redistribuables emploient des exécutables Windows x64 de test.
L’option `--signed-installer /path/to/vc_redist.x64.exe` ajoute la vérification
du téléchargement signé avec une copie officielle de l’installateur Microsoft.

```sh
python3 scripts/test_ios_addons.py --simulator SIMULATOR_UUID \
  --llvm /path/to/llvm-mingw/bin --build-dir /path/to/simulator-build \
  --resources /path/to/MastResources
```

The UI script uses a dedicated `Mast — UI adaptative` simulator and a simulated Windows backend. It renders 72 layouts and runs artwork/touch-control checks, not Windows-runtime or FPS tests. This initial script requires the iPhone-17e simulator type and iOS-27.3 runtime. It leaves its dedicated simulator booted for inspection.

Physical tests select **no phone by default**. Use a separate LLVM-MinGW compiler to build the Windows validation programs, copy their output to the app's `Documents/Programs`, then explicitly choose the device and installed bundle:

```sh
export MAST_IOS_DEVICE=YOUR_DEVICE_ID
export MAST_IOS_BUNDLE=io.github.yourname.mastios
python3 scripts/build_tests.py --llvm /path/to/llvm-mingw/bin
python3 scripts/test_duo.py smoke --jit --repeat 3
```

The optional Control test requires your own game under `Documents/Programs/CONTROLResonant` and `--observe`; no game is downloaded. The library audit additionally needs a matching macOS reference framework under `../../build/mast.framework`.

## Integration and licences

`scripts/package_framework.py` generates local framework/support files under `artifacts/`; this does not make the quick core distributable. Include the `ios/app/Localizations/{fr,es,en}.lproj` folders when reusing the reference SwiftUI interface. Local signing outputs, reports, downloads and dependencies are ignored by Git.

Mast adaptations/helpers follow [AGPL-3.0-only](../../LICENSE). Mullion remains separate under its own LGPL-2.1 licence and notices; this tree contains a patch and [licence text](patches/Mullion-LICENSE.txt), not a relicensed source copy. Its repository/base are pinned in `sources.json`. Apple SDK/metal-cpp, LLVM, FFmpeg, dav1d and other components retain their licences. Preserve all applicable notices. Read Mast's [clean-room rules](../../CLEANROOM.md) and [third-party licensing](../../third_party_licensing.md).
