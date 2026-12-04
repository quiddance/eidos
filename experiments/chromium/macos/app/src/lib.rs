use eidos::{signal, style, NativeExtension, Ui};
struct ChromiumPage;
impl NativeExtension for ChromiumPage {
    const NAME: &'static str = "dev.eidos.experimental.chromium.page";
    const VERSION: u32 = 1;
    type Properties = String;
    type Event = String;
    fn encode(value: &String) -> Vec<u8> { value.as_bytes().to_vec() }
    fn decode_event(bytes: &[u8]) -> Result<String, String> {
        String::from_utf8(bytes.to_vec()).map_err(|e| e.to_string())
    }
}
fn app() -> Ui {
    let mut ui = Ui::new("Eidos Chromium integration", "dev.eidos.chromiumexperiment", 900., 700.);
    let url = signal("first.html".to_string());
    let title = signal("Waiting for Chromium".to_string());
    ui.column(style! {padding:12,gap:8,grow:1}, |ui| {
        ui.text(|| "Eidos controls with a full Chromium native surface".into());
        let read = title.clone();
        ui.text(move || format!("Page: {}", read.get()));
        let write = url.clone();
        ui.button("Navigate to second page", move || write.set("second.html".into()));
        let read = url.clone();
        ui.native::<ChromiumPage>("Chromium page", move || read.get(), move |value| title.set(value))
            .style(|| style! {grow:1});
    });
    ui
}
eidos::app!(app);
