use super::editor::{revision, word, EditRevision};
use super::*;
#[derive(Clone, Copy, Debug, PartialEq, Eq, PartialOrd, Ord)]
pub struct CivilDate {
    pub year: u32,
    pub month: u32,
    pub day: u32,
}
impl CivilDate {
    pub fn validate(self) -> Result<(), String> {
        let leap = self.year.is_multiple_of(4)
            && (!self.year.is_multiple_of(100) || self.year.is_multiple_of(400));
        let days = match self.month {
            1 | 3 | 5 | 7 | 8 | 10 | 12 => 31,
            4 | 6 | 9 | 11 => 30,
            2 => {
                if leap {
                    29
                } else {
                    28
                }
            }
            _ => 0,
        };
        if !(1601..=9999).contains(&self.year) || self.day == 0 || self.day > days {
            Err("invalid Gregorian date (years 1601..9999)".into())
        } else {
            Ok(())
        }
    }
}
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct DatePickerState {
    pub value: CivilDate,
    pub min: CivilDate,
    pub max: CivilDate,
}
impl DatePickerState {
    pub fn validate(self) -> Result<(), String> {
        self.value.validate()?;
        self.min.validate()?;
        self.max.validate()?;
        if self.min > self.value || self.value > self.max {
            Err("date value outside bounds".into())
        } else {
            Ok(())
        }
    }
}
/// An inclusive range of Gregorian dates. A single day is a valid range.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct DateRangeState {
    pub start: CivilDate,
    pub end: CivilDate,
    pub min: CivilDate,
    pub max: CivilDate,
}

impl DateRangeState {
    pub fn validate(self) -> Result<(), String> {
        self.start.validate()?;
        self.end.validate()?;
        self.min.validate()?;
        self.max.validate()?;
        if self.min > self.start || self.start > self.end || self.end > self.max {
            return Err("dates must satisfy min <= start <= end <= max".into());
        }
        Ok(())
    }

    fn endpoint(self, start: bool) -> DatePickerState {
        if start {
            DatePickerState {
                value: self.start,
                min: self.min,
                max: self.end,
            }
        } else {
            DatePickerState {
                value: self.end,
                min: self.start,
                max: self.max,
            }
        }
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq, PartialOrd, Ord)]
pub struct TimeOfDay {
    pub hour: u32,
    pub minute: u32,
}
impl TimeOfDay {
    pub fn validate(self) -> Result<(), String> {
        if self.hour >= 24 || self.minute >= 60 {
            Err("invalid civil time".into())
        } else {
            Ok(())
        }
    }
    fn minutes(self) -> u32 {
        self.hour * 60 + self.minute
    }
}
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct TimePickerState {
    pub value: TimeOfDay,
    pub min: TimeOfDay,
    pub max: TimeOfDay,
}
impl TimePickerState {
    pub fn validate(self) -> Result<(), String> {
        self.value.validate()?;
        self.min.validate()?;
        self.max.validate()?;
        if self.min > self.value || self.value > self.max {
            Err("time value outside same-day bounds".into())
        } else {
            Ok(())
        }
    }
}
struct DateExtension;
impl NativeExtension for DateExtension {
    const NAME: &'static str = "dev.eidos.date-picker";
    const VERSION: u32 = 1;
    type Properties = (u64, DatePickerState);
    type Event = (u64, CivilDate);
    fn encode((r, s): &Self::Properties) -> Vec<u8> {
        s.validate().expect("invalid date picker state");
        let mut b = r.to_le_bytes().to_vec();
        for d in [s.value, s.min, s.max] {
            for v in [d.year, d.month, d.day] {
                b.extend_from_slice(&v.to_le_bytes());
            }
        }
        b
    }
    fn decode_event(b: &[u8]) -> Result<Self::Event, String> {
        if b.len() != 20 {
            return Err("date event requires 20 bytes".into());
        }
        let d = CivilDate {
            year: word(b, 8),
            month: word(b, 12),
            day: word(b, 16),
        };
        d.validate()?;
        Ok((revision(b), d))
    }
}
struct TimeExtension;
impl NativeExtension for TimeExtension {
    const NAME: &'static str = "dev.eidos.time-picker";
    const VERSION: u32 = 1;
    type Properties = (u64, TimePickerState);
    type Event = (u64, TimeOfDay);
    fn encode((r, s): &Self::Properties) -> Vec<u8> {
        s.validate().expect("invalid time picker state");
        let mut b = r.to_le_bytes().to_vec();
        for d in [s.value, s.min, s.max] {
            b.extend_from_slice(&d.minutes().to_le_bytes());
        }
        b
    }
    fn decode_event(b: &[u8]) -> Result<Self::Event, String> {
        if b.len() != 12 || word(b, 8) >= 1440 {
            return Err("invalid time event".into());
        }
        let m = word(b, 8);
        Ok((
            revision(b),
            TimeOfDay {
                hour: m / 60,
                minute: m % 60,
            },
        ))
    }
}
struct ColorExtension;
impl NativeExtension for ColorExtension {
    const NAME: &'static str = "dev.eidos.color-picker";
    const VERSION: u32 = 1;
    type Properties = (u64, Color);
    type Event = (u64, Color);
    fn encode((r, c): &Self::Properties) -> Vec<u8> {
        assert_eq!(c.0 & 255, 255, "color picker requires an opaque color");
        [r.to_le_bytes().as_slice(), c.0.to_le_bytes().as_slice()].concat()
    }
    fn decode_event(b: &[u8]) -> Result<Self::Event, String> {
        if b.len() != 12 || word(b, 8) & 255 != 255 {
            return Err("invalid opaque color event".into());
        }
        Ok((revision(b), Color(word(b, 8))))
    }
}
impl Ui {
    pub fn date_picker(
        &mut self,
        label: impl Into<String>,
        state: Signal<DatePickerState>,
    ) -> Element {
        let read = state.clone();
        self.date_binding(label, move || read.get(), move |s| state.set(s))
    }

