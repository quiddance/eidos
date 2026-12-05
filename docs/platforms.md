# Platform setup

Run compiler commands from the Eidos checkout. Each command below uses the Tasks package; substitute another application directory or `Cargo.toml` to build your app. Choose a new output directory when generating source again.

The native build script compiles the Rust application in release mode and enables optimization for generated native code.

## macOS

Install Xcode, its command-line tools, Rust, and Python 3.10 or later. Select Xcode as the active developer directory:

```sh
sudo xcode-select -s /Applications/Xcode.app/Contents/Developer
cargo run -p eidos-cli -- build examples/rust-task-manager --target macos --out build/macos
python3 scripts/build.py macos build/macos
open build/macos/build/Eidos.app
```

The build uses the host Mac's architecture and requires macOS 13 or later. Local bundles receive an ad hoc signature by default. Configure a signing identity and entitlements through [Apple packaging metadata](native-integration.md#apple-signing-and-extensions). Notarization remains part of your distribution process.

## iPhone and iPad

The simulator build uses Apple Silicon and requires an installed iOS simulator runtime. Add the Rust target:

```sh
rustup target add aarch64-apple-ios-sim
cargo run -p eidos-cli -- build examples/rust-task-manager --target ios --out build/ios
python3 scripts/build.py ios-simulator build/ios
xcrun simctl list devices available
```

Install the resulting bundle on a booted simulator by replacing `DEVICE_UDID` with its identifier:

```sh
xcrun simctl install DEVICE_UDID build/ios/build/Eidos.app
xcrun simctl launch DEVICE_UDID dev.eidos.tasks
```

For iPad, use `--target ipados` and `ipados-simulator`. Both builds produce a universal UIKit app for iPhone and iPad, with iOS 16 as the minimum deployment target. UIKit supplies safe-area geometry, native touch controls, and system text sizing.

To compile for a physical device:

```sh
rustup target add aarch64-apple-ios
python3 scripts/build.py ios build/ios
```

Device bundles are unsigned by default. Supply an issued provisioning profile and signing identity through [Apple packaging metadata](native-integration.md#apple-signing-and-extensions) to sign during the build. Simulator signatures cannot be used on physical devices. A device build writes to the same bundle path, so keep separate generated directories when retaining both builds.

## Windows

Install Visual Studio Build Tools with C++ support and the Windows SDK, a Rust MSVC toolchain, and Python 3.10 or later. Open a Developer Command Prompt for the architecture of your Rust toolchain.

```bat
cargo run -p eidos-cli -- build examples/rust-task-manager --target windows --out build/windows
python scripts/build.py windows build/windows
build\windows\build\Eidos.exe
```

The adapter uses Win32 controls and per-monitor DPI awareness. The native compiler and Rust target must agree on architecture.

## Linux

Install a C compiler, Rust, Python, `pkg-config`, and the development package for GTK 4.8 or later. On Ubuntu:

```sh
sudo apt-get install build-essential pkg-config libgtk-4-dev python3
cargo run -p eidos-cli -- build examples/rust-task-manager --target linux --out build/linux
python3 scripts/build.py linux build/linux
./build/linux/build/eidos
```

Run the app within a graphical desktop session. GTK uses the session's Wayland or X11 display and accessibility services. When running remotely, use the desktop user's session environment.

## Android

Install a JDK, Android SDK platform and build tools, and an NDK. Set `ANDROID_HOME` to your SDK directory. Set `ANDROID_NDK_HOME` to select a particular NDK; otherwise the build uses the newest installed version.

```sh
rustup target add aarch64-linux-android
cargo run -p eidos-cli -- build examples/rust-task-manager --target android --out build/android
python3 scripts/build.py android build/android
"$ANDROID_HOME/platform-tools/adb" devices
"$ANDROID_HOME/platform-tools/adb" -s DEVICE_SERIAL install -r build/android/build/Eidos.apk
"$ANDROID_HOME/platform-tools/adb" -s DEVICE_SERIAL shell am start -n dev.eidos.tasks/dev.eidos.EidosHost
```

The APK targets ARM64 devices and emulators running Android 8.0 (API 26) or later. The build script runs on macOS or Linux. It keeps a local debug signing key under `target/` so subsequent development builds can update an installed app. Keep your release signing key separate and use a release signing process before distribution.

## Application identity

Set `identifier` in `[package.metadata.eidos]` and pass the same value to `Ui::new`. Use a reverse-DNS value you control, such as `com.example.counter`. Use at least two dot-separated ASCII alphanumeric segments, each starting with a letter. A segment can contain up to 63 characters; the complete identifier can contain up to 128. The identifier distinguishes installed apps and Linux application instances. Keep it stable when updating an app.

`title`, `width`, and `height` in the package metadata describe the packaged app. Match them to the arguments passed to `Ui::new` so installation metadata and the running window agree.

Windows character shortcuts require Windows 10 version 1607 or later. An embedded host must expose an accurate supported Windows version through its application manifest; otherwise character shortcuts remain unhandled to preserve native dead-key state.
