# Layout

Eidos computes geometry with Taffy and applies the resulting frames to native views. Rows, columns, grids and stacks use the same Rust layout code on every platform. Native text and controls supply their intrinsic measurements.

## Rows and columns

Use `row` for a horizontal flow and `column` for a vertical flow. `gap` sets spacing between children. `padding` adds space inside the container. `gap_x`, `gap_y`, `padding_x` and `padding_y` override the corresponding axis.

```rust
use eidos::{ui, Align, Justify, Ui, Wrap};

fn actions(ui: &mut Ui) {
    ui! {ui,
        row(gap_x:12, gap_y:8, padding:16,
            wrap:Wrap::Wrap, align:Align::Center, justify:Justify::End) {
            button("Save", || {});
            button("Cancel", || {});
        }
    }
}
```

`align` positions children on the cross axis. `justify` distributes them on the main axis. `align_self` overrides cross-axis alignment for one child. `Wrap::Wrap` moves children to another line when space runs out. `Wrap::Reverse` reverses the order of those lines. The default is `Wrap::NoWrap`. `align_content` distributes multiple lines across the available cross-axis space.

`width` and `height` request fixed logical dimensions. `min_width`, `max_width`, `min_height` and `max_height` constrain them. Unspecified dimensions use available space and native measurement. `grow` distributes spare flex space. `shrink` permits a flex item to shrink. Avoid fixed heights for text or native controls whose measurements change with content, font settings or available width.

## Grids

`grid` places children in tracks. `grid_columns` and `grid_rows` are vectors of `GridTrack`, so the track count can change reactively. Auto placement fills rows by default and creates more rows as needed.

```rust
use eidos::{ui, GridPlacement, GridTrack, Ui};

fn summary(ui: &mut Ui) {
    ui! {ui,
        grid(gap:12, grid_columns:vec![GridTrack::points(160.), GridTrack::fraction(1.)]) {
            text("Summary").style(|| eidos::style! {
                grid_column:GridPlacement::span(2)
            });
            text("Name");
            text("Ada");
        }
    }
}
```

`GridTrack::points(n)` fixes a track's size. `GridTrack::fraction(n)` shares remaining space according to its weight, with a zero minimum so intrinsic content cannot force the track wider. `GridTrack::default()` uses automatic sizing. `GridTrack::minmax(min, max)` accepts `TrackSize::Auto`, `MinContent`, `MaxContent` or `Points`. `Fraction` is also allowed as the maximum. A fractional minimum is invalid.

For a toolbar with a flexible editor between two single-line labels, give both labels a max-content track. This reserves each label’s measured width up to its `max_width` before the editor takes the remaining space.

```rust
use eidos::{GridTrack, TrackSize};

let label = GridTrack::minmax(TrackSize::MaxContent, TrackSize::MaxContent);
let columns = vec![label, GridTrack::fraction(1.), label];
```

Pass `columns` as `grid_columns`. To let the editor use space left over after truncation, give the label `character_ellipsis: true` and a `max_width`. Eidos asks the native label how much space it needs within that limit. Some platforms report a smaller width when another whole character won’t fit. An explicit `width` reserves that space even when the text is shorter.

The middle track can shrink to zero. If the labels, gaps and padding alone exceed the available width, the grid overflows. At narrow widths, reduce the label cap or hide optional content.

`GridPlacement::span(n)` lets auto placement choose the starting line. `GridPlacement::at(start, span)` selects a one-based line. Apply placements through `grid_column` and `grid_row` on the child. Spans must be positive and fit within Taffy's signed 16-bit grid-line range, as must explicit track counts.

`grid_flow` selects `GridFlow::Row`, `Column`, `RowDense` or `ColumnDense`. Dense placement fills earlier gaps and can change visual order. Declaration and accessibility order remain unchanged. `grid_auto_column` and `grid_auto_row` size implicit tracks. Grid children use `align` and `align_self` vertically, and `justify_items` and `justify_self` horizontally.

### Change the items in a grid

Use `for_each_keyed_layout(Layout::Grid, style, items, key, render)` for changing collections. Each keyed render scope is one grid item. Apply its span or item constraints with `ui.style(...)` inside `render`. The returned holder accepts reactive track styles. Reordering retained keys preserves their controls, local signals and subscriptions. Removing a key disposes its scope. `Layout::Column`, `Row` and `Stack` use the same keyed API. `for_each_keyed` remains the column shorthand.

## Stacks and absolute positioning