    /// Two native date pickers, each bounded by the opposite endpoint.
    /// The fields wrap onto separate lines when space is limited.
    pub fn date_range_picker(
        &mut self,
        label: impl Into<String>,
        state: Signal<DateRangeState>,
    ) -> Element {
        let label = label.into();
        self.date_range_fields(&label, ["Start", "End"], state)
    }

    /// Choose localized visible and accessible names for the two endpoints.
    pub fn date_range_picker_labeled(
        &mut self,
        start_label: &str,
        end_label: &str,
        state: Signal<DateRangeState>,
    ) -> Element {
        self.date_range_fields("", [start_label, end_label], state)
    }

    fn date_range_fields(
        &mut self,
        group: &str,
        labels: [&str; 2],
        state: Signal<DateRangeState>,
    ) -> Element {
        assert!(
            labels.iter().all(|s| !s.trim().is_empty()),
            "date range endpoints need names"
        );
        let tokens = self.tokens();
        self.column(Style::default(), |ui| {
            ui.row(Style::default(), |ui| {
                ui.style(move || {
                    let gap = tokens.number("date-range/gap").unwrap_or(12.).max(0.);
                    style! { gap: gap, wrap: Wrap::Wrap }
                });
                for (index, label) in labels.into_iter().enumerate() {
                    let start = index == 0;
                    let read = state.clone();
                    let write = state.clone();
                    let name = format!("{group} {label}").trim().to_owned();
                    let text = label.to_owned();
                    ui.column(
                        style! { gap: 4, grow: 1, shrink: 1, width: 200, min_width: 0 },
                        |ui| {
                            ui.text(move || text.clone());
                            ui.date_binding(
                                name,
                                move || {
                                    let range = read.get();
                                    range.validate().expect("invalid date range");
                                    range.endpoint(start)
                                },
                                move |date| {
                                    write.update(|range| {
                                        if start {
                                            range.start = date.value;
                                        } else {
                                            range.end = date.value;
                                        }
                                    })
                                },
                            );
                        },
                    );
                }
            });
        })
    }

