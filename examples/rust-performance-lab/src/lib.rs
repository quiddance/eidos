use eidos::{batch, signal, style, ui, Signal, Ui};
use std::{cell::Cell, rc::Rc, time::Instant};

struct Row {
    id: u32,
    value: Signal<u64>,
}
impl PartialEq for Row {
    fn eq(&self, other: &Self) -> bool {
        self.id == other.id
    }
}
impl Row {
    fn new(id: u32) -> Rc<Self> {
        Rc::new(Self {
            id,
            value: signal(0),
        })
    }
}
#[derive(Clone)]
struct Lab {
    rows: Signal<Vec<Rc<Row>>>,
    requested: Signal<String>,
    mounted: Signal<bool>,
    report: Signal<String>,
    evaluations: Rc<Cell<usize>>,
}
fn validate_count(count: u32, windows: bool) -> Result<(), &'static str> {
    match count {
        100 | 1000 => Ok(()),
        10000 if !windows => Ok(()),
        // Each unvirtualized row creates a container and a text HWND.
        10000 => Err(
            "10000 native rows exceed the default Windows USER-handle budget. Choose 100 or 1000.",
        ),
        _ if windows => Err("Enter 100 or 1000."),
        _ => Err("Enter 100, 1000, or 10000."),
    }
}
impl Lab {
    fn new() -> Self {
        Self {
            rows: signal((1..=100).map(Row::new).collect()),
            requested: signal("100".into()),
            mounted: signal(true),
            evaluations: Rc::new(Cell::new(0)),
            report: signal(
                "Choose an operation to measure Rust signal propagation and command queuing."
                    .into(),
            ),
        }
    }
    fn measure(&self, name: &str, operation: impl FnOnce()) {
        let before = self.evaluations.get();
        let start = Instant::now();
        operation();
        let elapsed = start.elapsed();
        let after = self.evaluations.get();
        self.report.set(format!(
            "{name}: {:.3} ms; {} row effects. Native apply/presentation excluded.",
            elapsed.as_secs_f64() * 1000.,
            after.saturating_sub(before)
        ));
    }
    fn apply_count(&self) {
        let count = self.requested.get().parse::<u32>().unwrap_or(0);
        if let Err(message) = validate_count(count, cfg!(target_os = "windows")) {
            self.report.set(message.into());
            return;
        }
        self.measure("Rust construction/queue", || {
            self.rows.update(|rows| {
                rows.truncate(count as usize);
                let mut next = rows.iter().map(|row| row.id).max().unwrap_or(0) + 1;
                while rows.len() < count as usize {
                    rows.push(Row::new(next));
                    next += 1;
                }
            })
        });
    }
    fn isolated(&self) {
        let row = self.rows.with(|rows| rows.first().cloned());
        self.measure("Isolated update", || {
            if let Some(row) = row {
                row.value.update(|value| *value += 1);
            }
        });
    }
    fn all(&self) {
        let rows = self.rows.get();
        self.measure("Batched update", || {
            batch(|| {
                for row in &rows {
                    row.value.update(|value| *value += 1);
                }
            })
        });
    }
    fn reverse(&self) {
        self.measure("Keyed reorder", || self.rows.update(|rows| rows.reverse()));
    }
}
fn app() -> Ui {
    let mut ui = Ui::new("Eidos Performance Lab", "dev.eidos.performance", 900., 800.);
    let lab = Lab::new();
    let apply = {
        let lab = lab.clone();
        move || lab.apply_count()
    };
    let isolated = {
        let lab = lab.clone();
        move || lab.isolated()
    };
    let all = {
        let lab = lab.clone();
        move || lab.all()
    };
    let reverse = {
        let lab = lab.clone();
        move || lab.reverse()
    };
    let visible = {
        let lab = lab.clone();
        move || lab.mounted.get()
    };
    let mount = {
        let lab = lab.clone();
        move |ui: &mut Ui| {
            let rows = lab.rows.clone();
            ui.for_each_keyed(move || rows.get(), |row: &Rc<Row>| row.id, {
                let evaluations = lab.evaluations.clone();
                move |ui: &mut Ui, row: Signal<Rc<Row>>| {
                    let row = row.get();
                    let evaluations = evaluations.clone();
                    ui.text(move || {
                        evaluations.set(evaluations.get() + 1);
                        format!("Row {}: {}", row.id, row.value.get())
                    });
                }
            });
        }
    };
    let count_label = if cfg!(target_os = "windows") {
        "Row count: 100 / 1000"
    } else {
        "Row count: 100 / 1000 / 10000"
    };
    ui! {ui,
        column(padding:20,gap:10,grow:1){
            text("Native workload lab");
            text("Rust duration, not FPS or frame presentation.");
            input(count_label,lab.requested.clone());
            button("Apply row count",apply);
            row(gap:6){
                button("Update one",isolated).style(||style!{shrink:1});
                button("Update all",all).style(||style!{shrink:1});
                button("Reverse rows",reverse).style(||style!{shrink:1});
            }
            toggle("Mount native rows",lab.mounted.clone());
            text({let rows=lab.rows.clone();move||format!("{} configured rows",rows.get().len())});
            text(move||lab.report.get());
            scroll(height:400,grow:1){show_when(visible,mount);}
        }
    }
    ui
}
eidos::app!(app);
#[cfg(test)]
mod tests {
    use super::*;
    use eidos::{eidos_ui_event, Bytes};
    fn click(ui: &mut Ui, label: &str) {
        let id = ui.inspect().iter().find(|n| n.text == label).unwrap().id;
        assert_eq!(unsafe { eidos_ui_event(ui, id, 0, Bytes::default(), 0) }, 1);
    }
    #[test]
    fn isolated_update_does_not_rerun_unrelated_rows_and_reorder_retains_ids() {
        let mut ui = app();
        let before: Vec<_> = ui
            .inspect()
            .iter()
            .filter(|n| n.text.starts_with("Row "))
            .map(|n| n.id)
            .collect();
        click(&mut ui, "Update one");
        assert!(ui
            .inspect()
            .iter()
            .any(|n| n.text.contains("1 row effects.")));
        assert_eq!(
            ui.inspect()
                .iter()
                .filter(|node| node.text.starts_with("Row ") && node.text.ends_with(": 1"))
                .count(),
            1
        );
        click(&mut ui, "Reverse rows");
        assert_eq!(
            before,
            ui.inspect()
                .iter()
                .filter(|n| n.text.starts_with("Row "))
                .map(|n| n.id)
                .collect::<Vec<_>>()
        );
    }
    #[test]
    fn count_growth_after_reverse_preserves_unique_keys_and_counts_new_effects() {
        let mut ui = app();
        let input = ui
            .inspect()
            .into_iter()
            .find(|node| node.label.starts_with("Row count:"))
            .unwrap()
            .id;
        for (count, reverse) in [("1000", true), ("100", false), ("1000", false)] {
            assert_eq!(
                unsafe {
                    eidos_ui_event(
                        &mut ui,
                        input,
                        1,
                        Bytes {
                            data: count.as_ptr(),
                            len: count.len(),
                        },
                        0,
                    )
                },
                1
            );
            click(&mut ui, "Apply row count");
            let rows: Vec<_> = ui
                .inspect()
                .into_iter()
                .filter(|node| node.text.starts_with("Row "))
                .collect();
            assert_eq!(rows.len(), count.parse::<usize>().unwrap());
            let labels: std::collections::BTreeSet<_> = rows.iter().map(|row| &row.text).collect();
            assert_eq!(labels.len(), rows.len());
            if count == "1000" {
                assert!(ui
                    .inspect()
                    .iter()
                    .any(|node| node.text.contains("900 row effects.")));
            }
            if reverse {
                click(&mut ui, "Reverse rows");
            }
        }
    }
    #[test]
    fn windows_count_guard_prevents_exhausting_native_handles() {
        for windows in [false, true] {
            assert!(validate_count(100, windows).is_ok());
            assert!(validate_count(1000, windows).is_ok());
            assert!(validate_count(42, windows).is_err());
        }
        assert!(validate_count(10000, false).is_ok());
        assert!(validate_count(10000, true)
            .unwrap_err()
            .contains("USER-handle budget"));
    }
}
