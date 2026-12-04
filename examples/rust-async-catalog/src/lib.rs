use eidos::{
    batch, memo, on_cleanup, signal, style, Lifecycle, SendError, Sender, Ui, VirtualOptions,
    VirtualSource,
};
use std::{
    cell::Cell,
    rc::Rc,
    sync::{
        atomic::{AtomicBool, Ordering},
        Arc,
    },
    thread,
    time::Duration,
};
#[derive(Clone, PartialEq)]
struct Record {
    id: u64,
    name: String,
}
enum Update {
    Progress(usize),
    Finished(Result<Vec<Record>, String>),
}
struct Response {
    generation: u64,
    update: Update,
}
fn load(generation: u64, fail: bool, cancel: Arc<AtomicBool>, sender: Sender<Response>) {
    thread::spawn(move || {
        let mut records = Vec::with_capacity(1000);
        for chunk in 0..10 {
            if cancel.load(Ordering::Acquire) || sender.is_closed() {
                return;
            }
            thread::sleep(Duration::from_millis(75));
            records.extend((chunk * 100..(chunk + 1) * 100).map(|id| Record {
                id,
                name: format!("Catalog record {id:04}"),
            }));
            // Progress is replaceable; a full queue may drop it. Completion retries.
            let _ = sender.try_send(Response {
                generation,
                update: Update::Progress(records.len()),
            });
        }
        let result = if fail {
            Err("The local provider rejected this request. Retry with failure disabled.".into())
        } else {
            Ok(records)
        };
        let mut response = Response {
            generation,
            update: Update::Finished(result),
        };
        loop {
            if cancel.load(Ordering::Acquire) || sender.is_closed() {
                return;
            }
            match sender.try_send(response) {
                Ok(()) | Err(SendError::Closed(_)) => return,
                Err(SendError::Full(value)) => {
                    response = value;
                    thread::sleep(Duration::from_millis(2));
                }
            }
        }
    });
}
#[derive(Clone, PartialEq)]
struct Request {
    id: u64,
    fail: bool,
}
fn catalog(ui: &mut Ui) {
    let records = signal(Vec::<Record>::new());
    let status = signal("Choose Load catalog.".to_string());
    let query = signal(String::new());
    let fail = signal(false);
    let request = signal(None::<Request>);
    let next = Rc::new(Cell::new(0u64));
    let (jobs, phase) = (request.clone(), status.clone());
    ui.on_lifecycle(move |event| {
        if matches!(event, Lifecycle::Background | Lifecycle::Closing) {
            jobs.set(None);
            if event != Lifecycle::Closing {
                phase.set("Request cancelled while backgrounded.".into());
            }
        }
    });
    ui.toggle("Fail next request", fail.clone());
    let (jobs, phase) = (request.clone(), status.clone());
    ui.button("Load catalog", move || {
        let id = next.get() + 1;
        next.set(id);
        batch(|| {
            phase.set(format!("Loading request {id} on a worker thread…"));
            jobs.set(Some(Request {
                id,
                fail: fail.get(),
            }));
        });
    });
    let (jobs, phase) = (request.clone(), status.clone());
    ui.button("Cancel request", move || {
        batch(|| {
            jobs.set(None);
            phase.set("Request cancelled. Existing records retained.".into());
        });
    });
    let (jobs, rows, phase) = (request.clone(), records.clone(), status.clone());
    ui.for_each_keyed(
        move || request.get().into_iter().collect::<Vec<_>>(),
        |request| request.id,
        move |ui, item| {
            let request = item.get();
            let cancel = Arc::new(AtomicBool::new(false));
            let cleanup = cancel.clone();
            on_cleanup(move || cleanup.store(true, Ordering::Release));
            let (jobs, rows, phase) = (jobs.clone(), rows.clone(), phase.clone());
            let sender = ui.channel(2, move |response: Response| {
                if response.generation != request.id {
                    return;
                }
                match response.update {
                    Update::Progress(count) => {
                        phase.set(format!("Request {}: {count}/1000 records", request.id))
                    }
                    Update::Finished(result) => batch(|| {
                        match result {
                            Ok(items) => {
                                let count = items.len();
                                rows.set(items);
                                phase.set(format!("Loaded {count} records."));
                            }
                            Err(error) => phase.set(error),
                        }
                        jobs.set(None);
                    }),
                }
            });
            load(request.id, request.fail, cancel, sender);
        },
    );
    ui.text(move || status.get());
    ui.input("Filter catalog", query.clone());
    let filtered = memo(move || {
        let query = query.get().to_lowercase();
        records.with(|rows| {
            rows.iter()
                .filter(|r| r.name.to_lowercase().contains(&query))
                .cloned()
                .collect::<Vec<_>>()
        })
    });
    let total = filtered.clone();
    ui.text(move || format!("Visible records: {}", total.with(Vec::len)));
    ui.virtual_list(
        style! {height:360,grow:1},
        VirtualOptions::default(),
        VirtualSource::memo(filtered, |row| row.id),
        |ui, row| {
            ui.text(move || row.get().name);
        },
    );
}
fn app() -> Ui {
    let mut ui = Ui::new("Eidos Async Catalog", "dev.eidos.asynccatalog", 560., 720.);
    let mounted = signal(true);
    let lifecycle = signal("Starting".to_string());
    let events = lifecycle.clone();
    ui.on_lifecycle(move |event| events.set(format!("Application: {event:?}")));
    ui.scroll(style! {grow:1}, |ui| {
      ui.column(style!{padding:20,gap:10,grow:1},|ui| {
        ui.text(||"Asynchronous local catalog".into()).style(||style!{font_size:24});
        ui.text(||"Worker results cross a bounded UI channel. Unmount cancels the request and its subscriptions.".into());
        ui.toggle("Mount catalog",mounted.clone());ui.text(move||lifecycle.get());
        ui.show_when(move||mounted.get(),catalog);
      });
    });
    ui
}
eidos::app!(app);

