# Android Native Baseline — Findings and Next Gates

**Branch:** `android/bootstrap-ci`  
**Target:** Android 13 / API 33+, `arm64-v8a`, C++20  
**Status:** Source-level corrections committed; CI execution is not yet verified.

## Current Android target boundary

The current `android/CMakeLists.txt` builds one shared library, `libarmgt_android.so`, from:

- `android/src/main/cpp/native_bridge.cpp`
- `daemon/src/guest_memory_map.cpp`
- `daemon/src/renderer_bridge.cpp`
- `daemon/src/timeline_trace.cpp`

The JNI wrapper starts the existing `RendererBridge` in `headless` mode. This is a native command/memory bridge, not yet a complete Android application, PS4 guest CPU runtime, Vulkan renderer, or GT7 launcher. There is no Android Gradle application module or manifest in this branch at this stage.

## Changes made in this baseline pass

1. **JNI worker-state race fixed.** `AndroidRuntime::Start()` now publishes `running_ = true` before constructing the worker. Previously, a fast worker exit could publish `false` and then be overwritten by the caller's later `true`, reporting a stopped worker as running. Thread-construction exceptions reset the state to false.
2. **Guest-memory contract comment corrected.** The header previously claimed `MAP_SHARED | MAP_FIXED`, while the implementation intentionally uses a non-clobbering `mmap()` address hint. The documentation now states that `fixed_1to1` is true only when the OS returns the exact requested address. If the hint is unavailable, the mapping has a separate host pointer and callers must use `Translate()`.
3. **Platform-specific mmap comment generalized.** The implementation no longer describes the protected address range as exclusively a macOS allocator concern.
4. **Guest/host page alignment regression assertion added.** `tests/test_guest_memory_map.cpp` checks that the runtime host page size divides the 16 KiB PS4 guest page size.
5. **Backing-file offset validation added.** `RegionFile::Map()` now reads `_SC_PAGESIZE` at runtime and rejects `file_offset` values that are not host-page aligned before calling `mmap()`. The 16 KiB guest size remains a separate protocol constant. The direct-address hint is attempted only when the requested guest VA is also host-page aligned.
6. **Translated fallback regression added.** The memory test maps a guest address inside the high PS4 guest arena with direct placement disabled, then verifies `Translate()`, `WriteDirect()`, and `ReadNonFaulting()` work through the independent host mapping.
7. **Page-size terminology corrected.** Protocol and GuestMemoryMap comments now identify 16 KiB as guest-memory granularity, not an assertion about the host OS page size.
8. **Fallback test made allocator-independent.** The regression no longer assumes `mmap(nullptr)` must return an address numerically different from the guest VA; it validates behavior through the translation and read/write round-trip instead.

## Guest page size versus host page size

- `protocol/include/armgt/protocol.hpp` defines `kPs4PageSize = 0x4000` (16 KiB). This is a guest/protocol granularity and must remain unchanged.
- `mmap()` file offsets and mapping protections are governed by the Android kernel's host page size. Android supports both 4 KiB and 16 KiB kernels; the implementation queries `_SC_PAGESIZE` and validates file offsets at runtime. 16 KiB-aligned PS4 backing offsets satisfy both common configurations. [Android 16 KB page-size guidance](https://developer.android.com/guide/practices/page-sizes).
- The Android linker options request 16 KiB maximum/common ELF segment alignment. This is a packaging/loadability requirement and does not redefine guest page ownership.
- The guest arena address hint is opportunistic and non-clobbering. It must never be changed to `MAP_FIXED` merely to force a direct pointer. If exact placement fails, code must preserve the translated-pointer path.

## CI baseline observation

The latest push workflow run checked is run `51990054698` (#24), for commit `b852526329535bfd3a8b0071c5df4851d9b72434`; it completed with conclusion `failure`. Both the run's jobs endpoint and the attempt-specific jobs endpoint return `total_count: 0`. The commit's check-runs endpoint also returns zero check runs, while the combined commit status remains `pending`. The workflow definition is reported `active`, and the connected repository permission is `admin`/`push`. There are consequently no runner logs and no evidence that either CMake configure or compilation started. This is not classified as a compiler failure. The Actions execution/dispatch problem remains unresolved.

A new push will be used to determine whether job creation is now working. If the new run again has zero jobs, repository Actions execution/permissions or workflow dispatch configuration must be resolved before treating source build results as available.

## Next validation gates

### Gate A — Workflow execution

- Confirm GitHub creates both `host-tests` and `android-arm64` jobs.
- If jobs are created, inspect each job's logs and fix the first concrete failure.
- Require host CMake build and `ctest --no-tests=error` to pass.
- Require NDK CMake configure/build for `arm64-v8a`, API 33 to pass.
- Inspect ELF class, AArch64 machine type, PT_LOAD alignment, JNI exports, and undefined symbols.

### Gate B — GuestMemoryMap Android portability

- Compile the same `GuestMemoryMap` implementation with the Android NDK.
- Add/run tests on an Android 4 KiB page device and a 16 KiB page device where available.
- Verify backing-file offsets are host-page aligned; retain the 16 KiB guest-page model. The source now rejects a misaligned backing offset before entering `mmap()`.
- Verify address-hint collision safely falls back to translated host pointers and never clobbers an existing mapping. The regression test now covers the translated fallback inside the high guest arena; a real address-collision test remains a device/host integration check.
- Verify map/unmap, transient reads, shared backing aliases, and descriptor exhaustion paths.

### Gate C — Runtime prerequisites

Only after A and B pass, proceed to Android-specific runtime work: guest memory reservation policy, AOT ELF/PIC loading, symbol resolution, thread/TLS, and service dispatch. Do not claim that the current headless bridge executes GT7 guest code.

## Explicit non-claims

- No GT7 ELF/PRX import manifest is available, so GT7 NID coverage cannot be measured.
- No game boot or gameplay test has been performed.
- A successful native library build would not prove APK packaging, guest CPU execution, Vulkan rendering, or game compatibility.
