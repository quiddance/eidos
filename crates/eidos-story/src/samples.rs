use super::view::palette;
use eidos::{style, Color, Drawing, Font, Style, TokenValue, Ui};

#[derive(Clone, Copy, Debug, Eq, PartialEq, Ord, PartialOrd)]
#[cfg_attr(feature = "reload", derive(serde::Serialize, serde::Deserialize))]
pub(super) enum Category {
    Colors,
    Typography,
    Spacing,
    Radii,
    Sizing,
    Other,
}

// Interpret path segments and camelCase words, so "gap" doesn't match "stopgap".
fn words(name: &str) -> String {
    let mut text = String::with_capacity(name.len());
    let mut lower = false;
    for c in name.chars() {
        if !c.is_alphanumeric() || (lower && (c.is_uppercase() || c.is_numeric())) {
            text.push(' ');
        }
        if c.is_alphanumeric() {
            text.push(c.to_ascii_lowercase());
        }
        lower = c.is_lowercase();
    }
    text
}

pub(super) fn classify(name: &str, value: &TokenValue) -> Category {
    use Category::*;
    match value {
        TokenValue::Color(_) => return Colors,
        TokenValue::Font(_) => return Typography,
        _ => {}
    }
    let path = words(name);
    let has = |terms: &[&str]| path.split_whitespace().any(|word| terms.contains(&word));
    if has(&[
        "radius", "radii", "rounding", "rounded", "corner", "corners",
    ]) {
        return Radii;
    }
    if has(&["letter", "tracking", "leading", "lineheight"]) {
        return Typography;
    }
    if has(&[
        "space", "spaces", "spacing", "gap", "gaps", "pad", "padding", "margin", "inset", "insets",
        "gutter",
    ]) {
        return Spacing;
    }
    if has(&[
        "font",
        "fonts",
        "typography",
        "type",
        "family",
        "weight",
        "italic",
        "title",
        "heading",
        "body",
        "caption",
        "text",
    ]) || (has(&["line"]) && has(&["height"]))
    {
        return Typography;
    }
    if has(&[
        "size",
        "sizes",
        "sizing",
        "width",
        "height",
        "dimension",
        "dimensions",
        "stroke",
        "thickness",
    ]) {
        return Sizing;
    }
    Other
}

pub(super) fn describe(value: &TokenValue) -> String {
    match value {
        TokenValue::Color(c) => format!("#{:08X}", c.0),
        TokenValue::Number(n) => n.to_string(),
        TokenValue::String(s) => s.to_string(),
        TokenValue::Boolean(b) => b.to_string(),
        TokenValue::Font(f) => {
            let mut label = format!("{} · {}", f.family.as_deref().unwrap_or("System"), f.size);
            if let Some(weight) = f.weight {
                label.push_str(&format!(" · {weight}"));
            }
            if f.italic == Some(true) {
                label.push_str(" · Italic");
            }
            label
        }
    }
}

fn sample_font(name: &str, value: &TokenValue) -> Font {
    let base = Font::system(22.);
    let path = words(name);
    let has = |term: &str| path.split_whitespace().any(|word| word == term);
    let mut font = match value {
        TokenValue::Font(f) => f.clone(),
        TokenValue::String(s) if !s.trim().is_empty() && !s.chars().any(char::is_control) => {
            base.family(s.clone())
        }
        TokenValue::Boolean(italic) => base.italic(*italic),
        TokenValue::Number(n) if has("weight") => base.weight(n.clamp(1., 1000.) as u32),
        TokenValue::Number(n) => Font::system(*n),
        _ => base,
    };
    font.size = font.size.clamp(8., 40.);
    font
}

pub(super) fn specimen(ui: &mut Ui, name: &str, value: &TokenValue) {
    let colors = palette(ui);
    let category = classify(name, value);
    match value {
        TokenValue::Color(color) => {
            let color = *color;
            ui.column(Style::default(), |_| {}).style(move || {
                style! {
                    width: 116, height: 38, radius: 8, background: color,
                    border_width: 1, border_color: Color(colors().muted & 0xffffff00 | 0x44)
                }
            });
        }
        _ if category == Category::Typography => {
            let font = sample_font(name, value);
            let label = if font.size > 26. { "Aa" } else { "Aa Bb 123" };
            ui.text(move || label.into()).style(move || {
                style! {
                    font: font.clone(), foreground: colors().ink
                }
            });
        }
        TokenValue::Number(n) if category != Category::Other => {
            let size = n.max(0.);
            ui.canvas(
                name,
                move || {
                    let p = colors();
                    let mut d = Drawing::new(144., 44.);
                    let accent = Color(p.accent);
                    match category {
                        Category::Spacing => {
                            let gap = size.min(88.);
                            d.fill_round_rect([0., 8., 28., 28.], 5., accent);
                            d.fill_round_rect([28. + gap, 8., 28., 28.], 5., accent);
                            if gap > 0. {
                                d.fill_rect([28., 8., gap, 28.], Color(p.selected));
                                d.fill_rect([28., 21., gap, 2.], accent);
                            }
                        }
                        Category::Radii => {
                            d.fill_round_rect([0., 2., 84., 40.], size.min(20.), accent);
                        }
                        _ => {
                            d.fill_round_rect([0., 16., 144., 12.], 3., Color(p.selected));
                            let width = size.min(144.);
                            d.fill_round_rect([0., 16., width, 12.], (width / 2.).min(3.), accent);
                        }
                    }
                    d
                },
                |_| {},
            )
            .style(|| style! { width: 144, height: 44, enabled: false });
        }
        _ => {}
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn categories_use_value_types_and_word_boundaries() {
        use Category::*;
        let n = TokenValue::Number(16.);
        for (name, category) in [
            ("title/size", Typography),
            ("font_weight.bold", Typography),
            ("letter-spacing", Typography),
            ("buttonGap", Spacing),
            ("gap2", Spacing),
            ("card/padding-x", Spacing),
            ("corners/medium", Radii),
            ("button.borderRadius", Radii),
            ("icon-size", Sizing),
            ("stopgap", Other),
        ] {
            assert_eq!(classify(name, &n), category, "{name}");
        }
        assert_eq!(classify("text", &Color(0).into()), Colors);
        assert_eq!(classify("banner", &Font::system(16.).into()), Typography);
    }

    #[test]
    fn type_samples_preserve_variations_and_bound_large_sizes() {
        let font = Font::system(72.).family("Georgia").weight(600).italic(true);
        let value = TokenValue::Font(font.clone());
        assert_eq!(describe(&value), "Georgia · 72 · 600 · Italic");
        assert_eq!(sample_font("hero", &value), Font { size: 40., ..font });
        assert_eq!(
            sample_font("title/weight", &700_f32.into()).weight,
            Some(700)
        );
    }
}
