//! Regression probes for root Ui ownership before create_app adopts its scope.
use super::*;

#[test]
fn dropping_direct_root_retires_its_undispatched_child() {
    let root = Ui::new("Direct root", "dev.eidos.direct", 200., 200.);
    let child = root
        .windows()
        .open(WindowOptions::new("Pending", 100., 100.), |_| {})
        .unwrap();
    let token = child.token;
    drop(root);
    let retained = REGISTRY.with(|registry| registry.borrow().entries.contains_key(&token));
    // Always retire the probe before asserting: a failed regression must not
    // leave an owned Ui for thread-local registry destruction to reenter.
    eidos_windows_shutdown();
    assert!(
        !retained,
        "dropping a directly constructed root retained its unclaimed child"
    );
    assert_eq!(
        child.state.get(),
        WindowState::Failed(WindowError::Unavailable)
    );
}

#[test]
fn factory_returning_another_root_retires_the_discarded_roots_children() {
    let token = Rc::new(Cell::new(0));
    let captured = token.clone();
    let returned = create_app(move || {
        let discarded = Ui::new("Discarded", "dev.eidos.discarded", 200., 200.);
        let child = discarded
            .windows()
            .open(WindowOptions::new("Pending", 100., 100.), |_| {})
            .unwrap();
        captured.set(child.token);
        Ui::new("Returned", "dev.eidos.returned", 200., 200.)
    });
    assert!(!returned.is_null());
    let retained = REGISTRY.with(|registry| registry.borrow().entries.contains_key(&token.get()));
    eidos_windows_shutdown();
    unsafe {
        eidos_ui_destroy(returned);
    }
    assert!(
        !retained,
        "a successful factory retained a discarded root's unclaimed child"
    );
}

#[test]
fn terminal_observer_cannot_reopen_a_dying_direct_root() {
    let root = Ui::new("Direct root", "dev.eidos.reentrant", 200., 200.);
    let manager = root.windows();
    let child = manager
        .open(WindowOptions::new("Pending", 100., 100.), |_| {})
        .unwrap();
    let state = child.state();
    let rejected = Rc::new(Cell::new(false));
    let observed = rejected.clone();
    let scope = Scope::detached();
    scope.run(|| {
        effect(move || {
            if matches!(state.get(), WindowState::Failed(_) | WindowState::Closed) {
                observed.set(matches!(
                    manager.open(WindowOptions::new("Reopened", 100., 100.), |_| {}),
                    Err(WindowError::Closed)
                ));
            }
        })
    });
    drop(root);
    let pending = REGISTRY.with(|registry| registry.borrow().entries.len());
    eidos_windows_shutdown();
    assert!(rejected.get());
    assert_eq!(pending, 0);
}

#[test]
fn cancelling_unclaimed_windows_removes_open_before_observers_run() {
    let root = Ui::new("Root", "dev.eidos.cancelqueue", 100., 100.);
    for _ in 0..1000 {
        let child = root
            .windows()
            .open(WindowOptions::new("Child", 100., 100.), |_| {})
            .unwrap();
        let observed = child.state();
        let opener = root.inner.clone();
        let scope = Scope::detached();
        scope.run(|| {
            effect(move || {
                if observed.get() == WindowState::Closed {
                    assert!(!opener
                        .borrow()
                        .pending
                        .iter()
                        .any(|command| command.op == 21));
                }
            })
        });
        child.close();
    }
    assert!(!root
        .inner
        .borrow()
        .pending
        .iter()
        .any(|command| command.op == 21));
}

#[test]
fn close_dominates_pending_activation_and_allows_retry_after_drain() {
    unsafe {
        let root = create_app(|| Ui::new("Root", "dev.eidos.controlqueue", 100., 100.));
        (*root)
            .inner
            .borrow()
            .capabilities
            .set(Some(UiCapabilities {
                multiple_windows: true,
                ..Default::default()
            }));
        let manager = (*root).windows();
        for _ in 0..1000 {
            manager.activate_current().unwrap();
        }
        manager.close_current().unwrap();
        assert_eq!(manager.activate_current(), Err(WindowError::Closed));
        manager.close_current().unwrap();
        assert_eq!(
            (*root)
                .inner
                .borrow()
                .pending
                .iter()
                .filter(|command| matches!(command.op, 22 | 23))
                .map(|command| command.op)
                .collect::<Vec<_>>(),
            vec![23]
        );
        let mut commands = Commands::default();
        eidos_ui_updates(root, &mut commands);
        manager.activate_current().unwrap();
        manager.close_current().unwrap();
        assert_eq!(
            (*root)
                .inner
                .borrow()
                .pending
                .iter()
                .filter(|command| matches!(command.op, 22 | 23))
                .map(|command| command.op)
                .collect::<Vec<_>>(),
            vec![23]
        );
        eidos_ui_destroy(root);
    }
}
