use eidos::{signal, style, ui, SelectedFile, SystemOperation, Ui};
use std::rc::Rc;

fn app() -> Ui {
    let mut app = Ui::new(
        "Eidos File Workbench",
        "dev.eidos.fileworkbench",
        620.,
        600.,
    );
    let file = signal(Rc::new(SelectedFile {
        name: "example.bin".into(),
        bytes: vec![0, 1, 2, 255, b'E', b'i', b'd', b'o', b's'],
    }));
    let name = signal("export.bin".to_string());
    let status = signal("Choose a file up to 1 MiB, or export the sample bytes.".to_string());
    app.column(style! {padding:20,gap:12,grow:1}, |ui| {
        ui! {ui,text("File workbench");}
        let system = ui.system();
        let (service, output) = (system.clone(), status.clone());
        ui.button("Check file support", move || {
            let done = output.clone();
            if let Err(error) = service.capabilities(move |result| {
                done.set(match result {
                    Ok(caps) => format!(
                        "Open file: {}; export file: {}",
                        caps.supports(SystemOperation::OpenFile),
                        caps.supports(SystemOperation::ExportFile)
                    ),
                    Err(error) => format!("{:?}: {}", error.kind, error.message),
                });
            }) {
                output.set(error.to_string());
            }
        });
        let (service, output, selected) = (system.clone(), status.clone(), file.clone());
        ui.button("Open file", move || {
            let (done, selected) = (output.clone(), selected.clone());
            match service.open_file(1024 * 1024, move |result| match result {
                Ok(file) => {
                    done.set(format!("Opened {} bytes.", file.bytes.len()));
                    selected.set(Rc::new(file));
                }
                Err(error) => done.set(format!("{:?}: {}", error.kind, error.message)),
            }) {
                Ok(_) => output.set("Choose a file in the system picker.".into()),
                Err(error) => output.set(error.to_string()),
            }
        });
        let selected = file.clone();
        ui.text(move || {
            let file = selected.get();
            format!("{}: {} bytes", file.name, file.bytes.len())
        });
        let selected = file.clone();
        ui.text(move || {
            selected
                .get()
                .bytes
                .iter()
                .take(32)
                .map(|byte| format!("{byte:02x}"))
                .collect::<Vec<_>>()
                .join(" ")
        });
        ui.input("Export filename", name.clone());
        let (service, output) = (system, status.clone());
        ui.button("Export file", move || {
            let done = output.clone();
            match service.export_file(name.get(), file.get().bytes.clone(), move |result| {
                done.set(match result {
                    Ok(()) => "File exported.".into(),
                    Err(error) => format!("{:?}: {}", error.kind, error.message),
                });
            }) {
                Ok(_) => output.set("Choose an export destination in the system picker.".into()),
                Err(error) => output.set(error.to_string()),
            }
        });
        ui.text(move || status.get());
    });
    app
}
eidos::app!(app);
