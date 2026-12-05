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
        let rev = Rc::new(RefCell::new(EditRevision::default()));
        let observed = rev.clone();
        let read = state.clone();
        self.native::<DateExtension>(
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