#[cfg(test)]
mod tests {
    use super::*;
    use eidos::{eidos_ui_dispatch, eidos_ui_event, Bytes};
    fn event(ui: &mut Ui, label: &str, kind: u32, checked: bool) {
        let id = ui
            .inspect()
            .iter()
            .find(|n| n.label == label || n.text == label)
            .unwrap()
            .id;
        assert_eq!(
            unsafe { eidos_ui_event(ui, id, kind, Bytes::default(), checked as u8) },
            1
        );
    }
    fn has(ui: &Ui, text: &str) -> bool {
        ui.inspect().iter().any(|n| n.text == text)
    }
    fn wait(ui: &mut Ui, text: &str) {
        let deadline = std::time::Instant::now() + Duration::from_secs(3);
        while !has(ui, text) {
            assert!(std::time::Instant::now() < deadline, "missing {text}");
            thread::sleep(Duration::from_millis(5));
            assert_eq!(unsafe { eidos_ui_dispatch(ui) }, 1);
        }
    }
    #[test]
    fn worker_error_retry_replacement_and_unmount_use_scoped_binary_dispatch() {
        let mut ui = app();
        event(&mut ui, "Load catalog", 0, false);
        assert!(has(&ui, "Loading request 1 on a worker thread…"));
        event(&mut ui, "Fail next request", 2, true);
        event(&mut ui, "Load catalog", 0, false);
        wait(
            &mut ui,
            "The local provider rejected this request. Retry with failure disabled.",
        );
        assert!(has(&ui, "Visible records: 0"));
        event(&mut ui, "Load catalog", 0, false);
        event(&mut ui, "Fail next request", 2, false);
        event(&mut ui, "Load catalog", 0, false);
        wait(&mut ui, "Loaded 1000 records.");
        event(&mut ui, "Load catalog", 0, false);
        event(&mut ui, "Cancel request", 0, false);
        thread::sleep(Duration::from_millis(800));
        assert_eq!(unsafe { eidos_ui_dispatch(&mut ui) }, 1);
        assert!(has(&ui, "Request cancelled. Existing records retained."));
        event(&mut ui, "Load catalog", 0, false);
        event(&mut ui, "Mount catalog", 2, false);
        event(&mut ui, "Mount catalog", 2, true);
        thread::sleep(Duration::from_millis(800));
        assert_eq!(unsafe { eidos_ui_dispatch(&mut ui) }, 1);
        assert!(has(&ui, "Choose Load catalog."));
        assert!(has(&ui, "Visible records: 0"));
    }
}
