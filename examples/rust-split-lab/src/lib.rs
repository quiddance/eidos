use eidos::{signal, style, ui, EditorState, SplitAxis, SplitPane, SplitState, Ui, Wrap};
fn app() -> Ui {
    let mut app = Ui::new("Eidos Split Lab", "dev.eidos.splitlab", 800., 760.);
    let split = signal(SplitState {
        position: 0.4,
        min_first: 80.,
        min_second: 120.,
        collapsed: None,
    });
    let nested = signal(SplitState {
        position: 0.5,
        min_first: 80.,
        min_second: 80.,
        collapsed: None,
    });
    let first = signal(EditorState::plain(
        "First pane\nEdit this text, collapse the pane, then restore it.",
    ));
    let second = signal(EditorState::plain(
        "Upper pane\nThis document stays mounted while either divider moves.",
    ));
    let third = signal(EditorState::plain(
        "Lower pane\nDrag the horizontal divider above me.",
    ));
    let viewport = app.viewport();
    app.scroll(style!{grow:1},|ui|{
        ui.column(style!{padding:12,gap:10},|ui|{
            ui!{ui,text("Split Lab").style(||style!{font_size:24});}
            ui.text(||"Drag either divider or focus it and use arrow keys. Panes keep their text when collapsed.".into());
            let state=split.clone();ui.text(move||format!("Split: {:.0} percent",state.get().position*100.));
            ui.row(style!{gap:8,wrap:Wrap::Wrap},|ui|{
                for (label,collapsed) in [("Collapse first",Some(SplitPane::First)),("Collapse second",Some(SplitPane::Second)),("Restore panes",None)] {
                    let state=split.clone();ui.button(label,move||state.update(|s|s.collapsed=collapsed));
                }
                let state=split.clone();ui.button("Reset divider",move||state.update(|s|{s.position=0.4;s.collapsed=None;}));
                let state=nested.clone();ui.button("Toggle lower pane",move||state.update(|s|s.collapsed=if s.collapsed.is_some(){None}else{Some(SplitPane::Second)}));
            });
            let frame=ui.column(style!{height:480},|ui|{
                ui.split(SplitAxis::Horizontal,split.clone(),style!{grow:1,min_width:0},|ui|{
                    ui!{ui,editor("First pane document",first.clone()).style(||style!{grow:1,min_width:0,min_height:0});}
                },|ui|{
                    ui.split(SplitAxis::Vertical,nested,style!{grow:1,min_width:0,min_height:0},|ui|{
                        ui!{ui,editor("Upper pane document",second.clone()).style(||style!{grow:1,min_width:0,min_height:0});}
                    },|ui|{
                        ui!{ui,editor("Lower pane document",third.clone()).style(||style!{grow:1,min_width:0,min_height:0});}
                    });
                });
            });
            frame.style(move||style!{height:(viewport.get().height*0.6).clamp(280.,600.),min_width:0});
            ui.text(||"Minimum widths: 80 and 120. Inner minimum heights: 80 each. Smaller viewports shrink these proportions.".into());
        });
    });
    app
}
eidos::app!(app);
