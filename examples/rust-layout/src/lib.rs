use eidos::{ui, Ui};
fn app() -> Ui {
    let mut ui = Ui::new("Eidos Layout", "dev.eidos.layout", 640., 480.);
    ui! {ui,column(padding:24,gap:16){text("Rows and columns");row(gap:16){column(width:250,gap:8){text("Left column");text("A second native label");}column(grow:1){text("Right column");}}}}
    ui
}
eidos::app!(app);
