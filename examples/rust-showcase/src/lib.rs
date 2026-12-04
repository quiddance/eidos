use eidos::{memo, signal, style, ui, Signal, Style, Ui};

#[derive(Clone, Copy, PartialEq)]
enum Category {
    All,
    Controls,
    Layout,
    Reactive,
}
#[derive(Clone, PartialEq)]
struct Preview {
    id: u32,
    name: &'static str,
    category: Category,
}
fn previews() -> Vec<Preview> {
    [
        (1, "Text", Category::Controls),
        (2, "Button", Category::Controls),
        (3, "Input", Category::Controls),
        (4, "Toggle", Category::Controls),
        (5, "Rows and columns", Category::Layout),
        (6, "Scroll", Category::Layout),
        (7, "Conditional section", Category::Reactive),
        (8, "Keyed collection", Category::Reactive),
    ]
    .into_iter()
    .map(|(id, name, category)| Preview { id, name, category })
    .collect()
}
fn paint(custom: Signal<bool>) -> impl Fn() -> Style {
    move || {
        if custom.get() {
            style! {foreground:0x214f70ffu32,font_size:18,border_color:0x87a9bfff_u32,border_width:1,radius:6}
        } else {
            Style::default()
        }
    }
}
fn preview(ui: &mut Ui, item: Preview, custom: Signal<bool>) {
    ui.text(move || item.name.to_string())
        .style(|| style! {font_size:20});
    match item.id {
        1 => {
            ui.text(|| "ქართული · 日本語 · Native text".into())
                .style(paint(custom));
        }
        2 => {
            let count = signal(0);
            let read = count.clone();
            ui.text(move || format!("Clicks: {}", read.get()));
            ui.button("Click preview", move || count.update(|v| *v += 1))
                .style(paint(custom));
        }
        3 => {
            let value = signal(String::new());
            ui.input("Preview input", value.clone())
                .style(paint(custom));
            ui.text(move || format!("You entered: {}", value.get()));
        }
        4 => {
            let value = signal(false);
            ui.toggle("Preview toggle", value.clone())
                .style(paint(custom));
            ui.text(move || format!("Checked: {}", value.get()));
        }
        5 => {
            ui.row(style! {gap:8}, |ui| {
                ui.column(style! {grow:1,padding:8}, |ui| {
                    ui.text(|| "Left".into()).style(paint(custom.clone()));
                });
                ui.column(style! {grow:1,padding:8}, |ui| {
                    ui.text(|| "Right".into()).style(paint(custom.clone()));
                });
            });
        }
        6 => {
            ui.scroll(style! {height:100}, |ui| {
                for row in 1..=8 {
                    ui.text(move || format!("Scroll item {row}"))
                        .style(paint(custom.clone()));
                }
            });
        }
        7 => {
            let visible = signal(false);
            ui.toggle("Mount preview", visible.clone());
            ui.show_when(
                move || visible.get(),
                |ui| {
                    let count = signal(0);
                    let read = count.clone();
                    ui.text(move || format!("Local count: {}", read.get()));
                    ui.button("Increment local", move || count.update(|v| *v += 1));
                },
            );
        }
        8 => {
            let items = signal(vec![1, 2, 3]);
            let read = items.clone();
            ui.for_each_keyed(
                move || read.get(),
                |id| *id,
                |ui, item| {
                    ui.text(move || format!("Stable row {}", item.get()));
                },
            );
            ui.button("Reverse preview rows", move || {
                items.update(|items| items.reverse())
            });
        }
        _ => unreachable!(),
    }
}
fn app() -> Ui {
    let mut ui = Ui::new("Eidos Showcase", "dev.eidos.showcase", 900., 800.);
    let query = signal(String::new());
    let category = signal(Category::All);
    let custom = signal(false);
    let visible = memo({
        let query = query.clone();
        let category = category.clone();
        move || {
            let query = query.get().to_lowercase();
            let category = category.get();
            previews()
                .into_iter()
                .filter(|item| {
                    (category == Category::All || item.category == category)
                        && item.name.to_lowercase().contains(&query)
                })
                .collect::<Vec<_>>()
        }
    });
    let cards = {
        let custom = custom.clone();
        move |ui: &mut Ui, item: Signal<Preview>| {
            ui.column(style! {padding:12,gap:8}, |ui| {
                preview(ui, item.get(), custom.clone())
            });
        }
    };
    ui! {ui,
        scroll(grow:1){
            column(padding:20,gap:12){
                text("Native component gallery");
                input("Search components",query);
                toggle("Use custom styling",custom);
                rust {
                    ui.row(style!{gap:6},|ui|{
                        for (label,value) in [("All",Category::All),("Controls",Category::Controls),("Layout",Category::Layout),("Reactive",Category::Reactive)]{
                            let category=category.clone();
                            ui.button(label,move||category.set(value)).style(||style!{shrink:1});
                        }
                    });
                }
                text({let visible=visible.clone();move||format!("{} previews",visible.get().len())});
                for_each_keyed(move||visible.get(),|item:&Preview|item.id,cards);
            }
        }
    }
    ui
}
eidos::app!(app);
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn categories_and_search_select_only_supported_previews() {
        assert_eq!(previews().len(), 8);
        assert_eq!(
            previews()
                .iter()
                .filter(|p| p.category == Category::Controls)
                .count(),
            4
        );
        let ui = app();
        assert!(ui.inspect().iter().any(|n| n.label == "Search components"));
    }
}
