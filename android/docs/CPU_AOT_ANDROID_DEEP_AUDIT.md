# CPU AOT Android Deep Audit

**Branch:** `android/bootstrap-ci`  
**Audit scope:** PS4 ELF input -> relocation -> function discovery -> Rellume/LLVM lifting -> ARM64 object generation -> link/stage -> runtime dispatch and execution.  
**Status:** Source-path audit; no implementation changes and no Android build claimed.

## Executive conclusion

The existing CPU AOT path is a substantive native recompilation system, not a generic interpreter. It parses PS4 x86-64 ELF images, resolves PS4 module-qualified imports and relocations, discovers guest entry points, lifts x86-64 instructions through Rellume into LLVM IR, emits ARM64 object files, and dispatches native functions through a runtime.

The reusable core is significant:
- PS4 ELF parsing and metadata/relocation logic in `elf_image.py`.
- Guest function discovery and control-flow analysis in `stage_aot.py`.
- Rellume lifting, guest-memory ordering, and constant-target chaining in `recompile.cpp` / `guest_lift.hpp`.
- Guest register state and vector/x87 lowering logic.
- Import/NID service model and portions of guest thread/TLS semantics.

However, the current pipeline is **not Android-targetable by changing a few platform headers**. The compiler, object generation, assembly, linking, runtime ABI, loader, memory manager, dynamic module strategy, and process entry are explicitly Apple/Mach-O-oriented. The current Android CMake target does not compile this CPU runtime; it compiles a separate daemon/renderer bridge subset.

The next engineering stage must be a deliberate host/target split and a Linux/Android runtime port. Do not claim the game can boot merely because the existing Android JNI shared library builds.

## 1. Verified AOT pipeline

### 1.1 Guest input and ELF parsing

Primary file: `cpu-arm64/elf_image.py`.

Observed behavior:
- Accepts little-endian ELF64 with `EM_X86_64`, matching PS4 guest images.
- Loads `PT_LOAD` and SCE RELRO segments into byte buffers, materializing BSS.
- Reads `PT_TLS`, `PT_DYNAMIC`, `PT_GNU_EH_FRAME`, `PT_SCE_PROCPARAM`, and `PT_SCE_DYNLIBDATA`.
- Reads SCE dynamic tags for string/symbol tables and RELA/JMPREL tables.
- Builds module-qualified import identities from NID, library, and module names.
- Applies relocation kinds 8 (`R_X86_64_RELATIVE`), 16 (`R_X86_64_DTPMOD64`), and kinds 1/6/7 (symbol relocations used by the current game).
- Assigns distinct synthetic addresses to unresolved imports so missing imports remain observable.
- Rejects unsupported relocation kinds and relocation locations outside guest segments.

**Assessment:** This is guest-format logic and is a strong reuse candidate. Keep the PS4 ELF parser distinct from the host Android ELF loader. The guest input remains x86-64 ELF even though the host output becomes AArch64 ELF.

**Required follow-up:** Audit every relocation encountered in the target game dump and all PRX files; verify symbol binding/visibility, weak/undefined symbols, RELRO, PLT/GOT behavior, TLS variants, initializer arrays, and overflow/bounds handling. Existing support is evidence for the tested game/version, not proof of all PS4 ELF variants.

### 1.2 Function discovery and staging

Primary file: `cpu-arm64/stage_aot.py` (945 lines).

Observed behavior:
- Starts from executable entry points, initializers, observed PCs, imports, and known callback tables.
- Uses Capstone x86-64 decoding and control-flow inspection.
- Follows static branches, PLT slots, initializer arrays, callback pointers, and recognized relative jump tables.
- Compiles discovered entries in batches.
- Supports a speculative discovery budget and `--all-functions`; README documents roughly 2.9 million unwind-described function entry points for the referenced v1.71 image.
- Emits per-module segment files, TLS templates, module descriptors, imports, and a native target table.
- Uses an object cache keyed by ELF/compiler inputs and generated vector source/header/compiler inputs.
- Emits chain stubs for referenced guest targets without compiled code; the dispatcher then handles unresolved targets.

The stager currently:
- Calls `/usr/bin/arch -arm64` for the recompiler.
- Calls `xcrun --find clang++` and `xcrun --show-sdk-path`.
- Uses Apple `nm` flags and Apple assembler invocations.
- Writes Mach-O-specific assembly sections and symbols.
- Documents the staged output as a thin arm64 Mach-O executable plus `libarmgt_runtime.dylib`.

