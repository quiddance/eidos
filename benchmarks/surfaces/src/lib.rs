//! Native benchmark fixtures. Mount one surface at a time on the UI thread.
use eidos::{
    batch, create_app, on_cleanup, signal, style, ui, Color, Drawing, GridTrack, Lifecycle,
    PointerPhase, Signal, Style, Ui,
};
use std::{cell::RefCell, rc::Rc, time::Instant};

type Tick = Box<dyn FnMut(u32) -> u64>;
thread_local! {
    static CURRENT: RefCell<Option<(Rc<()>,Tick)>> = const { RefCell::new(None) };
}
fn clear(owner: &Rc<()>) {
    CURRENT.with_borrow_mut(|s| {
        if s.as_ref().is_some_and(|(key, _)| Rc::ptr_eq(owner, key)) {
            *s = None;
        }
    });
}

#[no_mangle]
pub extern "C" fn perf_tick(frame: u32) -> u64 {
    CURRENT.with_borrow_mut(|s| s.as_mut().map_or(0, |(_, tick)| batch(|| tick(frame))))
}

#[no_mangle]
pub extern "C" fn perf_create(kind: u32) -> *mut Ui {
    if kind > 7 {
        return std::ptr::null_mut();
    }
    create_app(|| fixture(kind))
}
/// Drive the canvas through the common pointer ABI, outside device input routing.
///
/// # Safety
/// The caller owns the live kind-6 app and is on its UI thread.
#[no_mangle]
pub unsafe extern "C" fn perf_drag(app: *mut Ui, phase: u32, frame: u32) -> i32 {
    let t = frame as f32 * 0.055;
    eidos::eidos_ui_pointer(
        app,
        1,
        phase,
        1,
        160. + 135. * t.sin(),
        120. + 99. * (t * 1.7).sin(),
        u32::from(phase != 2),
        0,
    )
}
fn app() -> Ui {
    fixture(0)
}
eidos::app!(app);

fn fixture(kind: u32) -> Ui {
    let mut ui = Ui::new("Eidos Surface Bench", "dev.eidos.surfacebench", 800., 600.);
    let tick: Tick = match kind {
        0 | 7 => labels(&mut ui, kind == 7),
        1 => fade(&mut ui),
        2 => {
            ui.scroll(style! {grow:1}, |ui| {
                for i in 0..60 {
                    ui.text(move || paragraph(i, 0));
                }
            });
            Box::new(|_| 0)
        }
        3 => {
            let order = signal((0..100u32).collect::<Vec<_>>());
            let source = order.clone();
            ui.scroll(style! {grow:1}, |ui| {
                ui.for_each_keyed(
                    move || source.get(),
                    |id| *id,
                    |ui, id| {
                        ui! {ui,text(move || format!("Row {:03}",id.get()));}
                    },
                );
            });
            Box::new(move |_| {
                order.update(|ids| ids.rotate_left(1));
                0
            })
        }
        4 => springs(&mut ui),
        5 => {
            let mounted = signal(false);
            let visible = mounted.clone();
            ui.show_when(
                move || visible.get(),
                |ui| {
                    ui.grid(grid(10, 10), |ui| {
                        for i in 0..100 {
                            ui.text(move || format!("Item {i}"));
                        }
                    });
                },
            );
            Box::new(move |_| {
                mounted.update(|v| *v = !*v);
                0
            })
        }
        6 => {
            let position = signal((160f32, 120f32));
            let point = position.clone();
            let canvas = ui.canvas(
                "Drag the square",
                move || {
                    let (x, y) = point.get();
                    let mut d = Drawing::new(320., 240.);
                    d.fill_rect([0., 0., 320., 240.], Color(0x142b42ff));
                    d.fill_rect([x - 12., y - 12., 24., 24.], Color(0xffbb66ff));
                    d
                },
                move |event| {
                    if matches!(
                        event.phase,
                        PointerPhase::Down | PointerPhase::Move | PointerPhase::Up
                    ) {
                        position.set((event.x.clamp(12., 308.), event.y.clamp(12., 228.)));
                    }
                },
            );
            canvas.style(|| style! {width:320,height:240});
            Box::new(|_| 0)
        }
        _ => unreachable!(),
    };
    let owner = Rc::new(());
    CURRENT.with_borrow_mut(|s| *s = Some((owner.clone(), tick)));
    let closing = owner.clone();
    ui.on_lifecycle(move |event| {
        if matches!(event, Lifecycle::Closing) {
            clear(&closing)
        }
    });
    on_cleanup(move || clear(&owner));
    ui
}

