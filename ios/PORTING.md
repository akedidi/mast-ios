# iOS component completion

Work branch: `codex/ios-component-ports`. Use the component tests below to track
functional coverage before merging into `akedidi/mast-ios:main`.

## New verified work

The Apple-SDK build now implements `mast_own_key` using the app's iOS Keychain.
The key is device-local, is not synchronized, and never falls back to plaintext
or a new key when an existing item is malformed or inaccessible. Concurrent
creators read the winning item. `mast_keychain_quiet` keeps worker-local state;
Keychain operations never present authentication UI. The SDK-free build retains
its explicit unsupported fallback.

`ios/validation/cache-key-simulator.json` records two launches of a dedicated
simulator app against the real Security framework: repeat reads, persistence,
16 concurrent creators, malformed-item rejection and worker-local quiet state.
It records source and test hashes. Test fixtures use a separate service and
access group. No production Keychain item is changed. These tests do not prove
physical-device locked-state behavior or execution of translated Windows code.
The whole app and its seven runtime copies also build for an iPhone in a
separate output tree (`build/ios-component-completion`).

The original `host/translations.c` pack/unpack and quota manager are now
compiled for iOS as well. Only descriptor translation, the guest environment
and the app-process lifetime replace their macOS counterparts. Simulator tests
verify byte-for-byte LZFSE round trips, unchanged already-packed/empty data,
quota rejection and preservation of unrelated files.

The translated-code cache remains disabled by `MAST_TRANSLATIONS=/dev/null` in
`ios/entry.c`. Supplying its key alone is not a complete cache implementation.

## Remaining functional acceptance work

The iOS package can include Vulkan, OpenCL with its compiler, OpenGL/GLU, and
legacy DXVK/D7VK. The simulator tests cover an OpenGL pbuffer and GLU projection,
OpenCL platform enumeration, and DXVK dependency ownership under Windows.
The simulator GPU lacks features required by OpenCL and DXVK. The Apple
D3DMetal backend requires an iOS version of the Game Porting Toolkit framework.
See [external graphics](GRAPHICS.md).

Every item below needs implementation evidence and a relevant test before it
can be considered complete. Existing reports from older app builds are useful
baselines, not proof for this branch. This list groups capabilities; it is not
a count of individual Windows APIs.

- [ ] Windows x86-32 execution: guest address-space mapping, translator, narrow
  bridge pointers, thread and child-process lifecycle; actual unmodified x86
  program and installer on iOS, not merely removal of the import check.
  The separate `codex/ios-windows-x86-32` branch adds an internal, inactive
  4-GiB-aligned backing reservation and bridge alias page ownership. Native
  memory tests cover pointer conversion, alias detachment and repeated resets.
  This is groundwork: no runtime caller enables the reservation, no CPU bias is
  activated, and the launcher still rejects x86 executables. Runtime spans,
  interpreter accesses and lifecycle integration remain acceptance blockers.
- [ ] Windows ARM64 / ARM64EC: native execution, reserved-register handling,
  thunks, exceptions and lifecycle. Current stubs are not implementations.
- [ ] Graphics engine coverage: bring over the D3DMetal backend when its iOS
  dependency is available. Validate presentation and workloads on iPhone for
  the ported Windows graphics bridges.
- [ ] Certificate-store integration remains open.
  The optional GnuTLS build runs the Windows Schannel TLS 1.2/1.3 client and
  server in the simulator. The Apple SDK build shares the Authenticode signer
  with macOS. The simulator probe recognised a trusted signed PE, distinguished
  an unsigned PE and rejected a corrupt copy of the signed file.
  The Windows named-key test creates a P-256 signing key, reopens it in a new
  host, verifies the signature and rejects private export. It also checks
  container isolation and deletion. The encrypted key and its container key
  have mode 0600 in the simulator fixture.
- [ ] Network configuration: the SDK build supplies DNS facts through the iOS resolver.
  Routes, DHCP and full per-interface parity remain open. TCP and UDP owner
  tables use only guest-owned descriptors. IPv4, IPv6, TCP state and UDP were
  exercised by the original Windows fixture in the simulator.