**Assessment:** Discovery algorithms and generated metadata are reusable, but tool invocation, object naming/symbol conventions, assembly syntax/sections, and final link steps need a target-toolchain abstraction.

**Critical runtime issue:** Discovery is not necessarily complete. The runtime has on-demand compilation for a missing target. Android cannot inherit that behavior unchanged because the current implementation expects a macOS Python/compiler toolchain and emits/loads `.dylib` files. An Android design must explicitly choose one of:
1. Offline precompile all required functions and package/install the resulting native modules.
2. Provide an Android-compatible runtime compiler and a policy-compliant executable-code loading/cache path.
3. Hybrid: offline stage known code, then an explicitly engineered Android fallback for genuinely missing targets.

Do not silently replace missing functions with no-op stubs. Unknown/missing target behavior must remain fail-fast and diagnosable.

### 1.3 Rellume and LLVM lifting

Primary files: `cpu-arm64/recompile.cpp`, `cpu-arm64/guest_lift.hpp`.

Observed behavior:
- Parses the guest ELF as ELF64 little-endian x86-64.
- Uses Rellume configured for `x86_64` input.
- Uses a dedicated address space for guest CPU state/memory.
- Lifts requested guest entries to LLVM IR.
- Applies guest-memory ordering/fences so x86 guest ordering remains valid on weakly ordered ARM64.
- Optionally chains exits with constant guest targets into native tail calls (`musttail`), leaving wrapped/runtime entries in the dispatcher path.
- Emits native object files through LLVM's target machine.
- Has custom lowerings for instructions Rellume does not lift (AVX, F16C, BMI1, CRC32, SSE4a, CMPXCHG16B, XGETBV, traps, x87, etc.). README says SSE4.2 string compares are not yet lowered.

Hard platform blockers in the current source:
- Compile-time guard rejects anything except `__APPLE__ && __aarch64__`.
- Target triple is constructed as `arm64-apple-macosx<deployment>`.
- Uses `__ENVIRONMENT_MAC_OS_X_VERSION_MIN_REQUIRED__`.
- Calls `InitializeNativeTarget()`, which is sufficient for the native Apple ARM64 build but is not a robust cross-host AArch64 target initialization strategy.

**Required redesign:**
- Separate build-host platform from code-generation target.
- Add an explicit target configuration (e.g. `aarch64-linux-android33`) and target CPU/features.
- Initialize/register LLVM AArch64 target, target MC, asm printer and parser explicitly for cross-compilation; do not rely on host-native target initialization.
- Preserve x86-64 guest decoding/lifting regardless of host CPU.
- Emit PIC ELF AArch64 objects with Android-compatible ABI and relocation model.
- Ensure all helper/vector/x87 objects use the same target triple, ABI, CPU feature set, floating-point policy, and sysroot.
- Verify that Rellume and its LLVM version support the selected cross-target configuration.
- Do not use Apple-specific CPU names such as `apple-m1` in Android build/test paths.

### 1.4 Object generation and final linking

Primary files: `stage_aot.py`, `runtime_build.py`, `aot_entry.cpp`, `aot_runtime_api.hpp`.

Current output is explicitly Mach-O:
- `stage_aot.py` says guest ELF text is data; executable instructions live in Mach-O `__TEXT`.
- Dispatch table assembly uses Mach-O `__DATA_CONST,__const` and underscore-prefixed symbols.
- `link_runtime()` uses Apple Clang and links `aot_entry.cpp`, guest object files, and `libarmgt_runtime.dylib`.
- Runtime build uses `xcrun`, `-arch arm64`, Apple SDK, Apple frameworks, and `-dynamiclib`.
- `aot_entry.cpp` includes generated `aot_image.inc` and calls `armgt_aot_main`.
- `aot_runtime_api.hpp` comments define the ABI boundary as a Mach-O executable plus runtime dylib.

**Android output architecture recommendation:**
- Do not create a standalone executable that assumes macOS `main()`/launcher behavior.
- Build an Android-loadable AArch64 ELF shared object (or a small, well-defined set of shared objects) integrated with the JNI-owned process.
- Expose an explicit native start/stop API to JNI. The runtime must receive an explicit stage/game-data/cache configuration instead of deriving everything from `argv[0]`.
- Keep the AOT target table and segment metadata in ordinary ELF sections or explicit exported data structures. Do not depend on Mach-O section names or underscore symbol decoration.
- Link with NDK Clang/LLD and Android system libraries only. Replace Apple frameworks with Android-specific backends where genuinely needed.
- Ensure the package/install strategy handles the potentially very large game code and data separately from the APK's JNI library. Avoid assuming that the complete game stage can fit in one APK or one ELF shared object.

