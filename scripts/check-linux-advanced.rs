//! Link with the GTK keyboard and accessibility fixture.
use eidos::*;

fn app() -> Ui {
    let mut ui = Ui::new("Advanced", "dev.eidos.advanced", 480., 620.);
    let items = ["Alpha", "Beta"]
        .into_iter()
        .map(|name| Choice {
            key: name.into(),
            label: name.into(),
        })
        .collect::<Vec<_>>();
    ui.combobox(
        "City",
        signal(ChoiceState {
            items: items.clone(),
            selected: None,
        }),
    );
    ui.multi_select(
        "Tags",
        signal(MultiSelectState {
            items,
            selected: Default::default(),
        }),
    );
    let action = signal(String::new());
    let write = action.clone();
    let open = signal(false);
    let show = open.clone();
    ui.button("Palette", move || show.set(true));
    ui.command_palette(
        CommandPalette::new("Commands").shortcut('k'),
        open,
        || {
            vec![
                PaletteCommand::new("add", "Add"),
                PaletteCommand::new("edit", "Edit"),
            ]
        },
        move |key| write.set(key),
    );
    ui.text(move || action.get());
    ui.tree_view(TreeView::new("Files", || {
        vec![TreeNode::branch("docs", "Docs", || {
            vec![TreeNode::leaf("note", "Note")]
        })]
    }))
    .style(|| style! {height:140});
    ui.table(Table::new(
        "Items",
        vec![TableColumn::new("Name"), TableColumn::new("Size").numeric()],
        signal(vec![
            TableRow::new("a", ["Alpha", "10"]),
            TableRow::new("b", ["Beta", "2"]),
        ]),
    ))
    .style(|| style! {height:160});
    ui
}
eidos::app!(app);