    fn date_binding(
        &mut self,
        label: impl Into<String>,
        read: impl Fn() -> DatePickerState + 'static,
        write: impl Fn(DatePickerState) + 'static,
    ) -> Element {
        let rev = Rc::new(RefCell::new(EditRevision::default()));
        let observed = rev.clone();
        let read = Rc::new(read);
        let current = read.clone();
        self.native::<DateExtension>(
            label,
            move || {
                let s = read();
                let r = observed.borrow_mut().observe(&s);
                (r, s)
            },
            move |(r, value)| {
                let mut s = current();
                let mut rev = rev.borrow_mut();
                if rev.observe(&s) != r || value < s.min || value > s.max {
                    return;
                }
                if s.value != value {
                    s.value = value;
                    rev.accept(&s);
                    drop(rev);
                    write(s);
                }
            },
        )
    }
    pub fn time_picker(
        &mut self,
        label: impl Into<String>,
        state: Signal<TimePickerState>,
    ) -> Element {
        let rev = Rc::new(RefCell::new(EditRevision::default()));
        let observed = rev.clone();
        let read = state.clone();
        self.native::<TimeExtension>(
            label,
            move || {
                let s = read.get();
                let r = observed.borrow_mut().observe(&s);
                (r, s)
            },
            move |(r, value)| {
                let mut s = state.get();
                let mut rev = rev.borrow_mut();
                if rev.observe(&s) != r || value < s.min || value > s.max {
                    return;
                }
                if s.value != value {
                    s.value = value;
                    rev.accept(&s);
                    drop(rev);
                    state.set(s);
                }
            },
        )
    }
    pub fn color_picker(&mut self, label: impl Into<String>, state: Signal<Color>) -> Element {
        let rev = Rc::new(RefCell::new(EditRevision::default()));
        let observed = rev.clone();
        let read = state.clone();
        self.native::<ColorExtension>(
            label,
            move || {
                let s = read.get();
                let r = observed.borrow_mut().observe(&s);
                (r, s)
            },
            move |(r, value)| {
                let s = state.get();
                let mut rev = rev.borrow_mut();
                if rev.observe(&s) != r {
                    return;
                }
                if s != value {
                    rev.accept(&value);
                    drop(rev);
                    state.set(value);
                }
            },
        )
    }
}
#[cfg(test)]
mod tests {
    use super::*;
    fn day(day: u32) -> CivilDate {
        CivilDate {
            year: 2028,
            month: 2,
            day,
        }
    }
    fn range() -> DateRangeState {
        DateRangeState {
            min: day(1),
            start: day(8),
            end: day(22),
            max: day(29),
        }
    }

    #[test]
    fn range_is_inclusive_and_rejects_reversed_or_invalid_dates() {
        let same_day = DateRangeState {
            start: day(29),
            end: day(29),
            ..range()
        };
        assert!(same_day.validate().is_ok());
        assert!(DateRangeState {
            start: day(23),
            ..range()
        }
        .validate()
        .is_err());
        assert!(DateRangeState {
            max: day(30),
            ..range()
        }
        .validate()
        .is_err());
        assert!(DateRangeState {
            min: day(9),
            ..range()
        }
        .validate()
        .is_err());
        assert!(DateRangeState {
            max: day(21),
            ..range()
        }
        .validate()
        .is_err());
    }

