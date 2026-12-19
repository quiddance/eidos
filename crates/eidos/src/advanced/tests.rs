use super::*;

fn app() -> Ui {
    Ui::new("Controls", "org.test.advanced", 390., 620.)
}
fn choices() -> Vec<Choice> {
    ["Alpha", "Beta", "Gamma"]
        .into_iter()
        .map(|v| Choice {
            key: v.into(),
            label: v.into(),
        })
        .collect()
}
fn find(ui: &Ui, kind: u32, label: &str) -> u32 {
    ui.inspect()
        .into_iter()
        .find(|n| n.kind == kind && (n.label == label || n.text == label))
        .unwrap_or_else(|| panic!("Missing {kind} {label}"))
        .id
}
fn send(ui: &mut Ui, id: u32, kind: u32, text: &str, bits: u8) {
    assert_eq!(
        unsafe { eidos_ui_event(ui, id, kind, Bytes::of(text), bits) },
        1,
        "{}",
        ui.error.borrow()
    );
}
fn press(ui: &mut Ui, id: u32) {
    send(ui, id, 0, "", 0)
}
fn arrow(ui: &mut Ui, id: u32, direction: u8) {
    send(ui, id, 7, "", direction)
}
fn submit(ui: &mut Ui, id: u32) {
    send(ui, id, 3, "", 0)
}

unsafe extern "C" fn measure(_: *mut c_void, _: u32, _: f32, _: f32) -> UiSize {
    UiSize {
        width: 80.,
        height: 20.,
    }
}
fn layout(ui: &mut Ui, width: f32) -> BTreeMap<u32, Frame> {
    let mut frames = Frames::default();
    let mut commands = Commands::default();
    for _ in 0..12 {
        unsafe {
            assert_eq!(eidos_ui_updates(ui, &mut commands), 1);
            assert_eq!(
                eidos_ui_layout(
                    ui,
                    width,
                    620.,
                    Some(measure),
                    std::ptr::null_mut(),
                    &mut frames
                ),
                1,
                "{}",
                ui.error.borrow()
            );
        }
        if ui.inner.borrow().pending.is_empty() {
            return ui.inner.borrow().previous.clone();
        }
    }
    panic!("layout did not settle")
}

#[test]
fn combo_filters_does_not_submit_an_empty_set_and_revalidates_renamed_keys() {
    let mut ui = app();
    let state = signal(ChoiceState {
        items: choices(),
        selected: None,
    });
    let button = ui.combobox("City", state.clone());
    press(&mut ui, button.id);
    let field = find(&ui, 17, "City");
    send(&mut ui, field, 1, "absent", 0);
    submit(&mut ui, field);
    assert_eq!(state.get().selected, None);
    find(&ui, 2, "No results");
    send(&mut ui, field, 1, "a", 0);
    arrow(&mut ui, field, DOWN);
    state.update(|s| s.items[1].label = "Bethany".into());
    let renamed = find(&ui, 15, "Bethany");
    submit(&mut ui, field);
    assert_eq!(state.get().selected.as_deref(), Some("Beta"));
    assert!(ui.inner.borrow().overlays.is_empty());
    assert!(!ui.inner.borrow().navigation_keys.contains_key(&field));
    assert!(!ui.inner.borrow().nodes.contains_key(&renamed));
    arrow(&mut ui, field, UP);
    find(&ui, 3, "City · Bethany");
}

#[test]
fn multiple_selection_keeps_hidden_keys_and_toggles_each_match() {
    let mut ui = app();
    let model = signal(MultiSelectState {
        items: choices(),
        selected: BTreeSet::from(["Alpha".to_owned()]),
    });
    let button = ui.multi_select("Tags", model.clone());
    press(&mut ui, button.id);
    let field = find(&ui, 17, "Tags");
    send(&mut ui, field, 1, "bET", 0);
    submit(&mut ui, field);
    assert_eq!(model.get().selected.len(), 2);
    find(&ui, 15, "Beta, selected");
    submit(&mut ui, field);
    assert_eq!(model.get().selected, BTreeSet::from(["Alpha".into()]));
    let done = find(&ui, 3, "Done");
    press(&mut ui, done);
    assert!(ui.inner.borrow().overlays.is_empty());
}

