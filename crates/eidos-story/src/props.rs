#[cfg(feature = "reload")]
#[doc(hidden)]
pub use super::reload::Fields;
pub use eidos::Ui;
use eidos::{effect, signal, style, untrack, Align, Color, GridTrack, Signal, SliderState, Style};

pub trait StoryProps {
    #[cfg(feature = "reload")]
    #[doc(hidden)]
    fn bind_reload(&self, _fields: &mut Fields) {}
    fn controls(&self, ui: &mut Ui);
}

#[derive(Default, Clone, Copy, PartialEq)]
pub struct Range {
    pub min: Option<f64>,
    pub max: Option<f64>,
    pub step: Option<f64>,
}

pub trait StoryControl {
    #[cfg(feature = "reload")]
    #[doc(hidden)]
    fn bind_reload(&self, _name: &str, _fields: &mut Fields, _range: Range) {}
    fn control(&self, ui: &mut Ui, label: &str, range: Range);
}

fn field(ui: &mut Ui, title: impl Fn() -> String + 'static, edit: impl FnOnce(&mut Ui)) {
    let viewport = ui.viewport();
    let colors = super::view::palette(ui);
    ui.grid(Style::default(), |ui| {
        ui.text(title)
            .style(move || style! { font_size: 13, font_weight: 500, foreground: colors().ink });
        ui.column(style! { max_width: 460 }, edit);
    })
    .style(move || {
        let columns = if viewport.get().width < 480. {
            vec![GridTrack::fraction(1.)]
        } else {
            vec![GridTrack::points(164.), GridTrack::fraction(1.)]
        };
        style! { grid_columns: columns, align: Align::Center, padding_y: 10, gap: 8 }
    });
    super::view::rule(ui);
}

impl StoryControl for Signal<bool> {
    #[cfg(feature = "reload")]
    fn bind_reload(&self, name: &str, fields: &mut Fields, _range: Range) {
        fields.add(name, self.clone(), |v| v.to_string(), |s| s.parse().ok());
    }
    fn control(&self, ui: &mut Ui, label: &str, _: Range) {
        let name = label.to_owned();
        field(
            ui,
            move || name.clone(),
            |ui| {
                ui.switch(label, self.clone())
                    .style(|| style! { align_self: Align::Start });
            },
        );
    }
}
impl StoryControl for Signal<String> {
    #[cfg(feature = "reload")]
    fn bind_reload(&self, name: &str, fields: &mut Fields, _range: Range) {
        fields.add(name, self.clone(), |v| v.to_string(), |s| s.parse().ok());
    }
    fn control(&self, ui: &mut Ui, label: &str, _: Range) {
        let name = label.to_owned();
        field(
            ui,
            move || name.clone(),
            |ui| {
                ui.input(label, self.clone());
            },
        );
    }
}
fn color_channels(source: Signal<Color>) -> (Signal<Color>, Signal<u8>) {
    let initial = untrack(|| source.get()).0;
    let rgb = signal(Color(initial | 255));
    let alpha = signal(initial as u8);
    let picker = rgb.clone();
    let opacity = alpha.clone();
    let target = source.clone();
    effect(move || {
        let value = picker.get().0;
        target.update(|color| color.0 = (value & !255) | (color.0 & 255));
    });
    let target = source.clone();
    effect(move || {
        let value = u32::from(opacity.get());
        target.update(|color| color.0 = (color.0 & !255) | value);
    });
    let picker = rgb.clone();
    let opacity = alpha.clone();
    effect(move || {
        let value = source.get().0;
        picker.set(Color(value | 255));
        opacity.set(value as u8);
    });
    (rgb, alpha)
}

