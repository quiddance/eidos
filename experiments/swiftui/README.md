# Travel journal

Run the same Rust notebook with three different Apple presentations. Choose a mode at launch with `EIDOS_TRIAL`.

| Mode | What changes |
| --- | --- |
| `native` (default) | Eidos uses its standard controls. Text-only tabs use UIKit on iPhone and iPad and SwiftUI on Mac. |
| `inline` | SwiftUI renders the range and sort pickers. Eidos still lays out the page and handles navigation. |
| `shell` | SwiftUI also presents the tabs and Details sheet. On iPhone and iPad it owns the navigation bar. On Mac the Details button sits inside the tab. |

## Run on Mac

Run these commands from the repository root with Xcode and Rust installed.

```sh
cargo build -p eidos-cli
target/debug/eidos build experiments/swiftui --target macos --out target/swiftui-mac
python3 scripts/build.py macos target/swiftui-mac
EIDOS_TRIAL=shell target/swiftui-mac/build/Eidos.app/Contents/MacOS/Eidos
```

## Run on an iPhone or iPad simulator

Use an Apple silicon Mac with the iOS simulator runtime installed. Build the CLI as above. Set `UDID` to the identifier of a booted simulator from `xcrun simctl list devices booted`.

```sh
rustup target add aarch64-apple-ios-sim
target/debug/eidos build experiments/swiftui --target ios --out target/swiftui-ios
python3 scripts/build.py ios-simulator target/swiftui-ios
xcrun simctl install "$UDID" target/swiftui-ios/build/Eidos.app
SIMCTL_CHILD_EIDOS_TRIAL=shell SIMCTL_CHILD_EIDOS_TAB_SYMBOLS=1 \
  xcrun simctl launch --terminate-running-process "$UDID" dev.eidos.swiftuitrial
```

Repeat just the launch command to change modes. Omit `SIMCTL_CHILD_EIDOS_TAB_SYMBOLS` to compare text-only tabs with the symbol labels in `shell` mode.

## Check state across tabs

In Notes, select Day and sort by Date. Edit the draft, visit Tasks, then return to Notes. The draft should keep your edits and the summary should read “Notes · Day · Date”. Open Details and dismiss it with Done.

All modes use the same Rust page function. Each picker sends its selection back through the Eidos choice binding. In `shell` mode the three tabs are fixed. Each retains its own Eidos host and Rust state for the life of the notebook. SwiftUI tracks whether the sheet is open. Relaunching resets the notebook.