#[test]
fn command_palette_matches_tokens_skips_disabled_and_ignores_retired_commands() {
    let mut ui = app();
    let open = signal(true);
    let enabled = signal(true);
    let read = enabled.clone();
    let actions = signal(Vec::new());
    let output = actions.clone();
    ui.command_palette(
        CommandPalette::new("Commands").shortcut('k'),
        open.clone(),
        move || {
            vec![
                PaletteCommand::new("one", "Create").enabled(false),
                PaletteCommand::new("two", "New folder")
                    .keywords("workspace project")
                    .enabled(read.get()),
                PaletteCommand::new("three", "Preferences").keywords("settings"),
            ]
        },
        move |key| output.update(|items| items.push(key)),
    );
    let field = find(&ui, 17, "Commands");
    send(&mut ui, field, 1, "PROJECT fol", 0);
    enabled.set(false);
    submit(&mut ui, field);
    assert!(open.get() && actions.get().is_empty());
    send(&mut ui, field, 1, "", 0);
    submit(&mut ui, field);
    assert_eq!(actions.get(), ["three"]);
    assert!(!open.get());
}

#[test]
fn tree_loads_only_on_expand_and_preserves_selection_while_collapsed() {
    let mut ui = app();
    let loads = Rc::new(Cell::new(0));
    let count = loads.clone();
    let selection = signal(None);
    let expanded = signal(BTreeSet::new());
    ui.tree_view(
        TreeView::new("Files", move || {
            let count = count.clone();
            vec![TreeNode::branch("a", "Folder", move || {
                count.set(count.get() + 1);
                vec![TreeNode::leaf("b", "File")]
            })]
        })
        .selection(selection.clone())
        .expanded(expanded.clone()),
    );
    assert_eq!(loads.get(), 0);
    let folder = find(&ui, 15, "Folder");
    arrow(&mut ui, folder, RIGHT);
    let child = find(&ui, 15, "File");
    assert_eq!(loads.get(), 1);
    assert!(ui
        .inner
        .borrow()
        .pending
        .iter()
        .any(|c| c.op == 41 && c.index == 2 && c.checked && c.id == folder));
    arrow(&mut ui, folder, DOWN);
    assert_eq!(selection.get().as_deref(), Some("b"));
    assert!(ui
        .inner
        .borrow()
        .pending
        .iter()
        .any(|c| c.op == 13 && c.id == child));
    let toggle = find(&ui, 15, "Toggle Folder");
    press(&mut ui, toggle);
    assert!(!ui.inner.borrow().nodes.contains_key(&child));
    assert_eq!(selection.get().as_deref(), Some("b"));
    press(&mut ui, toggle);
    let child = find(&ui, 15, "File");
    arrow(&mut ui, child, LEFT);
    assert_eq!(selection.get().as_deref(), Some("a"));
    arrow(&mut ui, folder, LEFT);
    assert!(expanded.get().is_empty());
    assert_eq!(loads.get(), 1);
}

