# armGT Android Port — Dependency and Platform Matrix

**Revision audited:** `13078f816d43536bcf47b368d5a8ae2375ea87a1`  
**Target:** Android API 33+, arm64-v8a, NDK/Clang, C++20 baseline

Legend:
- **Reuse** — portable in principle; still requires target build/tests.
- **Adapt** — retain behavior, replace or isolate host API.
- **Rewrite** — implementation is fundamentally platform-specific.
- **Unknown** — needs deeper file-level trace before approval.

| Component | Current source | Current platform/API assumptions | Android action | Priority |
|---|---|---|---|---|
| Shared protocol | `protocol/include/armgt/*` | C++20, atomics, POSIX fd helpers | Reuse after ABI, alignment, fd and memory-order tests | P0 |
| Shared-memory ring | `protocol/include/armgt/shm_ring.hpp` | Shared mapped memory, atomics | Adapt transport ownership and app-private paths | P0 |
| Client | `client/src/client.cpp` | Native process/session and shared memory | Adapt process/session launch and descriptor passing | P0 |
| Guest memory map | `daemon/src/guest_memory_map.cpp` | POSIX mmap/mprotect, file-backed regions | Adapt VM policy, address reservation and Android page sizes | P0 |
| Renderer bridge | `daemon/src/renderer_bridge.cpp` | POSIX shm/file/mmap, renderer target interface | Reuse command semantics; add Android target and lifecycle | P0 |
| Video-out protocol | `protocol/`, `daemon/` | Renderer-specific buffer/flip lifecycle | Adapt to Android swapchain and surface lifecycle | P0 |
| Vulkan context | `daemon/src/vulkan_context.cpp` | Vulkan loader/device initialization; optional legacy path | Reference only; extend/replace for Android surface/swapchain | P0 |
| CPU AOT ABI | `cpu-arm64/aot_runtime_api.hpp` | Explicit guest Mach-O and `libarmgt_runtime.dylib` ABI | Rewrite output/runtime ABI for Android ELF | P0 |
| CPU direct memory | `cpu-arm64/native_direct_memory.cpp` | Mach VM APIs, macOS VM tags/guard behavior | Rewrite memory backend using Android NDK/Linux primitives | P0 |
| CPU AOT toolchain | `cpu-arm64/CMakeLists.txt`, `stage_aot.py` | LLVM/Rellume; Apple Silicon build instructions | Adapt toolchain, generated ELF, relocations and target triple | P0 |
| Metal renderer | `metal-backend/` | Objective-C++, Metal, MetalFX, Apple frameworks | Rewrite GPU backend using Vulkan; preserve tested semantics | P0 |
| shadGT recompiler | `shadgt-arm64/` | External source checkout; C++23; Apple integration | Isolate GCN→IR→SPIR-V core; audit transitive deps and C++23 | P1 |
| shadGT renderer | `shadgt-arm64/CMakeLists.txt` | SDL3 Metal, Apple frameworks and renderer sources | Do not compile as-is; separate renderer-independent recompiler | P0 |
| macOS launcher | `macos/Launcher.swift` | SwiftUI/AppKit, Launch Services, macOS app bundle | Rewrite Android UI/lifecycle; use behavior as reference | P1 |
| Python launcher | `scripts/launch_gt7_armgt.py` | macOS paths, process inspection, Wine/NotProton | Rewrite platform orchestration; selectively reuse algorithms | P1 |
| Input | `metal-backend/src/metal_host_pad.mm`, CPU services | Apple GameController/CoreHaptics and host keyboard | Implement Android controller/touch/keyboard adapter | P1 |
| Audio | `cpu-arm64/aot_audio_pacing.hpp`, runtime services | Existing host audio assumptions need trace | Implement Android audio backend and latency tests | P1 |
| Shader/pipeline cache | `metal-backend/src/*cache*` and pipeline sources | Metal libraries, MSL, Apple cache identity | Port cache formats where neutral; reimplement Metal pipeline objects | P1 |
| Tests | `tests/*` | Mixed host, Apple and renderer tests | Reuse portable tests; split Apple-only and add Android device tests | P0 |
| Android JNI | `android/src/main/cpp/native_bridge.cpp` | JNI, Android log, headless RendererBridge | Keep as bootstrap; harden lifecycle/error handling | P0 |
| Android Java wrapper | `android/src/main/java/org/armgt/android/NativeBridge.java` | JNI wrapper only | Integrate into Gradle app after lifecycle design | P1 |
| Android CMake | `android/CMakeLists.txt` | NDK, arm64-v8a, API 33, C++20 | Validate and evolve as native subproject | P0 |
| Gradle/app packaging | Not present | None | Add in Milestone A4, not before architecture contract | P1 |

## Confirmed source-level evidence

### Root build
- Root CMake requires C++20.
- `daemon/` is added for Apple or UNIX.
- `metal-backend/` is added only on Apple.
- `shadgt-arm64/` is added only on Apple when the external checkout exists.
- The shadGT renderer build path enables Objective-C and Objective-C++.

### CPU runtime
- `cpu-arm64/README.md` describes a thin arm64 Mach-O executable and `libarmgt_runtime.dylib`.
- `cpu-arm64/aot_runtime_api.hpp` documents the ABI boundary as a guest Mach-O executable plus runtime dylib.
- `cpu-arm64/native_direct_memory.cpp` includes Mach headers and calls Mach VM APIs.

### Renderer
- `metal-backend/CMakeLists.txt` builds `.mm` sources and links Metal/MetalFX/Cocoa/QuartzCore and other Apple frameworks.
- `daemon/include/armgt/renderer_bridge.hpp` defines `IRendererTarget`, but does not provide an Android implementation.
- `daemon/src/vulkan_context.cpp` is a legacy optional Vulkan context, not a complete Android renderer.

### Android bootstrap
- `android/CMakeLists.txt` builds a shared library from JNI plus three daemon core sources.
- `native_bridge.cpp` sets `config.backend = "headless"`.
- Java wrapper only exposes native create/start/stop/running/destroy.
- No Gradle files, AndroidManifest, Activity, Vulkan surface or swapchain are present under `android/` at the audited revision.

## Questions that remain open

1. Exact Android compatibility of every POSIX operation in `daemon/` and `client/`.
2. Android virtual-address reservation strategy for guest regions and alias mappings.
3. Whether the current AOT generated objects can be emitted as Android ELF with compatible relocations and unwind data.
4. Android signal/fault handling and guest thread/TLS semantics.
5. Which portions of shadGT recompiler compile under Android NDK and whether C++23 is mandatory.
6. Exact GPU feature requirements for GT7's PM4, shader, texture, tessellation and compute paths.
7. Required audio, controller and video-out service coverage for the supported GT7 build.
8. Whether the Android application can safely host the native session in-process or needs a foreground service/process boundary.

## Validation policy

No component may be marked **Reuse** as complete until it builds under the Android NDK and its behavior has Android-specific tests. This matrix records likely disposition, not completed port status.
