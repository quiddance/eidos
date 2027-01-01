//! Native sliders, progress indicators and single-choice controls.
use super::*;

/// Direction in which a separator runs.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Orientation {
    Horizontal,
    Vertical,
}

impl Ui {
    /// Insert a passive system hairline. Use horizontal lines between rows
    /// in a column and vertical lines between items in a row.
    pub fn separator(&mut self, orientation: Orientation) -> Element {
        let vertical = orientation == Orientation::Vertical;
        let line = self.mount_extension(
            String::new(),
            Rc::new(extension::Snapshot {
                name: "dev.eidos.separator",
                version: 1,
                properties: u32::from(vertical).to_le_bytes().to_vec(),
            }),
            false,
            |_| Err("separators have no user events".into()),
        );
        line.style(move || Style {
            align_self: Some(Align::Stretch),
            width: vertical.then_some(1.),
            height: (!vertical).then_some(1.),
            ..Style::default()
        });
        line
    }
}

pub const SLIDER_MAX_STEPS: u32 = 1_048_576;
const MAX_CHOICES: usize = 4096;
const MAX_PAYLOAD: usize = 1_048_576;

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct SliderState {
    pub min: f64,
    pub max: f64,
    pub value: f64,
    pub step: Option<f64>,
}
impl SliderState {
    pub fn validate(&self) -> Result<(), String> {
        if ![self.min, self.max, self.value]
            .iter()
            .all(|n| n.is_finite())
            || self.min >= self.max
            || !(self.max - self.min).is_finite()
            || !(self.min..=self.max).contains(&self.value)
        {
            return Err("slider requires a finite increasing range and an in-range value".into());
        }
        if let Some(step) = self.step {
            let count = ((self.max - self.min) / step).ceil();
            // A step smaller than the largest local ULP can collapse adjacent positions,
            // even when min + step and max - step each differ from their endpoints.
            let magnitude = self.min.abs().max(self.max.abs()).max(self.max - self.min);
            let next = f64::from_bits(magnitude.to_bits() + 1);
            let spacing = if next.is_finite() {
                next - magnitude
            } else {
                magnitude - f64::from_bits(magnitude.to_bits() - 1)
            };
            if !step.is_finite()
                || step <= 0.
                || !count.is_finite()
                || count > f64::from(SLIDER_MAX_STEPS)
                || step < spacing
                || self.min + step <= self.min
                || self.max - step >= self.max
            {
                return Err(
                    "slider step must be representable with at most 1048576 intervals".into(),
                );
            }
        }
        Ok(())
    }
    /// Nearest step, including the maximum endpoint; ties choose the higher value.
    /// The range and step must be valid. Continuous values are clamped to the range.
    pub fn snap(&self, value: f64) -> f64 {
        let value = value.clamp(self.min, self.max);
        let Some(step) = self.step else { return value };
        let index = ((value - self.min) / step).floor();
        let lower = (self.min + index * step).clamp(self.min, self.max);
        let upper = (self.min + (index + 1.) * step).clamp(self.min, self.max);
        if value - lower < upper - value {
            lower
        } else {
            upper
        }
    }
    fn domain(&self) -> (f64, f64, Option<f64>) {
        (self.min, self.max, self.step)
    }
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Choice {
    pub key: String,
    pub label: String,
}
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct ChoiceState {
    pub items: Vec<Choice>,
    pub selected: Option<String>,
}
impl ChoiceState {
    pub fn validate(&self) -> Result<(), String> {
        if self.items.len() > MAX_CHOICES {
            return Err("choice has more than 4096 items".into());
        }
        let mut keys = BTreeSet::new();
        let mut size = 16usize;
        for item in &self.items {
            if item.key.is_empty()
                || item.key.len() > 256
                || item.label.len() > 4096
                || item.key.contains('\0')
                || item.label.contains('\0')
                || !keys.insert(item.key.as_str())
            {
                return Err(
                    "choice keys must be unique, nonempty and bounded; text cannot contain NUL"
                        .into(),
                );
            }
            size += 8 + item.key.len() + item.label.len();
        }
        if size > MAX_PAYLOAD {
            return Err("choice properties exceed 1 MiB".into());
        }
        if self
            .selected
            .as_ref()
            .is_some_and(|key| !keys.contains(key.as_str()))
        {
            return Err("selected choice key is absent".into());
        }
        Ok(())
    }
}
#[derive(Clone, Copy, Debug, PartialEq)]
pub enum Progress {
    Fraction(f64),
    Indeterminate,
}
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct ProgressOptions {
    /// A measured fraction or an unknown amount of work.
    pub progress: Progress,
    /// Let another element announce the status.
    pub decorative: bool,
    /// When false, unknown progress stays still. A linear indicator also becomes
    /// decorative. A ring keeps the requested accessibility setting.
    pub animate_indeterminate: bool,
}

impl Progress {
    pub fn validate(self) -> Result<(), String> {
        match self {
            Self::Fraction(value) if !value.is_finite() || !(0.0..=1.0).contains(&value) => {
                Err("progress fraction must be finite and between zero and one".into())
            }
            _ => Ok(()),
        }
    }
}

#[derive(Default)]
struct Revision<T> {
    domain: Option<T>,
    value: u64,
}
impl<T: PartialEq + Clone> Revision<T> {
    fn observe(&mut self, domain: &T) -> u64 {
        if self.domain.as_ref() != Some(domain) {
            self.value = self
                .value
                .checked_add(1)
                .expect("control revision exhausted");
            self.domain = Some(domain.clone());
        }
        self.value
    }
}
struct SliderExtension;
impl NativeExtension for SliderExtension {
    const NAME: &'static str = "dev.eidos.slider";
    const VERSION: u32 = 1;
    type Properties = (u64, SliderState);
    type Event = (u64, f64);
    fn encode((revision, state): &Self::Properties) -> Vec<u8> {
        state.validate().expect("invalid slider state");
        let mut bytes = revision.to_le_bytes().to_vec();
        for value in [state.min, state.max, state.value, state.step.unwrap_or(0.)] {
            bytes.extend_from_slice(&value.to_le_bytes());
        }
        bytes
    }
    fn decode_event(bytes: &[u8]) -> Result<Self::Event, String> {
        if bytes.len() != 16 {
            return Err("slider event requires 16 bytes".into());
        }
        let revision = u64::from_le_bytes(bytes[..8].try_into().unwrap());
        let value = f64::from_le_bytes(bytes[8..].try_into().unwrap());
        if !value.is_finite() {
            return Err("slider event is not finite".into());
        }
        Ok((revision, value))
    }
}
struct ChoiceExtension<const KIND: u8>;
impl<const KIND: u8> NativeExtension for ChoiceExtension<KIND> {
    const NAME: &'static str = match KIND {
        0 => "dev.eidos.choice",
        1 => "dev.eidos.segmented",
        2 => "dev.eidos.tabs",
        3 => "dev.eidos.toolbar",
        _ => panic!("unknown choice control"),
    };
    const VERSION: u32 = 1;
    type Properties = (u64, ChoiceState);
    type Event = (u64, u32);
    fn encode((revision, state): &Self::Properties) -> Vec<u8> {
        state.validate().expect("invalid choice state");
        let mut bytes = revision.to_le_bytes().to_vec();
        bytes.extend_from_slice(&(state.items.len() as u32).to_le_bytes());
        let index = state
            .selected
            .as_ref()
            .and_then(|key| state.items.iter().position(|c| &c.key == key));
        bytes.extend_from_slice(&index.map_or(u32::MAX, |i| i as u32).to_le_bytes());
        for item in &state.items {
            bytes.extend_from_slice(&(item.key.len() as u32).to_le_bytes());
            bytes.extend_from_slice(&(item.label.len() as u32).to_le_bytes());
            bytes.extend_from_slice(item.key.as_bytes());
            bytes.extend_from_slice(item.label.as_bytes());
        }
        bytes
    }
    fn decode_event(bytes: &[u8]) -> Result<Self::Event, String> {
        if bytes.len() != 12 {
            return Err("choice event requires 12 bytes".into());
        }
        Ok((
            u64::from_le_bytes(bytes[..8].try_into().unwrap()),
            u32::from_le_bytes(bytes[8..].try_into().unwrap()),
        ))
    }
}
struct ProgressExtension;
impl NativeExtension for ProgressExtension {
    const NAME: &'static str = "dev.eidos.progress";
    const VERSION: u32 = 1;
    type Properties = Progress;
    type Event = ();
    fn encode(state: &Progress) -> Vec<u8> {
        state.validate().expect("invalid progress state");
        let (mode, value): (u32, f64) = match state {
            Progress::Fraction(value) => (0, *value),
            Progress::Indeterminate => (1, 0.),
        };
        let mut bytes = mode.to_le_bytes().to_vec();
        bytes.extend_from_slice(&value.to_le_bytes());
        bytes
    }
    fn decode_event(_: &[u8]) -> Result<(), String> {
        Err("progress has no user events".into())
    }
}
fn encode_progress(state: &ProgressOptions, inactive_mode: u32) -> Vec<u8> {
    state.progress.validate().expect("invalid progress state");
    let (mode, value): (u32, f64) = match state.progress {
        Progress::Fraction(value) => (if state.decorative { 2 } else { 0 }, value),
        Progress::Indeterminate if !state.animate_indeterminate => (inactive_mode, 0.),
        Progress::Indeterminate => (if state.decorative { 3 } else { 1 }, 0.),
    };
    let mut bytes = mode.to_le_bytes().to_vec();
    bytes.extend_from_slice(&value.to_le_bytes());
    bytes
}
struct ProgressOptionsExtension;
impl NativeExtension for ProgressOptionsExtension {
    const NAME: &'static str = "dev.eidos.progress-options";
    const VERSION: u32 = 1;
    type Properties = ProgressOptions;
    type Event = ();
    fn encode(state: &ProgressOptions) -> Vec<u8> {
        encode_progress(state, 4)
    }
    fn decode_event(_: &[u8]) -> Result<(), String> {
        Err("progress has no user events".into())
    }
}
struct ProgressRingExtension;
impl NativeExtension for ProgressRingExtension {
    const NAME: &'static str = "dev.eidos.progress-ring";
    const VERSION: u32 = 1;
    type Properties = ProgressOptions;
    type Event = ();
    fn encode(state: &ProgressOptions) -> Vec<u8> {
        // The bar's single inactive mode is always decorative. Rings keep
        // accessibility independent of whether the arc is moving.
        encode_progress(state, if state.decorative { 5 } else { 4 })
    }
    fn decode_event(_: &[u8]) -> Result<(), String> {
        Err("progress rings have no user events".into())
    }
}