`stack` overlays its children in one grid cell. In-flow children contribute to the stack's intrinsic size. Later children paint above earlier children, including after keyed reordering. Use `align_self` and `justify_self` to position a child within the shared cell.

```rust
use eidos::{ui, Position, Ui};

fn preview(ui: &mut Ui) {
    ui! {ui,
        stack() {
            text("A preview with an overlay");
            text("New").style(|| eidos::style! {
                position:Position::Absolute, top:4, right:4
            });
        }
    }
}
```

`Position::Absolute` removes a child from normal flow. `left`, `right`, `top` and `bottom` position it in the parent. Opposing offsets can determine an otherwise automatic dimension. Absolute children do not expand the parent's intrinsic size. The default, `Position::Relative`, keeps the child in flow while allowing positional offsets. Offsets can be negative but must be finite.

A stack arranges ordinary views. Each native control retains its normal input and accessibility behavior. Ensure overlapping controls remain usable and that essential content is not obscured.

## Place content next to an element

Call `ui.anchored` after creating the target in the same container. It places a column outside the normal flow and centers it along the requested edge. Use `AnchorSide::Above`, `Below`, `Left` or `Right`. The gap is in logical units.

```rust
use eidos::{AnchorSide, Ui};

fn action(ui: &mut Ui) {
    let button = ui.button("Save draft", || {});
    let state = button.button_state();
    ui.anchored(&button, AnchorSide::Below, 8., |ui| {
        ui.show_when(move || state.get().focused, |ui| {
            ui.text(|| "Only you can see this draft".to_owned());
        });
    });
}
```

The column follows the measured target when it moves. If space runs out, Eidos tries the opposite edge and shifts the column inside its parent. Give the parent room for both views. A column larger than its parent can still overflow. Normal sibling paint order and clipping apply. This is a placement helper. It doesn't open a native window or manage dismissal and focus.

## Responsive styles

`Ui::viewport()` returns a read-only `Memo<Viewport>` with the native root's available width and height in logical pixels. The initial value comes from `Ui::new`. The host replaces it with actual available geometry before layout. Repeating layout at the same size does not notify subscribers again.

```rust
use eidos::{style, GridTrack, Style, Ui};

fn responsive(ui: &mut Ui) {
    let viewport = ui.viewport();
    let grid = ui.grid(Style::default(), |ui| {
        ui.text(|| "First".into());
        ui.text(|| "Second".into());
    });
    grid.style(move || style! {
        gap:12,
        grid_columns:vec![GridTrack::fraction(1.); if viewport.get().width < 520. { 1 } else { 2 }]
    });
}
```

This grid uses one column below 520 logical pixels and two at larger widths. Use the viewport for application breakpoints. The viewport measures the entire root. A component inside a sidebar may have much less space. In a fixed viewport, the embedding app supplies both dimensions. During [intrinsic measurement](native-integration.md#embed-a-section-with-a-variable-height), the viewport reports the proposed width and a height of zero. Base wrapping decisions on the width and give scrollable content a bounded height. The native host handles safe areas.

A reactive style is a complete snapshot. Include every property that should remain set. Omitted properties return to their defaults. Calling `.style()` does not change a container's layout kind. Use conditional views when switching between different container kinds.

`Style` is cloneable. Grid track vectors allocate when populated. Ordinary row and column styles do not allocate track storage. Size, spacing and track lengths must be finite and nonnegative. Minimum dimensions cannot exceed their matching maximums. Fractional track weights must be positive. Invalid styles are rejected when applied.

The [Layout Lab example](../examples/rust-layout-lab/README.md) combines responsive grids, spanning, wrapping and an absolute overlay with native controls.

## Hide a control and keep its state

Bind `Element::visible` to a Boolean signal when the same control should return with its state intact.

```rust
let expanded = eidos::signal(true);
let show = expanded.clone();
let panel = ui.column(eidos::Style::default(), |ui| {
    ui.text(|| "Details".into());
});
panel.visible(move || show.get());
ui.toggle("Show details", expanded);
```

A hidden subtree takes no layout space and receives no input. Its native views stay mounted and its reactive bindings keep running. Hiding it clears observed focus and dismisses overlays anchored to hidden controls. Showing it does not automatically restore focus. See [selecting text on repeated commands](focus.md#select-the-text-on-repeated-commands).

Choose `ui.show_when` instead when hiding the branch should dispose its effects and free its controls. To keep a control visible while disabling interaction, bind `enabled` in its style.
