use eidos::{signal, style, NativeExtension, Ui};

pub struct RangeControl;
#[derive(Clone, Copy)]
pub struct Range {
    pub min: f64,
    pub max: f64,
    pub value: f64,
}
impl NativeExtension for RangeControl {
    const NAME: &'static str = "dev.eidos.example.range";
    const VERSION: u32 = 1;
    type Properties = Range;
    type Event = f64;
    fn encode(p: &Range) -> Vec<u8> {
        assert!(p.min.is_finite() && p.max.is_finite() && p.value.is_finite());
        assert!(p.min < p.max && (p.min..=p.max).contains(&p.value));
        [p.min, p.max, p.value]
            .into_iter()
            .flat_map(f64::to_le_bytes)
            .collect()
    }
    fn decode_event(bytes: &[u8]) -> Result<f64, String> {
        let bytes: [u8; 8] = bytes
            .try_into()
            .map_err(|_| "range event needs eight bytes")?;
        let value = f64::from_le_bytes(bytes);
        if !value.is_finite() {
            return Err("range event must be finite".into());
        }
        Ok(value)
    }
}
fn app() -> Ui {
    let mut ui = Ui::new("Eidos Native Studio", "dev.eidos.nativestudio", 520., 560.);
    let value = signal(25.0);
    let mounted = signal(true);
    let enabled = signal(true);
    let events = signal(0u64);
    let lifecycle = signal("Waiting for lifecycle".to_string());
    let observed = lifecycle.clone();
    ui.on_lifecycle(move |event| observed.set(format!("Lifecycle: {event:?}")));
    ui.scroll(style! {grow:1}, |ui| {
        ui.column(style! {padding:20,gap:12}, |ui| {
            ui.text(|| "Native extension studio".into())
                .style(|| style! {font_size:24});
            ui.text(|| {
                "A registered platform slider exchanges typed binary properties and events.".into()
            });
            ui.toggle("Mount native range", mounted.clone());
            ui.toggle("Enable native range", enabled.clone());
            let read = value.clone();
            ui.text(move || format!("Value: {:.1}", read.get()));
            let read = events.clone();
            ui.text(move || format!("Native events: {}", read.get()));
            let (read, write, count, active) = (
                value.clone(),
                value.clone(),
                events.clone(),
                enabled.clone(),
            );
            ui.show_when(
                move || mounted.get(),
                move |ui| {
                    let read = read.clone();
                    let write = write.clone();
                    let count = count.clone();
                    ui.native::<RangeControl>(
                        "Native range value",
                        move || Range {
                            min: 0.,
                            max: 100.,
                            value: read.get(),
                        },
                        move |next| {
                            if (0.0..=100.0).contains(&next) {
                                write.set(next);
                                count.update(|n| *n += 1);
                            }
                        },
                    )
                    .style({
                        let active = active.clone();
                        move || style! {height:44,enabled:active.get()}
                    });
                },
            );
            ui.button("Set value to 75", move || value.set(75.));
            ui.text(move || lifecycle.get());
        });
    });
    ui
}
eidos::app!(app);
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn binary_contract_is_explicit_and_rejects_bad_events() {
        let encoded = RangeControl::encode(&Range {
            min: 0.,
            max: 100.,
            value: 25.,
        });
        assert_eq!(encoded.len(), 24);
        assert_eq!(RangeControl::decode_event(&encoded[16..]).unwrap(), 25.);
        assert!(RangeControl::decode_event(&[0; 7]).is_err());
        assert!(RangeControl::decode_event(&f64::NAN.to_le_bytes()).is_err());
    }
}