impl StoryControl for Signal<Color> {
    #[cfg(feature = "reload")]
    fn bind_reload(&self, name: &str, fields: &mut Fields, _range: Range) {
        fields.add(
            name,
            self.clone(),
            |v| v.0.to_string(),
            |s| s.parse().ok().map(Color),
        );
    }
    fn control(&self, ui: &mut Ui, label: &str, _: Range) {
        let (rgb, alpha) = color_channels(self.clone());
        let name = label.to_owned();
        field(
            ui,
            move || name.clone(),
            |ui| {
                ui.color_picker(label, rgb);
            },
        );
        alpha.control(
            ui,
            &format!("{label} opacity"),
            Range {
                min: Some(0.),
                max: Some(255.),
                step: Some(1.),
            },
        );
    }
}

trait Number: eidos::NumberValue {
    const INTEGER: bool;
    fn as_float(self) -> f64;
    fn convert(value: f64) -> Option<Self>;
}

macro_rules! numbers {
    ($integer:expr, $($ty:ty),*) => {$(
        impl Number for $ty {
            const INTEGER: bool = $integer;
            fn as_float(self) -> f64 { self as f64 }
            fn convert(value: f64) -> Option<Self> {
                let result = value as Self;
                (value.is_finite() && result.as_float().is_finite() &&
                    (!$integer || (value.abs() <= 9_007_199_254_740_991. && result.as_float() == value)))
                    .then_some(result)
            }
        }
    )*};
}
numbers!(true, i32, u32, usize, i64, u64, isize, i16, u16, i8, u8);
numbers!(false, f32, f64);

fn slider<T: Number>(source: Signal<T>, range: Range) -> Option<Signal<SliderState>> {
    let value = untrack(|| source.get()).as_float();
    let min = range.min.unwrap_or(value.min(0.));
    let max = range.max.unwrap_or(value.max(100.));
    let step = range.step.or(T::INTEGER.then_some(1.));
    T::convert(min)?;
    T::convert(max)?;
    if T::INTEGER && step?.fract() != 0. {
        return None;
    }
    let initial = SliderState {
        min,
        max,
        step,
        value,
    };
    initial.validate().ok()?;
    let state = signal(initial);
    // Distinguish native edits from mirrored updates so displaying a clamped
    // value never overwrites a source changed by the component.
    let mirrored = std::rc::Rc::new(std::cell::Cell::new(value));
    let previous = mirrored.clone();
    let read = state.clone();
    let target = source.clone();
    effect(move || {
        let edited = read.get().value;
        if edited != previous.get() {
            if let Some(next) = T::convert(edited) {
                target.set(next);
            }
        }
    });
    let write = state.clone();
    effect(move || {
        let current = source.get().as_float();
        if current.is_finite() {
            let value = current.clamp(min, max);
            mirrored.set(value);
            write.set(SliderState { value, ..initial });
        }
    });
    Some(state)
}