#[test]
fn table_keeps_stable_keys_while_reordering_and_renaming() {
    let mut ui = app();
    let selected = signal(None);
    let sort = signal(None);
    let rows = signal(vec![
        TableRow::new("a", ["First", "10"]),
        TableRow::new("b", ["Second", "2"]),
        TableRow::new("c", ["Third", "2"]),
    ]);
    ui.table(
        Table::new(
            "Docs",
            vec![TableColumn::new("Name"), TableColumn::new("Size").numeric()],
            rows.clone(),
        )
        .selection(selected.clone())
        .sort(sort.clone()),
    );
    let first = find(&ui, 15, "Name First, Size 10");
    let second = find(&ui, 15, "Name Second, Size 2");
    press(&mut ui, first);
    let header = find(&ui, 3, "Size");
    press(&mut ui, header);
    assert_eq!(
        sort.get(),
        Some(TableSort {
            column: 1,
            descending: false
        })
    );
    let frames = layout(&mut ui, 390.);
    let third = find(&ui, 15, "Name Third, Size 2");
    assert!(frames[&second].y < frames[&third].y && frames[&third].y < frames[&first].y);
    assert_eq!(selected.get().as_deref(), Some("a"));
    rows.update(|items| items[0].cells[0] = "Updated".into());
    assert_eq!(find(&ui, 15, "Name Updated, Size 10"), first);
    press(&mut ui, header);
    let frames = layout(&mut ui, 390.);
    assert!(frames[&first].y < frames[&second].y);
    arrow(&mut ui, first, DOWN);
    assert_eq!(selected.get().as_deref(), Some("b"));
}

#[test]
fn large_table_bounds_mounted_rows_and_resizes_header_with_cells() {
    let mut ui = app();
    let rows = signal(
        (0..10_000)
            .map(|i| TableRow::new(i.to_string(), [format!("File {i}"), i.to_string()]))
            .collect(),
    );
    ui.table(Table::new(
        "Inventory",
        vec![
            TableColumn::new("Name"),
            TableColumn::new("Count").numeric(),
        ],
        rows,
    ));
    let initial = layout(&mut ui, 400.);
    let list = find(&ui, 7, "Inventory");
    let header = find(&ui, 3, "Count");
    let cell = find(&ui, 2, "0");
    let cell_column = ui.inner.borrow().nodes[&cell].parent.unwrap();
    let divider = ui.inspect().into_iter().find(|n| n.kind == 9).unwrap().id;
    let event = [1u64.to_le_bytes(), 0.7f64.to_le_bytes()].concat();
    assert_eq!(
        unsafe {
            eidos_ui_extension_event(
                &mut ui,
                divider,
                Bytes {
                    data: event.as_ptr(),
                    len: event.len(),
                },
            )
        },
        1
    );
    let resized = layout(&mut ui, 400.);
    let movement = |id| resized[&id].x - initial[&id].x;
    assert!(movement(header) > 30.);
    // Numeric labels stay pinned to the trailing edge while the cell resizes.
    assert_eq!(resized[&header].x, resized[&cell_column].x);
    assert_eq!(resized[&header].width, resized[&cell_column].width);
    assert_eq!(initial[&cell_column].x, initial[&header].x);
    assert!(resized[&cell_column].width < initial[&cell_column].width);
    let mounted = |ui: &Ui| ui.inspect().iter().filter(|n| n.kind == 15).count();
    assert!(mounted(&ui) < 24);
    assert_eq!(
        unsafe { eidos_ui_scroll(&mut ui, list, 92_000., 400., 210.) },
        1
    );
    assert!(mounted(&ui) < 24);
    assert!(!ui.inner.borrow().nodes.contains_key(&cell));
    press(&mut ui, header);
    layout(&mut ui, 400.);
    assert!(mounted(&ui) < 24);
    find(&ui, 2, "File 0");
}

#[test]
fn initial_selection_and_keyboard_navigation_reveal_the_measured_row() {
    let mut ui = app();
    let options = (0..100)
        .map(|i| Choice {
            key: i.to_string(),
            label: format!("Option {i}"),
        })
        .collect();
    let state = signal(ChoiceState {
        items: options,
        selected: Some("8".into()),
    });
    let button = ui.combobox("Numbers", state.clone());
    press(&mut ui, button.id);
    let field = find(&ui, 17, "Numbers");
    let list = find(&ui, 7, "Numbers");
    for i in 8..28 {
        let frames = layout(&mut ui, 390.);
        let row = find(
            &ui,
            15,
            &format!("Option {i}{}", if i == 8 { ", selected" } else { "" }),
        );
        let row = frames[&row];
        let viewport = frames[&list];
        assert!(
            row.y >= viewport.y - 0.5 && row.y + row.height <= viewport.y + viewport.height + 0.5,
            "row {i} {row:?} is outside {viewport:?}"
        );
        arrow(&mut ui, field, DOWN);
    }
    submit(&mut ui, field);
    assert_eq!(state.get().selected.as_deref(), Some("28"));
}

