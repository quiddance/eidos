use eidos::{batch, memo, signal, style, ui, Signal, Ui};
use std::{cell::Cell, rc::Rc};

struct Task {
    id: u64,
    title: Signal<String>,
    done: Signal<bool>,
}
impl PartialEq for Task {
    fn eq(&self, other: &Self) -> bool {
        self.id == other.id
    }
}
impl Task {
    fn new(id: u64, title: &str) -> Rc<Self> {
        Rc::new(Self {
            id,
            title: signal(title.into()),
            done: signal(false),
        })
    }
}

fn app() -> Ui {
    let mut ui = Ui::new("Eidos Tasks", "dev.eidos.tasks", 900., 720.);
    let tasks = signal(vec![
        Task::new(1, "Plan the next release"),
        Task::new(2, "Review accessibility"),
        Task::new(3, "Try keyed reorder"),
    ]);
    let next = Rc::new(Cell::new(4));
    let draft = signal(String::new());
    let query = signal(String::new());
    let show_completed = signal(true);
    let visible = memo({
        let tasks = tasks.clone();
        let query = query.clone();
        let show_completed = show_completed.clone();
        move || {
            let query = query.get().to_lowercase();
            let show = show_completed.get();
            tasks.with(|items| {
                items
                    .iter()
                    .filter(|task| {
                        (show || !task.done.get())
                            && task.title.get().to_lowercase().contains(&query)
                    })
                    .cloned()
                    .collect::<Vec<_>>()
            })
        }
    });
    let remaining = memo({
        let tasks = tasks.clone();
        move || tasks.with(|items| items.iter().filter(|task| !task.done.get()).count())
    });
    let add = {
        let tasks = tasks.clone();
        let draft = draft.clone();
        let next = next.clone();
        move || {
            let title = draft.get().trim().to_owned();
            if !title.is_empty() {
                let id = next.get();
                next.set(id + 1);
                batch(|| {
                    tasks.update(|items| items.push(Task::new(id, &title)));
                    draft.set(String::new());
                });
            }
        }
    };
    let reverse = {
        let tasks = tasks.clone();
        move || tasks.update(|items| items.reverse())
    };
    let clear_completed = {
        let tasks = tasks.clone();
        move || tasks.update(|items| items.retain(|task| !task.done.get()))
    };
    let render_task = {
        let tasks = tasks.clone();
        move |ui: &mut Ui, row: Signal<Rc<Task>>| {
            let task = row.get();
            ui.column(style! { gap: 8, padding: 6 }, |ui| {
                ui.input("Task title", task.title.clone())
                    .style(|| style! { grow: 1, shrink: 1 });
                ui.row(style! { gap: 12 }, |ui| {
                    ui.toggle("Done", task.done.clone());
                    let tasks = tasks.clone();
                    let id = task.id;
                    ui.button("Delete", move || {
                        tasks.update(|items| items.retain(|task| task.id != id))
                    });
                });
            });
        }
    };
    let visible_rows = {
        let visible = visible.clone();
        move || visible.get()
    };
    let empty = {
        let visible = visible.clone();
        move || visible.get().is_empty()
    };
    ui! { ui,
        column(gap: 12, padding: 24, grow: 1) {
            text("Tasks");
            text(move || format!("{} remaining", remaining.get()));
            row(gap: 8) {
                input("New task", draft.clone()).style(|| style! { grow: 1, shrink: 1 });
                button("Add task", add);
            }
            input("Filter tasks", query.clone());
            toggle("Show completed", show_completed.clone());
            row(gap: 8) {
                button("Reverse order", reverse);
                button("Clear completed", clear_completed);
            }
            scroll(height: 420, grow: 1) {
                for_each_keyed(visible_rows, |task: &Rc<Task>| task.id, render_task);
                show_when(empty, |ui: &mut Ui| {
                    ui.text(|| "No tasks match your filter.".into());
                });
            }
        }
    }
    ui
}
eidos::app!(app);

#[cfg(test)]
mod tests {
    use super::*;
    use eidos::{eidos_ui_event, eidos_ui_layout, Bytes, Frames, UiSize};
    fn control(ui: &Ui, label: &str) -> u32 {
        ui.inspect()
            .into_iter()
            .find(|n| n.label == label || n.text == label)
            .unwrap()
            .id
    }
    fn event(ui: &mut Ui, id: u32, kind: u32, text: &str, checked: bool) {
        assert_eq!(
            unsafe {
                eidos_ui_event(
                    ui,
                    id,
                    kind,
                    Bytes {
                        data: text.as_ptr(),
                        len: text.len(),
                    },
                    checked as u8,
                )
            },
            1
        );
    }
    #[test]
    fn adds_filters_completes_reorders_and_deletes_through_native_events() {
        let mut ui = app();
        let draft = control(&ui, "New task");
        event(&mut ui, draft, 1, "Added task", false);
        let add = control(&ui, "Add task");
        event(&mut ui, add, 0, "", false);
        assert_eq!(
            ui.inspect()
                .iter()
                .filter(|n| n.label == "Task title")
                .count(),
            4
        );
        let ids: Vec<_> = ui
            .inspect()
            .iter()
            .filter(|n| n.label == "Task title")
            .map(|n| n.id)
            .collect();
        let reverse = control(&ui, "Reverse order");
        event(&mut ui, reverse, 0, "", false);
        assert_eq!(
            ids,
            ui.inspect()
                .iter()
                .filter(|n| n.label == "Task title")
                .map(|n| n.id)
                .collect::<Vec<_>>()
        );
        let filter = control(&ui, "Filter tasks");
        event(&mut ui, filter, 1, "Added", false);
        assert_eq!(
            ui.inspect()
                .iter()
                .filter(|n| n.label == "Task title")
                .count(),
            1
        );
        let done = control(&ui, "Done");
        event(&mut ui, done, 2, "", true);
        let clear = control(&ui, "Clear completed");
        event(&mut ui, clear, 0, "", false);
        assert!(ui
            .inspect()
            .iter()
            .any(|n| n.text == "No tasks match your filter."));
    }
    unsafe extern "C" fn measure(_: *mut std::ffi::c_void, _: u32, width: f32, _: f32) -> UiSize {
        UiSize {
            width: if width < 0. { 110. } else { width.min(110.) },
            height: 28.,
        }
    }
    #[test]
    fn controls_fit_a_phone_width() {
        let mut ui = app();
        let mut out = Frames::default();
        assert_eq!(
            unsafe {
                eidos_ui_layout(
                    &mut ui,
                    320.,
                    640.,
                    Some(measure),
                    std::ptr::null_mut(),
                    &mut out,
                )
            },
            1
        );
        for frame in unsafe { std::slice::from_raw_parts(out.data, out.len) } {
            assert!(frame.x >= 0. && frame.x + frame.width <= 320.1, "{frame:?}");
        }
    }
}
