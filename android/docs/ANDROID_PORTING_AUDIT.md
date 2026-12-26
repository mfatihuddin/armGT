# armGT Android Port — Source Code Audit

**Audit date:** 2026-12-26  
**Repository:** `mfatihuddin/armGT`  
**Audited branch:** `android/bootstrap-ci`  
**Audited revision:** `13078f816d43536bcf47b368d5a8ae2375ea87a1`  
**Target:** Android 13+ (API 33), arm64-v8a, C++20 baseline

## 1. Executive summary

The repository is an Apple-Silicon/macOS-oriented GT7 native execution and rendering project. It is not currently a portable emulator core with a thin platform-specific window layer. The Android directory is an early JNI/native command-bridge experiment, not a complete Android application or a runnable GT7 port.

The source inventory at the audited revision contains 444 tracked files:
- 148 C/C++ source files
- 169 C/C++ headers
- 50 Python files
- 10 CMakeLists.txt files
- 37 Objective-C/Objective-C++/Metal source files

Counts are extension-based and may overlap (for example, Objective-C++ files are also C++ source files).

**Critical conclusion:** do not begin by translating the Metal backend one file at a time or by treating the existing Android shared library as a functioning renderer. First separate the portable guest/protocol/runtime logic from macOS VM, launcher, window, input, and graphics implementations. Then define Android-specific implementations behind stable interfaces.

## 2. Current repository architecture

| Area | Current responsibility | Android assessment |
|---|---|---|
| `protocol/` | Shared command/session protocol, ring and payload definitions | Strong reuse candidate; audit atomics, fd passing, alignment and ABI |
| `client/` | Native client for the shared command session | Likely reusable after POSIX/descriptor audit; not currently part of Android JNI target |
| `daemon/` | Guest memory mappings, command processing, renderer bridge, video-out synchronization | Partial reuse; POSIX paths are portable, memory semantics and platform hooks need validation |
| `cpu-arm64/` | PS4 x86-64 AOT compiler/stager, runtime ABI, direct-memory implementation | Major porting blocker; current AOT/runtime contract is explicitly Mach-O/macOS-oriented |
| `metal-backend/` | Direct Apple Metal renderer, shader/pipeline caches and presentation | Not portable to Android; must retain reusable GPU semantics but implement a new Vulkan backend |
| `shadgt-arm64/` | shadGT GCN-to-SPIR-V recompiler and renderer integration | Recompiler subset may be reusable; current CMake and graphics integration are Apple/Metal-specific |
| `macos/` | Swift launcher, app packaging, macOS lifecycle and process orchestration | Not reusable as Android UI; use as behavioral reference only |
| `scripts/` | Stage preparation, runtime launch, diagnostics and renderer tooling | Python algorithms may be reusable; shell paths, Mach-O, macOS and Wine assumptions must be isolated |
| `tests/` | Protocol, guest memory, CPU, renderer and macOS-specific regression tests | Reuse portable tests; add Android NDK/device tests and Vulkan conformance tests |
| `android/` | JNI bridge and standalone NDK CMake target | Bootstrap only; no Gradle app, manifest, Activity, Vulkan surface or Android renderer |

## 3. Root build-system findings

The root `CMakeLists.txt` sets C++20 and adds:
- `protocol/`
- `client/`
- `daemon/` when `APPLE OR UNIX`
- `metal-backend/` only on Apple
- `shadgt-arm64/` only on Apple and when a compatible external shadGT checkout exists

The optional shadGT renderer path is explicitly documented as native arm64-Apple and its CMake enables Objective-C/Objective-C++. The Metal backend links Apple frameworks including Metal, MetalFX, QuartzCore, Cocoa, GameController, CoreHaptics, ImageIO, CoreGraphics and UniformTypeIdentifiers.

The root `cpu-arm64/CMakeLists.txt` builds compiler/staging tools against LLVM and Rellume. The root CPU-only configuration is not the Android game runtime.