fn grid_focus(ui: &mut Ui, id: u32) {
    let data = [1u32.to_le_bytes(), id.to_le_bytes(), 0u32.to_le_bytes()].concat();
    assert_eq!(
        unsafe {
            eidos_ui_focus(
                ui,
                Bytes {
                    data: data.as_ptr(),
                    len: data.len(),
                },
            )
        },
        1,
        "{}",
        ui.error.borrow()
    );
}
fn grid_shortcut(ui: &mut Ui, label: &str) {
    let data = {
        let inner = ui.inner.borrow();
        let command = inner
            .pending
            .iter()
            .rev()
            .find(|c| c.op == 15 && c.label == label)
            .unwrap();
        assert_eq!(command.text[20], 1, "{label} disabled");
        [
            &1u32.to_le_bytes()[..],
            &command.id.to_le_bytes(),
            &command.text[..8],
        ]
        .concat()
    };
    assert_eq!(
        unsafe {
            eidos_ui_shortcut(
                ui,
                Bytes {
                    data: data.as_ptr(),
                    len: data.len(),
                },
            )
        },
        1,
        "{}",
        ui.error.borrow()
    );
}
fn grid_rows() -> Signal<Vec<TableRow>> {
    signal(vec![
        TableRow::new("a", ["Alpha", "10", "A"]),
        TableRow::new("b", ["Beta", "2", "B"]),
    ])
}
fn sorted_grid(rows: Signal<Vec<TableRow>>) -> DataGrid {
    DataGrid::new(
        "Stock",
        vec![
            TableColumn::new("Name"),
            TableColumn::new("Count").numeric(),
            TableColumn::new("Ref").read_only(),
        ],
        rows,
    )
    .sort(signal(Some(TableSort {
        column: 1,
        descending: false,
    })))
}
#[test]
fn grid_arrows_follow_sort_and_edits_preserve_external_changes() {
    let mut ui = app();
    let rows = grid_rows();
    let selection = signal(None);
    ui.data_grid(sorted_grid(rows.clone()).selection(selection.clone()));
    layout(&mut ui, 390.);
    let beta = find(&ui, 15, "Name: Beta");
    arrow(&mut ui, beta, RIGHT);
    assert_eq!(selection.get(), Some(GridCell::new("b", 1)));
    let two = find(&ui, 15, "Count: 2");
    arrow(&mut ui, two, DOWN);
    assert_eq!(selection.get(), Some(GridCell::new("a", 1)));
    let ten = find(&ui, 15, "Count: 10");
    press(&mut ui, ten);
    let input = find(&ui, 4, "Count");
    grid_focus(&mut ui, input);
    send(&mut ui, input, 1, "1", 0);
    assert_eq!(rows.get()[0].cells[1], "10");
    submit(&mut ui, input);
    assert_eq!(rows.get()[0].cells[1], "1");
    let one = find(&ui, 15, "Count: 1");
    assert!(ui
        .inner
        .borrow()
        .pending
        .iter()
        .any(|c| c.op == 13 && c.id == one));
    arrow(&mut ui, one, DOWN);
    assert_eq!(selection.get(), Some(GridCell::new("b", 1)));
    press(&mut ui, one);
    let input = find(&ui, 4, "Count");
    grid_focus(&mut ui, input);
    send(&mut ui, input, 1, "5", 0);
    rows.update(|r| r[0].cells[1] = "7".into());
    grid_focus(&mut ui, 0);
    assert_eq!(rows.get()[0].cells[1], "7");
    let seven = find(&ui, 15, "Count: 7");
    press(&mut ui, seven);
    let input = find(&ui, 4, "Count");
    grid_focus(&mut ui, input);
    send(&mut ui, input, 1, "3", 0);
    grid_shortcut(&mut ui, "Cancel edit");
    assert_eq!(rows.get()[0].cells[1], "7");
    let id = find(&ui, 15, "Ref: A");
    press(&mut ui, id);
    assert!(ui.inspect().iter().all(|n| n.kind != 4));
}
#[test]
fn grid_clipboard_uses_focused_cell_and_applies_rectangles_atomically() {
    let mut ui = app();
    let rows = grid_rows();
    ui.data_grid(sorted_grid(rows.clone()));
    let beta = find(&ui, 15, "Name: Beta");
    grid_focus(&mut ui, beta);
    grid_shortcut(&mut ui, "Copy cell");
    let op = |ui: &Ui| {
        ui.inner
            .borrow()
            .pending
            .iter()
            .rev()
            .find(|c| c.op == 9)
            .map(|c| (c.id, c.text.clone()))
            .unwrap()
    };
    let (copy, text) = op(&ui);
    assert_eq!(text, b"Beta");
    assert_eq!(
        unsafe { eidos_ui_service_result(&mut ui, copy, 0, Bytes::of("")) },
        1
    );
    let paste = |ui: &mut Ui, text: &str, blur: bool| {
        grid_shortcut(ui, "Paste cells");
        let (request, _) = op(ui);
        if blur {
            grid_focus(ui, 0);
        }
        assert_eq!(
            unsafe { eidos_ui_service_result(ui, request, 0, Bytes::of(text)) },
            1,
            "{}",
            ui.error.borrow()
        );
    };
    for text in ["a\tb\tc", "a\tb\nc", "x\ny\nz"] {
        paste(&mut ui, text, false);
        assert_eq!(rows.get(), grid_rows().get());
    }
    paste(&mut ui, "stale", true);
    assert_eq!(rows.get(), grid_rows().get());
    grid_focus(&mut ui, beta);
    paste(&mut ui, "First\t30\r\nSecond\t20\r\n", false);
    assert_eq!(
        rows.get(),
        [
            TableRow::new("a", ["Second", "20", "A"]),
            TableRow::new("b", ["First", "30", "B"])
        ]
    );
}