/// A command in a responsive native toolbar.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct ToolbarAction {
    key: String,
    label: String,
    group: String,
}
impl ToolbarAction {
    pub fn new(key: impl Into<String>, label: impl Into<String>) -> Self {
        Self {
            key: key.into(),
            label: label.into(),
            group: String::new(),
        }
    }
    pub fn group(mut self, group: impl Into<String>) -> Self {
        self.group = group.into();
        self
    }
}

impl Ui {
    pub fn slider(&mut self, label: impl Into<String>, state: Signal<SliderState>) -> Element {
        let revision = Rc::new(RefCell::new(Revision::default()));
        let read = state.clone();
        let observed = revision.clone();
        self.native::<SliderExtension>(
            label,
            move || {
                let state = read.get();
                let revision = observed.borrow_mut().observe(&state.domain());
                (revision, state)
            },
            move |(event_revision, value)| {
                let mut current = state.get();
                current.validate().expect("invalid slider state");
                // Read the signal itself: its native-update effect may still be queued in a batch.
                let current_revision = revision.borrow_mut().observe(&current.domain());
                if event_revision != current_revision
                    || !(current.min..=current.max).contains(&value)
                {
                    return;
                }
                let value = current.snap(value);
                if current.value != value {
                    current.value = value;
                    state.set(current);
                }
            },
        )
    }
    pub fn choice(&mut self, label: impl Into<String>, state: Signal<ChoiceState>) -> Element {
        self.single_choice::<0>(label, state)
    }

