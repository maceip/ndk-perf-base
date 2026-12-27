# NDK App Template

This is a template application that configures a bit more than the new project
wizard in Android Studio. The differences are:

- Better default gitignore
- A gitattributes file
- Includes testing support
- Removed empty proguard config
- Updated out of date dependencies
- A less cluttered CMakeLists.txt
- Added a version script to protect the app's symbol visibility
- Uses `RegisterNatives` via `JNI_OnLoad` instead of name-based lookups
- Added C++ unit tests
- Enable clang-tidy
- Builds with pre-release versions of Gradle, the Android Gradle plugin, Kotlin
  and the NDK. Versions are in `gradle/libs.versions.toml`,
  `gradle/wrapper/gradle-wrapper.properties` and `app/build.gradle.kts`
- Enables Kotlin's experimental language features. `LanguageFeaturesTest` has
  working examples
- Compiles release builds for link-time optimization
- The app is a canvas that recognizes the digit you draw on it. It draws with
  Vulkan on its own thread, and tells Android how long each frame is allowed to
  take
- Adds a matrix multiply that picks between SME2 and NEON when it runs. The
  digit network uses it
- Adds native benchmarks. Run them on a connected arm64 device with
  `./benchmark.sh`
- Adds `./gradlew checkNative`, which finds problems with native code before you
  release it. Other apps can use it too, see below

The build needs JDK 21 or newer, and the app needs Android 7.0 (API 24) or newer.
Drawing needs Vulkan 1.3; without it, the app says so.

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

## Forking the template

You should change the following after forking this template:

1. Change the project name using the `rootProject.name` property in
   `settings.gradle.kts`.
2. Update the `groupId` and `applicationId`. `git grep com.example` and
   `git grep -i myapplication` to find places to update. You'll also need to
   rename and `com/example/myapplication` directories to match your new IDs, and
   update the argument to `env->FindClass` and the signature of `create` in
   `JNI_OnLoad`.
3. Update the CMake `project` name in `CMakeLists.txt`.
4. (Optional) Relicense the project if you don't want your code covered by Zero
   Clause BSD.

## Checking native code before a release

With a phone connected, `./gradlew checkNative` answers three questions. Each
also has a task of its own:

- `checkPageSizes`: will Google Play accept it? This names every native library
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

## How to use this template in Android Studio

Open Android Studio and open this directory when selecting a project.

## How to use this template in Visual Studio Code

Warning: I struggled a lot to get this to work, and wasn't happy with the
result. The C++ features are annoying to keep working, and I didn't find any
answers about how to work with Kotlin or even Java in Android projects. Please
send a PR if you figure out better instructions.

Open VSCode and open this directory to create the workspace.

Install the
[C++](https://marketplace.visualstudio.com/items?itemName=ms-vscode.cpptools)
extension.

The C++ extension needs the `compile_commands.json` file that is generated by
CMake during the build, so build the project once to prepare that for the
editor: `./gradlew assemble`.

Next you need to configure VSCode to use the generated `compile_commands.json`
file. If you open a C++ file in the app project, VSCode may pop up a dialog in
the bottom right of the window that will do that for you. If it doesn't, you can
configure it manually:

1. Run `find app/.cxx -name compile_commands.json` to find the fils that were
   generated.
2. Open the C/C++: Edit Configurations (UI) window (ctrl+shift+P or cmd+shift+P
   on macOS, then search for that)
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

Warning: The output location of `compile_commands.json` is not stable because
AGP uses a hash of the CMake commands as part of the output directory as a way
to share objects between identical build variants. This means that you may need
to repeat these steps if you change your build.gradle.kts file. If the `find`
command above is showing more than one hash for each CMake build type, you'll
need to do a clean build and then rebuild to determine which path is the correct
one. See https://issuetracker.google.com/232986281 for more information.
