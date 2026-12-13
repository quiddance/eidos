# Chromium browser hosts

The [Rust browser](../../examples/rust-browser/README.md) needs a host that starts Chromium and runs its event loop. Eidos lays out the toolbar and the page container. A native extension attaches the page and forwards navigation events to Rust.

Use a matching Aven Chromium engine and bridge. The [macOS example](results/macos.json) uses Chromium 158.0.8127.18 and bridge version 40. These instructions assume you already have the engine build. Run the commands from the Eidos repository root.

The example supports one tab. You can enter an address, navigate through history, reload or stop a page and close or reopen the tab. Your application must handle downloads, permission prompts, browser extensions and distribution packaging.

## macOS

Gather the engine output directory, application bundle and matching `AvenBridge.h`. Component libraries can sit inside the bundle or beside it. The first [build_keychain.py](macos/build_keychain.py) command checks the libraries against the engine output and writes a build plan. The second uses that plan to relink the component with a separate Eidos Keychain identity. Keep the output outside the engine tree.

```sh
python3 experiments/chromium/macos/build_keychain.py \
  --engine-out /path/to/chromium/out/aven-macos \
  --app /path/to/Aven.app \
  --out build/eidos-keychain
python3 experiments/chromium/macos/build_keychain.py \
  --engine-out /path/to/chromium/out/aven-macos \
  --app /path/to/Aven.app \
  --out build/eidos-keychain --build
```

Use [run.py](macos/run.py) to build and launch an isolated copy of the browser.

```sh
python3 experiments/chromium/macos/run.py \
  --engine-app /path/to/Aven.app \
  --bridge-header /path/to/AvenBridge.h \
  --engine-library build/eidos-keychain/libchrome_dll.dylib \
  --out build/eidos-browser-macos
```

Use a fresh output directory on APFS. The runner copies the bundle and component libraries without hard links, replaces the copied UI and engine libraries, and signs the result locally. The source engine bundle stays intact. Chromium helper processes need permission to start, so run the browser outside a restrictive development-process sandbox.

Add `--build-only` to prepare the bundle without launching it. Open `build/eidos-browser-macos/Aven.app` from Finder afterward. To rebuild an existing copy, quit that browser and pass `--reuse`. To launch the copy without recompiling, omit `--engine-library` and pass both `--reuse` and `--launch-only`.

The launcher stores its profile and private home under `~/Library/Application Support/Eidos Browser/`. Its Keychain identity is separate from Aven. The bundle contains the local pages used as the initial browser content. Closing the window requests normal engine shutdown. The host detaches its pages during shutdown.

The Mac adapter waits for the engine to confirm its direct-network routes before loading a page. A rejected configuration appears as an error in the browser. Closing a tab disposes it immediately, without asking about unsaved changes. Quitting the app uses the engine's close-confirmation flow.

## Linux with GTK 4 and X11

The Linux adapter creates Chromium's X11 child directly under the GTK window. It updates the child position and scale after GTK allocation and forwards focus and visibility. A Wayland desktop can run this host through Xwayland. The adapter requires an X11 surface.

The build uses a prepared Aven Chromium tree with an existing `out/aven-linux-arm64` component build. The commands below run on macOS with that tree's host Clang, LLD, and ARM64 Linux sysroot. Install the Rust `aarch64-unknown-linux-gnu` target and host `pkg-config` first.

```sh
python3 experiments/chromium/linux/prepare_engine.py \
  /path/to/chromium/src build/eidos-browser-engine
python3 experiments/chromium/linux/build_engine.py \
  build/eidos-browser-engine/plan.json
python3 experiments/chromium/linux/build_ui.py \
  --clang /path/to/chromium/src/third_party/llvm-build/Release+Asserts/bin/clang \
  --sysroot /path/to/chromium/src/build/linux/debian_bullseye_arm64-sysroot \
  --out build/eidos-browser-ui
python3 experiments/chromium/linux/stage_runtime.py \
  /path/to/chromium/src/out/aven-linux-arm64 \
  build/eidos-browser-engine \
  build/eidos-browser-ui/libEidosChromiumUI.so \
  build/eidos-browser-runtime
```

The engine overlay and staged runtime must be outside the source Chromium tree. Staging uses a fresh destination and copies the matching component libraries and resources. It does not rebuild the source engine in place.

On an ARM64 Linux desktop with GTK 4 and X11 or Xwayland, install the staged runtime into a dedicated application directory and launch it.

```sh
python3 experiments/chromium/linux/run_guest.py \
  /path/to/eidos-browser-runtime --destination "$HOME/eidos-browser"
python3 experiments/chromium/linux/install_launcher.py --desktop
```

The launcher is `~/eidos-browser/launch`. The `--desktop` flag also adds an application-menu entry. By default, the browser uses `~/eidos-browser/profile` and does not enable remote debugging. It opens the bundled local page from `~/eidos-browser/runtime/pages/`. Set `EIDOS_BROWSER_HOME` to choose another initial URL.

Chromium's Linux sandbox must be usable at the installed executable path. On Ubuntu systems that restrict unprivileged user namespaces, an administrator must authorize that exact executable through AppArmor. The supplied [AppArmor profile](linux/eidos-browser.apparmor) names `/home/parallels/eidos-browser/runtime/chrome`. Review and adjust that path for another installation before installing the profile. The accompanying [install_sandbox.py](linux/install_sandbox.py) requires root and refuses to overwrite an existing profile. Keep Chromium's sandbox enabled.

## Application integration

The Rust crate declares an external host on every target. A standard Eidos build produces an embeddable host library. The surrounding application must register version 2 of `dev.eidos.experimental.chromium.page` and own the engine's lifetime. See the [example's binary contract](../../examples/rust-browser/README.md#native-contract).

The supplied engine adapters cover macOS and Linux X11. Windows, iOS, iPadOS, and Android need their own Chromium engine and surface adapters before they can run this browser. Apple mobile engine entitlements and store distribution are separate platform requirements.
