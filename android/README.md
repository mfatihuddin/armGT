# armGT Android workspace

This directory is the Android port working root. The first target is a native Android
shared library for **arm64-v8a**, minimum API **33 (Android 13)**, compiled as **C++20**.

## Current target

`armgt_android` is built from the existing portable armGT core:

- `daemon/src/guest_memory_map.cpp`
- `daemon/src/renderer_bridge.cpp`
- `daemon/src/timeline_trace.cpp`
- `android/src/main/cpp/native_bridge.cpp`

The Java JNI façade is:

`src/main/java/org/armgt/android/NativeBridge.java`

It owns the native `RendererBridge` lifecycle and runs its command loop on a worker thread.
The bridge currently uses `backend = "headless"`; it does not claim to render GT7 frames.

## Build with Android NDK

Install Android SDK platform 35, NDK 28.2.13676358 and CMake 3.31.6, then run from
the repository root:

```bash
export ANDROID_SDK_ROOT="$HOME/Android/Sdk"
export ANDROID_NDK_HOME="$ANDROID_SDK_ROOT/ndk/28.2.13676358"
export ANDROID_CMAKE="$ANDROID_SDK_ROOT/cmake/3.31.6/bin/cmake"

"$ANDROID_CMAKE" -S android -B build/android-arm64 \
  -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a \
  -DANDROID_PLATFORM=android-33 \
  -DANDROID_STL=c++_shared \
  -DCMAKE_BUILD_TYPE=Release

"$ANDROID_CMAKE" --build build/android-arm64 --parallel 2
```

The output is `build/android-arm64/libarmgt_android.so`.

## Host regression tests

The repository's existing portable tests remain configured from the root:

```bash
cmake -S . -B build/host \
  -DCMAKE_BUILD_TYPE=Release \
  -DARMGT_BUILD_TESTS=ON \
  -DARMGT_ENABLE_SHADGT_ARM64=OFF \
  -DARMGT_BUILD_SHADGT_RENDERER=OFF

cmake --build build/host --parallel 2
ctest --test-dir build/host --output-on-failure --no-tests=error
```

## Enable GitHub Actions on this fork

GitHub does not automatically run inherited workflows on a newly created fork until the
fork owner explicitly enables them. Open the repository's **Actions** tab:

https://github.com/mfatihuddin/armGT/actions

If GitHub shows **"Workflows aren't being run on this forked repository"**, click
**"I understand my workflows, go ahead and enable them"**. Then the next push to
`android/bootstrap-ci` will trigger the workflow below. The first run recorded for this
branch currently has `conclusion=failure` with `0` jobs, so it did not compile or test
anything; do not treat that run as a code failure or a successful build.

The workflow is `.github/workflows/android-native.yml`. It builds the portable host core
and the Android arm64 JNI shared library. See [CI setup](CI_SETUP.md).

## Important scope boundary

This initial Android milestone is a real JNI/native command and guest-memory bridge, not a
complete APK and not a GPU renderer. The repository currently has no Android Gradle application,
Android Vulkan `IRendererTarget`, Android surface/swapchain integration, or Android video-out
presenter. Those pieces must be ported and tested before the app can display the game.

GitHub Actions builds this NDK shared library and separately runs the repository's existing
host CMake tests. APK Gradle tasks are intentionally not invoked until an actual Android
application module is added.
