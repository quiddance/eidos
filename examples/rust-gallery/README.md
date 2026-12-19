# Eidos Gallery

[View the component definitions](src/lib.rs) or [build your own catalog](../../docs/design-systems.md#preview-your-components).

To [run on a phone or tablet](../../docs/design-systems.md#run-gallery-on-a-device), start in the Eidos checkout. Choose `android`, `ios` or `ipados`. The setup check reports missing tools, device access and signing requirements.

```sh
cargo run -p eidos-cli -- gallery --list-devices
cargo run -p eidos-cli -- gallery --target android --doctor
cargo run -p eidos-cli -- gallery --target android --device DEVICE_ID
```

For [live edits on a device](../../docs/design-systems.md#preview-live-edits-on-a-device), add `--watch` to the launch command. The phone keeps its native controls while your computer rebuilds the catalog. For example, with Apple signing configured and an iPhone connected over USB, run the following from the Eidos checkout.

```sh
cargo run -p eidos-cli -- gallery --target ios --watch --tokens examples/rust-gallery/tokens.json
```

For [live previews](../../docs/design-systems.md#reload-a-running-catalog) on macOS, Windows or Linux, run this from the repository root.

```sh
cargo run -p eidos-cli -- gallery examples/rust-gallery --watch --tokens examples/rust-gallery/tokens.json
```

Select **Seat selector**, press **Add** and edit `space.medium` in [tokens.json](tokens.json). The **Day** theme updates in place. Rename the seat selector in [src/lib.rs](src/lib.rs) and keep its `.id("booking.seats")`. The new name appears in the same window with the selected variant and seat count intact.

To build a standalone macOS app, use the regular build commands.

```sh
cargo run -p eidos-cli -- build examples/rust-gallery --target macos --out build/seat-catalog
python3 scripts/build.py macos build/seat-catalog
open build/seat-catalog/build/Eidos.app
```

For [other targets](../../docs/platforms.md), use `examples/rust-gallery` as the package and `dev.eidos.gallery` as the application identifier.

On narrow screens, tap the **Gallery** logo to open the library from the right. Pick a component or a token category to close the drawer. Tap outside it or use the close button to return to your preview. On wider screens, the library stays open on the left.

- To [reuse the built-in catalog](../../docs/design-systems.md#reuse-the-built-in-catalog), call `.builtins()` or register individual groups. Select a built-in component and open **Guide** to read the usage note and copy its Rust example.
- In **Forms**, save and revert a display name, check a partial selection or add a tag. Try **Password field** in a standalone build. In **Actions**, open the secondary menu on **Split button**. In **Feedback**, switch **Async view** to **Fail**, then choose **Retry**. See [Forms, actions and feedback](../../docs/forms-actions-feedback.md).
- In **Advanced controls**, search by city in **Combobox** or filter teams in **Multi-select**. Expand **Projects** in **Tree view** and use the arrow keys. In **Table**, choose **10,000 rows**, press **Pages** and drag the header divider. Open **Command palette** and search for “print” to find **Export PDF**. See the [guide](../../docs/advanced-controls.md) and [examples](../../crates/eidos-catalog/src/advanced.rs).
- In **Specialized controls**, edit a quantity in **Data grid**, change the length of a stay in **Date range picker**, resize the swatches in **Collection view** or reverse the order of events in **Timeline**. See the [guide](../../docs/specialized-controls.md) and [examples](../../crates/eidos-catalog/src/specialized.rs).
- In **Overlays**, try [popup menus, a popover, a dialog, a sheet and a toast](../../crates/eidos-catalog/src/overlays.rs). Rename a draft, cancel the edit and reopen the dialog. Press and hold or right-click **Travel journal** in **Context menu**. Compare **Timed** and **Persistent** in **Toast**. See the [overlay guide](../../docs/overlays.md) for the APIs.
- In **Application structure**, try the [six navigation examples](../../crates/eidos-catalog/src/navigation.rs). Edit a draft under **Tabs**, switch away and return. Open **Navigation split view → Three panes** and resize the window while editing. In **Toolbar**, try the overflow menu at phone width. See the [navigation guide](../../docs/navigation.md) for the APIs and platform behavior.
- Open **Everyday controls** to test [fields, search, icon buttons, segments, tooltips and badges](../../crates/eidos-catalog/src/everyday.rs). Try **Field → Invalid**, correct the address and toggle **Required**. In **Number field**, use the step buttons, type a value or change the inspector slider. All three edit the same signal.
- Open **Foundations → Button** to try a native button with a symbol and title. Compare the variants, toggle **Enabled** and watch the activation count. Check **Icons** and **Anchored layout** on different platforms. See the [source](../../crates/eidos-catalog/src/foundations.rs) and [platform design guide](../../docs/platform-design.md).
- In **Seat selector**, use **Add** or drag the **Quantity** slider. Toggle **Locked** to disable both preview buttons. **Reset** restores the selected variant.
- Select **Compare** to try the available, full and locked states independently.
- Switch between **Day** and **Night**. Open **Tokens** below the preview to see which names the component reads.
- Choose **Design tokens** in the sidebar to browse the [whole theme](tokens.json). Compare the gaps under **Spacing**, inspect **Corner radius** or search for a font family under **Typography**.
- Choose **Order total** to edit numeric values or **Notice** to try a color picker and a custom editor.

Run `cargo test -p eidos-gallery` to check the interaction flows without launching a native window.
