//! Keep editing text separate from a typed numeric model.
use super::*;
use std::{fmt::Display, str::FromStr};

/// A numeric type accepted by [Ui::number_field]. Eidos implements this for
/// Rust's primitive integers and floating-point types.
pub trait NumberValue: Copy + PartialOrd + Display + FromStr + 'static {
    const DECIMAL: bool;
    const SIGNED: bool;
    fn finite(self) -> bool;
    fn positive(self) -> bool;
    fn shift(self, step: Self, up: bool) -> Option<Self>;
}

macro_rules! integers {
    ($signed:expr, $($t:ty),*) => {$(
        impl NumberValue for $t {
            const DECIMAL: bool = false;
            const SIGNED: bool = $signed;
            fn finite(self) -> bool { true }
            fn positive(self) -> bool { self > 0 }
            fn shift(self, step: Self, up: bool) -> Option<Self> {
                if up { self.checked_add(step) } else { self.checked_sub(step) }
            }
        }
    )*};
}
integers!(true, i8, i16, i32, i64, i128, isize);
integers!(false, u8, u16, u32, u64, u128, usize);

macro_rules! decimals {
    ($($t:ty),*) => {$(
        impl NumberValue for $t {
            const DECIMAL: bool = true;
            const SIGNED: bool = true;
            fn finite(self) -> bool { self.is_finite() }
            fn positive(self) -> bool { self > 0. }
            fn shift(self, step: Self, up: bool) -> Option<Self> {
                let result = if up { self + step } else { self - step };
                result.is_finite().then_some(result)
            }
        }
    )*};
}
decimals!(f32, f64);

/// Optional inclusive bounds and increment buttons for [Ui::number_field].
#[derive(Clone)]
pub struct NumberField<T> {
    value: Signal<T>,
    bounds: Option<(T, T)>,
    step: Option<T>,
    precision: Option<u8>,
    step_labels: Option<Rc<(String, String)>>,
}

impl<T: NumberValue> From<Signal<T>> for NumberField<T> {
    fn from(value: Signal<T>) -> Self {
        Self::new(value)
    }
}

impl<T: NumberValue> NumberField<T> {
    pub fn new(value: Signal<T>) -> Self {
        Self {
            value,
            bounds: None,
            step: None,
            precision: None,
            step_labels: None,
        }
    }

    pub fn range(mut self, min: T, max: T) -> Self {
        assert!(
            min.finite() && max.finite() && min <= max,
            "invalid number field range"
        );
        self.bounds = Some((min, max));
        self
    }

    pub fn step(mut self, step: T) -> Self {
        assert!(
            step.finite() && step.positive(),
            "number field step must be positive and finite"
        );
        self.step = Some(step);
        self
    }

    /// Decimal places to show on commit. This only affects the formatted text.
    pub fn precision(mut self, places: u8) -> Self {
        assert!(T::DECIMAL, "precision requires a decimal field");
        self.precision = Some(places);
        self
    }

    /// Localized accessible names for the optional stepper actions.
    pub fn step_labels(mut self, decrease: impl Into<String>, increase: impl Into<String>) -> Self {
        self.step_labels = Some(Rc::new((decrease.into(), increase.into())));
        self
    }

    fn format(&self, value: T) -> String {
        match self.precision {
            Some(n) => format!("{:.*}", n as usize, value),
            None => value.to_string(),
        }
    }

    fn parse(&self, text: &str) -> Option<T> {
        let parsed = if T::DECIMAL && text.contains(',') {
            text.replace(',', ".").parse::<T>()
        } else {
            text.parse::<T>()
        }
        .ok()?;
        (parsed.finite()
            && self
                .bounds
                .is_none_or(|(min, max)| (min..=max).contains(&parsed)))
        .then_some(parsed)
    }

    fn next(&self, up: bool, step: T) -> Option<T> {
        let current = self.value.get();
        let next = current.shift(step, up);
        let next = if let Some((min, max)) = self.bounds {
            match next {
                Some(n) if n < min => min,
                Some(n) if n > max => max,
                Some(n) => n,
                None if up => max,
                None => min,
            }
        } else {
            next?
        };
        (next != current).then_some(next)
    }

    fn editor(&self, ui: &mut Ui, label: String, step_enabled: Option<Signal<bool>>) -> Element {
        let initial = untrack(|| self.value.get());
        assert!(initial.finite(), "initial number must be finite");
        let draft = signal(self.format(initial));
        let text = draft.clone();
        let config = self.clone();
        let commit_text = draft.clone();
        let source = self.clone();
        let binding = Rc::new(NumberBinding {
            hints: u32::from(T::DECIMAL) | (u32::from(T::SIGNED) << 1),
            edit: Box::new(move |s| {
                batch(|| {
                    text.set(s.to_owned());
                    if let Some(value) = config.parse(s) {
                        config.value.set(value);
                    }
                });
            }),
            commit: Box::new(move || commit_text.set(source.format(source.value.get()))),
            step_enabled,
            submit: RefCell::new(None),
        });
        let element = ui.create(
            NUMBER_FIELD,
            Some(ui.parent),
            if self.step.is_some() {
                style! { grow: 1, shrink: 1, min_width: 0 }
            } else {
                Style::default()
            },
            self.format(initial),
            label,
            false,
            Some(ControlBinding::Number(binding.clone())),
        );
        let display = draft.clone();
        element.text(move || display.get());
        let config = self.clone();
        element.retain(effect(move || {
            let value = config.value.get();
            if untrack(|| draft.with(|s| config.parse(s))) != Some(value) {
                draft.set(config.format(value));
            }
        }));
        let focus = element.focused();
        let mut had_focus = false;
        element.retain(effect(move || {
            let now = focus.get();
            if had_focus && !now {
                untrack(|| (binding.commit)());
            }
            had_focus = now;
        }));
        ui.inner.borrow_mut().pending.push(OwnedCommand {
            op: 31,
            id: element.id,
            ..Default::default()
        });
        element
    }
}

