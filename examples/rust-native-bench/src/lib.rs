//! Production widgets used by the independent native comparison harnesses.
mod scene;
use eidos::{signal, style, Signal, Ui, VirtualList, VirtualOptions, VirtualSource};
use std::{
    cell::{Cell, RefCell},
    collections::BTreeSet,
    panic::{catch_unwind, AssertUnwindSafe},
};
thread_local! {
    static CONFIG: Cell<(u32,usize)> = const { Cell::new((0,1000)) };
    static CONTROLS: RefCell<Option<Controls>> = const { RefCell::new(None) };
}
struct Controls {
    count: Signal<usize>,
    width: Signal<f32>,
    expanded: Signal<BTreeSet<usize>>,
    phase: Signal<f32>,
    blank: Signal<bool>,
    list: Option<VirtualList>,
}
/// Configure the next app on this thread. kind: 0 variable list, 1 retained drawing, 2 multiline scroll.
#[no_mangle]
pub extern "C" fn eidos_bench_config(kind: u32, count: u64) -> i32 {
    let max_count = match kind {
        0 | 1 => 1_000_000,
        2 => 10_000,
        _ => return 0,
    };
    if count == 0 || count > max_count {
        return 0;
    }
    CONFIG.with(|c| c.set((kind, count as usize)));
    1
}
/// Mutate the live fixture, then drain the ordinary Eidos command/layout batches.
/// op: 0 count, 1 scroll index, 2 toggle row expansion, 3 viewport width, 4 drawing phase,
/// 5 empty drawing (value 1) or restore the scene (value 0).
#[no_mangle]
pub extern "C" fn eidos_bench_action(op: u32, value: f64) -> i32 {
    if !value.is_finite() || value < 0. {
        return 0;
    }
    catch_unwind(AssertUnwindSafe(|| {
        CONTROLS.with(|controls| {
            let controls = controls.borrow();
            let Some(c) = controls.as_ref() else { return 0 };
            match op {
                0 if (1. ..=1_000_000.).contains(&value) => c.count.set(value as usize),
                1 => {
                    let Some(list) = &c.list else { return 0 };
                    list.scroll_to_index(value as usize);
                }
                2 => c.expanded.update(|rows| {
                    let id = value as usize;
                    if !rows.remove(&id) {
                        rows.insert(id);
                    }
                }),
                3 if value == 240. || value == 360. => c.width.set(value as f32),
                4 => c.phase.set(value as f32),
                5 if value == 0. || value == 1. => c.blank.set(value == 1.),
                _ => return 0,
            }
            1
        })
    }))
    .unwrap_or(0)
}
fn app() -> Ui {
    let (kind, initial) = CONFIG.with(Cell::get);
    let mut ui = Ui::new(
        "Eidos Native Benchmark",
        "dev.eidos.nativebench",
        if kind == 0 { 360. } else { 800. },
        if kind == 0 { 480. } else { 600. },
    );
    if kind == 2 {
        CONTROLS.with_borrow_mut(|controls| *controls = None);
        ui.scroll(style! {grow:1}, |ui| {
            for i in 0..initial {
                ui.text(move || {
                    format!(
                        "Report {i:03} / revision 000000. The latest measurements cover layout, \
                         input handling and changes to visible rows. Each label wraps across \
                         multiple lines as the window narrows. The next sample tracks changes \
                         across all visible items.\nDetails for this entry include the sample \
                         period, the current value and the previous reading."
                    )
                });
            }
        });
        return ui;
    }
    let count = signal(initial);
    let width = signal(360.);
    let expanded = signal(BTreeSet::new());
    let phase = signal(0.);
    let blank = signal(false);
    let list = if kind == 0 {
        let source_count = count.clone();
        let row_expanded = expanded.clone();
        let list = ui.virtual_list(
            style! {width:360,height:480},
            VirtualOptions {
                estimated_height: 48.,
                overscan: 2,
            },
            VirtualSource::new(move || source_count.get(), |i| i, |i| *i),
            move |ui, item| {
                let expanded = row_expanded.clone();
                ui.column(style! {padding:4,gap:0}, |ui| {
                    ui.text(move || {
                        let id = item.get();
                        let extra = if expanded.with(|rows| rows.contains(&id)) {
                            8
                        } else {
                            0
                        };
                        format!(
                            "Row {id}: {}",
                            "Variable height native row. ".repeat(id % 4 + 1 + extra)
                        )
                    })
                    .style(|| style! {font_size:14});
                });
            },
        );
        let w = width.clone();
        list.style(move || style! {width:w.get(),height:480});
        Some(list)
    } else {
        let groups = count.clone();
        let p = phase.clone();
        let clear = blank.clone();
        ui.canvas(
            "Benchmark retained drawing",
            move || {
                if clear.get() {
                    eidos::Drawing::new(800., 600.)
                } else {
                    scene::scene(groups.get(), p.get())
                }
            },
            |_| {},
        )
        .style(|| style! {width:800,height:600});
        None
    };
    CONTROLS.with(|c| {
        *c.borrow_mut() = Some(Controls {
            count,
            width,
            expanded,
            phase,
            blank,
            list,
        })
    });
    eidos::on_cleanup(|| {
        CONTROLS.with(|c| {
            c.borrow_mut().take();
        })
    });
    ui
}
eidos::app!(app);

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn multiline_scroll_mounts_every_label_without_action_state() {
        assert_eq!(eidos_bench_config(2, 0), 0);
        assert_eq!(eidos_bench_config(2, 10_001), 0);
        assert_eq!(eidos_bench_config(3, 1), 0);
        assert_eq!(eidos_bench_config(2, 60), 1);
        let app = eidos::create_app(app);
        assert!(!app.is_null());
        let size = unsafe { eidos::eidos_ui_initial_size(app) };
        assert_eq!((size.width, size.height), (800., 600.));
        let nodes = unsafe { &*app }.inspect();
        assert_eq!(nodes.iter().filter(|n| n.kind == 6).count(), 1);
        let labels: Vec<_> = nodes
            .iter()
            .filter(|n| n.text.starts_with("Report "))
            .collect();
        assert_eq!(labels.len(), 60);
        assert!(labels
            .iter()
            .all(|n| n.text.contains("revision 000000.")
                && n.text.contains("\nDetails for this entry")));
        assert_eq!(eidos_bench_action(0, 1000.), 0);
        unsafe { eidos::eidos_ui_destroy(app) };
        assert_eq!(eidos_bench_action(1, 0.), 0);
    }
    #[test]
    fn production_fixtures_expose_lazy_rows_and_retained_scene_batches() {
        assert_eq!(eidos_bench_config(0, 1_000_000), 1);
        let app = eidos::create_app(app);
        assert!(!app.is_null());
        assert!(unsafe { &*app }.inspect().len() < 100);
        assert_eq!(eidos_bench_action(1, 999_999.), 1);
        assert!(unsafe { &*app }
            .inspect()
            .iter()
            .any(|n| n.text.starts_with("Row 999999:")));
        assert_eq!(eidos_bench_action(2, 999_999.), 1);
        unsafe { eidos::eidos_ui_destroy(app) };
        assert_eq!(eidos_bench_action(0, 1000.), 0);
        assert_eq!(eidos_bench_config(1, 100), 1);
        let app = eidos::create_app(super::app);
        let mut commands = eidos::Commands::default();
        assert_eq!(unsafe { eidos::eidos_ui_updates(app, &mut commands) }, 1);
        let batch = unsafe { std::slice::from_raw_parts(commands.data, commands.len) };
        let drawing = batch.iter().find(|c| c.op == 7).unwrap().drawing;
        assert_eq!((drawing.width, drawing.height), (800., 600.));
        assert_eq!(drawing.len, 705);
        assert_eq!(eidos_bench_action(5, 1.), 1);
        assert_eq!(unsafe { eidos::eidos_ui_updates(app, &mut commands) }, 1);
        let batch = unsafe { std::slice::from_raw_parts(commands.data, commands.len) };
        let empty = batch.iter().find(|c| c.op == 7).unwrap().drawing;
        assert_eq!(empty.len, 0);
        assert_eq!((empty.width, empty.height), (800., 600.));
        assert_eq!(eidos_bench_action(5, 0.), 1);
        assert_eq!(unsafe { eidos::eidos_ui_updates(app, &mut commands) }, 1);
        let batch = unsafe { std::slice::from_raw_parts(commands.data, commands.len) };
        assert_eq!(batch.iter().find(|c| c.op == 7).unwrap().drawing.len, 705); // 7 binary commands per group plus background/save/clip/transform/restore.
        unsafe { eidos::eidos_ui_destroy(app) };
    }
}
