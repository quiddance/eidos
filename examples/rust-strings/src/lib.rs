use eidos::{signal, ui, Ui};
fn app() -> Ui {
    let mut ui = Ui::new("Eidos Strings", "dev.eidos.strings", 640., 480.);
    let value = signal("ქართული · 日本語 · 🙂".to_string());
    ui! {ui,column(padding:24,gap:12){text("Quotes: \"native\" and a backslash: \\");input("Unicode text",value.clone());text(move||format!("You entered: {}",value.get()));}}
    ui
}
eidos::app!(app);
