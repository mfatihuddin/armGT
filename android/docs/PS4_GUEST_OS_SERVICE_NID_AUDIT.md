# PS4 Guest OS Services, NID, Sysmodule and Import Audit

**Repository:** `mfatihuddin/armGT`  
**Branch:** `android/bootstrap-ci`  
**Scope:** Native AOT runtime service registry, generated NID map, direct NID registrations, kernel special imports, system-module handling, PRX loading and service backends.  
**Status:** Static source audit only. No PS4 game dump was available in this audit, so the exact set and frequency of imports used by the target build cannot yet be measured.

## 1. Executive conclusion

armGT already contains a broad, game-oriented PS4 HLE/service layer. This is not a blank guest OS implementation. It has native service backends for kernel/POSIX file and time calls, pthread/synchronization, equeues/event flags, fibers, memory management, controllers/audio, VideoOut/GnmDriver, fonts, save data, PlayGo, user/app-content services, offline NP/network behavior, USB/wheel input and optional PRX modules.

However, this is **selective compatibility for a specific GT7 build and its observed boot/runtime needs**, not a complete PS4 firmware/kernel implementation. Several services deliberately return success without implementing the full console behavior; network/PSN is deliberately offline; USB/wheel code is directly tied to Apple IOKit; graphics registration depends on shadGT's libraries and Apple-oriented graphics bridge. The existence of a registered NID therefore does not imply semantic completeness or Android readiness.

The decisive missing measurement is the target game's actual import inventory. Without the matching PS4 dump (eboot, all imported PRX/SYS modules and metadata), no honest percentage of GT7 import coverage can be reported. The static registry counts below describe code present in this branch, not the fraction of imports required by the game.

## 2. Static registry inventory

Counts were calculated from the checked-in source and generated registry on this branch:

| Metric | Count | Interpretation |
|---|---:|---|
| `ARMGT_SERVICE(name)` function definitions | 326 | Native service function bodies found by static scan; not all are independently registered |
| Service names in source registration tables | 286 | Names found in `S(name)` and explicit named aliases |
| Generated NID rows | 295 | Entries in `aot_service_nids.inc`; generated from registered names and optional reference library |
| Direct NID registrations | 79 | Explicit `register_nid_service("...", fn)` calls |
| Overlap between generated and direct NID sets | 16 | Same NID appears in both paths |
| Unique generated + direct NIDs | 358 | Static NID keys before considering dynamic shadGT symbol resolver registrations |
| Known PS4 sysmodule IDs | 278 | IDs in `aot_sysmodule_ids.hpp` |
| `KernelFunction` enum entries | 46 | Runtime-special import operations, including the `Unavailable` fallback category |

These counts must not be added as if each row were a distinct PS4 API. A single named service can map to multiple library/module NIDs; some implementation functions are aliases; direct registrations may overlap generated NIDs; and shadGT's VideoOut/GnmDriver/Font resolvers add another dynamic registration path.

### Registry resolution path

1. Guest import metadata is staged into the generated image's `Import` table.
2. Runtime dispatch checks the import's `KernelFunction`, `ThreadOp`, and `SyncOp` classifications.
3. For an ordinary unresolved/special `Unavailable` import, `CallService()` extracts the NID from the import identity and calls `find_service()`.
4. `find_service()` checks direct NID registrations first, then binary-searches the generated `aot_service_nids.inc` table and resolves the service name to the registered native function.
5. The resolved function is cached by guest import PC and in a thread-local slot.
6. If no service exists, normal behavior is failure. `ARMGT_STUB_UNKNOWN=1` is a diagnostic escape hatch that logs once and returns zero.

Important: the fallback option is not a compatibility layer. Returning zero can corrupt handles, state machines, pointers, callbacks and synchronization. It must not be enabled for a production Android build or treated as a successful boot.

## 3. Service domain audit

### 3.1 Kernel and POSIX base — partial, relatively substantial

