use eidos::{signal, style, ui, Align, Choice, ChoiceState, Progress, SliderState, Ui};

fn app() -> Ui {
    let mut app = Ui::new("Eidos Controls Lab", "dev.eidos.controlslab", 560., 720.);
    let slider = signal(SliderState {
        min: -1.,
        max: 1.,
        value: 0.,
        step: Some(0.25),
    });
    let choice = signal(ChoiceState {
        items: vec![
            Choice {
                key: "quiet".into(),
                label: "Quiet".into(),
            },
            Choice {
                key: "balanced".into(),
                label: "Balanced".into(),
            },
            Choice {
                key: "fast".into(),
                label: "Fast".into(),
            },
        ],
        selected: Some("balanced".into()),
    });
    let enabled = signal(true);
    let mounted = signal(true);
    let busy = signal(false);
    let fraction = signal(0.25f64);
    app.scroll(style! { grow: 1 }, |ui| {
        ui.column(style! { padding: 20, gap: 12 }, |ui| {
            ui.text(|| "Controls Lab".into())
                .style(|| style! { font_size: 24 });
            ui.text(|| {
                "Use the native controls, then change their values and options from Rust.".into()
            });
            ui.toggle("Enable controls", enabled.clone());
            ui.toggle("Mount controls", mounted.clone());
            let visible = mounted.clone();
            let range = slider.clone();
            let selected = choice.clone();
            ui.show_when(
                move || visible.get(),
                move |ui| {
                    let controls = ui.column(style! { gap: 12 }, |ui| {
                        ui! { ui,
                            slider("Adjustment", range.clone());
                            choice("Mode", selected.clone());
                        }
                    });
                    let active = enabled.clone();
                    controls.style(move || style! { gap: 12, enabled: active.get() });
                },
            );
            let read = slider.clone();
            ui.text(move || {
                format!(
                    "Adjustment: {:.3} ({:.1} to {:.1})",
                    read.get().value,
                    read.get().min,
                    read.get().max
                )
            });
            let read = choice.clone();
            ui.text(move || {
                format!(
                    "Selected key: {}",
                    read.get().selected.as_deref().unwrap_or("none")
                )
            });
            let range = slider.clone();
            ui.button("Set adjustment to maximum", move || {
                range.update(|s| s.value = s.max)
            });
            let range = slider.clone();
            ui.button("Change range and step", move || {
                range.set(SliderState {
                    min: -2.5,
                    max: 2.5,
                    value: 0.,
                    step: Some(0.5),
                });
            });
            let range = slider.clone();
            ui.button("Use continuous slider", move || {
                range.update(|s| s.step = None)
            });
            let selected = choice.clone();
            ui.button("Reverse choices", move || {
                selected.update(|s| s.items.reverse())
            });
            let selected = choice.clone();
            ui.button("Add choice", move || {
                selected.update(|s| {
                    let mut number = s.items.len();
                    while s
                        .items
                        .iter()
                        .any(|item| item.key == format!("extra-{number}"))
                    {
                        number += 1;
                    }
                    s.items.push(Choice {
                        label: format!("Extra {number}"),
                        key: format!("extra-{number}"),
                    });
                })
            });
            ui.button("Remove selected choice", move || {
                choice.update(|s| {
                    let key = s.selected.take();
                    s.items.retain(|item| Some(&item.key) != key.as_ref());
                })
            });
            ui.toggle("Indeterminate progress", busy.clone());
            let read_busy = busy.clone();
            let read_fraction = fraction.clone();
            ui.progress("Operation progress", move || {
                if read_busy.get() {
                    Progress::Indeterminate
                } else {
                    Progress::Fraction(read_fraction.get())
                }
            });
            let read = fraction.clone();
            ui.text(move || format!("Progress: {:.0}%", read.get() * 100.));
            ui.button("Advance progress", move || {
                fraction.update(|value| *value = (*value + 0.25) % 1.25)
            });
            let clear = signal(true);
            ui.row(style! { gap: 8, align: Align::Center }, |ui| {
                ui.text(|| "Clear after submit".into())
                    .style(|| style! { grow: 1, shrink: 1 });
                ui.switch("Clear after submit", clear.clone());
            });
            let code = signal(String::new());
            let submitted = signal(0_u32);
            let count = submitted.clone();
            ui.secure_input("Sample code", code.clone())
                .on_submit(move || {
                    count.update(|n| *n += 1);
                    if clear.get() {
                        code.set(String::new());
                    }
                });
            ui.text(move || format!("Submissions: {}", submitted.get()));
            ui.row(style! { align: Align::Center }, |ui| {
                ui.text(|| "Grouped code".into())
                    .style(|| style! { font_size: 15 });
            });
            let sample = signal("00428761".to_string());
            ui.otp_display("Sample to enter", sample.clone(), &[4, 4])
                .style(|| style! { max_width: 360, height: 52, shrink: 1 });
            ui.button("Change sample", move || {
                sample.update(|s| {
                    *s = if s == "00428761" {
                        "65017382"
                    } else {
                        "00428761"
                    }
                    .into()
                });
            });
            let digits = signal(String::new());
            let field = ui.otp_input("Eight-digit code", digits.clone(), &[4, 4]);
            field.style(|| style! { max_width: 360, height: 52, shrink: 1 });
            let result = signal(String::new());
            let status = result.clone();
            field.on_submit(move || {
                if digits.with(String::len) == 8 {
                    digits.set(String::new());
                    status.set("Code submitted".into());
                } else {
                    status.set("Enter all eight digits".into());
                }
            });
            ui.text(move || result.get());
            ui.button("Focus code", move || field.request_focus());
        });
    });
    app
}
eidos::app!(app);
