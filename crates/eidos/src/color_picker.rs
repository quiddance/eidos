//! Inline HSV editor. Register the color gradient extension on the hosting surface.
use super::*;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct ColorChoice {
    /// Packed sRGB (0xRRGGBB).
    pub rgb: u32,
    /// Whole percentage, 0 through 100.
    pub opacity: u8,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum ColorAction {
    Preview(ColorChoice, bool),
    Accept(ColorChoice),
    SampleScreen(ColorChoice),
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct ColorPanel {
    pub title: String,
    pub initial: ColorChoice,
    pub opacity: bool,
    pub sampler: bool,
    pub swatches: Vec<u32>,
    pub recent: Vec<u32>,
}

#[derive(Clone, Copy, Default, PartialEq)]
struct Draft {
    hue: f64,
    saturation: f64,
    value: f64,
    opacity: u8,
}
impl Draft {
    fn from_choice(choice: ColorChoice) -> Self {
        let mut d = Self {
            opacity: choice.opacity,
            ..Default::default()
        };
        d.select(choice.rgb);
        d
    }
    fn select(&mut self, rgb: u32) {
        let [r, g, b] = [16, 8, 0].map(|shift| ((rgb >> shift) & 255u32) as f64 / 255.);
        self.value = r.max(g).max(b);
        let delta = self.value - r.min(g).min(b);
        self.saturation = if self.value > 0. {
            delta / self.value
        } else {
            0.
        };
        // Grays carry no hue. Keep the current one for the next saturation edit.
        if delta > 0. {
            let sector = if self.value == r {
                (g - b) / delta
            } else if self.value == g {
                2. + (b - r) / delta
            } else {
                4. + (r - g) / delta
            };
            self.hue = sector.rem_euclid(6.) / 6.;
        }
    }
    fn choice(self) -> ColorChoice {
        let channel = |offset: f64| {
            let k = (offset + self.hue * 6.) % 6.;
            (255. * self.value * (1. - self.saturation * k.min(4. - k).clamp(0., 1.))).round()
                as u32
        };
        ColorChoice {
            rgb: channel(5.) << 16 | channel(3.) << 8 | channel(1.),
            opacity: self.opacity,
        }
    }
}

fn hex(input: &str) -> Option<u32> {
    let input = input.trim();
    let digits = input.strip_prefix('#').unwrap_or(input);
    if !matches!(digits.len(), 3 | 6) || !digits.bytes().all(|c| c.is_ascii_hexdigit()) {
        return None;
    }
    let n = u32::from_str_radix(digits, 16).ok()?;
    Some(if digits.len() == 3 {
        ((n & 0xf00) << 8 | (n & 0xf0) << 4 | (n & 15)) * 17
    } else {
        n
    })
}
fn percent(input: &str) -> Option<u8> {
    if !input.bytes().all(|b| b.is_ascii_digit()) {
        return None;
    }
    input.parse::<u8>().ok().filter(|&n| n <= 100)
}

#[derive(Clone, Copy)]
#[repr(u8)]
enum Axis {
    Shade,
    Hue,
    Opacity,
}
struct Gradient;
impl NativeExtension for Gradient {
    const NAME: &'static str = "dev.eidos.color-gradient";
    const VERSION: u32 = 1;
    type Properties = (Axis, Draft);
    type Event = (f64, f64);
    fn encode(&(axis, d): &Self::Properties) -> Vec<u8> {
        let mut bytes = vec![axis as u8, d.opacity];
        for value in [d.hue, d.saturation, d.value] {
            bytes.extend(((value * 65535.).round() as u16).to_le_bytes());
        }
        bytes
    }
    fn decode_event(bytes: &[u8]) -> Result<Self::Event, String> {
        let [a, b, c, d] = *bytes else {
            return Err("Invalid gradient coordinates".into());
        };
        let unit = |a, b| u16::from_le_bytes([a, b]) as f64 / 65535.;
        Ok((unit(a, b), unit(c, d)))
    }
}

#[derive(Clone)]
struct Editor {
    draft: Signal<Draft>,
    hex: Signal<String>,
    percent: Signal<String>,
    send: Rc<dyn Fn(ColorAction)>,
}
impl Editor {
    fn valid(&self) -> bool {
        hex(&self.hex.get()).is_some() && percent(&self.percent.get()).is_some()
    }
    fn accept(&self) {
        if self.valid() {
            (self.send)(ColorAction::Accept(self.draft.get().choice()))
        }
    }
    fn change(&self, update: impl FnOnce(&mut Draft)) {
        batch(|| {
            self.draft.update(update);
            let choice = self.draft.get().choice();
            self.hex.set(format!("{:06X}", choice.rgb));
            self.percent.set(choice.opacity.to_string());
        })
    }
    fn gradient(&self, ui: &mut Ui, axis: Axis) {
        let (label, height) = match axis {
            Axis::Shade => ("Saturation and brightness", 132),
            Axis::Hue => ("Hue", 18),
            Axis::Opacity => ("Opacity", 18),
        };
        let read = self.draft.clone();
        let edit = self.clone();
        ui.native::<Gradient>(
            label,
            move || (axis, read.get()),
            move |(x, y)| {
                edit.change(|d| match axis {
                    Axis::Shade => {
                        d.saturation = x;
                        d.value = y;
                    }
                    Axis::Hue => d.hue = x,
                    Axis::Opacity => d.opacity = (x * 100.).round() as u8,
                })
            },
        )
        .style(move || style! {width:240,height:height});
    }
    fn field(&self, ui: &mut Ui, opacity: bool, width: i32) {
        let (label, value, help) = if opacity {
            (
                "Opacity percent",
                self.percent.clone(),
                "Enter a whole number from 0 to 100",
            )
        } else {
            (
                "Hex color",
                self.hex.clone(),
                "Enter three or six hex digits, such as 88C or 789ABC",
            )
        };
        let mut focused = None;
        let field = ui.row(style! {}, |ui| {
            if !opacity {
                ui.text(|| "#".into())
                    .style(|| style! {width:11,height:17,font_size:12,opacity:0.7});
            }
            let input = ui.input(label, value.clone());
            let submit = self.clone();
            input.on_submit(move || submit.accept());
            input.tooltip(move || help.into());
            focused = Some(input.focused());
            input.style(move || {
                style! {
                    width:if opacity {40} else {width-32}, height:17,
                    font_size:12, font_weight:500, background:0x00000000
                }
            });
            if opacity {
                ui.text(|| "%".into())
                    .style(|| style! {width:14,height:17,font_size:12,opacity:0.7});
            }
        });
        let focused = focused.unwrap();
        field.style(move || {
            let valid = if opacity {
                percent(&value.get()).is_some()
            } else {
                hex(&value.get()).is_some()
            };
            let stroke = if !valid {
                0xea4343ff
            } else if focused.get() {
                0x808080cc
            } else {
                0x80808033
            };
            style! {width:width,height:28,align:Align::Center,padding_x:8,gap:5,radius:7,
            background:0x8080801c,border_width:1,border_color:stroke}
        });
        let edit = self.clone();
        // Only react to text input. Quantizing a pointer edit back through RGB
        // would lose saturation at black and move the hue handle at red.
        let input_value = if opacity {
            self.percent.clone()
        } else {
            self.hex.clone()
        };
        field.retain(effect(move || {
            let text = input_value.get();
            untrack(|| {
                let mut d = edit.draft.get();
                if opacity {
                    if let Some(n) = percent(&text) {
                        d.opacity = n;
                    }
                } else if let Some(rgb) = hex(&text) {
                    if rgb != d.choice().rgb {
                        d.select(rgb);
                    }
                }
                edit.draft.set(d);
            });
        }));
    }
    fn swatches(&self, ui: &mut Ui, colors: &[u32]) {
        ui.row(style! {height:28}, |ui| {
            for &rgb in colors {
                let edit = self.clone();
                let selected = self.draft.clone();
                let active = self.draft.clone();
                let scheme = ui.color_scheme();
                let button = ui.list_item_content(
                    format!("#{rgb:06X}"),
                    move || active.get().choice().rgb == rgb,
                    move || edit.change(|d| d.select(rgb)),
                    |ui| {
                        ui.column(
                            style! {width:22,height:22,radius:11,background:Color::rgb(rgb),border_width:1,border_color:0x80808055},
                            |_| {},
                        );
                    },
                );
                let state = button.button_state();
                button.style(move || {
                    let active = selected.get().choice().rgb == rgb;
                    let dark = scheme.get() == Some(ColorScheme::Dark);
                    style! {width:28,height:28,min_width:28,min_height:28,radius:14,align:Align::Center,justify:Justify::Center,button_variant:ButtonVariant::Plain,
                    background:0x00000000, hover_background:0x00000000, border_color:if dark{0xffffffdd}else{0x000000dd},
                    border_width:if active{1.5}else if state.get().hovered{0.7}else{0.}}
                });
            }
        })
        .style(|| style! {gap:2,height:28,justify:Justify::Start});
    }
}

fn sample(initial: ColorChoice, current: ColorChoice) -> Drawing {
    let mut draw = Drawing::new(24., 24.);
    let rect = [0.5, 0.5, 23., 23.];
    for (i, c) in [initial, current].into_iter().enumerate() {
        draw.save().clip_rect([i as f32 * 12., 0., 12., 24.]);
        if c.opacity < 100 {
            draw.fill_ellipse(rect, Color::rgb(0xffffff));
            for row in 0..6 {
                for col in 0..6 {
                    if (row + col) % 2 == 0 {
                        draw.save()
                            .clip_rect([col as f32 * 4., row as f32 * 4., 4., 4.])
                            .fill_ellipse(rect, Color::rgb(0xbfbfbf))
                            .restore();
                    }
                }
            }
        }
        draw.fill_ellipse(rect, Color(c.rgb << 8 | (c.opacity as u32 * 255 / 100)))
            .restore();
    }
    draw.stroke_ellipse(rect, Color(0x80808066), 1.);
    draw
}

impl Ui {
    /// Mount a 268-point panel. Each palette row holds up to eight sRGB colors.
    /// The host owns dismissal, screen sampling and storage of accepted colors.
    pub fn color_panel(
        &mut self,
        panel: ColorPanel,
        send: impl Fn(ColorAction) + 'static,
    ) -> Element {
        let initial = panel.initial;
        let edit = Editor {
            draft: signal(Draft::from_choice(initial)),
            hex: signal(format!("{:06X}", initial.rgb)),
            percent: signal(initial.opacity.to_string()),
            send: Rc::new(send),
        };
        let root = self.column(style! {width:268,padding:14,gap:10}, |ui| {
            ui.row(style! {height:28,gap:6,align:Align::Center}, |ui| {
                let restore = edit.clone();
                let read = edit.draft.clone();
                ui.button_content(
                    "Restore original color",
                    move || restore.change(|d| *d = Draft::from_choice(initial)),
                    |ui| {
                        ui.canvas("Original and current color", move || sample(initial, read.get().choice()), |_| {})
                            .style(|| style! {width:24,height:24});
                    },
                )
                .style(|| style! {width:26,height:26,min_width:26,min_height:26,align:Align::Center,justify:Justify::Center,button_variant:ButtonVariant::Plain});
                ui.text(move || panel.title.clone())
                    .style(|| style! {grow:1,font_size:13,font_weight:600});
                if panel.sampler {
                    let sample = edit.clone();
                    let scheme = ui.color_scheme();
                    let button = ui.button_content(
                        "Pick color from screen",
                        move || (sample.send)(ColorAction::SampleScreen(sample.draft.get().choice())),
                        |ui| {
                            ui.canvas(
                                "Eyedropper",
                                move || {
                                    let mut d = Drawing::new(22., 22.);
                                    let ink = Color::rgb(if scheme.get() == Some(ColorScheme::Dark) {
                                        0xffffff
                                    } else {
                                        0x212121
                                    });
                                    d.begin_path()
                                        .move_to(4., 18.)
                                        .line_to(5., 14.)
                                        .line_to(12., 7.)
                                        .line_to(15., 10.)
                                        .line_to(8., 17.)
                                        .close_path()
                                        .stroke_path(ink, 1.5)
                                        .line([10., 5.], [17., 12.], ink, 1.5)
                                        .line([14., 8.], [18., 4.], ink, 5.);
                                    d
                                },
                                |_| {},
                            )
                            .style(|| style! {width:22,height:22});
                        },
                    );
                    button.tooltip(|| "Pick color from screen".into());
                    button.style(|| style! {width:24,height:24,min_width:24,min_height:24,button_variant:ButtonVariant::Plain});
                }
                let done = edit.clone();
                let valid = edit.clone();
                ui.button("Done", move || done.accept())
                    .style(move || style! {height:26,width:54,font_size:12,enabled:valid.valid()});
            });
            edit.gradient(ui, Axis::Shade);
            edit.gradient(ui, Axis::Hue);
            if panel.opacity {
                edit.gradient(ui, Axis::Opacity);
            }
            ui.row(style! {gap:6,height:28,align:Align::Center}, |ui| {
                edit.field(ui, false, if panel.opacity { 158 } else { 240 });
                if panel.opacity {
                    edit.field(ui, true, 76);
                }
            });
            ui.column(style! {height:1,background:0x80808044}, |_| {});
            ui.column(style! {gap:4}, |ui| {
                for row in panel.swatches.chunks(8) {
                    edit.swatches(ui, row);
                }
            });
            if !panel.recent.is_empty() {
                ui.text(|| "Recent".into())
                    .style(|| style! {height:14,font_size:11,font_weight:500});
                edit.swatches(ui, &panel.recent[..panel.recent.len().min(8)]);
            }
        });
        let mut previous = (initial, true);
        root.retain(effect(move || {
            let next = (edit.draft.get().choice(), edit.valid());
            if next != previous {
                previous = next;
                untrack(|| (edit.send)(ColorAction::Preview(next.0, next.1)));
            }
        }));
        root
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn entry_and_conversion() {
        assert_eq!(hex("  #aF2 "), Some(0xaaff22));
        assert_eq!(hex("04cCeE"), Some(0x04ccee));
        for invalid in [
            "", "#", "##abc", "abcdef00", "1234", "00z", "12345+", "0x12ff",
        ] {
            assert_eq!(hex(invalid), None);
        }
        for invalid in ["", "0.5", "101", "-3", "+1", "13%"] {
            assert_eq!(percent(invalid), None);
        }
        for n in 0..=100 {
            assert_eq!(percent(&n.to_string()), Some(n));
        }
        let levels = [0, 1, 3, 70, 127, 170, 241, 254, 255];
        for r in levels {
            for g in levels {
                for b in levels {
                    let choice = ColorChoice {
                        rgb: r << 16 | g << 8 | b,
                        opacity: 64,
                    };
                    assert_eq!(Draft::from_choice(choice).choice(), choice);
                }
            }
        }
        let mut draft = Draft::default();
        draft.select(0x0000ff);
        draft.select(0xffffff);
        draft.saturation = 1.;
        assert_eq!(
            draft.choice(),
            ColorChoice {
                rgb: 255,
                opacity: 0
            }
        );
    }

    #[test]
    fn invalid_input_blocks_return_and_swatch_restores_validity() {
        let mut ui = Ui::new("Color", "dev.eidos.color", 268., 435.);
        let events = Rc::new(RefCell::new(Vec::new()));
        let output = events.clone();
        let initial = ColorChoice {
            rgb: 0x123456,
            opacity: 32,
        };
        ui.color_panel(
            ColorPanel {
                title: "Fill".into(),
                initial,
                opacity: true,
                sampler: true,
                swatches: vec![0xff0000],
                recent: vec![],
            },
            move |action| output.borrow_mut().push(action),
        );
        let tree = ui.inspect();
        let node = |label: &str| tree.iter().find(|n| n.label == label).unwrap().id;
        let mut event = |label: &str, kind: u32, text: &str| unsafe {
            assert_eq!(
                eidos_ui_event(&mut ui, node(label), kind, Bytes::of(text), 0),
                1
            );
        };
        event("Hex color", 1, "##abc");
        event("Hex color", 3, "");
        assert_eq!(*events.borrow(), [ColorAction::Preview(initial, false)]);
        event("#FF0000", 0, "");
        event("Hex color", 3, "");
        let red = ColorChoice {
            rgb: 0xff0000,
            ..initial
        };
        assert_eq!(events.borrow().last(), Some(&ColorAction::Accept(red)));
        event("Restore original color", 0, "");
        event("Pick color from screen", 0, "");
        assert_eq!(
            events.borrow().last(),
            Some(&ColorAction::SampleScreen(initial))
        );
    }
}
