use eidos::{signal, style, Color, Drawing, PointerPhase, Ui};

const REVENUE: [f32; 12] = [
    150., 230., 180., 310., 270., 390., 330., 420., 360., 450., 410., 470.,
];

pub fn scene(groups: usize, phase: f32) -> Drawing {
    let mut drawing = Drawing::new(800., 600.);
    drawing.fill_rect([0., 0., 800., 600.], Color(0xffffffff));
    drawing.save().clip_rect([0., 0., 800., 600.]);
    drawing.transform([1., 0., 0., 1., phase % 2., 0.]);
    for i in 0..groups {
        let x = (i % 20) as f32 * 40.;
        let y = ((i / 20) % 15) as f32 * 40.;
        drawing.fill_rect([x, y, 30., 20.], Color(0x2659b3a6));
        drawing.fill_ellipse([x + 10., y + 9., 20., 12.], Color(0xcc331ab3));
        drawing.begin_path().move_to(x, y + 30.);
        drawing.cubic_to([x + 10., y, x + 20., y + 40., x + 30., y + 10.]);
        drawing.stroke_path(Color(0x1a9933ff), 2.);
        drawing.text([x, y + 22.], 14., Color(0x000000ff), "Row");
    }
    drawing.restore();
    drawing
}
fn app() -> Ui {
    let groups = signal(100usize);
    let requested = signal("100".to_string());
    let phase = signal(0f32);
    let chart = signal(true);
    let selected = signal(3usize);
    let status = signal("Drag the chart, or use Previous / Next data point.".to_string());
    let mut app = Ui::new(
        "Eidos Drawing Studio",
        "dev.eidos.drawingstudio",
        900.,
        800.,
    );
    app.column(style! { padding: 12, gap: 8, grow: 1, shrink: 1 }, |ui| {
        ui.text(|| "Retained drawing studio".into())
            .style(|| style! { font_size: 24 });
        ui.text(|| {
            "Native paint · paths · text · transforms · clipping · accessible controls".into()
        });
        ui.toggle("Interactive chart", chart.clone());
        ui.input("Drawing groups: 100, 1000 or 10000", requested.clone());
        let (request, apply_groups, apply_status) =
            (requested.clone(), groups.clone(), status.clone());
        ui.button("Apply drawing load", move || {
            match request.get().parse::<usize>() {
                Ok(count @ (100 | 1000 | 10000)) => {
                    apply_groups.set(count);
                    apply_status.set(format!("{count} retained drawing groups"));
                }
                _ => apply_status.set("Choose 100, 1000 or 10000 groups.".into()),
            }
        });
        let (g, p, mode, point) = (
            groups.clone(),
            phase.clone(),
            chart.clone(),
            selected.clone(),
        );
        let (pointer_point, pointer_status) = (selected.clone(), status.clone());
        ui.canvas(
            "Interactive revenue chart; use Previous and Next data point for keyboard access",
            move || {
                if !mode.get() {
                    return scene(g.get(), p.get());
                }
                let mut drawing = Drawing::new(800., 600.);
                drawing.fill_round_rect([0., 0., 800., 600.], 18., Color(0x152238ff));
                drawing.text([32., 24.], 26., Color(0xffffffff), "Monthly revenue");
                drawing.save().clip_rect([32., 88., 736., 440.]);
                let values = REVENUE;
                for (index, value) in values.iter().enumerate() {
                    let x = 42. + index as f32 * 60.;
                    let color = if index == point.get() {
                        Color(0xffbf69ff)
                    } else {
                        Color(0x52c7dfff)
                    };
                    let height = value * 0.85;
                    drawing.fill_round_rect([x, 520. - height, 38., height], 6., color);
                }
                drawing.restore();
                for index in 0..12 {
                    drawing.text(
                        [42. + index as f32 * 60., 530.],
                        14.,
                        Color(0xffffffff),
                        format!("{}", index + 1),
                    );
                }
                drawing.line([32., 520.], [768., 520.], Color(0xb5c8e3ff), 2.);
                drawing.text(
                    [32., 565.],
                    18.,
                    Color(0xffffffff),
                    format!(
                        "Month {}: revenue {}",
                        point.get() + 1,
                        REVENUE[point.get()]
                    ),
                );
                drawing
            },
            move |event| {
                if matches!(event.phase, PointerPhase::Down | PointerPhase::Move) {
                    let index = ((event.x - 42.) / 60.).floor().clamp(0., 11.) as usize;
                    pointer_point.set(index);
                    pointer_status.set(format!("Selected month {} via pointer", index + 1));
                }
            },
        )
        .style(|| style! { grow: 1, shrink: 1 });
        let previous = selected.clone();
        ui.button("Previous data point", move || {
            previous.update(|v| *v = v.saturating_sub(1))
        });
        let next = selected.clone();
        ui.button("Next data point", move || {
            next.update(|v| *v = (*v + 1).min(11))
        });
        let shift = phase.clone();
        ui.button("Shift retained scene", move || shift.update(|v| *v += 1.));
        ui.text(move || {
            format!(
                "Month {}: revenue {}",
                selected.get() + 1,
                REVENUE[selected.get()]
            )
        });
        ui.text(move || status.get());
    });
    app
}
eidos::app!(app);
