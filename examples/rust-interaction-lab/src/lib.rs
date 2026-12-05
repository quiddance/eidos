use eidos::{signal, style, Color, Drawing, GestureEvent, GestureOptions, PointerPhase, Ui};
use std::collections::BTreeMap;

fn app() -> Ui {
    let mut ui = Ui::new(
        "Eidos Interaction Lab",
        "dev.eidos.interactionlab",
        640.,
        800.,
    );
    let mounted = signal(true);
    let enabled = signal(true);
    let exclusive = signal(true);
    let wheel = signal(false);
    let status = signal("Touch, drag, hover, or scroll the canvas.".to_owned());
    let last_gesture = signal("Last gesture: none".to_owned());
    let contacts = signal(BTreeMap::<u64, (f32, f32)>::new());
    let zoom = signal(1f32);
    let translation = signal((0f32, 0f32));
    let rotation = signal(0f32);
    ui.scroll(style! { grow: 1 }, |ui| {
        ui.column(style! { padding: 16, gap: 10 }, |ui| {
            ui.text(|| "Interaction Lab".into());
            ui.input("Native text input", signal("Selection stays native".into()));
            ui.toggle("Canvas mounted", mounted.clone());
            ui.toggle("Canvas enabled", enabled.clone());
            ui.toggle("Exclusive manipulation on next mount", exclusive.clone());
            ui.toggle("Consume wheel on next mount", wheel.clone());
            ui.text(|| "Turn exclusive off and Apply to let parent scrolling own the canvas. Options apply on remount.".into());
            let mount = mounted.clone();
            ui.button("Apply options and remount", move || {
                mount.set(false);
                mount.set(true);
            });
            let position = translation.clone();
            ui.button("Move right", move || position.update(|v| v.0 += 10.));
            let position = translation.clone();
            ui.button("Move left", move || position.update(|v| v.0 -= 10.));
            let angle = rotation.clone();
            ui.button("Rotate artwork", move || {
                angle.update(|v| *v += std::f32::consts::FRAC_PI_4)
            });
            let scale = zoom.clone();
            ui.button("Zoom in", move || scale.update(|v| *v = (*v + 0.1).min(4.)));
            let scale = zoom.clone();
            ui.button("Zoom out", move || {
                scale.update(|v| *v = (*v - 0.1).max(0.2))
            });
            let points = contacts.clone();
            let scale = zoom.clone();
            let position = translation.clone();
            let angle = rotation.clone();
            ui.button("Reset interaction", move || {
                points.set(BTreeMap::new());
                scale.set(1.);
                position.set((0., 0.));
                angle.set(0.);
            });
            let artwork_position = translation.clone();
            let artwork_scale = zoom.clone();
            let artwork_rotation = rotation.clone();
            ui.text(move || {
                let (x, y) = artwork_position.get();
                format!("Artwork: x={x:.1} y={y:.1} scale={:.2} rotation={:.2}", artwork_scale.get(), artwork_rotation.get())
            });
            let visible = mounted.clone();
            let points = contacts.clone();
            let scale = zoom.clone();
            let output = status.clone();
            let gesture_output = last_gesture.clone();
            ui.show_when(
                move || visible.get(),
                move |ui| {
                    let cleanup_points = points.clone();
                    eidos::on_cleanup(move || cleanup_points.set(BTreeMap::new()));
                    let drawing_position = translation.clone();
                    let drawing_rotation = rotation.clone();
                    let drawing_points = points.clone();
                    let drawing_scale = scale.clone();
                    let event_points = points.clone();
                    let event_status = output.clone();
                    let canvas = ui.canvas(
                        "Contact canvas; use Zoom in and Zoom out for accessible scaling",
                        move || {
                            let mut drawing = Drawing::new(400., 260.);
                            drawing.fill_rect([0., 0., 400., 260.], Color(0x142b42ff));
                            let (x, y) = drawing_position.get();
                            let angle = drawing_rotation.get();
                            let scale = drawing_scale.get();
                            drawing.save().transform([
                                angle.cos() * scale,
                                angle.sin() * scale,
                                -angle.sin() * scale,
                                angle.cos() * scale,
                                200. + x,
                                130. + y,
                            ]);
                            drawing.fill_round_rect([-45., -30., 90., 60.], 8., Color(0xffbb66ff));
                            drawing.text([-28., -8.], 16., Color(0x142b42ff), "Eidos");
                            drawing.restore();
                            let radius = 8.;
                            for (_, (x, y)) in drawing_points.get() {
                                drawing.fill_ellipse(
                                    [x - radius, y - radius, radius * 2., radius * 2.],
                                    Color(0x55ccffff),
                                );
                            }
                            drawing
                        },
                        move |event| {
                            event_points.update(|points| match event.phase {
                                PointerPhase::Down | PointerPhase::Move => {
                                    points.insert(event.pointer_id, (event.x, event.y));
                                }
                                PointerPhase::Up | PointerPhase::Cancel => {
                                    points.remove(&event.pointer_id);
                                }
                                _ => {}
                            });
                            event_status.set(format!(
                                "Pointer: {:?} {:?}; wheel {:.1}, {:.1}; pressure {:?}",
                                event.kind,
                                event.phase,
                                event.scroll_x,
                                event.scroll_y,
                                event.pressure
                            ));
                        },
                    );
                    let active = enabled.clone();
                    canvas.style(move || style! { height: 260, enabled: active.get() });
                    let gesture_status = gesture_output.clone();
                    let gesture_scale = scale.clone();
                    let gesture_position = translation.clone();
                    let gesture_rotation = rotation.clone();
                    let base_scale = signal(1f32);
                    let base_position = signal((0f32, 0f32));
                    let base_rotation = signal(0f32);
                    canvas
                        .gestures(
                            GestureOptions {
                                pan: true,
                                pinch: true,
                                rotation: true,
                                long_press: true,
                                exclusive: exclusive.get(),
                                consume_wheel: wheel.get(),
                            },
                            move |event| {
                                if let GestureEvent::Gesture {
                                    kind,
                                    phase,
                                    x,
                                    y,
                                    scale,
                                    rotation,
                                    ..
                                } = event
                                {
                                    let began = phase == eidos::GesturePhase::Began;
                                    match kind {
                                        eidos::GestureKind::Pan => {
                                            if began {
                                                base_position.set(gesture_position.get());
                                            }
                                            let (bx, by) = base_position.get();
                                            gesture_position.set((bx + x, by + y));
                                        }
                                        eidos::GestureKind::Pinch => {
                                            if began {
                                                base_scale.set(gesture_scale.get());
                                            }
                                            gesture_scale
                                                .set((base_scale.get() * scale).clamp(0.2, 4.));
                                        }
                                        eidos::GestureKind::Rotation => {
                                            if began {
                                                base_rotation.set(gesture_rotation.get());
                                            }
                                            gesture_rotation.set(base_rotation.get() + rotation);
                                        }
                                        eidos::GestureKind::LongPress => {}
                                    }
                                }
                                gesture_status.set(format!("Last gesture: {event:?}"));
                            },
                        )
                        .expect("canvas gestures");
                },
            );
            ui.text(move || format!("Active contacts: {}", contacts.get().len()));
            ui.text(move || status.get());
            ui.text(move || last_gesture.get());
        });
    });
    ui
}
eidos::app!(app);