Primary file: `aot_service_kernel.cpp`.

Observed services include:
- File descriptors and filesystem operations: open/close/read/write/pread/pwrite/lseek/stat/fstat/mkdir/rmdir/unlink/rename/truncate/fsync/getdents.
- POSIX aliases for common calls and guest errno via `__Error`.
- Clock/time/sleep: clock_gettime, gettimeofday, usleep, nanosleep, TSC frequency.
- Process identity and selected kernel helpers.
- Pthread name/priority/scheduling/affinity helpers.
- Reader/writer locks, condition variables, once operations, and related synchronization.
- Optional PRX load entry point.

Risks and gaps:
- Host file operations are POSIX, but path translation/mount policy and errno conversion are still guest compatibility policy; Android app-private paths and scoped storage must be introduced.
- Some pthread functions are compatibility approximations: rename and scheduling/affinity setters can report success without applying full PS4 semantics.
- Priority getters return fixed compatibility values; this is not proof of scheduler parity.
- `sceKernelLoadStartModule` returns ENOENT when an optional module cannot be loaded.
- `sceKernelGetOpenPsId` returns a synthetic constant, not a real console identifier.
- Kernel time helpers still use Mach time in startup/service code and must be replaced for Android.

### 3.2 Kernel special imports — 46 operations, not Linux syscall emulation

Primary files: `aot_runtime_api.hpp`, `aot_startup.cpp`.

The runtime has 46 `KernelFunction` enum entries. These are special import operations handled directly by the AOT runtime: memory/string primitives, guest direct-memory allocate/map/reserve/unmap/alias/batch-map, TLS address calculation, guest thread/atexit hooks, semaphore operations, clocks/TSC, SDK metadata, sysmodule calls, etc.

This is **not** a general PS4 syscall dispatcher and does not mean guest x86-64 `syscall` instructions are forwarded to Linux. Most guest OS behavior is represented by imported library/NID functions or these special runtime imports. Android must implement the guest semantics, not pass PS4 syscall numbers to Bionic/Linux.

The memory-related special imports are among the most critical for Android because their current implementation calls the macOS-backed `DirectMemory` manager.

### 3.3 Equeue and event flags — real implementation, needs semantic testing

Primary file: `aot_service_equeue.cpp`.

The registry includes equeue create/delete/wait, user events, timer events, event inspection, and event-flag create/delete/set/clear/wait/poll/cancel.

The implementation has actual event state and wait paths rather than simply returning success. It must still be validated against PS4 semantics: filter values, edge/level behavior, timeout units, cancellation, trigger data lifetime, event ordering, thread wakeups, and interactions with the graphics flip/vblank proxy. Android port must preserve synchronization and avoid replacing blocking waits with polling stubs.

### 3.4 Fibers — explicit HLE implementation, ABI-sensitive

Primary file: `aot_service_fiber.cpp`.

Fifteen direct NID registrations are present for libSceFiber operations, including initialize/finalize/run/switch/self/return-to-thread/attach-context/info and context-size checks.

This is a critical ABI-sensitive area. Verify context layout, stack alignment, saved nonvolatile registers, floating-point/vector state, nested fiber switches, callbacks, exception/exit behavior and interaction with the AOT guest thread model. A fiber implementation that works on Apple ARM64 is not automatically Android-correct.

### 3.5 Graphics, VideoOut and GnmDriver — large dynamic registry, platform-coupled

Primary file: `aot_service_graphics.cpp`.

The file initializes shadGT library metadata and calls:
- `Libraries::GnmDriver::RegisterLib(&resolver)`
- `Libraries::VideoOut::RegisterLib(&resolver)`

This is a distinct dynamic registration route; its total NID count is not represented by the 295-row generated service include alone.

