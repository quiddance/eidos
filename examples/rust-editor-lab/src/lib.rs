use eidos::{signal, style, ui, EditorState, Signal, TextRange, TextStyle, Ui, Wrap};

const SAMPLE: &str = "Hello, world! 😀\nქართული · 日本語 · مرحبا\nSelect text, then apply a format.\nUse the native clipboard and Undo commands.";

fn format_selection(state: &Signal<EditorState>, edit: impl FnMut(&mut TextStyle)) {
    state.update(|document| {
        if !document.read_only {
            document
                .format(document.selection, edit)
                .expect("native selection is valid");
        }
    });
}
fn app() -> Ui {
    let mut app = Ui::new("Eidos Editor Lab", "dev.eidos.editorlab", 640., 760.);
    let document = signal(EditorState::plain(SAMPLE));
    let viewport = app.viewport();
    app.scroll(style! {grow:1}, |ui| {
        ui.column(style! {padding:16,gap:10}, |ui| {
            ui! { ui, text("Editor Lab").style(|| style! {font_size:24}); }
            ui.text(|| "Select a range to format it. Native selection, clipboard, and Undo remain available.".into());
            ui.row(style! {gap:8,wrap:Wrap::Wrap}, |ui| {
                for (label, attribute) in [("Bold",0),("Italic",1),("Underline",2),("Strike",3)] {
                    let state=document.clone();
                    ui.button(label,move||format_selection(&state,|style| match attribute {
                        0=>style.bold= !style.bold,1=>style.italic= !style.italic,
                        2=>style.underline= !style.underline,_=>style.strikethrough= !style.strikethrough,
                    }));
                }
                let state=document.clone();
                ui.button("Blue",move||format_selection(&state,|style|style.foreground=Some(eidos::Color::rgb(0x165dce))));
                let state=document.clone();
                ui.button("Clear format",move||format_selection(&state,|style|*style=TextStyle::default()));
            });
            let size=viewport.clone();
            ui! { ui, editor("Document", document.clone()).style(move||style! {height:(size.get().height*0.36).clamp(180.,320.),min_width:0}); }
            let state=document.clone();ui.text(move||format!("Selection: {}..{}",state.get().selection.start,state.get().selection.end));
            let state=document.clone();ui.text(move||match state.get().composition {Some(r)=>format!("Composition: {}..{}",r.start,r.end),None=>"Composition: none".into()});
            let state=document.clone();ui.text(move||format!("Document text: {}",state.get().text));
            let state=document.clone();ui.text(move||format!("Read only: {}",state.get().read_only));
            ui.row(style!{gap:8,wrap:Wrap::Wrap},|ui|{
                let state=document.clone();ui.button("Toggle read only",move||state.update(|s|s.read_only= !s.read_only));
                let state=document.clone();ui.button("Select all",move||state.update(|s|s.selection=TextRange{start:0,end:s.text.encode_utf16().count() as u32}));
                let state=document.clone();ui.button("Replace document",move||state.set(EditorState::plain("Replaced from Rust.\nUnicode: 🦀 e\u{301} 日本語")));
                ui.button("Reset document",move||document.set(EditorState::plain(SAMPLE)));
            });
        });
    });
    app
}
eidos::app!(app);
