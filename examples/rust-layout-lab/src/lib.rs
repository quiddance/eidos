use eidos::{
    signal, style, ui, Align, Color, GridPlacement, GridTrack, Justify, Layout, Memo, Position,
    Signal, Style, Ui, Viewport, Wrap,
};
use std::{cell::Cell, rc::Rc};

fn grid_demo(
    ui: &mut Ui,
    cards: Signal<Vec<u32>>,
    three_columns: Signal<bool>,
    spanning: Signal<bool>,
    viewport: Memo<Viewport>,
    action: Signal<String>,
) {
    let item_viewport = viewport.clone();
    let grid = ui.for_each_keyed_layout(
        Layout::Grid,
        Style::default(),
        move || cards.get(),
        |id| *id,
        move |ui, item| {
            let number = item.get();
            let taps = signal(0u32);
            let span = spanning.clone();
            let width = item_viewport.clone();
            ui.style(move || {
                let tracks = if number == 1 && span.get() && width.get().width >= 520. {
                    2
                } else {
                    1
                };
                style! { padding: 12, gap: 8, grid_column: GridPlacement::span(tracks) }
            });
            ui.text(move || format!("Card {number}"));
            ui.text(|| "Native text measurement determines this card's height.".into());
            let count = taps.clone();
            ui.text(move || format!("Card {number} taps: {}", count.get()));
            let out = action.clone();
            ui.button(format!("Choose card {number}"), move || {
                taps.update(|n| *n += 1);
                out.set(format!("Card {number} selected."));
            });
        },
    );
    grid.style(move || {
        let count = if viewport.get().width < 520. {
            1
        } else if three_columns.get() {
            3
        } else {
            2
        };
        style! { gap: 12, grid_columns: vec![GridTrack::fraction(1.); count] }
    });
}

fn wrapping_demo(
    ui: &mut Ui,
    wrapping: Signal<bool>,
    centered: Signal<bool>,
    action: Signal<String>,
) {
    let row = ui.row(Style::default(), |ui| {
        for number in 1..=7 {
            let out = action.clone();
            ui.button(format!("Item {number}"), move || {
                out.set(format!("Item {number} selected."));
            })
            .style(|| style! { min_width: 120, max_width: 180 });
        }
    });
    row.style(move || {
        let wrap = if wrapping.get() {
            Wrap::Wrap
        } else {
            Wrap::NoWrap
        };
        let justify = if centered.get() {
            Justify::Center
        } else {
            Justify::Start
        };
        style! { gap_x: 12, gap_y: 16, wrap: wrap, justify: justify, align: Align::Center }
    });
}

fn stack_demo(ui: &mut Ui, action: Signal<String>) {
    ui! { ui,
        stack(min_height: 200) {
            column(padding: 20, gap: 12, min_height: 200) {
                text("Base layer");
                text("The stack keeps its in-flow content's intrinsic size. The badge is absolutely positioned.");
                button("Use base button", move || action.set("Base button selected.".into()));
            }
            text("Overlay badge").style(|| style! {
                position: Position::Absolute,
                top: 10,
                right: 10,
                background: Color::rgb(0xf4d06f),
                foreground: Color::rgb(0x202020),
                font_size: 12
            });
        }
    }
}

fn app() -> Ui {
    let mut app = Ui::new("Eidos Layout Lab", "dev.eidos.layoutlab", 760., 780.);
    let viewport = app.viewport();
    let mode = signal(0u8);
    let cards = signal(vec![1u32, 2, 3, 4, 5, 6]);
    let next_card = Rc::new(Cell::new(7u32));
    let three = signal(false);
    let span = signal(false);
    let wrap = signal(true);
    let centered = signal(false);
    let action = signal("Choose a card to confirm its native button still works.".to_string());

    app.scroll(style! { grow: 1 }, |ui| {
        ui.column(style! { padding: 20, gap: 12, grow: 1 }, |ui| {
            ui! { ui, text("Layout Lab").style(|| style! { font_size: 24 }); }
            let size = viewport.clone();
            ui.text(move || {
                let size = size.get();
                format!("Native viewport: {:.0} × {:.0} logical pixels", size.width, size.height)
            });
            ui.text(|| "Resize the window or rotate the device. Grids use one column below 520 logical pixels.".into());
            ui.row(style! { gap: 8, wrap: Wrap::Wrap }, |ui| {
                for (label, value) in [("Grid", 0), ("Wrapping row", 1), ("Stack", 2)] {
                    let state = mode.clone();
                    ui.button(label, move || state.set(value));
                }
            });
            ui.row(style! { gap: 8, wrap: Wrap::Wrap }, |ui| {
                let rows = cards.clone();
                let next = next_card.clone();
                ui.button("Add card", move || {
                    let id = next.get();
                    next.set(id + 1);
                    rows.update(|rows| rows.push(id));
                });
                let rows = cards.clone();
                ui.button("Remove last card", move || {
                    rows.update(|rows| { rows.pop(); });
                });
                let rows = cards.clone();
                ui.button("Reverse cards", move || rows.update(|rows| rows.reverse()));
            });
            ui.toggle("Three grid columns", three.clone());
            ui.toggle("Span first card", span.clone());
            ui.toggle("Wrap items", wrap.clone());
            ui.toggle("Center items", centered.clone());

            let selected = mode.clone();
            let (columns, spanning, size, state, rows) =
                (three, span, viewport, action.clone(), cards);
            ui.show_when(move || selected.get() == 0, move |ui| {
                grid_demo(ui, rows.clone(), columns.clone(), spanning.clone(), size.clone(), state.clone());
            });
            let selected = mode.clone();
            let state = action.clone();
            ui.show_when(move || selected.get() == 1, move |ui| {
                wrapping_demo(ui, wrap.clone(), centered.clone(), state.clone());
            });
            let state = action.clone();
            ui.show_when(move || mode.get() == 2, move |ui| {
                stack_demo(ui, state.clone());
            });
            ui.text(move || action.get());
        });
    });
    app
}
eidos::app!(app);

#[cfg(test)]
mod tests {
    use super::*;
    use eidos::{eidos_ui_destroy, eidos_ui_event, Bytes};

    #[test]
    fn card_reorder_and_insertion_preserve_local_count_and_control_identity() {
        let app = eidos::create_app(app);
        unsafe {
            let find = |label: &str| {
                (*app)
                    .inspect()
                    .iter()
                    .find(|n| n.text == label)
                    .unwrap()
                    .id
            };
            let card = find("Choose card 1");
            assert_eq!(eidos_ui_event(app, card, 0, Bytes::default(), 0), 1);
            assert_eq!(
                eidos_ui_event(app, find("Reverse cards"), 0, Bytes::default(), 0),
                1
            );
            assert_eq!(
                eidos_ui_event(app, find("Add card"), 0, Bytes::default(), 0),
                1
            );
            assert_eq!(find("Choose card 1"), card);
            assert!((*app).inspect().iter().any(|n| n.text == "Card 1 taps: 1"));
            assert!((*app).inspect().iter().any(|n| n.text == "Choose card 7"));
            eidos_ui_destroy(app);
        }
    }
}