pub(super) struct NumberBinding {
    pub hints: u32,
    pub step_enabled: Option<Signal<bool>>,
    pub edit: Box<dyn Fn(&str)>,
    pub commit: Box<dyn Fn()>,
    pub submit: RefCell<Option<SubmitAction>>,
}

impl Ui {
    /// Accepts a typed signal or a [NumberField] with bounds and a step.
    /// Incomplete edits stay local until submit or focus loss.
    #[track_caller]
    pub fn number_field<T: NumberValue>(
        &mut self,
        label: impl Into<String>,
        config: impl Into<NumberField<T>>,
    ) -> Element {
        let config = config.into();
        let label = label.into();
        let Some(step) = config.step else {
            return config.editor(self, label, None);
        };
        let mut editor = None;
        self.row(style! {gap: 4, align: Align::Center}, |ui| {
            let enabled = signal(true);
            editor = Some(config.editor(ui, label.clone(), Some(enabled.clone())));
            for (up, icon, verb) in [
                (false, Icon::Remove, "Decrease"),
                (true, Icon::Add, "Increase"),
            ] {
                let change = config.clone();
                let availability = config.clone();
                let active = enabled.clone();
                let name = match config.step_labels.as_deref() {
                    Some((_, increase)) if up => increase.clone(),
                    Some((decrease, _)) => decrease.clone(),
                    None => format!("{verb} {label}"),
                };
                ui.icon_button(name, icon, move || {
                    if let Some(next) = change.next(up, step) {
                        change.value.set(next);
                    }
                })
                .style(
                    move || style! { enabled: active.get() && availability.next(up, step).is_some(), padding_x: 6 },
                );
            }
        });
        editor.unwrap()
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn edit(ui: &mut Ui, id: u32, s: &str) {
        assert_eq!(unsafe { eidos_ui_event(ui, id, 1, Bytes::of(s), 0) }, 1);
    }

    fn focus(ui: &mut Ui, id: u32) {
        let words = [1u32.to_le_bytes(), id.to_le_bytes(), 0u32.to_le_bytes()].concat();
        assert_eq!(
            unsafe {
                eidos_ui_focus(
                    ui,
                    Bytes {
                        data: words.as_ptr(),
                        len: words.len(),
                    },
                )
            },
            1
        );
    }

    #[test]
    fn draft_preserves_input_until_commit_and_blur() {
        let mut ui = Ui::new("Amount", "org.test.amount", 400., 180.);
        let value = signal(4.25f64);
        let field = ui.number_field(
            "Price",
            NumberField::new(value.clone())
                .range(-10., 10.)
                .precision(2),
        );
        let submitted = signal(0.);
        let result = submitted.clone();
        let amount = value.clone();
        field.on_submit(move || result.set(amount.get()));
        assert_eq!(
            ui.inner
                .borrow()
                .pending
                .iter()
                .filter(|c| c.op == 31)
                .count(),
            1
        );
        for draft in ["-", "999", "NaN", "1e999", "1,2.4"] {
            edit(&mut ui, field.id, draft);
            assert_eq!(value.get(), 4.25);
            assert_eq!(ui.inner.borrow().nodes[&field.id].text, draft);
        }
        edit(&mut ui, field.id, "-3,5");
        assert_eq!(value.get(), -3.5);
        assert_eq!(ui.inner.borrow().nodes[&field.id].text, "-3,5");
        assert_eq!(
            unsafe { eidos_ui_event(&mut ui, field.id, 3, Bytes::default(), 0) },
            1
        );
        assert_eq!(submitted.get(), -3.5);
        assert_eq!(ui.inner.borrow().nodes[&field.id].text, "-3.50");
        focus(&mut ui, field.id);
        edit(&mut ui, field.id, "");
        focus(&mut ui, 0);
        assert_eq!(ui.inner.borrow().nodes[&field.id].text, "-3.50");
        value.set(1.234);
        assert_eq!(ui.inner.borrow().nodes[&field.id].text, "1.23");
        assert_eq!(value.get(), 1.234);
    }

    #[test]
    fn stepper_honors_bounds_disabled_state_and_large_integer_precision() {
        let mut ui = Ui::new("Count", "org.test.count", 400., 180.);
        let value = signal(u64::MAX - 1);
        let config = NumberField::new(value.clone())
            .range(u64::MAX - 6, u64::MAX)
            .step(2);
        let field = ui.number_field("Count", config);
        let enabled = signal(true);
        let active = enabled.clone();
        field.style(move || style! {enabled: active.get()});
        let plus = ui
            .inspect()
            .iter()
            .find(|n| n.label == "Increase Count")
            .unwrap()
            .id;
        let click = |ui: &mut Ui| unsafe { eidos_ui_event(ui, plus, 0, Bytes::default(), 0) };
        enabled.set(false);
        assert_eq!(click(&mut ui), 0);
        enabled.set(true);
        assert_eq!(click(&mut ui), 1);
        assert_eq!(value.get(), u64::MAX);
        assert_eq!(click(&mut ui), 0);
        edit(&mut ui, field.id, "0");
        assert_eq!(value.get(), u64::MAX);
        edit(&mut ui, field.id, &(u64::MAX - 5).to_string());
        assert_eq!(value.get(), u64::MAX - 5);
    }
}