    /// Shows a short row of mutually exclusive, named options. Selection
    /// uses the same stable keys and revision checks as [Ui::choice].
    pub fn segmented_control(
        &mut self,
        label: impl Into<String>,
        state: Signal<ChoiceState>,
    ) -> Element {
        self.single_choice::<1>(label, state)
    }

    /// The platform selector for peer views. Use [Ui::tab_view] for retained pages.
    pub fn tabs(&mut self, label: impl Into<String>, state: Signal<ChoiceState>) -> Element {
        self.single_choice::<2>(label, state)
    }

    /// Groups adjacent actions and sends the stable key of the invoked command.
    pub fn toolbar(
        &mut self,
        label: impl Into<String>,
        read: impl Fn() -> Vec<ToolbarAction> + 'static,
        mut invoke: impl FnMut(String) + 'static,
    ) -> Element {
        let model = memo(move || {
            let mut items = Vec::new();
            let mut previous = None;
            let actions = read();
            let keys: BTreeSet<_> = actions.iter().map(|a| a.key.clone()).collect();
            let mut separators = (0..)
                .map(|i| format!("separator-{i}"))
                .filter(|key| !keys.contains(key));
            for item in actions {
                assert!(!item.label.trim().is_empty(), "invalid toolbar action");
                if previous.as_ref().is_some_and(|group| group != &item.group) {
                    items.push(Choice {
                        key: separators.next().unwrap(),
                        label: String::new(),
                    });
                }
                previous = Some(item.group);
                items.push(Choice {
                    key: item.key,
                    label: item.label,
                });
            }
            ChoiceState {
                items,
                selected: None,
            }
        });
        let revision = Rc::new(RefCell::new(Revision::default()));
        let observed = revision.clone();
        let source = model.clone();
        self.native::<ChoiceExtension<3>>(
            label,
            move || {
                let state = source.get();
                let rev = observed.borrow_mut().observe(&state.items);
                (rev, state)
            },
            move |(rev, index)| {
                let state = model.get();
                if rev != revision.borrow_mut().observe(&state.items) {
                    return;
                }
                if let Some(item) = state
                    .items
                    .get(index as usize)
                    .filter(|v| !v.label.is_empty())
                {
                    invoke(item.key.clone());
                }
            },
        )
    }

