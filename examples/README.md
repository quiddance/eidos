# Interactive apps

The review set uses native controls on macOS, iPhone, iPad, Windows, Linux and Android. Each app has its own identifier. Most examples keep state in memory; System Services also stores application preferences.

| App | Try it | Identifier |
| --- | --- | --- |
| Eidos Virtual Records | Choose a million records, jump to Last, expand a row, edit Row text, filter even records, reverse the order and narrow the viewport. Row heights follow the native text measurement. | `dev.eidos.virtualrecords` |
| Eidos Drawing Studio | Select a chart bar by pointer or Previous/Next. Turn off Interactive chart, choose 100, 1,000 or 10,000 drawing groups, then shift the retained scene. | `dev.eidos.drawingstudio` |
| [Eidos Interaction Lab](rust-interaction-lab/README.md) | Move, scale and rotate the canvas artwork with native gestures or labeled controls. Observe contact IDs and compare canvas manipulation with parent scrolling. | `dev.eidos.interactionlab` |
| [Eidos Transfer Lab](rust-transfer-lab/README.md) | Drag text or a generated file to the target, change its byte limit, cancel a pending drop and share a received file. | `dev.eidos.transferlab` |
| Eidos State Lab | Change independent counters, switch the observed counter, batch a name change, reorder keyed counters and unmount/remount the local panel. | `dev.eidos.statelab` |
| Eidos Tasks | Add tasks, edit text, filter, reorder, complete and remove them. | `dev.eidos.tasks` |
| Eidos Profile | Enter a name and email, accept the terms, reveal optional notes, submit and reset. Submission is local; it sends no network request. | `dev.eidos.profile` |
| Eidos Accounts | Change account data and inspect the derived dashboard totals. | `dev.eidos.dashboard` |
| Eidos Focus Lab | Request focus for native controls, disable a target and remove a conditional field. | `dev.eidos.focuslab` |
| Eidos Environment Lab | Observe native preferences, switch the custom palette and start or stop a motion-aware progress preview. | `dev.eidos.environmentlab` |
| Eidos Image Gallery | Share PNG/JPEG sources, change fit, remount views and open an image file. | `dev.eidos.imagegallery` |
| [Eidos Editor Lab](rust-editor-lab/README.md) | Edit Unicode text, format selections and observe native composition. | `dev.eidos.editorlab` |
| [Eidos Picker Lab](rust-picker-lab/README.md) | Choose dates, times and RGB colors, then change the allowed bounds. | `dev.eidos.pickerlab` |
| [Eidos Split Lab](rust-split-lab/README.md) | Resize nested panes and retain edited documents through collapse and restoration. | `dev.eidos.splitlab` |
| Eidos Controls Lab | Change fractional ranges, reorder choices and switch native progress modes. | `dev.eidos.controlslab` |
| Eidos Native Studio | Change a platform slider, disable it, and unmount or remount its native extension. | `dev.eidos.nativestudio` |
| Eidos Async Catalog | Load records on a worker, inspect progress, cancel, replace a request, and retry a failure. | `dev.eidos.asynccatalog` |
| Eidos System Services | Copy and paste text, save and load preferences across relaunch, open a URL, inspect capabilities and cancel a scoped read. | `dev.eidos.systemservices` |
| Eidos Layout Lab | Resize the native viewport, switch grid columns, span a card, wrap rows and position an overlay. | `dev.eidos.layoutlab` |
| Eidos Appearance | Change the custom theme, disable the preview button and restore native defaults. | `dev.eidos.appearance` |

See the [editing guide](../docs/editing.md) for editor ranges, picker values and split geometry.

See the [interaction guide](../docs/interactions.md) for gesture options, transfer bounds and platform behavior.

The [Eidos Browser](rust-browser/README.md) example uses a separate Chromium host and includes local pages with links, forms and scrolling content. It is not part of the review-app launcher.

## Build and open

Run commands from the repository root after completing the platform setup in the [main README](../README.md). The launcher builds the selected apps using the current compiler and native templates. Artifacts and a JSON catalog containing launch arguments go in `build/review-apps/<target>/`.

```sh
python3 scripts/review-apps.py macos
open 'build/review-apps/macos/Eidos Virtual Records.app'
```

Select individual apps with repeated `--app` arguments:

```sh
python3 scripts/review-apps.py macos --app virtual-records --app drawing-studio
```

For iPhone or iPad, use a booted simulator UDID from `xcrun simctl list devices booted`. Installation preserves the app's identifier.

```sh
python3 scripts/review-apps.py ios-simulator --device IPHONE_UDID
python3 scripts/review-apps.py ipados-simulator --device IPAD_UDID
xcrun simctl launch IPHONE_UDID dev.eidos.virtualrecords
```

For Android, put the SDK's `platform-tools` on `PATH` and use a serial from `adb devices`:

```sh
python3 scripts/review-apps.py android --device ANDROID_SERIAL
adb -s ANDROID_SERIAL shell am start -n dev.eidos.virtualrecords/dev.eidos.EidosHost
```

Build Linux apps on Linux with GTK 4 development packages installed. Build Windows apps in a Visual Studio developer shell with the Rust MSVC toolchain available.

```sh
python3 scripts/review-apps.py linux
'build/review-apps/linux/Eidos Virtual Records'
```

```powershell
python scripts/review-apps.py windows
& 'build/review-apps/windows/Eidos Virtual Records.exe'
```

Replace the app name or identifier to open another app. On mobile, installed apps also appear in the launcher. Windows and Linux binaries can be opened from their output directory.

## Virtual records behavior

Jump uses a zero-based index in the current filtered order. First and Last navigate to its endpoints. Row text updates every mounted row and is also used when another row scrolls into view. Longer text and expanded rows change the measured height; there is no per-record height table in the app.

Expansion belongs to a stable record ID, so it survives scrolling away and returning. Filtering or reversal preserves the visible record when it still exists. Only visible rows and a small overscan margin have native controls. Unmeasured rows use an estimate until they are mounted.
