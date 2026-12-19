# Building an Eidos app

An Eidos app is a Rust library. Its factory builds the first view and returns a `Ui`. Native controls stay mounted as the user works. In this counter, a click changes the label without rebuilding the button.

```rust
use eidos::{signal, style, ui, Ui};

fn app() -> Ui {
    let mut ui = Ui::new("Counter", "com.example.counter", 360., 180.);
    let count = signal(0);
    ui! { ui,
        column(padding: 24, gap: 12) {
            text({
                let count = count.clone();
                move || format!("Count: {}", count.get())
            }).style(|| style! { font_size: 24, foreground: 0x174d75ffu32 });
            button("Add one", move || count.update(|value| *value += 1));
        }
    }
    ui
}

eidos::app!(app);
```

For a complete Cargo manifest, a test and platform build commands, follow [Build your first Eidos app](../../docs/getting-started.md). To add a Rust view to an existing app, use [native integration](../../docs/native-integration.md).

## State and ownership

The button takes ownership of one signal handle. The label takes a clone so it can read the same value on each update. [Signals, memos and effects](../eidos-state/README.md) explains when each closure runs.

Use `signal(value)` for writable state, `memo(move || value)` for derived state, and `effect(move || { ... })` for side effects. A signal can hold a number, a string, a struct, an enum or a collection. Clone a handle to share the same state with another closure.

`get()` returns a cloned value. `with()` borrows a value for a closure. `set()` replaces it. `update()` edits a copy. `batch()` groups writes so observers see the completed update. Use `untrack()` when a read should not subscribe the current observer.

The app factory owns a reactive scope. Conditional sections and keyed rows own child scopes. Removing a section disposes its observers, event callbacks, and registered `on_cleanup` callbacks. A signal can outlive a section when another part of the app retains its handle.

## Native primitives

Use the same `Ui` to mix `ui!` blocks and builder calls. A function taking `&mut Ui` can build a reusable section anywhere in a layout.

`column`, `row`, and `scroll` accept nested content. `scroll` supplies one content column internally, so its body can contain several elements. Give it a height or a flex allocation to create a bounded viewport.

`text` accepts a static literal in `ui!`, or a closure returning `String`. `button` accepts a label and click closure. `input` binds a `Signal<String>` and requires an accessible label. `toggle` binds a `Signal<bool>` and accepts its visible label. Native editing, selection, focus, and control accessibility remain with the platform.

```rust
use eidos::{signal, ui, Ui};
let mut ui = Ui::new("Form", "dev.example.form", 640., 480.);
let name = signal(String::new());
let subscribed = signal(false);
ui! { ui,
    column(gap: 12) {
        input("Name", name.clone());
        toggle("Subscribe", subscribed.clone());
        text(move || format!("Hello, {}", name.get()));
    }
}
```

Use `text("Title")` for a literal inside the macro. The builder equivalent is `ui.text(|| "Title".to_owned())`. Use a `rust { ... }` block inside the macro for a loop or a local binding.

Most control builders return an `Element`. Use its `.style(...)` method to bind layout or appearance to a signal. For controls with a range, selected item or progress value, see [native controls](../../docs/controls.md).

## Conditional sections and keyed collections

