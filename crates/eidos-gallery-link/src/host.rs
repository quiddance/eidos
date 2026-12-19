//! The catalog and Taffy stay on the development machine. The device measures
//! its native controls in batches and returns their intrinsic sizes next turn.
use crate::wire::{self, Event, Input, Update};
use eidos::*;
use std::collections::{BTreeMap, BTreeSet};
use std::ffi::c_void;

type Constraint = (u32, u32);

#[derive(Default)]
struct Metrics {
    // None denotes a request in flight. Keep constraints bit-exact, including
    // Taffy's -1 sentinel for unconstrained measurement.
    sizes: BTreeMap<Constraint, Option<UiSize>>,
    font: Option<(u32, u32, u32, u8, u32, Vec<u8>)>,
}

#[derive(Default)]
pub struct Host {
    generation: Option<u64>,
    viewport: Option<(f32, f32)>,
    metrics: BTreeMap<u32, Metrics>,
    requests: Vec<(u32, f32, f32)>,
}

fn bytes(value: &[u8]) -> Bytes {
    Bytes {
        data: value.as_ptr(),
        len: value.len(),
    }
}

unsafe extern "C" fn measure(context: *mut c_void, id: u32, w: f32, h: f32) -> UiSize {
    let host = unsafe { &mut *context.cast::<Host>() };
    let sizes = &mut host.metrics.entry(id).or_default().sizes;
    let key = (w.to_bits(), h.to_bits());
    if let Some(Some(size)) = sizes.get(&key) {
        return *size;
    }
    if !sizes.contains_key(&key) {
        // Bound the history of widths seen during repeated resizes.
        if sizes.len() >= 128 {
            sizes.retain(|_, size| size.is_none());
        }
        sizes.insert(key, None);
        host.requests.push((id, w, h));
    }
    sizes.values().flatten().next().copied().unwrap_or(UiSize {
        width: if w < 0. { 80. } else { w.min(80.) },
        height: if h < 0. { 24. } else { h.min(24.) },
    })
}

impl Host {
    fn accept_sizes(&mut self, answers: Vec<(u32, f32, f32, f32, f32)>) -> BTreeSet<u32> {
        let mut changed = BTreeSet::new();
        for (id, w, h, width, height) in answers {
            let Some(node) = self.metrics.get_mut(&id) else {
                continue;
            };
            let key = (w.to_bits(), h.to_bits());
            let Some(slot) = node.sizes.get_mut(&key) else {
                continue;
            };
            if slot.is_none()
                && width.is_finite()
                && height.is_finite()
                && width >= 0.
                && height >= 0.
            {
                *slot = Some(UiSize { width, height });
                changed.insert(id);
            }
        }
        changed
    }

    unsafe fn drain(&mut self, app: *mut Ui, out: &mut Update) -> Result<bool, String> {
        let mut commands = Commands::default();
        if unsafe { eidos_ui_updates(app, &mut commands) } != 1 {
            return Err("Could not drain Gallery UI updates".into());
        }
        if commands.len == 0 {
            return Ok(false);
        }
        let batch = unsafe { std::slice::from_raw_parts(commands.data, commands.len) };
        for c in batch {
            if !wire::supported(c) {
                return Err(format!(
                    "Unsupported device preview command {} (kind {})",
                    c.op, c.kind
                ));
            }
            match c.op {
                1 => {
                    self.metrics.remove(&c.id);
                }
                2 | 3 | 8 => {
                    if let Some(node) = self.metrics.get_mut(&c.id) {
                        node.sizes.clear();
                    }
                }
                5 => {
                    let a = &c.appearance;
                    let node = self.metrics.entry(c.id).or_default();
                    let family = if a.font_family.len == 0 {
                        vec![]
                    } else {
                        unsafe { std::slice::from_raw_parts(a.font_family.data, a.font_family.len) }
                            .to_vec()
                    };
                    let font = (
                        a.mask & (8 | 16 | 1024 | 2048 | 4096 | 16384 | (0b1111 << 15)),
                        a.font_size.to_bits(),
                        a.font_weight,
                        a.font_italic,
                        a.border_width.to_bits(),
                        family,
                    );
                    if node.font.as_ref() != Some(&font) {
                        node.sizes.clear();
                        node.font = Some(font);
                    }
                }
                _ => {}
            }
            out.ops.push(unsafe { wire::capture(c) });
        }
        Ok(true)
    }

