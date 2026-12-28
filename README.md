<p align="center">
  <img src="docs/masthead.png" width="100%" alt="ndk-perf-base — a native Android app template that recognizes the digit you draw">
</p>

# Android NDK performance template

Draw a digit and the app recognizes it on the device. The Kotlin UI calls C++20
through registered JNI methods. A dedicated thread renders with Vulkan 1.3 when
available and draws into a CPU window buffer otherwise. Both renderers use the
same recognition code and retain strokes across rotation.

**[Use this template](https://github.com/maceip/ndk-perf-base/generate)** ·
**[The illustrated page](https://maceip.github.io/ndk-perf-base/)** ·
**[Hyperbionic](https://github.com/rpmred/hyperbionic/tree/main/research/ndk-perf)**

---

## Start a project

Use **Use this template** on GitHub and select the default branch. Clone your new
repository, then run these commands from its root with Python 3 and JDK 21.

```sh
python3 tools/rename_project.py --name "Ink Example" --package dev.ink.example --dry-run
python3 tools/rename_project.py --name "Ink Example" --package dev.ink.example
./gradlew :app:assembleDebug
```

Choose your own name and lowercase reverse-domain package. The script updates
the app label, Gradle and CMake project names, namespace, application ID, Kotlin
sources and tests, XML view class and JNI lookup strings. It leaves the reusable
plugin ID and the native library name alone. Run it before custom edits, review
the moved files with `git status` and commit the changes. Open the root directory
in Android Studio.

The app supports Android 7.0 (API 24) and later. The build uses preview tools
and experimental Kotlin features. See `LanguageFeaturesTest` for examples.

## Toolchain

| Component           | Version                        | Set in                                     |
| ------------------- | ------------------------------ | ------------------------------------------ |
| Android Gradle      | 9.7.0-alpha01                  | `gradle/libs.versions.toml`                |
| Kotlin              | 2.5.20-Beta1 (built in to AGP) | `gradle/libs.versions.toml`                |
| Gradle              | 9.10.0-milestone-3             | `gradle/wrapper/gradle-wrapper.properties` |
| JDK used in CI      | 21                             | `.github/workflows/build.yml`             |
| App JVM target      | 21                             | `app/build.gradle.kts`                     |
| NDK                 | r31 beta 1 (31.0.16996043)     | `app/build.gradle.kts`                     |
| CMake               | 4.4.5                          | `app/build.gradle.kts`                     |
| Compile SDK         | 37.2                           | `app/build.gradle.kts`                     |
| Target / min SDK    | 37 / 24                        | `app/build.gradle.kts`                     |

If the beta NDK license is missing, install the package with
`sdkmanager --channel=1 "ndk;31.0.16996043"` and accept the license.

## Tests and packaging

| Command | What it checks |
| --- | --- |
| `./gradlew check checkPageSizes` | Lint, host tests and 16 KB alignment of release libraries |
| `./gradlew -p native-checks test` | The reusable Gradle plugin |
| `./gradlew :app:assembleRelease && python3 tools/check_release.py` | Build an unsigned release APK and check it for test code |
| `./gradlew :app:connectedDebugAndroidTest` | UI, rotation, digit recognition, JNI and C++ on a connected device |
| `./gradlew -PforceSoftwareRenderer=true :app:connectedDebugAndroidTest` | Same suite with CPU rendering forced |

Only debug and releaseCheck include the native test library. The release build
uses link-time optimization and limits exported symbols with a version script.
The `releaseCheck` variant uses the debug signing key for device tests.

GitHub Actions runs the device suite on API 29 with a renamed app and forced
CPU rendering, and API 35 with automatic renderer selection. Both jobs publish
test results. For an additional Firebase Test Lab run on pushes, configure the
`FIREBASE_PROJECT_ID` repository variable and `FIREBASE_KEY` secret and choose
an available device in the workflow.

## Performance

On an arm64 device, run `./benchmark.sh` to measure the native kernels.
The digit network uses a single-row NEON kernel on arm64. Larger matrix
multiplications can use SME2 when supported. The benchmarks include both
network layer shapes and square matrices. Other architectures use portable C++.

The Linux guest runtime, third-party patches and device benchmarks now live in
[Hyperbionic](https://github.com/rpmred/hyperbionic/tree/main/research/ndk-perf).
The [research branch](https://github.com/maceip/ndk-perf-base/tree/research/hyperbionic)
preserves the original runtime and patch history. The template builds independently.

## Checking native code before a release

With a phone connected, `./gradlew checkNative` answers three questions. Each
also has a task of its own:

- `checkPageSizes`: This names every native library
  that doesn't work with 16 KB pages, and the dependency it comes from. It
  doesn't need a phone, so it also runs on GitHub.
- `compareNativeBenchmarks`: did it get slower? This builds the commit where your
  branch left `main` and takes turns running both versions. Anything that looks
  different is measured again before it counts. To see what your uncommitted
  changes do, use `-PnativeChecks.baseline=HEAD`.
- `checkReleaseOnDevice`: does the release build work? This runs the device tests
  on release code instead of debug code. It also reports mistakes in how the app
  uses Vulkan, by temporarily changing the phone's GPU debugging settings.

The checks are a Gradle plugin in `native-checks`. It isn't published anywhere
yet. To use it in another app, run
`./gradlew -p native-checks publishToMavenLocal`, add `mavenLocal()` to the
repositories in `pluginManagement`, and then:

```kotlin
plugins {
    id("io.github.maceip.native-checks") version "0.1.0"
}

nativeChecks {
    vulkanValidation = true // If the app uses Vulkan.
    benchmarks {
        target = "my_benchmarks" // A CMake executable that uses Google Benchmark.
    }
}
```

It was tested with version 9.7.0-alpha01, 9.5.3 and 8.13.2 of the Android Gradle
plugin. It only checks apps, not libraries.

## Changing the shaders or the network

The compiled shaders and the trained network are checked in, so building the app
doesn't need any extra tools. After changing a file in `app/src/main/cpp/shaders`
run `tools/compile_shaders.sh`. To train the network again, run
`uv run tools/train_digits.py`. It learns from
[MNIST](https://github.com/cvdfoundation/mnist) and from
[Pen-Based Recognition of Handwritten Digits](https://archive.ics.uci.edu/dataset/81/pen+based+recognition+of+handwritten+digits)
by E. Alpaydin and F. Alimoglu (CC BY 4.0), which the test samples are from too.

## How to use this template in Visual Studio Code

> **Warning.** I struggled a lot to get this to work, and wasn't happy with the
> result. The C++ features are annoying to keep working, and I didn't find any
> answers about how to work with Kotlin or even Java in Android projects. Please
> send a PR if you figure out better instructions.

Open VSCode and open this directory to create the workspace.

Install the
[C++](https://marketplace.visualstudio.com/items?itemName=ms-vscode.cpptools)
extension.

The C++ extension needs the `compile_commands.json` file that is generated by
CMake during the build, so build the project once to prepare that for the
editor: `./gradlew assemble`.

Next you need to configure VSCode to use the generated `compile_commands.json`
file. If you open a C++ file in the app project, VSCode may pop up a dialog in
the bottom right of the window that will do this for you. If it doesn't, you
can configure it manually:

1. Run `find app/.cxx -name compile_commands.json` to find the fils that were
   generated.
2. Open the C/C++: Edit Configurations (UI) window (ctrl+shift+P or cmd+shift+P
   on macOS, then search for that).
3. (Optional) Add a new configuration for this build type, such as
   `Android Debug arm64-v8a` (the name doesn't have any special meaning, it's
   just for your benefit).
4. Expand the "Advanced" settings
5. Set the "Compile commands" field to the path of the `compile_commands.json`
   file.

In either case, you'll have multiple `compile_commands.json` files to choose
from; one per CMake build type and ABI combo. For example, you'll have
`RelWithDebInfo/<some hash>/arm64-v8a` and `Debug/<some hash>/x86`. Pick
whichever is appropriate for the config you're testing.

> **Warning.** The output location of `compile_commands.json` is not stable
> because AGP uses a hash of the CMake commands as part of the output directory
> as a way to share objects between identical build variants. This means that
> you may need to repeat these steps if you change your build.gradle.kts file.
> The `find` command above is showing more than one hash for each CMake build
> type, you'll need to do a clean build and then rebuild to determine which path
> is the correct one. See https://issuetracker.google.com/232986281 for more
> information.

---

<sub>Zero Clause BSD. Originally derived from
[Dan Albert's NDK app template](https://github.com/DanAlbert/ndk-app-template).</sub>
