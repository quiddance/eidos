use eidos::{signal, style, Memo, Signal, Ui, Window, WindowOptions, WindowState};

#[derive(Clone)]
struct Child {
    window: Window,
    state: Memo<WindowState>,
}
impl PartialEq for Child {
    fn eq(&self, other: &Self) -> bool {
        self.window == other.window
    }
}
impl Eq for Child {}

fn content(ui: &mut Ui, count: Signal<u32>, text: Signal<String>, name: &'static str) {
    let windows = ui.windows();
    let status = signal("Ready".to_owned());
    let children: Signal<Vec<Child>> = signal(Vec::new());
    let capabilities = ui.capabilities();
    ui.scroll(style! { grow: 1 }, |ui| {
        ui.column(style! { padding: 20, gap: 12 }, |ui| {
            ui.text(move || format!("Window Lab: {name}"))
                .style(|| style! { font_size: 24 });
            ui.input("Shared text", text.clone());
            let read = count.clone();
            ui.text(move || format!("Shared count: {}", read.get()));
            let increment = count.clone();
            ui.button("Increment shared count", move || {
                increment.update(|value| *value += 1)
            });
            let manager = windows.clone();
            let output = status.clone();
            let opened = children.clone();
            let open_count = count.clone();
            let open_text = text.clone();
            ui.button("Open window", move || {
                opened.update(|values| {
                    values.retain(|child| {
                        !matches!(
                            child.state.get(),
                            WindowState::Closed | WindowState::Failed(_)
                        )
                    })
                });
                let shared_count = open_count.clone();
                let shared_text = open_text.clone();
                match manager.open(
                    WindowOptions::new("Eidos child window", 480., 600.),
                    move |ui| content(ui, shared_count, shared_text, "child"),
                ) {
                    Ok(window) => {
                        let child = Child {
                            state: window.state(),
                            window,
                        };
                        opened.update(|values| values.push(child));
                        output.set("Window requested".into());
                    }
                    Err(error) => output.set(error.to_string()),
                }
            });
            let manager = windows.clone();
            let output = status.clone();
            ui.button("Open child and close this window", move || {
                let shared_count = count.clone();
                let shared_text = text.clone();
                match manager.open(
                    WindowOptions::new("Eidos child window", 480., 600.),
                    move |ui| content(ui, shared_count, shared_text, "child"),
                ) {
                    Ok(_) => {
                        if let Err(error) = manager.close_current() {
                            output.set(error.to_string());
                        }
                    }
                    Err(error) => output.set(error.to_string()),
                }
            });
            let manager = windows.clone();
            let output = status.clone();
            ui.button("Activate this window", move || {
                output.set(match manager.activate_current() {
                    Ok(()) => "Activation requested".into(),
                    Err(error) => error.to_string(),
                });
            });
            let output = status.clone();
            ui.button("Close this window", move || {
                if let Err(error) = windows.close_current() {
                    output.set(error.to_string());
                }
            });
            ui.text(move || {
                format!(
                    "Children: {:?}",
                    children
                        .get()
                        .iter()
                        .map(|child| child.state.get())
                        .collect::<Vec<_>>()
                )
            });
            ui.text(move || format!("Capabilities: {:?}", capabilities.get()));
            ui.text(move || status.get());
        });
    });
}
fn app() -> Ui {
    let mut app = Ui::new("Eidos Window Lab", "dev.eidos.windowlab", 560., 720.);
    content(
        &mut app,
        signal(0),
        signal("Shared across independent windows".into()),
        "main",
    );
    app
}
eidos::app!(app);