The bridge contains guest VideoOut/equeue handling, flip submission, GPU backing tracking, direct-memory integration, and guest memory protection/write-watch behavior. It is not a self-contained Android graphics service. It includes Mach VM headers and Apple-specific code paths, creates an SDL dummy window, and is coupled to the current armgt client/daemon GPU protocol. The renderer/presentation backend and graphics services must be ported together; do not treat successful NID lookup as evidence that Android Vulkan presentation works.

### 3.6 I/O, input, audio, JPEG, USB and device services — mixed fidelity

Primary file: `aot_service_io.cpp`.

The registry includes:
- PS4 Pad APIs and motion/touch/lightbar/vibration integration with the armgt daemon.
- AudioOut and Audio3d API surface.
- SystemService and RTC calls.
- Zlib helpers.
- JPEG decoder functions.
- USB, mouse, remote play, streaming, device service and system gesture initialization.
- Virtual memory protection/query and direct-memory-size helpers.

Specific concerns:
- Several device/system services are initialization-only compatibility responses, not complete subsystems.
- Mouse open explicitly reports no attached mouse.
- Bluetooth HID NIDs are routed to a stub that returns success.
- Android input must map Android controllers/touch/gamepad events into the guest Pad model.
- AudioOut/Audio3d must be connected to an Android audio backend; registration alone does not provide playback.
- JPEG decoding and zlib use native dependencies that need NDK/build/license and ABI verification.
- USB code paths share wheel-specific functionality and are not a generic Android USB host implementation.

### 3.7 User, app content, PlayGo and random — title-oriented behavior

Primary file: `aot_service_system.cpp`.

Observed behavior:
- User service creates one or two synthetic local users, names and login events.
- Common dialog and save-data initialization calls return success.
- NetCtl reports no network connection.
- AppContent APIs expose selected simplified values and no add-on list.
- PlayGo parses `sce_sys/playgo-chunk.dat` and provides simplified chunk/progress behavior.
- Random bytes use host entropy with guest buffer validation.

These implementations may be sufficient for the currently targeted game flow, but synthetic local user identity, simplified app-content behavior and PlayGo progress semantics require comparison with actual GT7 startup and runtime expectations.

### 3.8 Save data, NP, trophy, Net, SSL and HTTP2 — intentionally offline/limited

Primary file: `aot_service_online_save.cpp`.

Observed:
- SaveData memory slots persist under `ARMGT_GUEST_DATA` or default to `/tmp/armgt-savedata0`.
- Mount state is represented by marker files and reports a simplified `/savedata0` mount.
- Some SaveData calls such as icon/parameter/sync operations currently return success without full PS4 save-data semantics.
- NP manager reports signed-out state; callbacks/trophies have simplified local behavior.
- NetCtl reports not connected; resolver/connect/SSL operations return offline errors.
- Network socket/pool handles are partly synthetic.
- Optional LAN-specific identity/reachability behavior exists behind configuration.

This means online PSN, trophies, SSL and general internet service compatibility must be considered unsupported or partial unless a specific path is separately implemented and tested. Android's network permission does not automatically make these PS4 APIs functional.

### 3.9 Font — shadGT integration plus native callback bridge

Primary file: `aot_service_font.cpp`.

Font and FontFt library registration is performed through shadGT's resolver, with ten explicit direct NID registrations for native adapters. The adapters substitute native allocator callbacks and bridge guest parser callbacks through `run_guest_callback`.

This is a valuable reuse path but needs Android dependency checks (FreeType and shadGT build flags), allocator ABI validation, callback reentrancy tests and guest pointer lifetime checks.

### 3.10 Wheel / USB — currently macOS-only

Primary file: `aot_service_wheel.cpp`.

The wheel implementation includes CoreFoundation, IOKit HID/USB and pthread QoS APIs. It implements Logitech HID/USB interactions and asynchronous report handling.

It cannot be compiled as-is for Android. Android needs a separate backend based on supported Android USB Host APIs (and possibly Bluetooth HID/controller APIs), with permission flow, device detach handling, descriptor parsing, async transfers and force-feedback policy. Preserve the protocol layer and wheel logic where portable; isolate IOKit-specific enumeration and I/O.