## 2. Runtime blockers

### 2.1 Startup and segment loader

Primary file: `cpu-arm64/aot_startup.cpp`.

Observed Apple dependencies:
- `<mach-o/getsect.h>`, `<mach-o/loader.h>`.
- `<mach/mach_time.h>`, `<mach/mach.h>`, `<mach/mach_vm.h>`.
- `mach_vm_allocate`, `mach_vm_map`, `mach_vm_deallocate`, `mach_vm_read_overwrite`.
- `mach_absolute_time` and `mach_timebase_info`.
- `pthread_get_stackaddr_np` and `pthread_get_stacksize_np`.
- Mach-O section lookup for fused functions.
- `dlopen`/ `dlsym` of `.dylib` runtime/JIT/optional modules.
- Process startup expects `argc == 1`, resolves stage directory from `argv[0]`, and then loads staged segment files.

**Android work:**
- Introduce a platform memory abstraction with reserve/map/protect/unmap/query operations.
- Implement safe fixed-address reservation. Never use destructive `MAP_FIXED` without first owning/reserving the entire range. Prefer a no-replace reservation strategy where supported, with a carefully validated fallback.
- Use Android/Linux monotonic clocks and stack introspection.
- Replace Mach-O section discovery with explicit ELF symbols/sections or generated metadata tables.
- Replace `.dylib` assumptions with `.so` and Android linker-compatible loading.
- Change startup from an argv-derived executable path to an explicit runtime configuration passed from JNI.
- Audit linker namespaces, app-private file permissions, asset extraction, and lifetime of loaded code/data.

### 2.2 Guest direct memory and host page sizes

Primary files: `native_direct_memory.cpp`, `native_direct_memory.hpp`, `aot_memory_access.hpp`, `aot_startup.cpp`.

Observed:
- `native_direct_memory.cpp` includes Mach VM headers and calls `mach_vm_region_recurse` / `mach_vm_map`.
- It also uses POSIX `mmap`, `mprotect`, `munmap`, temporary files, and shared file-backed mappings.
- `DirectMemory::page` is fixed at `0x4000` (16 KiB), matching PS4 guest page granularity.
- Some memory views can be GPU-only and depend on a macOS guard region.
- Startup contains macOS-specific address relocation workarounds for PS4 arena and PRT aperture addresses.

**Do not change the guest page constant to the host page size.** Define and test separately:
- PS4 guest logical page size (16 KiB).
- ELF segment alignment and guest mapping alignment.
- Host OS page size (4 KiB or 16 KiB on Android devices).

Every host mapping/protection operation must obey the actual Android kernel page granularity. Verify 4 KiB and 16 KiB devices/emulators. Audit the fixed-address map strategy against Android ASLR, Bionic mappings, linker reservations, and the process address-space layout. The macOS arena/PRT relocation workaround is not portable and must become a platform policy based on real Android address availability.

The current `MAP_FIXED` use is a safety-critical porting point: a bad range can replace an unrelated host mapping. Android implementation must reserve and own ranges before fixed remapping, and must never clobber JNI/runtime mappings.

### 2.3 Runtime JIT and optional modules

Primary file: `aot_startup.cpp`; stager: `stage_aot.py`; module loader: `prx_module.py`.

Observed:
- Runtime JIT invokes an external Python/compiler workflow when a guest target is missing.
- Compiled JIT artifacts are `.dylib` files loaded through `dlopen`.
- Optional PRX-derived modules are also dynamically loaded and their segments are copied into guest address space.
- The runtime uses `fork`/ `exec`/ `waitpid` for helper compilation and wheel-module preparation.

**Android decision required before implementation:**
- Offline AOT packaging is the simplest reliable first target, but discovery completeness and artifact size must be quantified.
- If runtime code generation is required, design it explicitly for Android NDK/LLVM, app sandbox, executable mapping/W^X, code cache, SELinux, and dynamic linker constraints.
- Do not assume macOS `fork + python + clang + dlopen(.dylib)` can be translated mechanically.
- Preserve versioning and integrity checks for generated modules; reject stale/incompatible objects.

### 2.4 Guest threads and TLS

Primary files: `aot_threads.cpp`, `aot_threads.hpp`, `guest_tls.py`, `aot_state.hpp`.