The Android CMake project is separate from the root build. It compiles:
- `android/src/main/cpp/native_bridge.cpp`
- `daemon/src/guest_memory_map.cpp`
- `daemon/src/renderer_bridge.cpp`
- `daemon/src/timeline_trace.cpp`

It does not compile the full CPU AOT runtime, client, Metal backend, shadGT renderer, Android Vulkan renderer or game launcher.

## 4. Existing Android implementation findings

### 4.1 JNI bridge

`android/src/main/cpp/native_bridge.cpp` exports:
- `JNI_OnLoad`
- `NativeBridge.nativeCreate`
- `NativeBridge.nativeStart`
- `NativeBridge.nativeStop`
- `NativeBridge.nativeIsRunning`
- `NativeBridge.nativeDestroy`

It creates an `AndroidRuntime`, starts `RendererBridge` on a worker thread and selects `config.backend = "headless"`.

The Java `NativeBridge.java` loads `armgt_android` and wraps the native handle. It is a façade only; there is no Activity, service, UI, manifest, app module, surface lifecycle, input integration or application packaging.

Review items before production use:
- Make native-handle ownership robust against concurrent close/start/isRunning calls and stale handles.
- Verify worker shutdown cannot block indefinitely when the command ring is idle or a peer disappears.
- Verify the worker's `running_` publication cannot report a stale true state if the worker exits immediately.
- Replace raw path-based session creation with an Android-owned, permission-checked app-private session contract.
- Define process-death and Activity/service lifecycle behavior.
- Add JNI exception and error propagation instead of boolean-only diagnostics.

### 4.2 Native target

The Android target currently hardcodes headless mode. The `IRendererTarget` interface is a useful abstraction seam, but no Android implementation exists.

The existing interface includes graphics/compute submission, guest-memory synchronization, completion polling, video-out buffer registration and flip submission. A real Android target must implement the required methods and semantics; a no-op implementation would not make the game render.

### 4.3 Android CMake

The Android CMake target requests arm64-v8a and C++20 and links Android log/system libraries. It also requests 16 KiB ELF segment alignment, which is a useful compatibility measure for newer Android devices.

The target's current output is a shared library, not an APK. The workflow's artifact is therefore not an installable Android application.

## 5. Portability blockers

### P0 — CPU memory and execution model

The CPU AOT documentation says the game stage is a thin arm64 Mach-O and the runtime is `libarmgt_runtime.dylib`. The AOT runtime API header explicitly describes a guest Mach-O executable/runtime ABI.

`cpu-arm64/native_direct_memory.cpp` directly includes:
- `<mach/mach.h>`
- `<mach/mach_vm.h>`

It calls Mach VM APIs including `mach_vm_region_recurse`, uses macOS VM guard tags/protection, and implements address-space assumptions specific to the current macOS runtime. This cannot compile unchanged with the Android NDK.

Required investigation:
1. Locate every Mach VM, MAP_JIT, pthread/QoS, signal, and executable-memory dependency across the CPU runtime.
2. Define Android equivalents for direct memory allocation, reservation, mapping, aliasing, protection, fault handling and synchronization.
3. Determine whether generated code is ELF-compatible and whether the runtime can be built as Android ELF shared objects.
4. Validate Android executable-memory policy, W^X, SELinux, page-size behavior, and 16 KiB page support.
5. Keep guest virtual-address semantics separate from host virtual-address implementation.

This is not a mechanical include replacement. The VM model and executable code lifecycle need a deliberate Android design.

### P0 — Renderer

The current production graphics implementation is Direct Metal. The Metal backend contains a large body of Metal/Objective-C++ code and Metal shader source. It is Apple-only and is selected by the root build only on Apple.

The repository does contain Vulkan-related code and a legacy `VulkanContext`, but that is not evidence of a complete Android renderer:
- `daemon/src/vulkan_context.cpp` is optional legacy Vulkan initialization.
- It is not an Android `IRendererTarget`.
- It does not provide Android `ANativeWindow`/surface/swapchain presentation.
- It does not translate the full Metal rendering pipeline into Vulkan.
- The shadGT CMake's full renderer path configures SDL3 Metal and Apple dependencies.