## 4. System module and PRX handling

### 4.1 Sysmodule ID list is not a module implementation list

`aot_sysmodule_ids.hpp` contains 278 known IDs. `SystemModules` in `aot_startup.cpp` uses that list as an allowlist for reference-count operations. For IDs outside the list, load/is-loaded paths are permissive and return success-like values rather than loading a real module. Known IDs update reference counts, but this does not prove that the module's exports and behavior are implemented.

`sysmodule.py` is a separate Python-side helper with a much smaller implementation: it models the random module and its load state. Do not confuse this helper with the native AOT service registry.

### 4.2 PRX loading is selective, not a general dynamic loader

Primary files: `prx_module.py`, `aot_prx_module.hpp`, `aot_startup.cpp`.

The runtime has optional-module loading and can register module exports by NID, then route calls into the module's guest code. The current native path has explicit optional module staging/JIT and Apple dynamic-library assumptions. `sceKernelLoadStartModule` can still fail with ENOENT.

Before Android implementation, enumerate the actual modules loaded by GT7 and classify each as:
- statically included in the main stage,
- loaded as guest PRX code,
- provided by a native HLE service,
- intentionally unavailable/offline,
- unsupported/missing.

Android needs a deterministic module manifest and Android-compatible code module loading strategy; do not rely on arbitrary macOS `.dylib` JIT artifacts.

## 5. Registration gaps and correctness hazards

### 5.1 Static registration is not the same as coverage

The 358 unique NIDs counted from generated and direct registries are only a static source inventory. It excludes/does not fully enumerate shadGT resolver registrations and says nothing about whether the target game's imports are all among them.

A proper coverage report requires the staged import table for the exact target game build and all required PRX modules. The comparison must be keyed by full import identity:
- NID,
- library name and version,
- module name,
- import PC / guest module,
- expected calling convention and signature.

NID-only matching is what the current native registry uses after import resolution, but the audit report should retain full identity so duplicate NIDs across libraries/modules and ABI mismatches can be detected.

### 5.2 `ARMGT_STUB_UNKNOWN` is dangerous outside discovery

The default path returns failure for unresolved imports. The opt-in discovery mode logs each unknown import and returns zero. This can let initialization continue into invalid state and cause misleading downstream crashes. Android production must keep strict failure and produce a structured unresolved-import report containing NID, library, module, guest PC, arguments and call count.

### 5.3 Return-success stubs need explicit classification

A scan found multiple services with intentionally minimal behavior, including initialization-only responses and placeholder getters/setters. They must be classified into:
- `FULL`: meaningful behavior and validated semantics,
- `PARTIAL`: some behavior implemented, known gaps,
- `STUB_SUCCESS`: returns success without the real subsystem behavior,
- `OFFLINE_ERROR`: deliberate network/PSN unsupported behavior,
- `PLATFORM_BLOCKED`: currently Apple-only backend,
- `UNKNOWN`: insufficient evidence.

Do not infer `FULL` from the fact that a service function exists or returns true (the C++ bool means dispatch succeeded, not that the guest API returned success).

## 6. Android port impact matrix

