use eidos::{ui, Ui};
fn app() -> Ui {
    let mut ui = Ui::new("Eidos Hello", "dev.eidos.hello", 640., 480.);
    ui! {ui,column(padding:24,gap:12){text("Hello, native world!");}}
    ui
}
eidos::app!(app);