    fn single_choice<const KIND: u8>(
        &mut self,
        label: impl Into<String>,
        state: Signal<ChoiceState>,
    ) -> Element {
        let revision = Rc::new(RefCell::new(Revision::default()));
        let read = state.clone();
        let observed = revision.clone();
        self.native::<ChoiceExtension<KIND>>(
            label,
            move || {
                let mut state = read.get();
                if KIND == 2 && state.selected.is_none() {
                    state.selected = state.items.first().map(|i| i.key.clone());
                }
                let revision = observed.borrow_mut().observe(&state.items);
                (revision, state)
            },
            move |(event_revision, index)| {
                let mut current = state.get();
                current.validate().expect("invalid choice state");
                let current_revision = revision.borrow_mut().observe(&current.items);
                if event_revision != current_revision {
                    return;
                }
                let Some(item) = current.items.get(index as usize) else {
                    return;
                };
                if current.selected.as_ref() != Some(&item.key) {
                    current.selected = Some(item.key.clone());
                    state.set(current);
                }
            },
        )
    }
    pub fn progress(
        &mut self,
        label: impl Into<String>,
        read: impl Fn() -> Progress + 'static,
    ) -> Element {
        self.native::<ProgressExtension>(label, read, |()| {})
    }

    /// Show progress in a passive circle. Unknown progress stops moving when
    /// the host reports reduced motion. Give the ring a square layout slot.
    pub fn progress_ring(
        &mut self,
        label: impl Into<String>,
        read: impl Fn() -> Progress + 'static,
    ) -> Element {
        self.progress_ring_with_options(label, move || ProgressOptions {
            progress: read(),
            decorative: false,
            animate_indeterminate: true,
        })
    }