| Service domain | Current source state | Android work |
|---|---|---|
| NID registry | Portable C++ data structures, static init | Keep registry; add deterministic generated registry and tests |
| Kernel/POSIX | POSIX + Darwin assumptions | Bionic compatibility, path sandbox, errno/time/threads audit |
| Special KernelFunction | Core logic coupled to DirectMemory/Mach time | Android memory/time/thread backends |
| Equeue/event flags | Native stateful implementation | Preserve semantics; host wait primitive tests |
| Fibers | Native implementation | Validate ARM64 context ABI and callback reentrancy |
| GnmDriver/VideoOut | shadGT + armgt daemon bridge + Mach APIs | Android surface/Vulkan presentation and memory coherency |
| Pad/audio/JPEG/zlib | Mixed native services | Android input/audio APIs and dependency port |
| User/AppContent/PlayGo | Simplified game-specific HLE | Compare against real target imports/call traces |
| SaveData/NP/Net/SSL | Partial/offline | Android private save storage; online services remain separate work |
| Font | shadGT/FreeType + guest callbacks | NDK dependencies and callback ABI validation |
| USB/wheel | Apple IOKit/CoreFoundation | New Android USB/Bluetooth backend |
| Sysmodule | 278-ID allowlist/reference counts | Real module manifest and export/service coverage |
| PRX | Selective optional module staging/loading | Android ELF AOT module packaging/loader |

## 7. Required next audit: target-specific import coverage

Do not begin bulk service porting until a matching game dump or equivalent import manifest is available. The next tool should produce a reproducible report from the actual stage manifest:

1. Parse every import from the main eboot and each PRX/SYS module.
2. Normalize each import to `(NID, library, library_version, module)`.
3. Classify each import as:
   - `KERNEL_SPECIAL` (one of the 46 KernelFunction paths),
   - `NAMED_SERVICE` (generated NID table),
   - `DIRECT_NID_SERVICE`,
   - `SHADGT_RESOLVER` (GnmDriver/VideoOut/Font),
   - `OPTIONAL_PRX_EXPORT`,
   - `UNRESOLVED`.
4. Include source implementation location, service fidelity classification, call-site PC and module name.
5. Generate a machine-readable CSV/JSON and Markdown summary.
6. Add a strict CI gate: unresolved imports must be zero for the declared boot profile, or every exception must be explicitly allowlisted with a reason. Do not allow `ARMGT_STUB_UNKNOWN` to satisfy the gate.
7. Add runtime tracing to count calls and collect return/error distributions for every import during a real boot attempt.
8. Compare all used services against expected behavior from the target game call traces and relevant PS4 ABI definitions.

### Acceptance criteria

- 100% of imports required by the chosen boot profile are classified.
- No unresolved NIDs silently return zero.
- Every `STUB_SUCCESS` is explicitly listed and justified by observed call behavior.
- Every platform-blocked service has a planned Android backend or is proven unused by the boot profile.
- Kernel special import paths are individually tested, including memory alias/map/protection, TLS, semaphores, equeue and thread/fiber callbacks.
- Sysmodule/PRX loading paths are verified using the actual module load list.
- A real runtime trace confirms the static import report; static coverage alone is not enough.

## 8. Files examined in this pass

- `cpu-arm64/aot_services.hpp`
- `cpu-arm64/aot_services.cpp`
- `cpu-arm64/gen_service_nids.py`
- `cpu-arm64/aot_service_nids.inc`
- `cpu-arm64/aot_sysmodule_ids.hpp`
- `cpu-arm64/aot_runtime_api.hpp`
- `cpu-arm64/aot_startup.cpp` (service dispatch, special import and sysmodule paths)
- `cpu-arm64/aot_service_kernel.cpp`
- `cpu-arm64/aot_service_system.cpp`
- `cpu-arm64/aot_service_io.cpp`
- `cpu-arm64/aot_service_graphics.cpp`
- `cpu-arm64/aot_service_fiber.cpp`
- `cpu-arm64/aot_service_equeue.cpp`
- `cpu-arm64/aot_service_online_save.cpp`
- `cpu-arm64/aot_service_font.cpp`
- `cpu-arm64/aot_service_wheel.cpp`
- `cpu-arm64/kernel_imports.py`
- `cpu-arm64/sysmodule.py`
- `cpu-arm64/prx_module.py`
- `cpu-arm64/aot_prx_module.hpp`

This is a source-registration and selected implementation audit, not a line-by-line validation of every service ABI or a runtime coverage measurement. The matching game dump/import manifest is required to calculate actual GT7 guest OS compatibility.