    /// Drive one batch of input, asynchronous callbacks and resulting layout.
    ///
    /// # Safety
    /// `app` must be live, exclusively available on its owning thread and
    /// paired with this Host for the lifetime of the loaded catalog.
    pub unsafe fn step(&mut self, app: *mut Ui, input: Input) -> Result<Update, String> {
        let generation = *self.generation.get_or_insert(input.generation);
        let mut out = Update {
            generation,
            ..Default::default()
        };
        if generation != input.generation {
            return Ok(out);
        }
        if unsafe { eidos_ui_dispatch(app) } != 1 {
            return Err("Could not dispatch Gallery callbacks".into());
        }
        for event in input.events {
            // An edit can arrive after another event removed or disabled its
            // control. Let the runtime validate these events and skip rejects.
            unsafe {
                match event {
                    Event::Viewport(w, h) => {
                        if w.is_finite() && h.is_finite() && w > 0. && h > 0. {
                            self.viewport = Some((w, h));
                        }
                    }
                    Event::Measured(sizes) => {
                        for id in self.accept_sizes(sizes) {
                            eidos_ui_invalidate_node(app, id);
                        }
                    }
                    Event::Invalidate => {
                        self.metrics.clear();
                        eidos_ui_invalidate_measurements(app);
                    }
                    Event::InvalidateNode(id) => {
                        self.metrics.remove(&id);
                        eidos_ui_invalidate_node(app, id);
                    }
                    Event::Action(id, kind, text, checked) => {
                        eidos_ui_event(app, id, kind, bytes(&text), checked);
                    }
                    Event::Extension(id, data) => {
                        eidos_ui_extension_event(app, id, bytes(&data));
                    }
                    Event::Environment(data) => {
                        eidos_ui_environment(app, bytes(&data));
                    }
                    Event::Shortcut(data) => {
                        eidos_ui_shortcut(app, bytes(&data));
                    }
                    Event::Menu(data) => {
                        eidos_ui_menu(app, bytes(&data));
                    }
                    Event::Focus(data) => {
                        eidos_ui_focus(app, bytes(&data));
                    }
                    Event::Scroll(id, offset, w, h) => {
                        eidos_ui_scroll(app, id, offset, w, h);
                    }
                    Event::Pointer(data) => {
                        eidos_ui_pointer_v2(app, bytes(&data));
                    }
                    Event::Gesture(data) => {
                        eidos_ui_gesture(app, bytes(&data));
                    }
                    Event::Lifecycle(event) => {
                        eidos_ui_lifecycle(app, event);
                    }
                }
            }
        }
        // A viewport change can mount more widgets before layout. Virtual
        // lists can likewise enqueue a second batch after measurement.
        let mut frames = BTreeMap::new();
        for pass in 0..64 {
            let updated = unsafe { self.drain(app, &mut out)? };
            let Some((w, h)) = self.viewport else { break };
            // Dispatch can change only geometry without sending commands.
            // Layout checks the root dirty bit before running Taffy.
            if pass != 0 && !updated {
                break;
            }
            let mut batch = Frames::default();
            if unsafe {
                eidos_ui_layout(
                    app,
                    w,
                    h,
                    Some(measure),
                    (self as *mut Self).cast(),
                    &mut batch,
                )
            } != 1
            {
                return Err("Gallery layout failed".into());
            }
            if batch.len != 0 {
                for f in unsafe { std::slice::from_raw_parts(batch.data, batch.len) } {
                    frames.insert(f.id, (f.id, f.x, f.y, f.width, f.height));
                }
            }
        }
        for op in &out.ops {
            if op.op == 1 {
                frames.remove(&op.id);
            }
        }
        out.frames = frames.into_values().collect();
        out.measures = std::mem::take(&mut self.requests);
        out.measures.retain(|(id, w, h)| {
            self.metrics
                .get(id)
                .is_some_and(|m| m.sizes.contains_key(&(w.to_bits(), h.to_bits())))
        });
        Ok(out)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn palette_shortcut_and_arrow_events_respect_catalog_reloads() {
        let mut ui = Ui::new("Test", "org.test.palette", 320., 640.);
        let open = signal(false);
        let command = signal(String::new());
        let result = command.clone();
        ui.command_palette(
            CommandPalette::new("Search").shortcut('k'),
            open.clone(),
            || {
                vec![
                    PaletteCommand::new("a", "First"),
                    PaletteCommand::new("b", "Second"),
                ]
            },
            move |key| result.set(key),
        );
        let mut host = Host::default();
        let mut step = |generation, events| unsafe {
            host.step(&mut ui, Input { generation, events }).unwrap()
        };
        let initial = step(3, vec![]);
        let registration = initial.ops.iter().find(|c| c.op == 15).unwrap();
        let mut payload = 1u32.to_le_bytes().to_vec();
        payload.extend(registration.id.to_le_bytes());
        payload.extend(&registration.text[..8]);
        step(2, vec![Event::Shortcut(payload.clone())]);
        assert!(!open.get());
        let update = step(3, vec![Event::Shortcut(payload.clone())]);
        let search = update
            .ops
            .iter()
            .find(|c| c.op == 40 && c.kind == 17)
            .unwrap()
            .id;
        assert!(update.ops.iter().any(|c| c.op == 41 && c.label == b"First"));
        step(
            3,
            vec![
                Event::Action(search, 7, vec![], 2),
                Event::Action(search, 3, vec![], 0),
            ],
        );
        assert_eq!(command.get(), "b");
        assert!(!open.get());
        step(3, vec![Event::Shortcut(payload)]);
        assert!(!open.get());
    }

    #[test]
    fn menu_activation_is_scoped_to_the_current_catalog_and_presentation() {
        let mut ui = Ui::new("Test", "org.test.popup", 320., 640.);
        let key = signal(0);
        let out = key.clone();
        ui.dropdown(
            "Sort",
            || {
                vec![MenuItem::Action {
                    key: 42,
                    label: "Size".into(),
                    enabled: true,
                    checked: None,
                }]
            },
            move |id| out.set(id),
        );
        let mut host = Host::default();
        let mut step = |generation, events| unsafe {
            host.step(&mut ui, Input { generation, events }).unwrap()
        };
        let initial = step(2, vec![]);
        let button = initial
            .ops
            .iter()
            .find(|c| c.op == 0 && c.kind == 3)
            .unwrap()
            .id;
        let update = step(2, vec![Event::Action(button, 0, vec![], 0)]);
        let show = update.ops.iter().find(|c| c.op == 18).unwrap();
        assert_eq!(show.parent, button as i32);
        let mut event = 1u32.to_le_bytes().to_vec();
        event.extend(show.id.to_le_bytes());
        event.extend(&show.text);
        event.extend(1u32.to_le_bytes());
        event.extend(1u32.to_le_bytes());
        let select = Event::Menu(event);
        step(1, vec![select.clone()]);
        assert_eq!(key.get(), 0);
        step(2, vec![select.clone()]);
        assert_eq!(key.get(), 42);
        key.set(0);
        step(2, vec![select]);
        assert_eq!(key.get(), 0);
    }

    #[test]
    fn measured_frames_settle_and_clicks_update_the_live_widget() {
        let mut ui = Ui::new("Test", "org.test.gallery", 320., 640.);
        let count = signal(0);
        let display = count.clone();
        ui.text(move || format!("Count {}", display.get()));
        ui.button("Add", move || count.update(|n| *n += 1));
        let mut host = Host::default();
        let mut step = |generation, events| unsafe {
            host.step(&mut ui, Input { generation, events }).unwrap()
        };
        let first = step(1, vec![]);
        let button = first.ops.iter().find(|c| c.text == b"Add").unwrap().id;
        let first_layout = step(1, vec![Event::Viewport(390., 844.)]);
        assert!(!first_layout.frames.is_empty());
        assert!(!first_layout.measures.is_empty());
        let mut next = first_layout;
        for _ in 0..8 {
            if next.measures.is_empty() {
                break;
            }
            let answers = next
                .measures
                .into_iter()
                .map(|(id, w, h)| (id, w, h, 120., 42.))
                .collect();
            next = step(1, vec![Event::Measured(answers)]);
        }
        assert!(next.measures.is_empty());
        let idle = step(1, vec![]);
        assert!(idle.ops.is_empty() && idle.frames.is_empty() && idle.measures.is_empty());
        let click = Event::Action(button, 0, vec![], 0);
        assert!(step(0, vec![click.clone()]).ops.is_empty());
        let update = step(1, vec![Event::Action(u32::MAX, 0, vec![], 0), click]);
        let label = update.ops.iter().find(|c| c.text == b"Count 1").unwrap().id;
        assert!(!update.measures.is_empty());
        assert!(update.measures.iter().all(|m| m.0 == label));
    }
}
