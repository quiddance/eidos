//! Grouped single-line inputs for one-time codes.
use super::*;

// A set bit ends a group. The last set bit also gives the field's capacity.
// Zero is reserved for ordinary text fields.
fn boundaries(groups: &[usize]) -> u32 {
    assert!(!groups.is_empty(), "OTP requires at least one group");
    let mut total = 0;
    let mut bits = 0;
    for &length in groups {
        assert!(
            length > 0 && length <= 32 - total,
            "OTP groups require 1 to 32 digits in total"
        );
        total += length;
        bits |= 1 << (total - 1);
    }
    bits
}

pub(super) fn accepts(groups: u32, bytes: &[u8]) -> bool {
    groups == 0
        || (bytes.len() <= (32 - groups.leading_zeros()) as usize
            && bytes.iter().all(u8::is_ascii_digit))
}

impl Ui {
    /// Displays a single editable code in groups of digit cells.
    ///
    /// The string contains only ASCII digits, with leading zeroes preserved.
    /// Use [`Element::on_submit`] for Return or Done. Filling the final cell
    /// does not automatically submit the code. [`Ui::inspect`] omits its value.
    ///
    /// ```
    /// use eidos::{signal, style, Ui};
    /// let mut ui = Ui::new("Code", "com.example.code", 360., 120.);
    /// let code = signal(String::new());
    /// let field = ui.otp_input("Eight-digit code", code.clone(), &[4, 4]);
    /// field.style(|| style! { width: 360, height: 52, shrink: 1 });
    /// field.on_submit(move || {
    ///     if code.with(String::len) == 8 {
    ///         // Verify the code here.
    ///     }
    /// });
    /// ```
    ///
    /// # Panics
    ///
    /// Groups must be nonempty and positive, with at most 32 digits in total.
    /// Programmatic writes must fit the field and contain only ASCII digits.
    #[track_caller]
    pub fn otp_input(
        &mut self,
        label: impl Into<String>,
        value: Signal<String>,
        groups: &[usize],
    ) -> Element {
        self.text_field(OTP_INPUT, label.into(), value, boundaries(groups), false)
    }

    /// Shows visible digits in the same cells as [`Ui::otp_input`]. The
    /// display exposes one grouped accessibility value, has no keyboard
    /// focus or editing actions, and omits its text from [`Ui::inspect`].
    #[track_caller]
    pub fn otp_display(
        &mut self,
        label: impl Into<String>,
        value: Signal<String>,
        groups: &[usize],
    ) -> Element {
        self.text_field(OTP_DISPLAY, label.into(), value, boundaries(groups), false)
    }

