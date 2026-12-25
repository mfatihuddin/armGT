# GitHub Actions setup for the armGT Android branch

Repository: https://github.com/mfatihuddin/armGT
Working branch: `android/bootstrap-ci`
Workflow: `.github/workflows/android-native.yml`

## Enable fork workflows

Open:

https://github.com/mfatihuddin/armGT/actions

GitHub can disable workflows automatically when a repository is forked. If the Actions
page shows **"Workflows aren't being run on this forked repository"**, click the green
button:

**I understand my workflows, go ahead and enable them**

You can also inspect repository policy at:

https://github.com/mfatihuddin/armGT/settings/actions

Under **Actions permissions**, allow GitHub-hosted actions and reusable workflows. The
workflow uses public actions `actions/checkout@v4`, `actions/setup-java@v4`,
`android-actions/setup-android@v3`, and `actions/upload-artifact@v4`.

No secrets, signing keys, or write permissions are required. The workflow token only needs
read access to repository contents.

## Trigger the build

After enabling workflows, a new push to `android/bootstrap-ci` triggers
`.github/workflows/android-native.yml`. You can also use GitHub's **Run workflow** control
when the workflow is available in the Actions UI.

Open the workflow here:

https://github.com/mfatihuddin/armGT/actions/workflows/android-native.yml

## First run diagnosis

The first push produced:

- workflow run ID: `51742687456`
- event: `push`
- branch: `android/bootstrap-ci`
- conclusion: `failure`
- jobs returned by GitHub: `0`
- downloaded job logs: unavailable because no job was created

Therefore the first run did **not** configure CMake, compile C++, run CTest, invoke NDK,
or produce an artifact. It is not evidence that the C++ changes compiled or failed.
Enable fork workflows and let a new push start a real run.

## What this workflow currently verifies

1. Linux host CMake build and the repository's existing CTest suite.
2. Android NDK CMake configure/build for `arm64-v8a`, API 33.
3. ELF architecture, PT_LOAD entries, JNI_OnLoad export, and absence of known Apple-only
   undefined symbols.
4. Upload of `libarmgt_android.so` as a GitHub Actions artifact.

It does **not** build an APK. The current repository does not yet contain a Gradle Android
application module. It also does not yet contain an Android Vulkan `IRendererTarget`,
surface/swapchain, or video-out presenter. Those are explicit future porting tasks.