impl<T: Number> StoryControl for Signal<T> {
    #[cfg(feature = "reload")]
    fn bind_reload(&self, name: &str, fields: &mut Fields, range: Range) {
        fields.add(
            name,
            self.clone(),
            |v| v.to_string(),
            |s| {
                s.parse::<T>().ok().filter(|v| {
                    let n = v.as_float();
                    n.is_finite()
                        && range.min.is_none_or(|min| n >= min)
                        && range.max.is_none_or(|max| n <= max)
                })
            },
        );
    }
    fn control(&self, ui: &mut Ui, label: &str, range: Range) {
        if range == Range::default() {
            let name = label.to_owned();
            field(
                ui,
                move || name.clone(),
                |ui| {
                    ui.number_field(label, self.clone());
                },
            );
        } else if let Some(state) = slider(self.clone(), range) {
            let title = label.to_owned();
            let source = self.clone();
            field(
                ui,
                move || format!("{title} · {}", source.get()),
                |ui| {
                    ui.slider(label, state);
                },
            );
        } else {
            let label = label.to_owned();
            ui.text(move || format!("{label} · Invalid slider range or value"));
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use eidos::Scope;

    #[test]
    fn translucent_color_preserves_channels_in_both_directions() {
        Scope::new().run(|| {
            let source = signal(Color(0x12345678));
            let mut ui = Ui::new("Test", "org.test", 300., 400.);
            source.control(&mut ui, "Fill", Range::default());
            let (rgb, alpha) = color_channels(source.clone());
            assert_eq!(rgb.get(), Color(0x123456ff));
            assert_eq!(alpha.get(), 0x78);
            rgb.set(Color::rgb(0xabcdef));
            assert_eq!(source.get(), Color(0xabcdef78));
            alpha.set(0);
            assert_eq!(source.get(), Color(0xabcdef00));
            source.set(Color(0x56789abc));
            assert_eq!(rgb.get(), Color(0x56789aff));
            assert_eq!(alpha.get(), 0xbc);
        });
    }

    #[test]
    fn derive_infers_labels_and_passes_custom_fields_by_reference() {
        fn custom(ui: &mut Ui, label: &str, value: &u8) {
            let text = format!("{label} {value}");
            ui.text(move || text.clone());
        }
        #[derive(crate::StoryProps)]
        struct Example<T> {
            button_title: Signal<String>,
            #[story(min = -10, max = 20, step = 2, label = "Inset")]
            size: Signal<i32>,
            #[story(skip)]
            _internal: T,
            #[story(with = custom)]
            item: u8,
        }
        Scope::new().run(|| {
            let mut ui = Ui::new("Test", "org.test", 300., 400.);
            Example {
                button_title: signal(String::new()),
                size: signal(4),
                _internal: (),
                item: 7,
            }
            .controls(&mut ui);
            let nodes = ui.inspect();
            for text in ["Button title", "Inset · 4", "Item 7"] {
                assert!(nodes.iter().any(|n| n.text == text), "{text}");
            }
        });
    }

    #[test]
    fn numeric_drafts_preserve_partial_edits_and_reject_nonfinite_values() {
        Scope::new().run(|| {
            let value = signal(3.0f32);
            let mut ui = Ui::new("Test", "org.test", 300., 400.);
            value.control(&mut ui, "Count", Range::default());
            let field = || {
                ui.inspect()
                    .into_iter()
                    .find(|node| node.kind == 18)
                    .unwrap()
            };
            let id = field().id;
            let edit = |ui: &mut Ui, input: &str| {
                let bytes = eidos::Bytes {
                    data: input.as_ptr(),
                    len: input.len(),
                };
                assert_eq!(unsafe { eidos::eidos_ui_event(ui, id, 1, bytes, 0) }, 1);
            };
            for input in ["-", "NaN", "1e99"] {
                edit(&mut ui, input);
                assert_eq!(value.get(), 3.);
            }
            edit(&mut ui, "-4.0");
            assert_eq!(value.get(), -4.);
            let field = || ui.inspect().into_iter().find(|node| node.id == id).unwrap();
            assert_eq!(field().text, "-4.0");
            value.set(7.);
            assert_eq!(field().text, "7");
        });
    }

    #[test]
    fn slider_syncs_without_snapping_on_mount() {
        Scope::new().run(|| {
            let value = signal(3i32);
            let state = slider(
                value.clone(),
                Range {
                    min: Some(-10.),
                    max: Some(10.),
                    step: Some(2.),
                },
            )
            .unwrap();
            assert_eq!(value.get(), 3);
            state.update(|s| s.value = -6.);
            assert_eq!(value.get(), -6);
            value.set(4);
            assert_eq!(state.get().value, 4.);
        });
    }

    #[test]
    fn integer_ranges_must_be_representable() {
        for range in [
            Range {
                min: Some(-1.),
                ..Range::default()
            },
            Range {
                step: Some(0.25),
                ..Range::default()
            },
            Range {
                max: Some(f64::INFINITY),
                ..Range::default()
            },
        ] {
            assert!(slider(signal(1usize), range).is_none());
        }
    }
}
