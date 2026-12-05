use super::*;
fn item(label: String) -> MenuItem<u32> {
    MenuItem::Action {
        key: 1,
        label,
        enabled: true,
        checked: None,
    }
}
fn event(ui: &mut Ui, id: u32, serial: u64, kind: u32, value: u32) {
    let mut bytes = 1u32.to_le_bytes().to_vec();
    bytes.extend(id.to_le_bytes());
    bytes.extend(1u64.to_le_bytes());
    bytes.extend(serial.to_le_bytes());
    bytes.extend(kind.to_le_bytes());
    bytes.extend(value.to_le_bytes());
    unsafe {
        assert_eq!(
            eidos_ui_menu(
                ui,
                Bytes {
                    data: bytes.as_ptr(),
                    len: bytes.len()
                }
            ),
            1
        );
    }
}
#[test]
fn pending_models_and_presentation_requests_are_bounded_per_menu() {
    let mut ui = Ui::new("Menus", "dev.eidos.queue", 100., 100.);
    let label = signal("First".to_owned());
    let read = label.clone();
    let menu = ui.menu(move || vec![item(read.get())], |_| {});
    let anchor = ui.text(|| "Anchor".into());
    for n in 0..1000 {
        label.set(format!("Action {n}"));
        menu.show(&anchor).unwrap();
    }
    let inner = ui.inner.borrow();
    let commands: Vec<_> = inner
        .pending
        .iter()
        .filter(|command| command.id == menu.id && matches!(command.op, 17..=19))
        .collect();
    assert_eq!(commands.len(), 2);
    assert_eq!((commands[0].op, commands[1].op), (17, 18));
    let pending_bytes: usize = commands
        .iter()
        .map(|command| {
            std::mem::size_of::<OwnedCommand>() + command.text.len() + command.label.len()
        })
        .sum();
    assert!(pending_bytes <= 64 * 1024 + 16 + 2 * std::mem::size_of::<OwnedCommand>());
    assert_eq!(&commands[0].text[..8], &commands[1].text[..8]);
    drop(inner);
    label.set("Final".into());
    assert_eq!(
        ui.inner
            .borrow()
            .pending
            .iter()
            .filter(|command| command.id == menu.id && matches!(command.op, 17..=19))
            .map(|command| command.op)
            .collect::<Vec<_>>(),
        vec![17]
    );
}
#[test]
fn cancelling_undispatched_replacement_keeps_latest_dismissal_barrier() {
    let mut ui = Ui::new("Menus", "dev.eidos.dismiss", 100., 100.);
    let calls = signal(0);
    let count = calls.clone();
    let menu = ui.menu(
        || vec![item("Action".into())],
        move |_| count.update(|value| *value += 1),
    );
    let anchor = ui.text(|| "Anchor".into());
    menu.show(&anchor).unwrap();
    let mut drained = Commands::default();
    unsafe {
        assert_eq!(eidos_ui_updates(&mut ui, &mut drained), 1);
    }
    event(&mut ui, menu.id, 1, 0, 1);
    for _ in 0..1000 {
        menu.show(&anchor).unwrap();
        menu.dismiss();
    }
    let inner = ui.inner.borrow();
    let commands: Vec<_> = inner
        .pending
        .iter()
        .filter(|command| command.id == menu.id && matches!(command.op, 17..=19))
        .collect();
    assert_eq!(commands.len(), 1);
    assert_eq!(commands[0].op, 19);
    assert_eq!(
        u64::from_le_bytes(commands[0].text[..8].try_into().unwrap()),
        1001
    );
    drop(inner);
    event(&mut ui, menu.id, 1001, 1, 1);
    event(&mut ui, menu.id, 1, 1, 1);
    assert_eq!(calls.get(), 0);
    event(&mut ui, menu.id, 1001, 0, 0);
    assert_eq!(menu.state().get(), MenuState::Idle);
}

#[test]
fn transient_scopes_leave_no_native_commands_but_dispatched_menu_is_removed() {
    let mut ui = Ui::new("Menus", "dev.eidos.transient", 100., 100.);
    for _ in 0..1000 {
        let scope = Scope::detached();
        scope.run(|| ui.menu(|| vec![item("Transient".into())], |_| {}));
        scope.dispose();
    }
    assert!(!ui
        .inner
        .borrow()
        .pending
        .iter()
        .any(|command| matches!(command.op, 17..=20)));
    let scope = Scope::detached();
    let label = signal("First".to_owned());
    let read = label.clone();
    let menu = scope.run(|| ui.menu(move || vec![item(read.get())], |_| {}));
    let mut commands = Commands::default();
    unsafe {
        assert_eq!(eidos_ui_updates(&mut ui, &mut commands), 1);
    }
    label.set("Updated but not yet dispatched".into());
    scope.dispose();
    let inner = ui.inner.borrow();
    let pending: Vec<_> = inner
        .pending
        .iter()
        .filter(|command| command.id == menu.id && matches!(command.op, 17..=20))
        .collect();
    assert_eq!(pending.len(), 1);
    assert_eq!(pending[0].op, 20);
}

#[test]
fn installed_bar_model_update_does_not_subscribe_to_internal_status() {
    let mut ui = Ui::new("Menus", "dev.eidos.statuscycle", 100., 100.);
    let checked = signal(false);
    let read = checked.clone();
    let menu = ui.menu_bar(
        move || {
            vec![MenuItem::Submenu {
                label: "Actions".into(),
                items: vec![MenuItem::Action {
                    key: 1u32,
                    label: "Checked option".into(),
                    enabled: true,
                    checked: Some(read.get()),
                }],
            }]
        },
        |_| {},
    );
    event(&mut ui, menu.id, 0, 0, 1);
    assert_eq!(menu.state().get(), MenuState::Presented);
    checked.set(true);
    assert_eq!(menu.state().get(), MenuState::Idle);
}
