# Platform setup

For a component catalog, [run Eidos Gallery on a device](design-systems.md#run-gallery-on-a-device). The CLI checks your setup and handles the build, installation and launch.

Run these commands from the Eidos checkout. To build your own app, replace `examples/rust-task-manager` with your package directory or `Cargo.toml` and use your [application identifier](#application-identity) in launch commands.

1. Generate native sources with `eidos-cli`. Choose a fresh output directory each time.
2. Run [`scripts/build.py`](../scripts/build.py) against that directory. It builds your Rust library in release mode and compiles the native sources with optimization.
3. Launch Tasks on [macOS](#macos), [iPhone or iPad](#iphone-and-ipad), [Windows](#windows), [Linux](#linux) or [Android](#android). For a library build, set [external startup](native-integration.md#own-the-application-startup) before generating sources and link the output into your app.

Use Rust and Python 3.10 or later on the build machine. The [getting started guide](getting-started.md) covers the Rust package setup.

## macOS

Install Xcode and its command-line tools. Select Xcode as the active developer directory.

```sh
sudo xcode-select -s /Applications/Xcode.app/Contents/Developer
cargo run -p eidos-cli -- build examples/rust-task-manager --target macos --out build/macos
python3 scripts/build.py macos build/macos
open build/macos/build/Eidos.app
```

The build uses the host Mac's architecture and requires macOS 13 or later. Local bundles receive an ad hoc signature by default. Configure a signing identity and entitlements through [Apple packaging metadata](native-integration.md#apple-signing-and-extensions). Notarization remains part of your distribution process.

## iPhone and iPad

### Run on a simulator

Use the [Xcode setup](#macos) on an Apple silicon Mac. The simulator build uses ARM64 and requires an installed iOS simulator runtime. Add the simulator target to Rust.

```sh
rustup target add aarch64-apple-ios-sim
cargo run -p eidos-cli -- build examples/rust-task-manager --target ios --out build/ios
python3 scripts/build.py ios-simulator build/ios
xcrun simctl list devices available
```

Replace `DEVICE_UDID` with the identifier of a booted simulator.

```sh
xcrun simctl install DEVICE_UDID build/ios/build/Eidos.app
xcrun simctl launch DEVICE_UDID dev.eidos.tasks
```

For iPad, use `--target ipados` and `ipados-simulator`. Both builds produce a universal UIKit app for iPhone and iPad, with iOS 16 as the minimum deployment target. UIKit supplies safe-area geometry, native touch controls, and system text sizing.

### Build for a device

For a device build, install the ARM64 iOS target.

```sh
rustup target add aarch64-apple-ios
python3 scripts/build.py ios build/ios
```

Device bundles are unsigned by default. Supply an issued provisioning profile and signing identity through [Apple packaging metadata](native-integration.md#apple-signing-and-extensions) to sign during the build. Simulator signatures cannot be used on physical devices. A device build writes to the same bundle path, so keep separate generated directories when retaining both builds.

## Windows

Install Visual Studio Build Tools with the v145 C++ toolset, Windows SDK 10.0.28000.0, Rust for MSVC and Python 3.10 or later. Use an x64 or ARM64 Developer Command Prompt that matches your Rust toolchain. MSBuild restores Microsoft.WindowsAppSDK 2.6.5 and Microsoft.Windows.CppWinRT 3.0.260818.1 from NuGet.

```bat
cargo run -p eidos-cli -- build examples/rust-task-manager --target windows --out build/windows
python scripts/build.py windows build/windows
build\windows\build\Eidos.exe
```

The standalone executable starts a WinUI 3 application. Keep its self-contained Windows App SDK files beside the executable, including the language folders. For an existing XAML tree, use the [external host](native-integration.md#mount-a-winui-surface).

### Cross-build Windows ARM64 on macOS

The cross-build uses a prepared SDK. Install the Rust target with `rustup target add aarch64-pc-windows-msvc`. Set these environment variables for [the ARM64 build helper](../scripts/winui.py).

| Variable | Directory |
|---|---|
| `EIDOS_LLVM_BIN` | Host tools including `clang-cl` and `lld-link` |
| `EIDOS_MSVC_ROOT` | SDK root containing `VC/Tools/MSVC/14.52.37025` and `Windows Kits/10` with SDK 10.0.28000.0 |
| `EIDOS_WINUI_PROVIDERS` | Matching SDK inputs with `generated/winrt` projections, `nuget/microsoft.windowsappsdk.*/2.6.5` packages and `direct` startup files |

```sh
cargo run -p eidos-cli -- build examples/rust-task-manager --target windows --out build/windows-arm64
python3 scripts/build.py windows build/windows-arm64
```

For a standalone executable, `direct` must contain the self-contained ARM64 build's generated `APP.MANIFEST`, `UNDOCKEDREGFREEWINRT-AUTOINITIALIZER.OBJ` and `WINDOWSAPPRUNTIMEAUTOINITIALIZER.OBJ`. Use the same SDK version for the projections, manifest and runtime. The cross-build produces binaries only. Stage them with the corresponding self-contained runtime, Visual C++ runtime, `Microsoft.UI.Xaml.Controls.pri` and XAML language resources such as `en-US/Microsoft.ui.xaml.dll.mui` and `en-US/Microsoft.UI.Xaml.Phone.dll.mui`.

### Run the Windows checks

To build the [embedded consumer](../scripts/check-windows-embedded.cpp) and [Tasks accessibility check](../scripts/check-windows-tasks.cpp) on macOS, run `python3 scripts/build-winui-checks.py build/winui-checks` with a new output directory. Stage the files from `embedded/build` and `task-manager/build` with the runtime. In a signed-in Windows session, run `EmbeddedCheck.exe` and `TasksCheck.exe Eidos.exe` from the corresponding directories.

## Linux

Install a C compiler, Rust, Python, `pkg-config`, and the development package for GTK 4.8 or later. On Ubuntu, install the build dependencies with APT.

```sh
sudo apt-get install build-essential pkg-config libgtk-4-dev python3
cargo run -p eidos-cli -- build examples/rust-task-manager --target linux --out build/linux
python3 scripts/build.py linux build/linux
./build/linux/build/eidos
```

Run the app within a graphical desktop session. GTK uses the session's Wayland or X11 display and accessibility services. When running remotely, use the desktop user's session environment.

## Android

Install a JDK, Android SDK platform and build tools, and an NDK. Set `ANDROID_HOME` to your SDK directory. Set `ANDROID_NDK_HOME` to select a particular NDK. Otherwise the build uses the newest installed version.

```sh
rustup target add aarch64-linux-android
cargo run -p eidos-cli -- build examples/rust-task-manager --target android --out build/android
python3 scripts/build.py android build/android
"$ANDROID_HOME/platform-tools/adb" devices
"$ANDROID_HOME/platform-tools/adb" -s DEVICE_SERIAL install -r build/android/build/Eidos.apk
"$ANDROID_HOME/platform-tools/adb" -s DEVICE_SERIAL shell am start -n dev.eidos.tasks/dev.eidos.EidosHost
```

Replace `DEVICE_SERIAL` with a serial from `adb devices`. The APK targets ARM64 devices and emulators running Android 8.0 (API 26) or later. The build script runs on macOS or Linux. It keeps a local debug signing key under `target/` so subsequent development builds can update an installed app. Keep your release signing key separate and use a release signing process before distribution.

## Application identity

Set `identifier` in `[package.metadata.eidos]` and pass the same value to `Ui::new`. Use a reverse-DNS value you control, such as `com.example.counter`. Use at least two dot-separated ASCII alphanumeric segments, each starting with a letter. A segment can contain up to 63 characters. The complete identifier can contain up to 128. The identifier distinguishes installed apps and Linux application instances. Keep it stable when updating an app.

`title`, `width`, and `height` in the package metadata describe the packaged app. Match them to the arguments passed to `Ui::new` so installation metadata and the running window agree.