Reusable behavior:
- Guest thread objects maintain guest CPU register state, stack, TLS, DTV, thread-specific data, priorities, and guest join/exit state.
- ELF TLS variant II layout is explicitly documented and implemented.
- Host threads are created with `std::thread`; TLS is allocated and initialized from guest templates.
- Apple QoS tuning and Mach VM diagnostic reads are conditional platform-specific behavior.

Android work:
- Validate guest TLS ABI layout against the PS4 ELF TLS model and the actual generated code's FS-base usage; do not confuse guest FS base with Bionic's own thread pointer.
- Verify stack guard, stack size, alignment, thread destructor, DTV, thread-specific key semantics, join/detach, cancellation and exit behavior.
- Replace Apple QoS with Android/Linux scheduling only where permissions and semantics are understood. Preserve correctness even when priority/affinity requests are not granted.
- Remove or port diagnostic-only Mach VM reads separately from core execution.

### 2.5 Guest unwind and exception handling

Primary file: `aot_unwind.hpp`.

The runtime parses guest `.eh_frame_hdr` metadata and exposes module unwind information to guest services. This is not equivalent to host C++ unwinding. Android port must test:
- Guest exception propagation and catch behavior.
- Correct guest module/FDE lookup after Android segment loading.
- Host ARM64 unwind metadata for generated functions where native crashes/backtraces are needed.
- Separation between guest x86-64 unwind tables and host ELF AArch64 unwind tables.

## 3. Existing tests and their limits

Inspected test files include:
- `tests/test_aot_startup.py`
- `tests/test_fused.py`
- `tests/test_aot_page_protection.cpp`
- `tests/test_aot_unwind.cpp`
- `tests/test_aot_batch_memory.cpp`

The tests provide useful coverage for synthetic PS4 ELF staging, AVX/vector lowering, startup callbacks, relocation/discovery, fused function equivalence, guest page protection, unwind parsing, and direct-memory batch operations.

But the CPU AOT integration tests are Apple-specific:
- `test_aot_startup.py` invokes `/usr/bin/arch -arm64`, Apple `nm`, and runs the staged Mach-O executable.
- `test_fused.py` invokes `xcrun`, Apple Clang, Apple SDK, Apple Mach-O dynamic libraries, and Apple-specific CPU names.
- `test_aot_batch_memory.cpp` includes Mach VM headers and calls `mach_vm_allocate` / `mach_vm_deallocate`.

Therefore these tests cannot currently certify Android runtime behavior.

## 4. Proposed Android CPU AOT architecture

Keep the stages separate and explicit:

1. **Host-side staging tool**
   - Runs on macOS ARM64, Linux x86-64/ARM64, or another supported developer/CI host.
   - Reads the original PS4 x86-64 ELF and PRX files.
   - Performs guest relocation, discovery, Rellume lifting and LLVM optimization.
   - Uses LLVM's AArch64 backend to emit Android-targeted PIC ELF objects.
   - Uses NDK-compatible Clang/LLD or a matching LLVM toolchain to compile lowerings and link final guest code modules.
   - Produces a manifest containing guest image identity, compiler/LLVM/Rellume versions, target triple, ABI, object hashes, guest segment/TLS metadata, imports, and entry-point table.

2. **Android native runtime**
   - Built with Android NDK for `arm64-v8a`, API 33 minimum.
   - JNI owns process lifecycle and passes a structured configuration to the runtime.
   - Loads guest data segments and Android ELF code modules with explicit bounds, mapping and protection checks.
   - Resolves guest addresses to native AArch64 function pointers using generated metadata.
   - Implements guest services, thread/TLS, direct memory, synchronization and exception/unwind behavior.
   - Uses Vulkan/daemon integration as a separate subsystem; CPU boot must not be reported as gameplay success until renderer and guest services are functional.

3. **Runtime missing-target policy**
   - First milestone: fail with a precise missing guest PC/module diagnostic; do not silently stub.
   - Later milestone: add an Android-compatible dynamic compilation strategy only if offline discovery cannot cover required paths.

4. **Packaging**
   - JNI/runtime libraries belong in the APK ABI directory.
   - Game dump and large staged code/data should use a documented private-storage or external-content install workflow.
   - Code cache must be writable only where required and compatible with Android's dynamic-code loading rules.
   - Do not put user-supplied game data in CI artifacts or publish it.

## 5. Implementation gates and acceptance criteria

### CPU-A0: complete source/ABI inventory
- Trace every runtime call into Mach, Mach-O, Darwin-only pthread, Apple framework and macOS process APIs.
- Inventory all compiler/stager commands and generated artifacts.
- Record every supported guest relocation and every runtime import/service dependency.
- Record exact Rellume and LLVM versions/patches and test reproducibility.

