use eidos::{Color, Drawing};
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