fn grid(cols: usize, rows: usize) -> Style {
    style! {width:800,height:600,grid_columns:vec![GridTrack::fraction(1.);cols],grid_rows:vec![GridTrack::fraction(1.);rows]}
}
fn paragraph(i: usize, version: u32) -> String {
    format!("Report {i:03} / revision {version:06}. The latest measurements cover layout, input handling and changes to visible rows. Each label wraps across multiple lines as the window narrows. The next sample tracks changes across all visible items.\nDetails for this entry include the sample period, the current value and the previous reading.")
}
fn labels(ui: &mut Ui, heavy: bool) -> Tick {
    let (count, changes) = if heavy { (100, 20) } else { (1000, 10) };
    let versions: Vec<_> = (0..count).map(|_| signal(0u32)).collect();
    let build = |ui: &mut Ui| {
        for (i, v) in versions.iter().cloned().enumerate() {
            if heavy {
                ui.text(move || paragraph(i, v.get()));
            } else {
                ui.text(move || format!("{:03}", (i + v.get() as usize) % 1000))
                    .style(|| style! {font_size:10});
            }
        }
    };
    if heavy {
        ui.scroll(style! {grow:1}, build);
    } else {
        ui.grid(grid(25, 40), build);
    }
    Box::new(move |frame| {
        let start = frame as usize * changes % count;
        for v in &versions[start..start + changes] {
            v.update(|n| *n += 1);
        }
        0
    })
}
fn fade(ui: &mut Ui) -> Tick {
    let values: Vec<_> = (0..500).map(|_| signal(1f32)).collect();
    ui.grid(grid(25, 20), |ui| {
        for (i, v) in values.iter().cloned().enumerate() {
            ui.text(move || format!("{i:03}"))
                .style(move || style! {opacity:v.get(),font_size:12});
        }
    });
    let mut outputs = [0f32; 500];
    Box::new(move |frame| {
        let started = Instant::now();
        for (i, output) in outputs.iter_mut().enumerate() {
            let t = ((frame as usize + i) % 240) as f32 / 120.;
            *output = 0.2 + 0.75 * (1. - (t - 1.).abs());
        }
        let ns = started.elapsed().as_nanos() as u64;
        for (v, value) in values.iter().zip(outputs) {
            v.set(value);
        }
        ns
    })
}
fn chain(ui: &mut Ui, values: &[Signal<f32>], level: usize) {
    let offset = values[0].clone();
    let node = ui.column(Style::default(), |ui| {
        if values.len() > 1 {
            chain(ui, &values[1..], level + 1)
        }
    });
    node.style(move ||style!{width:130,height:46-level*6,top:3,left:offset.get(),background:0x195789ffu32+((level as u32)*0x14200800)});
}
fn springs(ui: &mut Ui) -> Tick {
    let values: Vec<_> = (0..50).map(|_| signal(0f32)).collect();
    for row in values.as_chunks::<5>().0 {
        ui.column(style! {height:60}, |ui| chain(ui, row, 0));
    }
    let mut x = [0f32; 50];
    let mut velocity = [0f32; 50];
    Box::new(move |frame| {
        let started = Instant::now();
        const DT: f32 = 1. / 120.;
        for i in 0..50 {
            let goal = if i % 5 == 0 {
                55. + 40. * ((frame as f32 * DT) * 4. + (i / 5) as f32 * 0.4).sin()
            } else {
                x[i - 1]
            };
            velocity[i] += (200. * (goal - x[i]) - 20. * velocity[i]) * DT;
            x[i] += velocity[i] * DT;
        }
        let ns = started.elapsed().as_nanos() as u64;
        for (v, value) in values.iter().zip(x) {
            v.set(value);
        }
        ns
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    use eidos::*;
    unsafe extern "C" fn measure(_: *mut std::ffi::c_void, _: u32, width: f32, _: f32) -> UiSize {
        UiSize {
            width: 24.,
            height: if width > 0. && width < 750. { 14. } else { 12. },
        }
    }
    unsafe fn changes(app: *mut Ui) -> [usize; 8] {
        let mut out = Commands::default();
        assert_eq!(eidos_ui_updates(app, &mut out), 1);
        let mut counts = [0; 8];
        for i in 0..out.len {
            let c = &*out.data.add(i);
            if c.op < 8 {
                counts[c.op as usize] += 1;
            }
        }
        counts
    }
    unsafe fn frames(app: *mut Ui, width: f32) -> Vec<Frame> {
        let mut out = Frames::default();
        assert_eq!(
            eidos_ui_layout(
                app,
                width,
                600.,
                Some(measure),
                std::ptr::null_mut(),
                &mut out
            ),
            1
        );
        (0..out.len).map(|i| *out.data.add(i)).collect()
    }
    #[test]
    fn cases() {
        unsafe {
            for kind in 0..8 {
                let app = perf_create(kind);
                assert!(!app.is_null());
                let mut nodes = (*app).inspect();
                let label_count = nodes.iter().filter(|n| n.kind == 2).count();
                assert_eq!(
                    label_count,
                    [1000, 500, 60, 100, 0, 0, 0, 100][kind as usize]
                );
                let initial = changes(app);
                let layout = frames(app, 800.);
                assert_eq!(layout.len(), nodes.len());
                assert_eq!(initial[0], nodes.len());
                if kind == 0 || kind == 1 {
                    let h = if kind == 0 { 15. } else { 30. };
                    for (i, node) in nodes.iter().filter(|n| n.kind == 2).enumerate() {
                        let r = layout.iter().find(|r| r.id == node.id).unwrap();
                        assert_eq!(
                            (r.width, r.height, r.x, r.y),
                            (32., h, (i % 25) as f32 * 32., (i / 25) as f32 * h)
                        );
                    }
                }
                if kind == 6 {
                    let c = layout.iter().find(|r| r.id == 1).unwrap();
                    assert_eq!((c.x, c.y, c.width, c.height), (0., 0., 320., 240.));
                }
                let mut movement = 0;
                for f in 0..12 {
                    if kind == 6 {
                        let phase = if f == 0 {
                            0
                        } else if f == 11 {
                            2
                        } else {
                            1
                        };
                        assert_eq!(
                            eidos_ui_pointer(
                                app,
                                1,
                                phase,
                                1,
                                50. + f as f32,
                                90.,
                                u32::from(phase != 2),
                                0
                            ),
                            1
                        );
                    }
                    let ns = perf_tick(f);
                    if !matches!(kind, 1 | 4) {
                        assert_eq!(ns, 0);
                    }
                    let c = changes(app);
                    let changed = frames(app, if kind == 2 { 640. + f as f32 } else { 800. });
                    if f == 0 {
                        println!("kind={kind} initial_nodes={} labels={label_count} first_ops={c:?} changed_frames={}",nodes.len(),changed.len());
                    }
                    match kind {
                        0 => assert_eq!(c[2], 10),
                        1 => assert_eq!(c[5], 500),
                        2 => assert!(changed.len() >= 60),
                        3 => assert_eq!((c[4], c[0], c[1]), (100, 0, 0)),
                        4 => movement += changed.len(),
                        5 => {
                            nodes = (*app).inspect();
                            assert_eq!(
                                nodes.iter().filter(|n| n.kind == 2).count(),
                                if f % 2 == 0 { 100 } else { 0 }
                            );
                        }
                        6 => assert_eq!(c[7], 1),
                        7 => assert_eq!(c[2], 20),
                        _ => unreachable!(),
                    }
                }
                if kind == 4 {
                    assert!(movement > 100);
                }
                assert_eq!(eidos_ui_lifecycle(app, 5), 1);
                assert!(CURRENT.with_borrow(|v| v.is_none()));
                eidos_ui_destroy(app);
            }
        }
    }
}