The Vulkan context must be treated as a small reusable reference, not a ready-made Android backend.

### P0 — Launch and game runtime

The launcher is macOS Swift and Python process orchestration. The Python launch path contains macOS-specific paths and assumptions, including `/System/Volumes/Data`, `/opt/homebrew`, `~/Library`, macOS process inspection and a Wine/NotProton environment.

The Android app needs its own lifecycle, private storage, process/session ownership, permissions and native launch orchestration. The macOS launcher cannot be repackaged as an Android launcher.

### P1 — Input, audio and video-out

The repository has native input and video-out semantics, but the current host implementations are oriented around macOS frameworks and renderer integration. Android requires:
- Android input/controller mapping (GameController/KeyEvent/MotionEvent and USB/Bluetooth controller behavior)
- Android audio output and latency strategy
- Surface lifecycle and swapchain recreation
- Rotation, pause/resume and focus loss handling
- Correct guest video-out timing and buffer ownership

### P1 — External shadGT dependency

The shadGT source checkout is external and pinned by the macOS build instructions. The current shadGT integration requires compatible source and submodules and compiles with C++23 in portions of its target. The Android target currently declares C++20.

Before reusing shadGT:
- Record the exact tested upstream revision and all submodule SHAs.
- Audit its licenses and transitive dependencies.
- Identify all Objective-C/Metal/Sdl3-only sources.
- Determine whether the GCN-to-SPIR-V recompiler can be isolated from the Metal renderer.
- Check C++23 and Android NDK/Clang compatibility.
- Do not silently downgrade C++ standard or replace upstream functionality with stubs.

## 6. Reusable components (provisional)

These are candidates, not yet certified Android-compatible:

1. Protocol data structures and command-ring logic in `protocol/`.
2. Platform-neutral portions of `client/`.
3. Guest memory ownership algorithms and synchronization logic in `daemon/`, after separating host mapping syscalls.
4. PM4 parsing and renderer-independent GPU state logic, after dependency analysis.
5. CPU instruction lowering and AOT translation algorithms, after replacing platform-specific output/runtime assumptions.
6. Python stage analysis and shader preparation algorithms, after isolating host paths and tools.
7. Existing protocol, memory, CPU arithmetic and renderer-independent unit tests.

Do not reuse Metal API calls, Cocoa/Swift UI, Mach VM code, macOS launch orchestration or Apple-specific frameworks directly.

## 7. Build and CI truth

The current workflow can at best validate the existing host core and the narrow Android JNI/headless library. It does not prove:
- A complete Android runtime build
- A Vulkan renderer build
- A Gradle application build
- An APK build
- Installation or launch on Android 13
- Rendering or game boot

The previous workflow run reported failure with zero jobs. That run did not compile the code and cannot be used as evidence of a C++ or NDK build failure. A real CI run with created jobs and logs is required.

The Android CMake target and workflow must be validated independently after the audit docs are committed. Do not mark CI green based on a run with no jobs.

## 8. Required next engineering steps

1. Build a platform dependency inventory with file-level evidence for Mach, Objective-C, Metal, Vulkan, POSIX, SDL, input, audio and launcher APIs.
2. Extract a portable runtime contract from `RendererBridge`, `GuestMemoryMap`, `protocol` and CPU runtime.
3. Design Android host memory mapping and guest address-space behavior.
4. Design Android CPU runtime output format and executable-memory policy.
5. Design Vulkan renderer target and Android surface lifecycle.
6. Add Gradle application only after native interfaces and runtime ownership are defined.
7. Add device tests for memory mappings, JNI lifecycle, Vulkan device/swapchain, input, audio and app background/foreground transitions.
8. Build APK Debug and Release, run lint and tests, install on API 33+ device/emulator, then test with legally obtained game data.

## 9. Explicit non-goals for this audit

- No claim that GT7 currently boots on Android.
- No claim that the current headless JNI bridge renders frames.
- No fake Vulkan renderer or dummy successful submit path.
- No bundling of game dumps, firmware, keys or proprietary assets.
- No changes to the macOS production path as part of Android porting.
