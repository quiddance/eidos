use super::*;

pub(super) const RADIO_MARK: u32 = 20;
pub(super) const CHECK_MARK: u32 = 21;

#[derive(Clone, Copy)]
pub(super) enum MarkRole {
    Radio,
    Checkbox,
    StandaloneCheckbox,
}

#[derive(Clone, Copy, PartialEq, Eq)]
#[repr(u32)]
pub(super) enum MarkState {
    Off,
    On,
    Mixed,
}

impl Ui {
    // Revealing a password changes its presentation only. Keep the secure
    // kind so inspection, transfers and remote preview retain their policies.
    pub(super) fn sensitive_input(
        &mut self,
        label: impl Into<String>,
        value: Signal<String>,
    ) -> Element {
        self.text_field(SECURE_INPUT, label.into(), value, 0, true)
    }

    pub(super) fn mark_button(
        &mut self,
        label: impl Into<String>,
        role: MarkRole,
        state: impl Fn() -> MarkState + 'static,
        action: impl FnMut() + 'static,
    ) -> Element {
        let kind = match role {
            MarkRole::Radio => RADIO_MARK,
            MarkRole::Checkbox | MarkRole::StandaloneCheckbox => CHECK_MARK,
        };
        let label = label.into();
        assert!(!label.trim().is_empty(), "an option needs a label");
        let (caption, name) = if matches!(role, MarkRole::StandaloneCheckbox) {
            (String::new(), label)
        } else {
            (label, String::new())
        };
        let button = self.create(
            kind,
            Some(self.parent),
            style! { min_height:layout::button_target() },
            caption,
            name,
            false,
            Some(ControlBinding::Click(Rc::new(RefCell::new(action)), None)),
        );
        let id = button.id;
        let weak = button.inner.clone();
        let mut previous = None;
        button.retain(effect(move || {
            let value = state();
            if previous.replace(value) == Some(value) {
                return;
            }
            if let Some(inner) = weak.upgrade() {
                inner.borrow_mut().pending.push(OwnedCommand {
                    op: 42,
                    id,
                    kind,
                    index: value as u32,
                    ..Default::default()
                });
            }
        }));
        button
    }
}