| What changes? | Builder | What survives? |
| --- | --- | --- |
| A field appears and disappears | `show_when` | Values you keep outside the branch |
| A bounded collection changes order | `for_each_keyed` | Each retained key's controls and local state |
| A large list scrolls | [`virtual_list`](#variable-height-virtual-lists) | Mounted rows and any data you keep in the model |

`show_when(condition, build)` mounts content while its condition is true. Closing the section disposes its subscriptions. Opening it runs the builder again. Create the signal outside the section if the value needs to survive.

`for_each_keyed(items, key, render)` retains native rows by key. The renderer receives a `Signal<T>` containing the current item. Replacing an item with the same key updates that signal without rebuilding the row. Reordering moves existing controls and preserves row-local state. Duplicate keys are rejected before changing the tree.

```rust
use eidos::{signal, Ui};
let mut ui = Ui::new("List", "dev.example.list", 640., 480.);
let tasks = signal(vec![(1, "First task".to_string())]);
ui.for_each_keyed(
    {
        let tasks = tasks.clone();
        move || tasks.get()
    },
    |task| task.0,
    |ui, task| {
        ui.text(move || task.get().1);
    },
);
tasks.update(|rows| rows[0].1 = "Buy coffee".into());
```

The row with key `1` now displays **Buy coffee**. Use a stable identifier for each key. If you use the position in a sortable list, the state will follow the position when the user sorts. See [dynamic grids](../../docs/layout.md#change-the-items-in-a-grid) to lay out keyed items in several columns.

## Shared styles

Use `style!` for [layout](../../docs/layout.md) and appearance. Shared properties have the same name on every platform. Each time a style closure runs, its result replaces the previous style. Omit a property to restore its default. For example, if a button must stay 120 units wide while its color changes, include `width: 120` in every result.

| Property | Value |
| --- | --- |
| `gap`, `padding`, `grow`, `shrink` | Nonnegative number |
| `width`, `height` | Omit for intrinsic sizing or supply a nonnegative logical size |
| `background`, `foreground`, `border_color` | Packed `0xRRGGBBAA` color or `Color` |
| `hover_background` | Button background color while a pointer is over the button |
| `button_leading` | Set to `true` to align the label with the leading edge of a button |
| `button_trailing` | Align a title with the trailing edge, for example above a column of numbers. Choose only one alignment. |
| `error_text` | Use the platform error color for a text label. An explicit `foreground` takes precedence. |
| `font` | [Shared typography token](../../docs/design-systems.md) or a `Font` value |
| `font_family`, `font_weight`, `font_italic` | Native family name, weight from 1 to 1000 and italic flag |
| `font_size` | Positive logical size, adjusted for mobile accessibility text scaling |
| `border_width`, `radius` | Nonnegative logical size |
| `opacity` | Number from 0 to 1 |
| `enabled` | Boolean. Disabling a container blocks child events too |

`Color::rgb(0x173247)` supplies opaque RGB. Colors and fonts apply to the selected element. Set them directly on the controls that need them. A styled button still uses the platform's click and accessibility behavior.

Use a prefix for a property that only one platform supports.

```rust
use eidos::{style, MacosBezelStyle};
let button_style = style! {
    font_size: 18,
    background: 0x28628affu32,
    android::elevation: 4,
    macos::bezel_style: MacosBezelStyle::Rounded,
};
```

Other platforms ignore those native-only capabilities. A prefix on a shared property such as `macos::background` causes a compile error. macOS bezel choices are `Rounded`, `Square`, `Circular`, and `Inline`.

## Layout, updates, and inspection

Taffy calculates layout from native intrinsic measurements. Layout and appearance updates share the same style closure, but a color or opacity change does not invalidate text measurement. The native bridge receives borrowed command batches and only changed frame rectangles. It sends typed input events back by stable internal control IDs.

`Ui::inspect()` returns an explicit snapshot with control IDs, parent IDs, text, and Rust source locations. It is separate from the update path and does not expose a reactive graph to application code.

For the native side of a batch, see [bridge ownership](../../docs/bridge.md#ownership-and-failures). The [task manager](../../examples/rust-task-manager), [profile form](../../examples/rust-form), and [appearance app](../../examples/rust-appearance) show these APIs together.

## Variable-height virtual lists

`virtual_list` mounts the visible rows plus an overscan margin. Native text and control measurements determine each row's height. Until a row comes into view, an estimated height reserves its space.

```rust
use eidos::{signal, style, Ui, VirtualOptions, VirtualSource};
let records = signal((0..1000usize).collect::<Vec<_>>());
let source = VirtualSource::signal(records.clone(), |id| *id);
let mut ui = Ui::new("Records", "dev.example.records", 400., 600.);
let list = ui.virtual_list(
    style! { grow: 1 },
    VirtualOptions::default(),
    source,
    |ui, record| {
        ui.text(move || format!("Record {}", record.get()));
    },
);
list.scroll_to_index(500);
```

`VirtualSource::signal` and `VirtualSource::memo` automatically observe collection changes. They clone only the rows needed for the current window. A model change can trigger a scan to locate the previously visible key. Scrolling needs only indexed reads. Keys must be unique. A retained visible key keeps its native views, subscriptions, and local state when items move or change.

For generated or externally indexed datasets, use `VirtualSource::new(count, item_at, key)`. Read a reactive revision signal in `count` when the provider changes without changing length. Add `with_locator` to map a retained key back to its new index after filtering or reordering. Without a locator, data changes preserve the visible index instead. The records explorer generates up to a million rows this way without allocating a million records.

Rows that leave the overscan window are removed and their scopes are disposed. Store durable edits and selection in application signals or the source model. A field in an offscreen row loses native focus when that row unmounts. Mounted rows keep native keyboard and accessibility behavior.

### Sizing and scroll position

The scroll index uses at least one logical pixel per measured row. Use `VirtualOptions` to adjust the default height estimate of 48 logical units and overscan of two rows.

Width changes remeasure the visible window while preserving its first visible row and offset within that row. At the bottom, the list stays at the bottom as measured heights or the viewport change. Replacing or reordering data uses the source's key locator when available.

When you jump to a row, the list estimates its offset and corrects the position after measuring it. Native scroll tracks remain bounded while the shared index uses double-precision offsets, so million-row lists do not require enormous native views.

## Retained drawing

`canvas` accepts an accessible label, a reactive drawing closure, and a pointer handler. The closure builds a retained display list when its signals change. Native hosts copy that list and paint it without calling Rust during painting.

```rust
use eidos::{style, Color, Drawing, PointerPhase, Ui};
let mut ui = Ui::new("Sales", "com.example.sales", 800., 600.);
let canvas = ui.canvas(
    "Sales chart",
    || {
        let mut drawing = Drawing::new(800., 600.);
        drawing.fill_round_rect([20., 20., 240., 120.], 12., Color(0x2659b3ff));
        drawing.text([36., 40.], 24., Color(0xffffffff), "Sales");
        drawing
    },
    |event| {
        if event.phase == PointerPhase::Down {
            println!("Chart position: {}, {}", event.x, event.y);
        }
    },
);
canvas.style(|| style! { grow: 1, shrink: 1 });
```

### Paths and text

Drawing supports filled and stroked rectangles, rounded rectangles, ellipses, lines, text, and paths with line, quadratic, or cubic segments. Use `save`/`restore` around transforms and clipping. Start each path with `begin_path` and `move_to`, then consume it with `fill_path`, `stroke_path`, or `clip_path` before another drawing operation. Save/restore calls must balance. Colors use the same packed RGBA format as widget styles. Drawing text uses the native system font and a top-left origin. It accepts a single line and rejects CR, LF and NUL. Use native labels for wrapped paragraphs. Stroke widths must be positive.

### Pointer coordinates and accessibility

The native canvas fits the drawing's view box with centered Contain scaling. Pointer coordinates are converted back to that view box. The canvas ignores presses in the margins. Once captured, a pointer can move or end outside the box. Pointer events include phase, pointer ID, button bits, and modifier bits. The canvas exposes one accessibility element. Provide equivalent native controls for interactions with individual shapes.

Set `shrink: 1` on the canvas and its containing row or column when they must fit a bounded viewport. The drawing keeps its logical dimensions while its native surface uses the available space.

See the [records explorer](../../examples/rust-virtual-records) and [drawing studio](../../examples/rust-drawing-studio) for complete applications.
