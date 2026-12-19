#!/usr/bin/env python3
"""Check search navigation, selection and tree expansion with native AppKit or a booted UIKit simulator."""
from apple_fixture import run_fixture

SOURCE = r'''
use eidos::*;
fn app() -> Ui {
    let mut ui = Ui::new("Advanced", "dev.eidos.advancedcheck", 360., 600.);
    let items = vec![Choice { key: "a".into(), label: "Alpha".into() },
                     Choice { key: "b".into(), label: "Beta".into() }];
    let model = signal(ChoiceState { items: items.clone(), selected: None });
    ui.combobox("City", model.clone());
    ui.badge(move || model.get().selected.unwrap_or_default());
    ui.multi_select("Tags", signal(MultiSelectState { items, selected: Default::default() }));
    ui.tree_view(TreeView::new("Files", || vec![
        TreeNode::branch("docs", "Docs", || vec![TreeNode::leaf("note","Note")])
    ])).style(|| style! {height: 140});
    ui.table(Table::new("Items", vec![TableColumn::new("Name"), TableColumn::new("Size").numeric()],
        signal(vec![TableRow::new("a",["Alpha","10"]), TableRow::new("b",["Beta","2"])])))
        .style(|| style! {height: 160});
    ui.input("Command target", signal(String::new()));
    let palette = signal(false);
    let show = palette.clone();
    ui.button("Run", move || show.set(true));
    ui.command_palette(CommandPalette::new("Commands").shortcut('k'), palette,
        || vec![PaletteCommand::new("a", "Add")], move |_: String| {});
    ui
}
eidos::app!(app);
'''

if __name__ == '__main__':
    run_fixture('Advanced', SOURCE, __doc__)
