# armGT Android Port — Engineering Roadmap

**Baseline:** Android 13 / API 33, arm64-v8a, NDK C++20  
**Branch:** `android/bootstrap-ci`  
**Status:** Architecture audit in progress; no APK milestone completed.

## Guiding rules

1. Preserve original engine behavior; isolate platform differences behind interfaces.
2. No no-op renderer, fake success return, or stubbed guest service to make builds pass.
3. Every ported subsystem must have source references, tests and a clear compatibility statement.
4. Do not mix the Android implementation into the macOS production path.
5. Do not introduce Gradle packaging before the native lifecycle and ABI boundaries are understood.
6. Every CI run must have actual jobs/logs. A workflow run with zero jobs is not a build.
7. C++20 is the Android baseline; external dependencies that require C++23 must be explicitly assessed rather than silently downgraded.
8. Game data, firmware, keys and proprietary assets are supplied by the user and are never committed.

## Milestone A0 — Audit and inventory

**Deliverables**
- `ANDROID_PORTING_AUDIT.md`
- `PORTING_ROADMAP.md`
- `DEPENDENCY_MATRIX.md`
- File-level platform dependency inventory
- Baseline build/test report

**Exit criteria**
- Main runtime, renderer, CPU, launcher and memory flows are traced.
- Every P0 blocker has a proposed design and test plan.
- Existing Android target is accurately described as headless JNI foundation only.

## Milestone A1 — Portable protocol and daemon core

**Scope**
- Audit `protocol/`, `client/`, `daemon/`.
- Separate POSIX operations from Android-specific operations where required.
- Confirm shared memory/session transport works with Android app-private storage and Android process model.
- Verify atomics, memory ordering, file descriptor lifetime, page alignment, 64-bit offsets and synchronization.
- Audit guest-memory mapping flags and address collision behavior on Android.

**Deliverables**
- Portable core library target.
- Android platform memory/session adapter design.
- Unit tests for protocol, ring, session lifecycle and guest-memory mapping.
- Explicit error handling for process death and stale sessions.

**Exit criteria**
- Host regression tests pass.
- Android NDK core target builds.
- Device test validates mapping, cleanup and repeated start/stop.
- No rendering claims at this stage.

## Milestone A2 — Android CPU/runtime port

**Scope**
- Trace CPU stage generation from ELF input through generated native code and runtime loading.
- Replace Mach-O output/runtime assumptions with a documented Android ELF ABI.
- Implement Android virtual memory reservation/mapping/protection and direct-memory backing.
- Audit executable code allocation and W^X requirements.
- Implement guest thread, TLS, signals/fault handling, synchronization primitives and clock APIs.
- Verify generated code calling convention, relocations, unwind metadata, symbol resolution and dynamic linking.
- Validate 16 KiB Android page-size compatibility without changing guest-visible page granularity incorrectly.

**Deliverables**
- Android runtime shared library and AOT stage format.
- Runtime ABI specification.
- VM mapping implementation and tests.
- AOT smoke test using synthetic test code before any full game stage.

**Exit criteria**
- Generated ELF objects link/load on Android.
- Guest memory tests pass under Android.
- AOT function call, import dispatch, TLS and thread tests pass on device.
- No dependence on Mach headers or Mach VM symbols in Android target.

## Milestone A3 — Vulkan renderer and Android presentation

**Scope**
- Define Android `IRendererTarget` implementation.
- Reuse renderer-independent PM4/GPU state logic where possible.
- Reimplement Metal-specific resource, pipeline, shader, synchronization and presentation code using Vulkan.
- Integrate Android `ANativeWindow`, Vulkan surface and swapchain lifecycle.
- Implement device/queue selection, feature negotiation, memory allocator, descriptor/pipeline caches, barriers, fences/timeline semaphores and format handling.
- Establish shader conversion/compilation path for the existing GCN-to-SPIR-V recompiler.
- Add GPU buffer/image ownership synchronization with `GuestMemoryMap`.

**Deliverables**
- Android Vulkan target.
- Surface/swapchain presenter.
- Renderer resource and pipeline cache.
- Shader compilation and validation tools.
- Headless GPU command tests and on-device frame test.

**Exit criteria**
- Vulkan instance/device/surface/swapchain creation and recreation pass on Android 13+.
- A test triangle and texture upload/display pass on device.
- PM4 submission, fences, guest memory coherency and video-out flips pass dedicated tests.
- No Metal framework or Objective-C++ source is linked into Android.

## Milestone A4 — Android app shell and lifecycle

**Scope**
- Create Gradle Kotlin DSL app module and Android manifest.
- Implement Activity and foreground native session service if required.
- Load native libraries with ABI checks and structured error reporting.
- Own session paths in app-private storage.
- Implement surface callbacks and safe pause/resume/destroy.
- Add controller, touch, keyboard and audio integration.
- Implement import/selection of user-owned game data without bundling it.

**Deliverables**
- Installable Debug APK.
- Release APK (unsigned or user-signed according to a separately agreed signing process).
- App UI and diagnostics.
- Storage/import and session management.

**Exit criteria**
- Debug and Release assemble successfully.
- Lint and unit tests pass.
- Install/launch on Android 13+ arm64 device.
- Repeated pause/resume, surface recreation and process restart do not leak native resources.

## Milestone A5 — End-to-end boot and gameplay validation

**Scope**
- Validate exact supported game build/version and required user-provided files.
- Implement missing guest OS services only when traced and tested.
- Validate CPU, memory, GPU, video-out, audio and input together.
- Profile startup, memory pressure, shader compilation, thermal throttling and frame pacing.
- Add crash diagnostics and reproducible test captures.

**Exit criteria**
- Boot reaches a documented stable milestone with logs.
- Gameplay test matrix passes on named devices and Android versions.
- Known unsupported features are documented.
- No claim of full compatibility until a full race/session test passes.

## Suggested repository structure

```text
android/
  app/                       # Gradle application module (Milestone A4)
  native/
    common/                  # Android-neutral contracts/helpers
    platform/                # Android OS adapters
    memory/                  # Android guest memory implementation
    runtime/                 # Android CPU runtime
    renderer/
      vulkan/                # Vulkan renderer target
      presentation/          # ANativeWindow/swapchain
    jni/                     # JNI entry points and lifecycle
  tests/
    host/
    android/
    vulkan/
  docs/
    ANDROID_PORTING_AUDIT.md
    PORTING_ROADMAP.md
    DEPENDENCY_MATRIX.md
```

This is a target layout, not a statement that these modules already exist.

## Gate tracking

| Gate | Description | Current state |
|---|---|---|
| A0 | Source audit and dependency inventory | In progress |
| A1 | Portable protocol/daemon core | Not started |
| A2 | Android CPU/runtime and VM | Blocked by Mach-O/Mach VM assumptions |
| A3 | Vulkan renderer/presentation | Not started; no Android renderer target |
| A4 | Gradle Android application | Not started |
| A5 | End-to-end game validation | Blocked by A2–A4 |

## Release policy

A milestone is complete only when its exit criteria are backed by committed code, CI logs and, where required, device logs. A successful native library build is not an APK build. An APK build is not a game boot. A game boot is not proof of full gameplay compatibility.