    /// Set the ring's accessibility and animation independently. Stopping
    /// unknown progress preserves its label and does not imply a percentage.
    pub fn progress_ring_with_options(
        &mut self,
        label: impl Into<String>,
        read: impl Fn() -> ProgressOptions + 'static,
    ) -> Element {
        let environment = self.environment();
        self.native::<ProgressRingExtension>(
            label,
            move || {
                let mut state = read();
                if state.progress == Progress::Indeterminate
                    && environment.get().and_then(|e| e.reduced_motion) == Some(true)
                {
                    state.animate_indeterminate = false;
                }
                state
            },
            |()| {},
        )
    }

    /// Bind the value, accessibility and activity of one retained indicator.
    /// Use [Ui::progress] for the default native behavior.
    pub fn progress_with_options(
        &mut self,
        label: impl Into<String>,
        read: impl Fn() -> ProgressOptions + 'static,
    ) -> Element {
        self.native::<ProgressOptionsExtension>(label, read, |()| {})
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn toolbar_preserves_repeated_actions_and_rejects_stale_or_separator_events() {
        let mut ui = Ui::new("Toolbar", "dev.test.toolbar", 320., 180.);
        let actions = signal(vec![
            ToolbarAction::new("separator-0", "New"),
            ToolbarAction::new("send", "Send").group("Share"),
        ]);
        let read = actions.clone();
        let calls = signal(Vec::new());
        let write = calls.clone();
        let bar = ui.toolbar(
            "Commands",
            move || read.get(),
            move |key| write.update(|v| v.push(key)),
        );
        for index in [0, 1, 2, 2, 3] {
            assert_eq!(send(&mut ui, bar.id, &choice_event(1, index)), 1);
        }
        assert_eq!(calls.get(), ["separator-0", "send", "send"]);
        actions.update(|v| v.reverse());
        assert_eq!(send(&mut ui, bar.id, &choice_event(1, 0)), 1);
        assert_eq!(calls.get().len(), 3);
        assert_eq!(send(&mut ui, bar.id, &choice_event(2, 0)), 1);
        assert_eq!(calls.get().last().unwrap(), "send");
    }
    fn slider() -> SliderState {
        SliderState {
            min: -1.,
            max: 1.,
            value: 0.,
            step: Some(0.25),
        }
    }
    fn choices() -> ChoiceState {
        ChoiceState {
            items: vec![
                Choice {
                    key: "a".into(),
                    label: "Alpha".into(),
                },
                Choice {
                    key: "b".into(),
                    label: "Beta".into(),
                },
            ],
            selected: Some("a".into()),
        }
    }
    fn send(ui: &mut Ui, id: u32, bytes: &[u8]) -> i32 {
        unsafe {
            eidos_ui_extension_event(
                ui,
                id,
                Bytes {
                    data: bytes.as_ptr(),
                    len: bytes.len(),
                },
            )
        }
    }
    fn slider_event(revision: u64, value: f64) -> Vec<u8> {
        [revision.to_le_bytes(), value.to_le_bytes()].concat()
    }
    fn choice_event(revision: u64, index: u32) -> Vec<u8> {
        [
            revision.to_le_bytes().as_slice(),
            index.to_le_bytes().as_slice(),
        ]
        .concat()
    }
    #[test]
    fn segments_keep_the_key_and_ignore_retired_or_disabled_actions() {
        let mut ui = Ui::new("View", "org.test.segments", 400., 120.);
        let model = signal(choices());
        let element = ui.segmented_control("View", model.clone());
        assert_eq!(
            ui.inner
                .borrow()
                .pending
                .iter()
                .find(|c| c.id == element.id)
                .unwrap()
                .native_extension
                .as_ref()
                .unwrap()
                .name,
            "dev.eidos.segmented"
        );
        assert_eq!(send(&mut ui, element.id, &choice_event(1, 1)), 1);
        assert_eq!(model.get().selected.as_deref(), Some("b"));
        model.update(|m| m.items.reverse());
        assert_eq!(send(&mut ui, element.id, &choice_event(1, 1)), 1);
        assert_eq!(model.get().selected.as_deref(), Some("b"));
        assert_eq!(send(&mut ui, element.id, &choice_event(2, 1)), 1);
        assert_eq!(model.get().selected.as_deref(), Some("a"));
        element.style(|| style! {enabled: false});
        assert_eq!(send(&mut ui, element.id, &choice_event(2, 0)), 1);
        assert_eq!(model.get().selected.as_deref(), Some("a"));
    }

    #[test]
    fn slider_snap_endpoints_limits_and_binary() {
        let state = SliderState {
            min: -1.,
            max: 0.9,
            value: 0.9,
            step: Some(0.5),
        };
        assert!(state.validate().is_ok());
        assert_eq!(state.snap(-0.75), -0.5);
        assert_eq!(state.snap(0.8), 0.9);
        assert_eq!(state.snap(100.), 0.9);
        let bytes = SliderExtension::encode(&(7, state));
        assert_eq!(bytes.len(), 40);
        assert_eq!(&bytes[..8], &7u64.to_le_bytes());
        assert_eq!(&bytes[16..24], &0.9f64.to_le_bytes());
        for value in [f64::NAN, f64::INFINITY, -2.] {
            assert!(SliderState { value, ..slider() }.validate().is_err());
        }
        assert!(SliderState {
            step: Some(1e-12),
            ..slider()
        }
        .validate()
        .is_err());
        assert!(SliderState {
            min: 1e20,
            max: 1e20 + 1e6,
            value: 1e20,
            step: Some(1.)
        }
        .validate()
        .is_err());
        assert!(SliderState {
            min: 1e16,
            max: 1e16 + 20.,
            value: 1e16,
            step: Some(1.5)
        }
        .validate()
        .is_err());
        assert!(SliderState {
            value: 0.3,
            step: Some(0.1),
            ..slider()
        }
        .validate()
        .is_ok());
        assert!(SliderState {
            value: 0.35,
            step: Some(0.1),
            ..slider()
        }
        .validate()
        .is_ok());
        assert!(SliderExtension::decode_event(&[0; 15]).is_err());
        assert!(SliderExtension::decode_event(&slider_event(1, f64::NAN)).is_err());
    }
    #[test]
    fn choice_contract_rejects_ambiguous_or_unbounded_models() {
        let bytes = ChoiceExtension::<0>::encode(&(3, choices()));
        assert_eq!(
            &bytes[..16],
            &[
                3u64.to_le_bytes().as_slice(),
                2u32.to_le_bytes().as_slice(),
                0u32.to_le_bytes().as_slice()
            ]
            .concat()
        );
        let mut state = choices();
        state.items[1].key = "a".into();
        assert!(state.validate().is_err());
        state = choices();
        state.selected = Some("missing".into());
        assert!(state.validate().is_err());
        state = choices();
        state.items[0].label = "\0".into();
        assert!(state.validate().is_err());
        state = choices();
        state.items[0].key = "x".repeat(257);
        assert!(state.validate().is_err());
        let state = ChoiceState {
            items: (0..300)
                .map(|i| Choice {
                    key: i.to_string(),
                    label: "x".repeat(4096),
                })
                .collect(),
            selected: None,
        };
        assert!(state.validate().is_err());
        assert!(ChoiceExtension::<0>::decode_event(&[0; 13]).is_err());
        assert_eq!(
            ChoiceExtension::<0>::encode(&(
                1,
                ChoiceState {
                    items: vec![],
                    selected: None
                }
            ))
            .len(),
            16
        );
    }
    #[test]
    fn stale_events_are_rejected_before_effects_run_and_value_edits_keep_revision() {
        let value = signal(slider());
        let selected = signal(choices());
        let mut ui = Ui::new("Controls", "dev.eidos.test", 400., 400.);
        let range = ui.slider("Range", value.clone());
        let choice = ui.choice("Choice", selected.clone());
        batch(|| {
            value.update(|s| {
                s.max = 2.;
            });
            selected.update(|s| s.items.reverse());
            assert_eq!(send(&mut ui, range.id, &slider_event(1, 0.5)), 1);
            assert_eq!(send(&mut ui, choice.id, &choice_event(1, 0)), 1);
            assert_eq!(value.get().value, 0.);
            assert_eq!(selected.get().selected.as_deref(), Some("a"));
        });
        assert_eq!(send(&mut ui, range.id, &slider_event(2, 0.51)), 1);
        assert_eq!(value.get().value, 0.5);
        assert_eq!(send(&mut ui, range.id, &slider_event(2, 0.75)), 1);
        assert_eq!(value.get().value, 0.75);
        assert_eq!(send(&mut ui, choice.id, &choice_event(2, 0)), 1);
        assert_eq!(selected.get().selected.as_deref(), Some("b"));
        assert_eq!(send(&mut ui, choice.id, &choice_event(2, u32::MAX)), 1);
        assert_eq!(selected.get().selected.as_deref(), Some("b"));
    }
    #[test]
    fn disabled_and_removed_controls_do_not_accept_edits() {
        let value = signal(slider());
        let mounted = signal(true);
        let enabled = signal(true);
        let mut ui = Ui::new("Controls", "dev.eidos.test", 400., 400.);
        let id = Rc::new(Cell::new(0));
        let seen = id.clone();
        let read = value.clone();
        let active = enabled.clone();
        let visibility = mounted.clone();
        ui.show_when(
            move || visibility.get(),
            move |ui| {
                let control = ui.slider("Range", read.clone());
                seen.set(control.id);
                let active = active.clone();
                control.style(move || style! { enabled: active.get() });
            },
        );
        enabled.set(false);
        send(&mut ui, id.get(), &slider_event(1, 0.5));
        assert_eq!(value.get().value, 0.);
        // Removed-node delivery is rejected by the common extension boundary.
        mounted.set(false);
        assert_eq!(send(&mut ui, id.get(), &slider_event(1, 0.5)), 0);
        assert_eq!(value.get().value, 0.);
    }
    #[test]
    fn duplicate_events_do_not_notify_and_user_edits_snap_off_step_models() {
        let value = signal(SliderState {
            min: 0.,
            max: 1.,
            value: 0.35,
            step: Some(0.1),
        });
        let selected = signal(choices());
        let value_changes = Rc::new(Cell::new(0));
        let choice_changes = Rc::new(Cell::new(0));
        let read = value.clone();
        let count = value_changes.clone();
        let _value_effect = effect(move || {
            read.get();
            count.set(count.get() + 1);
        });
        let read = selected.clone();
        let count = choice_changes.clone();
        let _choice_effect = effect(move || {
            read.get();
            count.set(count.get() + 1);
        });
        let mut ui = Ui::new("Controls", "dev.eidos.test", 400., 400.);
        let range = ui.slider("Range", value.clone());
        let choice = ui.choice("Choice", selected.clone());
        assert_eq!(value.get().value, 0.35);
        let before = choice_changes.get();
        send(&mut ui, choice.id, &choice_event(1, 0));
        assert_eq!(choice_changes.get(), before);
        send(&mut ui, range.id, &slider_event(1, 0.31));
        assert!((value.get().value - 0.3).abs() < 1e-12);
        let before = value_changes.get();
        send(&mut ui, range.id, &slider_event(1, 0.31));
        assert_eq!(value_changes.get(), before);
    }
    #[test]
    fn reactive_invalid_states_fail_before_native_encoding() {
        let state = signal(slider());
        let mut ui = Ui::new("Controls", "dev.eidos.test", 400., 400.);
        ui.slider("Range", state.clone());
        let result = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
            state.update(|s| s.max = s.min);
        }));
        assert!(result.is_err());
    }
    #[test]
    fn progress_preserves_wire_format_and_updates_one_retained_control() {
        let mut ui = Ui::new("Controls", "dev.eidos.test", 400., 400.);
        let options = signal(ProgressOptions {
            progress: Progress::Fraction(0.25),
            decorative: false,
            animate_indeterminate: true,
        });
        let read = options.clone();
        let standard = ui.progress("Standard", move || read.get().progress);
        let read = options.clone();
        let custom = ui.progress_with_options("Custom", move || read.get());
        let read = options.clone();
        let ring = ui.progress_ring_with_options("Ring", move || read.get());
        options.update(|s| s.decorative = true);
        options.update(|s| s.progress = Progress::Indeterminate);
        options.update(|s| s.animate_indeterminate = false);
        options.update(|s| s.decorative = false);
        options.update(|s| s.animate_indeterminate = true);
        options.update(|s| s.progress = Progress::Fraction(1.));
        let inner = ui.inner.borrow();
        assert_eq!(inner.nodes[&custom.id].label, "Custom");
        let updates = |id, name| {
            inner
                .pending
                .iter()
                .filter(|c| c.id == id && matches!(c.op, 0 | 8))
                .map(|c| {
                    let snapshot = c.native_extension.as_ref().unwrap();
                    assert_eq!((snapshot.name, snapshot.version), (name, 1));
                    (c.op, snapshot.properties.clone())
                })
                .collect::<Vec<_>>()
        };
        let bytes = |mode: u32, value: f64| {
            [
                mode.to_le_bytes().as_slice(),
                value.to_le_bytes().as_slice(),
            ]
            .concat()
        };
        assert_eq!(
            updates(standard.id, "dev.eidos.progress"),
            [(0, bytes(0, 0.25)), (8, bytes(1, 0.)), (8, bytes(0, 1.))]
        );
        assert_eq!(
            updates(ring.id, "dev.eidos.progress-ring"),
            [
                (0, bytes(0, 0.25)),
                (8, bytes(2, 0.25)),
                (8, bytes(3, 0.)),
                (8, bytes(5, 0.)),
                (8, bytes(4, 0.)),
                (8, bytes(1, 0.)),
                (8, bytes(0, 1.))
            ]
        );
        assert_eq!(
            updates(custom.id, "dev.eidos.progress-options"),
            [
                (0, bytes(0, 0.25)),
                (8, bytes(2, 0.25)),
                (8, bytes(3, 0.)),
                (8, bytes(4, 0.)),
                (8, bytes(1, 0.)),
                (8, bytes(0, 1.))
            ]
        );
    }

    #[test]
    fn progress_is_read_only_and_validated() {
        for value in [-0.01, 1.01, f64::NAN, f64::INFINITY, f64::NEG_INFINITY] {
            assert!(
                std::panic::catch_unwind(|| ProgressOptionsExtension::encode(&ProgressOptions {
                    progress: Progress::Fraction(value),
                    decorative: true,
                    animate_indeterminate: false,
                }))
                .is_err()
            );
        }
        assert!(Progress::Fraction(1.01).validate().is_err());
        assert!(Progress::Fraction(f64::NAN).validate().is_err());
        assert!(ProgressExtension::decode_event(&[]).is_err());
        assert!(ProgressRingExtension::decode_event(&[]).is_err());
        assert!(ProgressOptionsExtension::decode_event(&[]).is_err());
    }
}