- [ ] File notifications: bounded directory polling is present. A Windows
  program with unmodified imports receives creation and cancellation events on
  the simulator. Snapshot comparisons honor separate metadata masks. Physical
  device validation, transient events and Windows ACL changes remain open.
- [ ] Persistent translated-code cache: bring over room management, packing,
  authenticated load/save, iOS-specific cache identity and safe JIT loading;
  verify warm/cold launches, corrupt cache rejection and concurrent programs.
- [ ] Direct3D call optimizations: validate an iOS adaptation of the disabled
  `host/calls.h` path; measure correctness and performance before activation.
- [ ] Windows web views, file panels and content accessibility: real native
  adapters for the Windows content, distinct from accessible SwiftUI buttons.
- [ ] Printing through iOS-supported services: actual Windows document output,
  cancellation and main-thread presentation.
- [ ] Audio and video coverage: validate MIDI output, microphone capture and
  VideoToolbox on iPhone. On the simulator, a Windows guest plays MIDI through
  AUMIDISynth with nonzero stereo samples and completes a timed MIDI stream.
  Windows media tests write and read H.264 and HEVC MP4 using the AVFoundation
  writer.
- [ ] Bridge reuse and process cleanup: DirectDraw and GDI+ return clean
  copies for reuse. The simulator exercised repeated rendering and a copy
  retirement when a Windows guest left an object alive. Presentation on
  device and cleanup of Direct2D/DirectWrite/WIC and COM services remain open.
- [ ] Additional-component management and public framework API: the iOS
  framework now exposes the shared redistributable catalogue, dependency
  scanning, installer selection, download and installation APIs. The simulator
  verifies an unsigned x64 OpenAL fixture, failure and retry, isolation,
  signed Microsoft download, unsigned-download rejection and cancellation.
  The caller explicitly requests each download and installation.
  Installation prompts and progress in the iOS library remain to integrate.
  Actual VC++ bootstrap installers and physical-device installation remain
  unverified.
- [ ] Mono/.NET and SDL: extend simulator coverage beyond the managed generics
  and exception test and the eight SDL subsystem initializers. The input bridge
  can be reused after running the SDL test three times in one simulator host.
- [ ] Original per-game rules and optional engines: verify deferred rules and
  resource requirements before enabling them.
- [ ] Shared game folders: new imports can opt into one C: container and a
  common D: root for selected executables. The interpreted simulator test
  verified a child launch with access to both drives and the following launch
  with its normal D: root. The SDK build also reads `folders.conf` for
  framework clients. The simulator verifies shared container lookup, nested
  folders and the working directory and arguments at direct launch.
  Management of that catalogue in the iOS app remains open.
- [ ] All seven official launchers: real installer, sign-in, library discovery,
  game install/start, argument routing, isolated C: drive and save preservation.
  Simulator SwiftUI fixtures validate only the iOS interface.
- [ ] Per-program isolation/offline controls and limits of shared app processes:
  preserve isolation claims, and document unsupported macOS-specific mechanisms.
- [ ] Distribution core and framework: Rattle build and relevant complete suites
  for CPU/runtime changes, iPhone app and runtime-copy builds, then physical
  iPhone/Duo checks. A quick Rust development core is not a distribution core.
  Once the matching CPU and runtime LLVM files are generated, use
  `ios/dev/scripts/build_ios.py --rattle --llvm PATH` to build both for iOS.

Finder, Dock and the macOS menu bar need appropriate iOS equivalents where
useful; their literal presence is not an iOS acceptance criterion. A platform
restriction must stay visible, rather than being replaced by a success stub.

## Integration

Do not publish a parity claim or merge this work merely because source checks
or UI tests pass. At final integration, carry both the Mast sources and the
outer workspace's build/test tools into the fork's published layout, review the
full diff against `main`, run its tests and preserve the original copyright and
third-party notices. Never stage private logs, provisioning profiles, app data,
installer downloads, generated build trees or device tokens.