    /// Like [`Ui::otp_input`], with a masked native editor and a dot per digit.
    /// The bound signal and in-process bridge still carry the original string.
    #[track_caller]
    pub fn secure_otp_input(
        &mut self,
        label: impl Into<String>,
        value: Signal<String>,
        groups: &[usize],
    ) -> Element {
        self.text_field(OTP_INPUT, label.into(), value, boundaries(groups), true)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn validates_group_boundaries_without_overflow() {
        assert_eq!(boundaries(&[4, 4]), 0x88);
        assert_eq!(boundaries(&[1, 2, 3]), 0b100101);
        assert_eq!(boundaries(&[32]), 1 << 31);
        assert_eq!(boundaries(&[1; 32]), u32::MAX);
        for bad in [&[][..], &[0], &[2, 0], &[32, 1], &[1, usize::MAX]] {
            assert!(catch_unwind(|| boundaries(bad)).is_err());
        }
        assert!(accepts(boundaries(&[32]), &[b'0'; 32]));
        assert!(!accepts(boundaries(&[32]), &[b'0'; 33]));
    }

    #[test]
    fn display_updates_without_accepting_input_focus_or_transfers() {
        let mut ui = Ui::new("Code", "dev.eidos.code", 360., 80.);
        let value = signal("00123456".to_owned());
        let display = ui.otp_display("Sample", value.clone(), &[4, 4]);
        display.request_focus();
        let mut batch = Commands::default();
        assert_eq!(unsafe { eidos_ui_updates(&mut ui, &mut batch) }, 1);
        let commands = unsafe { std::slice::from_raw_parts(batch.data, batch.len) };
        let create = commands
            .iter()
            .find(|c| c.id == display.id && c.op == 0)
            .unwrap();
        assert_eq!(create.kind, OTP_DISPLAY);
        assert_eq!(create.index, 0x88);
        assert!(!commands.iter().any(|c| matches!(c.op, 13 | 31)));
        assert!(!format!("{:?}", ui.inspect()).contains("00123456"));
        for kind in 0..=3 {
            assert_eq!(
                unsafe { eidos_ui_event(&mut ui, display.id, kind, Bytes::default(), 0) },
                0
            );
        }
        assert!(matches!(
            display.drag_source(|| DragData::Text("test".into())),
            Err(TransferError::Unsupported)
        ));
        assert!(value.get() == "00123456");
        value.set("87654321".into());
        assert_eq!(unsafe { eidos_ui_updates(&mut ui, &mut batch) }, 1);
        assert_eq!(batch.len, 1);
        let update = unsafe { *batch.data };
        assert_eq!((update.op, update.id, update.text.len), (2, display.id, 8));
        assert!(ui
            .inspect()
            .into_iter()
            .find(|n| n.id == display.id)
            .unwrap()
            .text
            .is_empty());
    }

    #[test]
    fn single_editor_redacts_both_modes_and_submits_only_on_request() {
        for masked in [false, true] {
            let mut ui = Ui::new("Demo", "dev.eidos.otp", 360., 80.);
            let code = signal("001".to_string());
            let field = if masked {
                ui.secure_otp_input("Code", code.clone(), &[2, 4])
            } else {
                ui.otp_input("Code", code.clone(), &[2, 4])
            };
            let calls = signal(0);
            let count = calls.clone();
            let current = code.clone();
            field.on_submit(move || {
                assert!(current.get() == "001234");
                count.update(|n| *n += 1);
                current.set(String::new());
            });
            field.request_focus();
            let mut batch = Commands::default();
            assert_eq!(unsafe { eidos_ui_updates(&mut ui, &mut batch) }, 1);
            let commands = unsafe { std::slice::from_raw_parts(batch.data, batch.len) };
            let create = commands
                .iter()
                .find(|c| c.id == field.id && c.op == 0)
                .unwrap();
            assert_eq!(create.kind, OTP_INPUT);
            assert_eq!(create.index, 0b100010);
            assert_eq!(create.checked, u8::from(masked));
            assert_eq!(
                commands
                    .iter()
                    .filter(|c| c.op == 0 && c.kind == OTP_INPUT)
                    .count(),
                1
            );
            for op in [13, 31] {
                assert!(commands.iter().any(|c| c.id == field.id && c.op == op));
            }
            let edit =
                |ui: &mut Ui, s: &str| unsafe { eidos_ui_event(ui, field.id, 1, Bytes::of(s), 0) };
            for bad in ["1234567", "12 34", "１２", "1x"] {
                assert_eq!(edit(&mut ui, bad), 0);
                assert!(code.get() == "001");
                assert!(!ui.error.borrow().contains(bad));
            }
            assert_eq!(edit(&mut ui, "001234"), 1);
            assert_eq!(calls.get(), 0);
            let snapshot = ui.inspect().into_iter().find(|n| n.id == field.id).unwrap();
            assert_eq!(snapshot.label, "Code");
            assert!(snapshot.text.is_empty());
            assert!(matches!(
                field.drag_source(|| DragData::Text("sample".to_owned())),
                Err(TransferError::Unsupported)
            ));
            assert_eq!(
                unsafe { eidos_ui_event(&mut ui, field.id, 3, Bytes::default(), 0) },
                1
            );
            assert_eq!(calls.get(), 1);
            assert!(code.get().is_empty());
        }
    }
}