    #[test]
    fn range_edits_invalidate_only_the_opposite_endpoint_and_recheck_pending_bounds() {
        let mut ui = Ui::new("Dates", "dev.test.dates", 460., 210.);
        let state = signal(range());
        ui.date_range_picker("Stay", state.clone());
        let endpoint = |name: &str| {
            ui.inspect()
                .into_iter()
                .find(|node| node.label == name)
                .unwrap()
                .id
        };
        let start = endpoint("Stay Start");
        let end = endpoint("Stay End");
        let edit = |ui: &mut Ui, id: u32, r: u64, d: u32| {
            let mut bytes = r.to_le_bytes().to_vec();
            for v in [2028u32, 2, d] {
                bytes.extend(v.to_le_bytes());
            }
            assert_eq!(
                unsafe {
                    eidos_ui_extension_event(
                        ui,
                        id,
                        Bytes {
                            data: bytes.as_ptr(),
                            len: bytes.len(),
                        },
                    )
                },
                1
            );
        };
        edit(&mut ui, start, 1, 23);
        assert_eq!(state.get(), range());
        edit(&mut ui, start, 1, 12);
        edit(&mut ui, start, 1, 15);
        assert_eq!(state.get().start, day(15));
        edit(&mut ui, end, 1, 24);
        assert_eq!(state.get().end, day(22));
        edit(&mut ui, end, 3, 14);
        assert_eq!(state.get().end, day(22));
        edit(&mut ui, end, 3, 15);
        assert_eq!(state.get().end, day(15));
        batch(|| {
            state.set(range());
            edit(&mut ui, end, 3, 27);
        });
        assert_eq!(state.get(), range());
    }

    #[test]
    fn range_wraps_in_a_narrow_parent_without_remounting() {
        unsafe extern "C" fn measure(_: *mut c_void, _: u32, _: f32, _: f32) -> UiSize {
            UiSize {
                width: 110.,
                height: 30.,
            }
        }
        let mut ui = Ui::new("Dates", "dev.test.dates", 600., 210.);
        let width = signal(340.);
        let read = width.clone();
        ui.date_range_picker_labeled("Arrival", "Departure", signal(range()))
            .style(move || style! {width:read.get()});
        let endpoints: Vec<_> = ui
            .inspect()
            .into_iter()
            .filter(|n| n.kind == 9)
            .map(|n| n.id)
            .collect();
        assert_eq!(endpoints.len(), 2);
        for wide in [false, true, false] {
            width.set(if wide { 500. } else { 340. });
            let mut frames = Frames::default();
            let mut commands = Commands::default();
            unsafe {
                assert_eq!(eidos_ui_updates(&mut ui, &mut commands), 1);
                assert_eq!(
                    eidos_ui_layout(
                        &mut ui,
                        600.,
                        210.,
                        Some(measure),
                        std::ptr::null_mut(),
                        &mut frames
                    ),
                    1
                );
            }
            let inner = ui.inner.borrow();
            let first = inner.previous[&endpoints[0]];
            let second = inner.previous[&endpoints[1]];
            if wide {
                assert_eq!(first.y, second.y);
                assert!(second.x >= first.x + first.width);
            } else {
                assert_eq!(first.x, second.x);
                assert!(second.y >= first.y + first.height);
            }
        }
    }

    #[test]
    fn civil_boundaries_and_strict_wire() {
        for year in [1600, 1900, 2100, 10000] {
            assert!(CivilDate {
                year,
                month: 2,
                day: 29
            }
            .validate()
            .is_err());
        }
        assert!(CivilDate {
            year: 2000,
            month: 2,
            day: 29
        }
        .validate()
        .is_ok());
        assert!(TimeOfDay {
            hour: 24,
            minute: 0
        }
        .validate()
        .is_err());
        assert!(TimeExtension::decode_event(&[0; 11]).is_err());
        assert!(ColorExtension::decode_event(&[0; 12]).is_err());
    }
    #[test]
    fn picker_echo_keeps_revision_and_external_change_rejects_stale() {
        let state = signal(Color::rgb(0));
        let mut ui = Ui::new("Picker", "dev.eidos.test", 400., 300.);
        let e = ui.color_picker("Color", state.clone());
        let send = |ui: &mut Ui, r, c| {
            let b = ColorExtension::encode(&(r, c));
            unsafe {
                eidos_ui_extension_event(
                    ui,
                    e.id,
                    Bytes {
                        data: b.as_ptr(),
                        len: b.len(),
                    },
                )
            }
        };
        send(&mut ui, 1, Color::rgb(1));
        send(&mut ui, 1, Color::rgb(2));
        assert_eq!(state.get(), Color::rgb(2));
        batch(|| {
            state.set(Color::rgb(3));
            send(&mut ui, 1, Color::rgb(4));
        });
        assert_eq!(state.get(), Color::rgb(3));
    }
}
