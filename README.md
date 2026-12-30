# Mast iOS — developer beta 0.1.0

A community port of [Mast](https://github.com/metalsharp/mast) for **iPhone**, with an interface adapted to compact displays and the Duo. Mast runs Windows x86-64 applications and games locally on Apple silicon. This fork builds on Mast’s existing experimental iOS port; the Windows runtime and translator were developed upstream.

**Source version: `0.1.0-ios-beta.1` · Official baseline: Mast `v1.0.40` · Documented local state: build 23, December 30, 2026.** This first beta is intended for developers. Stability and compatibility are still being validated. **No GitHub release or downloadable application binary is available yet.** A release will follow once development has stabilized.

## On-device screenshots

### Mast iOS home screen

![Mast iOS library on the Duo](assets/ios/mast-home-build21.png)

The library installed on the Duo, captured with build 21: search, categories, game artwork, launch button, Display shortcut and JIT status. These screenshots come from actual tests; game artwork belongs to its respective rights holders.

### Control Resonant with performance statistics

![Control Resonant on the Duo: 32 rendered FPS and 64 displayed FPS](assets/ios/control-build23-fps.png)

An actual **build 23** capture at the checkpoint: the HUD shows **32 rendered FPS / 64 displayed FPS**, using MetalFX Temporal, AMD input and ×2 frame generation. This is an instantaneous reading, not an average or a guarantee of 64 FPS while moving. Controlled movement comparisons for build 23 remain unfinished.

## Changes from upstream Mast

The comparison uses the official **v1.0.40** baseline, commit `3d1493946f2eecf4167a71d2be81dfec0a57c155`, including its experimental iOS port. The table describes this fork’s adaptations; it does not claim to replace the upstream engines.

| Area | Official Mast baseline | Adaptations in this fork |
| --- | --- | --- |
| Platform | Primarily a macOS project, with an experimental iOS foundation | iOS arm64 host, bridge builds, development signing and validation tools |
| Library | Upstream interfaces and infrastructure | SwiftUI library for applications, games and installers; folder or `.exe` import, favorites, search and per-program profiles |
| Presentation | Upstream iOS foundation | Adaptive portrait/landscape layouts, compact/Duo displays, larger text, French/Spanish/English, Steam artwork or Windows icons |
| Controls | Mast input infrastructure | Adjustable touch sticks and buttons, instant hiding, controller mode, keyboard/trackpad and desktop gestures |
| Session | Experimental host | In-game menu, RAM/Metal/thermal statistics, separate rendered and displayed FPS, and an in-app mini-window |
| Memory | Upstream reservations and allocators | Address-space headroom for native libraries, Direct3D command arenas limited to 256 MiB each on iOS, a page-reset fix and Memory+ support |
| Graphics | Mullion and its Windows/Metal APIs | iOS adaptation and GPU lifecycle handling, MetalFX/FSR4 settings, MetalFX ×2 generation, temporal telemetry and a Control profile |
| Development | Mast tools and tests | iOS scripts, Windows validation programs, UI, localization and library checks |

Build 23 also reduces the drawing work needed for touch-stick feedback and adds a per-game option to reduce motion blur, depth of field, film grain and distortion. **No FPS improvement has yet been attributed to these changes.**

## Observed performance and limitations

On the **physical Duo**, a historical two-minute **build 21** sequence at the same checkpoint, alternating a fixed view and camera rotation, measured **30.2–32.0 real frames/s** and **60.5–64.0 displayed frames/s**. Conditions: **800 × 450** output, **400 × 225** temporal input, MetalFX Performance, ×2 generation, three presentation buffers, Handheld detail preset, SDR, no ray tracing and a hot phone. These ranges describe the averages of six twenty-second windows, not instantaneous minimums.

![Control, historical build 21 reading: 30 rendered FPS and 60 displayed FPS](assets/ios/control-build21-fps.png)

These results do not establish 60 FPS without interpolation, smooth performance in every scene or long-session stability. Performance while moving may be lower and still needs validation. Heat, cached shaders and the scene strongly affect measurements. [Protocol, selected measurements and limitations](ios/dev/VALIDATION.md).

## Graphics implementation

- Spatial/temporal **MetalFX** and **FSR 4.1.2 INT8 Lite**, with Performance/Balanced/Quality presets and per-program options.
- **Apple MetalFX ×2 frame generation**, with separate rendered and displayed frame counters. It does not double game simulation speed or input responsiveness.
- Public **DLSS/NGX → MetalFX or FSR4** compatibility: NVIDIA’s model and Multi Frame Generation do not run on iOS. The dedicated build 22 D3D12/NGX test receives 150 reconstructions and presents 144 interpolated frames; selecting DLSS in Control still produces no accepted NGX reconstruction dispatch. The automatic profile uses AMD input.
- FSR4 requires **iOS 26+**, an **Apple9+** GPU and separately prepared models/shaders; generation uses the **iOS 27+** path. Games must provide color, depth, motion vectors and jitter through a compatible temporal path. Support is not universal across games.

## Memory: inspiration from Madeira iOS

Thanks to [**Madeira**](https://github.com/willfaust/Madeira), whose public documentation on **Memory+** and large address reservations helped guide the investigation. It helped distinguish the permitted RAM budget, virtual address space and Chromium/V8 reservations.

In our tests, Apple’s `com.apple.developer.kernel.increased-memory-limit` entitlement, actually granted by Xcode and verified in the signature, increased the available budget at launch from approximately **3.5 to 8.58 GB** and enabled a Windows region of **32 GiB of virtual address space**. This does not mean 32 GiB of RAM is available. Extended virtual addressing is a separate entitlement and was not needed for this progress.

**No patches from Madeira’s Wine core were incorporated into Mast’s core.** Mast’s reservation and memory adaptations are specific to this port. Results depend on the device and signing profile; Memory+ alone does not resolve every V8 allocation request. See the [Madeira Memory+ guide](https://github.com/willfaust/Madeira/blob/bbe835dea74c158cd93e5fa5f418316b9aedee0a/docs/guides/17-memory-plus.md) and [detailed credits](ios/dev/CREDITS.md).

## Installation

**This beta is available as source code only. There is no ready-to-install IPA, TestFlight invitation or App Store build yet.** Installation currently requires building and signing the app on a Mac. A complete build from a fresh checkout still needs independent validation; the steps below describe the development workflow used for this port.

### 1. Prepare your Mac and iPhone

You need an **Apple silicon Mac**, full **Xcode** with the iOS SDK and Metal tools, Rust, Python 3.9+, LLVM 23, CMake/Ninja and an Apple account configured in Xcode. Use a physical **iOS arm64 device**, enable **Developer Mode** in Settings → Privacy & Security, connect it by USB, unlock it and trust the Mac when prompted.

The host deployment target is iOS 17.4; documented device tests used iOS 27.3. FSR4 requires iOS 26+ and an Apple9+ GPU; MetalFX frame generation uses the iOS 27+ path. Memory requirements vary by program. These tests do not establish compatibility with every iPhone.

### 2. Get the sources and build

Clone into a path **without spaces**:

```sh
git clone --branch ios --recurse-submodules https://github.com/akedidi/mast-ios.git
cd mast-ios/ios/dev
```

Follow the [developer guide: prepare and build](ios/dev/README.md#prepare-and-build) to prepare the pinned inputs and compile the core, required bridges and app. Direct3D games need the graphics bridge; Control also needs the media bridge. [Optional FSR4 resources](ios/dev/README.md#optional-fsr4-resources) must be prepared separately: models and prebuilt runtimes are not included.

### 3. Sign and install on your iPhone

After building, run the following from `ios/dev`. Find your device identifier with the first command; replace `YOUR_DEVICE_ID`, `YOUR_TEAM_ID` and the example bundle identifier with your own values:

```sh
xcrun devicectl list devices
python3 scripts/sign_ios.py --device YOUR_DEVICE_ID --team YOUR_TEAM_ID --bundle io.github.yourname.mastios --increased-memory-limit
xcrun devicectl device install app --device YOUR_DEVICE_ID ../../build/ios/Payload/Mast.app
```

Your team ID is available in your Apple developer account or Xcode’s signing configuration. The signing script checks that Apple actually granted Memory+; another account or device is not guaranteed to receive it. See [signing details](ios/dev/README.md#sign-with-your-own-account).

**When updating an existing installation, keep its original bundle identifier and install over it. Do not uninstall Mast if you want to preserve its local programs, profiles and saves.** A different bundle identifier creates a separate app container.

### 4. Enable JIT and import your programs

The documented JIT workflow uses Xcode’s debugger on the Mac and must be repeated after every full app restart. See [the JIT instructions](ios/dev/README.md#enable-jit-with-the-mac-debugger); installing or signing the app alone does not enable JIT.

In Mast, choose **Add program** and import your own complete program folder or a standalone Windows x64 `.exe` through Files. Keep supporting files next to the executable. The app’s files are available under **On My iPhone → Mast iOS**. Select the program’s executable, adjust its Display and Controls settings, then launch it. For supported temporal games, choose MetalFX or FSR4 and enable MetalFX ×2 frame generation as appropriate; graphics changes apply on the next program launch.

No game files, Apple certificates, provisioning profiles or signed IPA are supplied. Use your own copies of programs. The quick Rust core is reserved for local tests under Mast’s rules; binary distribution requires the Rattle core, its validation and the applicable licenses.

[Source versions](ios/dev/sources.json) · [Beta notes](ios/dev/CHANGELOG.md) · [Validation and limitations](ios/dev/VALIDATION.md).

## Beta limitations and next steps

Nine of the fourteen bridges counted in the macOS audit are included in the audited iOS build; this does not guarantee complete API coverage. OpenGL/GLU, Vulkan, OpenCL and Direct3D 3–8 remain absent from the iOS package. The Mono runtime and Windows SDL2/SDL3 DLLs shipped in the macOS package are not included. The mini-window stays inside Mast and does not continue above other apps.

Areas still requiring stabilization include movement and long sessions in Control, memory recovery and repeated relaunches, physical controllers/vibration/audible sound, application compatibility and deployment on other iPhones. The additional DirectDraw/drawing/GDI+/services bridges have a limited number of loadable copies; after four uses of the same bridge, reopening Mast and re-enabling JIT may be necessary. No new iPhone 14 test is claimed.

Reports should include the device/iOS version, settings, program, reproduction steps and whether FPS figures are rendered or interpolated. Remove personal information from logs before sharing them. **A release will be created once development has stabilized.**

## Credits and licenses

- **Mast / metalsharp and its contributors**: runtime, x86-64 → arm64 translation, Windows APIs, experimental iOS port and visual identity. [Preserved upstream README](README.upstream.md), [license](LICENSE), [provenance](PROVENANCE.md) and [clean-room rules](CLEANROOM.md).
- **Mullion and its contributors**: Direct3D/Metal graphics engine, kept separate under its own license; iOS patch supplied.
- **Madeira / willfaust and its contributors**: documentation that inspired the Memory+ and address-reservation investigation, with no Wine core code incorporated.
- **AMD FidelityFX**, **Apple MetalFX**, LLVM, FFmpeg, dav1d and other dependencies retain their respective rights and notices.

Contains code from WinMac by sahib453 and the WinMac contributors  
https://github.com/sahib453/WinMac

The WinMac material adapted for FSR4 preparation retains its GPL-3.0-or-later notices and credits in `ios/dev/ports/winmac/`. It was modified for iOS. Other components retain their own licenses; no blanket license change is claimed. [Credits and versions](ios/dev/CREDITS.md) · [Mast third-party licensing](third_party_licensing.md).

This community fork is not an official Mast release and is not affiliated with the game publishers or projects mentioned here.