#[test]
fn grid_follows_a_sorted_commit_and_retires_deleted_drafts() {
    let mut ui = app();
    let rows = signal(
        (0..10_000)
            .map(|i| TableRow::new(i.to_string(), [i.to_string()]))
            .collect(),
    );
    ui.data_grid(
        DataGrid::new(
            "Numbers",
            vec![TableColumn::new("Index").numeric()],
            rows.clone(),
        )
        .sort(signal(Some(TableSort {
            column: 0,
            descending: false,
        }))),
    );
    layout(&mut ui, 390.);
    assert!(ui.inspect().iter().filter(|n| n.kind == 15).count() < 30);
    let zero = find(&ui, 15, "Index: 0");
    press(&mut ui, zero);
    let input = find(&ui, 4, "Index");
    send(&mut ui, input, 1, "10000", 0);
    submit(&mut ui, input);
    let moved = find(&ui, 15, "Index: 10000");
    assert!(ui
        .inner
        .borrow()
        .pending
        .iter()
        .any(|c| c.op == 13 && c.id == moved));
    press(&mut ui, moved);
    let input = find(&ui, 4, "Index");
    send(&mut ui, input, 1, "stale", 0);
    rows.set(vec![]);
    rows.set(vec![TableRow::new("0", ["10000"])]);
    find(&ui, 15, "Index: 10000");
    assert!(!ui.inspect().iter().any(|n| n.kind == 4));
}