### CPU-A1: host/target compiler split
- Remove Apple-only compile guard from the compiler only after explicit target configuration exists.
- Cross-compile synthetic x86-64 guest ELF functions to Android AArch64 ELF objects from a non-Android host.
- Verify object headers with LLVM readobj/readelf: ELF64, little-endian, AArch64, Android-compatible PIC relocations.
- Verify guest function symbols and relocation resolution with NDK LLVM tools.
- Run differential tests for lifted functions and vector/x87 lowerings against the existing macOS reference path.

### CPU-A2: Android runtime foundation
- Build runtime sources with NDK; no Mach headers, Mach-O APIs, Apple SDK or Apple frameworks in the Android target.
- Implement and test safe guest segment mapping, direct-memory aliases, protection changes, and unmapping.
- Pass tests on 4 KiB and 16 KiB Android page-size configurations.
- Validate FS-base/TLS, guest thread lifecycle, guest memory ordering and exception handling.
- Load a minimal generated AArch64 ELF guest-code module from JNI and execute a known test function.

### CPU-A3: real guest startup
- Stage a synthetic PS4 ELF with imports, relocations, TLS, initializers, and callbacks.
- Run its initializers through the Android runtime.
- Exercise unresolved imports and missing target diagnostics.
- Demonstrate a guest thread create/join and shared-memory synchronization test.
- Only then attempt a real game ELF/PRX startup.

### CPU-A4: full game CPU execution
- Measure function discovery coverage and all runtime JIT misses.
- Resolve required services rather than using `ARMGT_STUB_UNKNOWN` as a production behavior.
- Validate guest unwind, allocator callbacks, direct memory, optional modules and long-running threads.
- Report actual game boot evidence separately from successful APK compilation.

## 6. Current conclusion and next source-audit targets

**P0 — blocks Android CPU execution**
1. `recompile.cpp`: Apple-only guard and Apple target triple.
2. `stage_aot.py`: Apple toolchain, Mach-O assembly, symbol and link assumptions.
3. `runtime_build.py`: macOS SDK/frameworks and dylib output.
4. `aot_startup.cpp`: Mach VM, Mach time, Mach-O section lookup, argv-derived startup.
5. `native_direct_memory.cpp`: Mach VM reservation/guard logic and fixed mapping.
6. Runtime JIT/module loading: `.dylib` and external macOS Python/compiler workflow.

**P1 — correctness/compatibility**
1. Android address-space layout and safe fixed-address reservations.
2. Guest 16 KiB page semantics vs host 4/16 KiB pages.
3. Guest TLS/FS base, thread stack and scheduler behavior.
4. Guest unwind vs host ELF unwind.
5. Complete service/import coverage and dynamic target discovery.

**P2 — optimization after correctness**
1. Port optional function fusion and its Mach-O section table to ELF.
2. Optimize object cache and staging parallelism for cross-target builds.
3. Android CPU affinity/priority tuning.
4. Package splitting and incremental game-data staging.

### Files examined in this pass
- `cpu-arm64/README.md`
- `cpu-arm64/CMakeLists.txt`
- `cpu-arm64/elf_image.py`
- `cpu-arm64/stage_aot.py`
- `cpu-arm64/recompile.cpp`
- `cpu-arm64/guest_lift.hpp`
- `cpu-arm64/runtime_build.py`
- `cpu-arm64/relink_aot.py`
- `cpu-arm64/aot_runtime_api.hpp`
- `cpu-arm64/aot_entry.cpp`
- `cpu-arm64/aot_startup.cpp` (targeted sections)
- `cpu-arm64/native_direct_memory.cpp`
- `cpu-arm64/native_direct_memory.hpp`
- `cpu-arm64/aot_threads.cpp`
- `cpu-arm64/aot_threads.hpp`
- `cpu-arm64/aot_unwind.hpp`
- `cpu-arm64/aot_state.hpp`
- `cpu-arm64/direct_memory.py`
- `cpu-arm64/guest_tls.py`
- `cpu-arm64/fuse_stage.py`
- `tests/test_aot_startup.py`
- `tests/test_fused.py`
- `tests/test_aot_page_protection.cpp`
- `tests/test_aot_unwind.cpp`
- `tests/test_aot_batch_memory.cpp`
- `android/CMakeLists.txt`
- root `CMakeLists.txt`

This is a targeted end-to-end source-path audit, not a claim that every line of every CPU service implementation has been reviewed. The next audit pass should trace the service/import surface and all remaining Darwin dependencies before implementation begins.
