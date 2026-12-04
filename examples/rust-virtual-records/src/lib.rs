use eidos::{signal, style, ui, Signal, Ui, VirtualOptions, VirtualSource};
use std::collections::BTreeSet;

fn record_id(index: usize, count: usize, even: bool, reversed: bool) -> usize {
    let visible = if even { count.div_ceil(2) } else { count };
    let index = if reversed { visible - 1 - index } else { index };
    if even {
        index * 2
    } else {
        index
    }
}
fn app() -> Ui {
    let count = signal(100_000usize);
    let requested = signal("100000".to_string());
    let jump = signal("99999".to_string());
    let row_text = signal("Variable height native row. ".to_string());
    let even = signal(false);
    let reversed = signal(false);
    let narrow = signal(false);
    let expanded = signal(BTreeSet::<usize>::new());
    let selected = signal("Select a record or use Jump.".to_string());
    let status = signal("Rows are generated on demand; no dataset allocation.".to_string());
    let mut app = Ui::new(
        "Eidos Virtual Records",
        "dev.eidos.virtualrecords",
        420.,
        800.,
    );
    app.column(style! { padding: 12, gap: 8, grow: 1 }, |ui| {
        ui! { ui,
            text("Virtual records explorer").style(|| style! { font_size: 22 });
            text("Variable native row heights · stable keys · bounded native views");
        }
        ui.row(style! { gap: 8 }, |ui| {
            ui.input("Record count: 1000, 100000 or 1000000", requested.clone())
                .style(|| style! { grow: 1, shrink: 1 });
            let (request, apply_count, apply_status) =
                (requested.clone(), count.clone(), status.clone());
            ui.button("Apply count", move || {
                match request.get().parse::<usize>() {
                    Ok(value @ (1000 | 100_000 | 1_000_000)) => {
                        apply_count.set(value);
                        apply_status.set(format!(
                            "{value} records available; only visible rows are mounted."
                        ));
                    }
                    _ => apply_status.set("Choose 1000, 100000 or 1000000 records.".into()),
                }
            });
        });
        ui.toggle("Even records only", even.clone());
        ui.toggle("Reverse records", reversed.clone());
        ui.toggle("Narrow viewport (240 points)", narrow.clone());
        ui.input("Jump to visible index", jump.clone());
        ui.input("Row text", row_text.clone());
        let (c, e, r) = (count.clone(), even.clone(), reversed.clone());
        let (ci, ei, ri) = (count.clone(), even.clone(), reversed.clone());
        let (cl, el, rl) = (count.clone(), even.clone(), reversed.clone());
        let source = VirtualSource::new(
            move || {
                let n = c.get();
                let filtered = e.get();
                r.get();
                if filtered {
                    n.div_ceil(2)
                } else {
                    n
                }
            },
            move |index| record_id(index, ci.get(), ei.get(), ri.get()),
            |id| *id,
        )
        .with_locator(move |id| {
            let n = cl.get();
            let filtered = el.get();
            if *id >= n || (filtered && id % 2 != 0) {
                return None;
            }
            let visible = if filtered { n.div_ceil(2) } else { n };
            let index = if filtered { id / 2 } else { *id };
            Some(if rl.get() { visible - 1 - index } else { index })
        });
        let expanded_rows = expanded.clone();
        let selection = selected.clone();
        let list = ui.virtual_list(
            style! { grow: 1 },
            VirtualOptions::default(),
            source,
            move |ui, item: Signal<usize>| {
                let expanded = expanded_rows.clone();
                let text_item = item.clone();
                let row_text = row_text.clone();
                ui.text(move || {
                    let id = text_item.get();
                    let repeats = id % 4
                        + 1
                        + if expanded.with(|set| set.contains(&id)) {
                            8
                        } else {
                            0
                        };
                    format!("Row {id}: {}", row_text.get().repeat(repeats))
                })
                .style(|| style! { font_size: 14, padding: 4 });
                let expanded = expanded_rows.clone();
                let selection = selection.clone();
                ui.button("Expand / collapse record", move || {
                    let id = item.get();
                    expanded.update(|set| {
                        if !set.remove(&id) {
                            set.insert(id);
                        }
                    });
                    selection.set(format!("Selected record {id}"));
                });
            },
        );
        let width = narrow.clone();
        list.style(move || {
            if width.get() {
                style! { grow: 1, width: 240 }
            } else {
                style! { grow: 1 }
            }
        });
        let report = status.clone();
        ui.row(style! { gap: 8 }, |ui| {
            let first = list.clone();
            ui.button("First", move || first.scroll_to_index(0));
            let target = list.clone();
            ui.button("Jump", move || match jump.get().parse::<usize>() {
                Ok(index) => target.scroll_to_index(index),
                Err(_) => report.set("Enter a nonnegative visible index.".into()),
            });
            ui.button("Last", move || {
                let visible = if even.get() {
                    count.get().div_ceil(2)
                } else {
                    count.get()
                };
                list.scroll_to_index(visible.saturating_sub(1));
            });
        });
        ui.text(move || selected.get());
        ui.text(move || status.get());
    });
    app
}
eidos::app!(app);

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn lazy_filter_and_reverse_map_stable_record_ids() {
        assert_eq!(record_id(0, 1_000_000, false, true), 999_999);
        assert_eq!(record_id(0, 1_000_000, true, true), 999_998);
        assert_eq!(record_id(499_999, 1_000_000, true, true), 0);
        assert_eq!(record_id(2, 5, true, false), 4);
    }
}
