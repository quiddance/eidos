//! Shared layout properties resolved by Taffy for every native host.
use super::*;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Layout {
    Column,
    Row,
    Grid,
    Stack,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Align {
    Start,
    End,
    Center,
    Stretch,
    Baseline,
}
impl Align {
    fn native(self) -> taffy::AlignItems {
        match self {
            Self::Start => taffy::AlignItems::Start,
            Self::End => taffy::AlignItems::End,
            Self::Center => taffy::AlignItems::Center,
            Self::Stretch => taffy::AlignItems::Stretch,
            Self::Baseline => taffy::AlignItems::Baseline,
        }
    }
}
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Justify {
    Start,
    End,
    Center,
    SpaceBetween,
    SpaceAround,
    SpaceEvenly,
    Stretch,
}
impl Justify {
    fn native(self) -> taffy::JustifyContent {
        match self {
            Self::Start => taffy::JustifyContent::Start,
            Self::End => taffy::JustifyContent::End,
            Self::Center => taffy::JustifyContent::Center,
            Self::SpaceBetween => taffy::JustifyContent::SpaceBetween,
            Self::SpaceAround => taffy::JustifyContent::SpaceAround,
            Self::SpaceEvenly => taffy::JustifyContent::SpaceEvenly,
            Self::Stretch => taffy::JustifyContent::Stretch,
        }
    }
}
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub enum Wrap {
    #[default]
    NoWrap,
    Wrap,
    Reverse,
}
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub enum Position {
    #[default]
    Relative,
    Absolute,
}
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub enum GridFlow {
    #[default]
    Row,
    Column,
    RowDense,
    ColumnDense,
}
/// Track bounds in logical pixels or fractions of available grid space.
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub enum TrackSize {
    #[default]
    Auto,
    MinContent,
    MaxContent,
    Points(f32),
    Fraction(f32),
}
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct GridTrack {
    pub min: TrackSize,
    pub max: TrackSize,
}
impl GridTrack {
    pub const fn points(value: f32) -> Self {
        Self {
            min: TrackSize::Points(value),
            max: TrackSize::Points(value),
        }
    }
    pub const fn fraction(value: f32) -> Self {
        Self {
            min: TrackSize::Points(0.),
            max: TrackSize::Fraction(value),
        }
    }
    pub const fn minmax(min: TrackSize, max: TrackSize) -> Self {
        Self { min, max }
    }
    fn native(self) -> taffy::TrackSizingFunction {
        for bound in [self.min, self.max] {
            match bound {
                TrackSize::Points(v) => assert!(
                    v.is_finite() && v >= 0.,
                    "grid track lengths must be finite and nonnegative"
                ),
                TrackSize::Fraction(v) => assert!(
                    v.is_finite() && v > 0.,
                    "grid fractions must be finite and positive"
                ),
                _ => {}
            }
        }
        if let (TrackSize::Points(min), TrackSize::Points(max)) = (self.min, self.max) {
            assert!(min <= max, "grid minimum exceeds maximum");
        }
        let min = match self.min {
            TrackSize::Auto => taffy::MinTrackSizingFunction::auto(),
            TrackSize::MinContent => taffy::MinTrackSizingFunction::min_content(),
            TrackSize::MaxContent => taffy::MinTrackSizingFunction::max_content(),
            TrackSize::Points(v) => taffy::MinTrackSizingFunction::length(v),
            TrackSize::Fraction(_) => panic!("grid minimum cannot be fractional"),
        };
        let max = match self.max {
            TrackSize::Auto => taffy::MaxTrackSizingFunction::auto(),
            TrackSize::MinContent => taffy::MaxTrackSizingFunction::min_content(),
            TrackSize::MaxContent => taffy::MaxTrackSizingFunction::max_content(),
            TrackSize::Points(v) => taffy::MaxTrackSizingFunction::length(v),
            TrackSize::Fraction(v) => taffy::MaxTrackSizingFunction::fr(v),
        };
        taffy::MinMax { min, max }
    }
}
/// A one-based grid line and positive track span. None uses auto placement.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct GridPlacement {
    pub start: Option<u16>,
    pub span: u16,
}
impl Default for GridPlacement {
    fn default() -> Self {
        Self {
            start: None,
            span: 1,
        }
    }
}
impl GridPlacement {
    pub const fn span(span: u16) -> Self {
        Self { start: None, span }
    }
    pub const fn at(start: u16, span: u16) -> Self {
        Self {
            start: Some(start),
            span,
        }
    }
    fn native(self, stack_child: bool) -> taffy::Line<taffy::GridPlacement> {
        let start = self.start.or(if stack_child { Some(1) } else { None });
        assert!(
            self.span > 0 && self.span < i16::MAX as u16,
            "grid span exceeds supported line range"
        );
        if let Some(start) = start {
            assert!(
                start > 0 && u32::from(start) + u32::from(self.span) <= i16::MAX as u32,
                "grid placement exceeds supported line range"
            );
        }
        taffy::Line {
            start: start
                .map(|line| taffy::GridPlacement::Line((line as i16).into()))
                .unwrap_or(taffy::GridPlacement::Auto),
            end: taffy::GridPlacement::Span(self.span),
        }
    }
}
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Viewport {
    pub width: f32,
    pub height: f32,
}
impl Ui {
    /// Available native root size in logical pixels; changes before layout runs.
    pub fn viewport(&self) -> Memo<Viewport> {
        let viewport = self.inner.borrow().viewport.clone();
        memo(move || viewport.get())
    }
    #[track_caller]
    pub(super) fn layout_container(
        &mut self,
        layout_kind: Layout,
        style: Style,
        build: impl FnOnce(&mut Ui),
    ) -> Element {
        if matches!(layout_kind, Layout::Column | Layout::Row) {
            return self.container(if layout_kind == Layout::Row { 1 } else { 0 }, style, build);
        }
        let kind = if layout_kind == Layout::Stack { 10 } else { 0 };
        let element = self.create(
            kind,
            Some(self.parent),
            style.clone(),
            String::new(),
            String::new(),
            false,
            None,
        );
        {
            let mut inner = self.inner.borrow_mut();
            let stack_child = inner.nodes[&self.parent].layout_kind == Layout::Stack;
            let node = inner.nodes.get_mut(&element.id).unwrap();
            node.layout_kind = layout_kind;
            let layout = node.layout;
            inner
                .tree
                .set_style(layout, style.native(kind, layout_kind, stack_child))
                .unwrap();
        }
        let mut child = Self::context(self.inner.clone(), element.id, self.token_usage.clone());
        build(&mut child);
        element
    }
    #[track_caller]
    pub fn grid(&mut self, style: Style, build: impl FnOnce(&mut Ui)) -> Element {
        self.layout_container(Layout::Grid, style, build)
    }
    /// Overlays children in one grid cell. Later children paint above earlier ones.
    #[track_caller]
    pub fn stack(&mut self, style: Style, build: impl FnOnce(&mut Ui)) -> Element {
        self.layout_container(Layout::Stack, style, build)
    }
}

#[derive(Clone, Debug, Default, PartialEq)]
pub struct Style {
    pub gap: f32,
    pub padding: f32,
    pub gap_x: Option<f32>,
    pub gap_y: Option<f32>,
    pub padding_x: Option<f32>,
    pub padding_y: Option<f32>,
    pub min_width: Option<f32>,
    pub min_height: Option<f32>,
    pub max_width: Option<f32>,
    pub max_height: Option<f32>,
    pub align: Option<Align>,
    pub align_self: Option<Align>,
    pub justify: Option<Justify>,
    pub justify_items: Option<Align>,
    pub justify_self: Option<Align>,
    pub align_content: Option<Justify>,
    pub wrap: Wrap,
    pub grid_columns: Vec<GridTrack>,
    pub grid_rows: Vec<GridTrack>,
    pub grid_auto_column: GridTrack,
    pub grid_auto_row: GridTrack,
    pub grid_flow: GridFlow,
    pub grid_column: GridPlacement,
    pub grid_row: GridPlacement,
    pub position: Position,
    pub left: Option<f32>,
    pub right: Option<f32>,
    pub top: Option<f32>,
    pub bottom: Option<f32>,
    pub grow: f32,
    pub shrink: f32,
    pub width: Option<f32>,
    pub height: Option<f32>,
    pub background: Option<Color>,
    pub hover_background: Option<Color>,
    pub button_leading: bool,
    pub button_trailing: bool,
    pub error_text: bool,
    /// Use the platform secondary foreground on text without an explicit color.
    pub secondary_text: bool,
    /// Use the native focus color for a row, column or stack border.
    pub focus_border: bool,
    /// Display text on one line, trimming the end with an ellipsis when constrained.
    pub character_ellipsis: bool,
    /// Keep the beginning and end of one line when space is limited.
    /// WinUI falls back to trailing ellipsis. Takes precedence over character_ellipsis.
    pub middle_ellipsis: bool,
    /// Lay out one line of text without extra native label padding.
    /// Use character_ellipsis to truncate instead of clipping.
    pub inset_free_text: bool,
    /// On Windows, paint a layout container’s background up to the inner edge of its border.
    pub windows_inner_border_background: bool,
    /// Show the input label as a placeholder in the native secondary color.
    pub secondary_placeholder: bool,
    /// Override a regular input’s placeholder color in standard contrast.
    pub placeholder_color: Option<Color>,
    pub button_variant: ButtonVariant,
    pub apple_glass: bool,
    /// Keep disabled content buttons at their normal content opacity on Apple platforms.
    pub apple_preserve_disabled_content: bool,
    /// Use macOS labelColor for regular inputs, icons or content buttons without an explicit foreground.
    pub macos_label_foreground: bool,
    /// Keep selected text in a regular macOS input the same color as unselected text.
    pub macos_inherit_selection_foreground: bool,
    /// Select all text when a regular macOS input handles Return through a submit handler.
    pub macos_select_all_on_submit: bool,
    pub foreground: Option<Color>,
    pub border_color: Option<Color>,
    pub font_size: Option<f32>,
    pub font_family: Option<Rc<str>>,
    pub font_weight: Option<u32>,
    pub font_italic: Option<bool>,
    /// Request equal-width digits in text while preserving the surrounding typeface.
    pub tabular_digits: bool,
    pub border_width: Option<f32>,
    pub radius: Option<f32>,
    pub opacity: Option<f32>,
    pub enabled: Option<bool>,
    pub android_elevation: Option<f32>,
    pub macos_bezel_style: Option<MacosBezelStyle>,
}
pub(super) fn platform() -> &'static str {
    option_env!("EIDOS_PREVIEW_PLATFORM").unwrap_or(std::env::consts::OS)
}

pub(super) fn button_target() -> f32 {
    match platform() {
        "android" => 48.,
        "ios" => 44.,
        _ => 32.,
    }
}

impl Style {
    pub(super) fn caption(tokens: &Tokens) -> Self {
        let mut style = Self::default();
        if let Some(font) = tokens.font("text/caption") {
            style.set_font(font);
        }
        style
    }

    pub(super) fn for_node(
        &self,
        inner: &Inner,
        kind: u32,
        layout: Layout,
        parent: Option<u32>,
    ) -> taffy::Style {
        let in_stack = parent.is_some_and(|id| inner.nodes[&id].layout_kind == Layout::Stack);
        let mut native = self.native(kind, layout, in_stack);
        // Floating UIKit sheets scale the hierarchy, including hit testing.
        // Reserve space in layout so adjacent actions never share a hit area.
        if platform() == "ios"
            && !inner.overlays.is_empty()
            && matches!(kind, 3 | CONTENT_BUTTON | RADIO_MARK | CHECK_MARK)
        {
            let mut ancestor = parent;
            while let Some(id) = ancestor {
                if inner.overlays.contains_key(&id) {
                    self.apply_button_target(&mut native, kind, 48.);
                    break;
                }
                ancestor = inner.nodes[&id].parent;
            }
        }
        native
    }

    /// Applies all font fields together. Later individual fields can override them.
    pub fn set_font(&mut self, font: Font) {
        self.font_size = Some(font.size);
        self.font_family = font.family;
        self.font_weight = font.weight;
        self.font_italic = font.italic;
    }
    pub(super) fn appearance_for(&self, kind: u32) -> Appearance {
        let mut appearance = self.appearance();
        // Bit 31 is scoped by node kind. INPUT uses it for Return selection.
        // Keep bit 24 for the constrained measurement path and tail fallback.
        if kind == 2 {
            appearance.mask &= !(1 << 31);
            if self.middle_ellipsis {
                appearance.mask |= (1 << 24) | (1 << 31);
            }
        }
        appearance
    }

    pub(super) fn appearance(&self) -> Appearance {
        assert!(
            self.font_weight.is_none_or(|w| (1..=1000).contains(&w)),
            "font weight must be 1..=1000"
        );
        assert!(
            self.font_family.as_deref().is_none_or(valid_family),
            "invalid font family"
        );
        assert!(
            self.font_size.is_none_or(|v| v.is_finite() && v > 0.),
            "font size must be finite and positive"
        );
        assert!(
            [self.border_width, self.radius, self.android_elevation]
                .into_iter()
                .flatten()
                .all(|v| v.is_finite() && v >= 0.),
            "visual dimensions must be finite and nonnegative"
        );
        assert!(
            self.opacity
                .is_none_or(|v| v.is_finite() && (0. ..=1.).contains(&v)),
            "opacity must be between zero and one"
        );
        assert!(
            !(self.button_leading && self.button_trailing),
            "a button can align to only one edge"
        );
        let values = [
            self.background.is_some(),
            self.foreground.is_some(),
            self.border_color.is_some(),
            self.font_size.is_some(),
            self.border_width.is_some(),
            self.radius.is_some(),
            self.opacity.is_some(),
            self.enabled.is_some(),
            self.android_elevation.is_some(),
            self.macos_bezel_style.is_some(),
            self.font_family.is_some(),
            self.font_weight.is_some(),
            self.font_italic.is_some(),
            self.hover_background.is_some(),
            self.button_leading,
            self.button_variant == ButtonVariant::Prominent,
            self.button_variant == ButtonVariant::Plain,
            self.button_variant == ButtonVariant::Destructive,
            self.apple_glass,
            self.button_trailing,
            self.error_text && self.foreground.is_none(),
            self.tabular_digits,
            self.secondary_text && !self.error_text && self.foreground.is_none(),
            self.focus_border && self.border_color.is_none(),
            self.character_ellipsis,
            self.secondary_placeholder,
            self.inset_free_text,
            self.windows_inner_border_background,
            self.apple_preserve_disabled_content,
            self.macos_label_foreground && self.foreground.is_none(),
            self.macos_inherit_selection_foreground,
            self.macos_select_all_on_submit,
        ];
        let mask = values
            .into_iter()
            .enumerate()
            .fold(0, |mask, (bit, set)| mask | ((set as u32) << bit));
        Appearance {
            mask,
            background_rgba: self.background.map(|c| c.0).unwrap_or(0),
            hover_background_rgba: self.hover_background.map(|c| c.0).unwrap_or(0),
            foreground_rgba: self.foreground.map(|c| c.0).unwrap_or(0),
            border_rgba: self.border_color.map(|c| c.0).unwrap_or(0),
            font_size: self.font_size.unwrap_or(0.),
            border_width: self.border_width.unwrap_or(0.),
            corner_radius: self.radius.unwrap_or(0.),
            opacity: self.opacity.unwrap_or(1.),
            enabled: self.enabled.unwrap_or(true) as u8,
            android_elevation: self.android_elevation.unwrap_or(0.),
            macos_bezel_style: self.macos_bezel_style.map(|v| v as u32).unwrap_or(0),
            // OwnedCommand supplies the borrowed bytes when exporting the batch.
            font_family: Bytes::default(),
            font_weight: self.font_weight.unwrap_or(0),
            font_italic: self.font_italic.unwrap_or(false) as u8,
        }
    }
    pub(super) fn native(&self, kind: u32, layout: Layout, stack_child: bool) -> taffy::Style {
        assert!(
            [self.gap, self.padding, self.grow, self.shrink]
                .into_iter()
                .chain(
                    [
                        self.gap_x,
                        self.gap_y,
                        self.padding_x,
                        self.padding_y,
                        self.min_width,
                        self.min_height,
                        self.max_width,
                        self.max_height
                    ]
                    .into_iter()
                    .flatten()
                )
                .chain(self.width)
                .chain(self.height)
                .all(|n| n.is_finite() && n >= 0.),
            "style values must be finite and nonnegative"
        );
        assert!(
            [self.left, self.right, self.top, self.bottom]
                .into_iter()
                .flatten()
                .all(f32::is_finite),
            "position offsets must be finite"
        );
        assert!(
            self.min_width
                .zip(self.max_width)
                .is_none_or(|(min, max)| min <= max)
                && self
                    .min_height
                    .zip(self.max_height)
                    .is_none_or(|(min, max)| min <= max),
            "minimum size must not exceed maximum size"
        );
        assert!(
            self.grid_columns.len() < i16::MAX as usize && self.grid_rows.len() < i16::MAX as usize,
            "grid track count exceeds supported line range"
        );
        let button = kind == CONTENT_BUTTON;
        let target = button_target();
        let stack = layout == Layout::Stack;
        let template = |tracks: &[GridTrack]| {
            tracks
                .iter()
                .map(|track| taffy::GridTemplateComponent::Single(track.native()))
                .collect()
        };
        let mut native = taffy::Style {
            display: if matches!(layout, Layout::Grid | Layout::Stack) {
                Display::Grid
            } else {
                Display::Flex
            },
            flex_direction: if layout == Layout::Row {
                FlexDirection::Row
            } else {
                FlexDirection::Column
            },
            gap: Size {
                width: LengthPercentage::length(self.gap_x.unwrap_or(self.gap)),
                height: LengthPercentage::length(self.gap_y.unwrap_or(self.gap)),
            },
            padding: Rect {
                left: LengthPercentage::length(self.padding_x.unwrap_or(self.padding)),
                right: LengthPercentage::length(self.padding_x.unwrap_or(self.padding)),
                top: LengthPercentage::length(self.padding_y.unwrap_or(self.padding)),
                bottom: LengthPercentage::length(self.padding_y.unwrap_or(self.padding)),
            },
            align_items: self.align.map(Align::native),
            align_self: self.align_self.map(Align::native),
            justify_content: self.justify.map(Justify::native),
            justify_items: self.justify_items.map(Align::native),
            justify_self: self.justify_self.map(Align::native),
            align_content: self.align_content.map(Justify::native),
            flex_wrap: match self.wrap {
                Wrap::NoWrap => taffy::FlexWrap::NoWrap,
                Wrap::Wrap => taffy::FlexWrap::Wrap,
                Wrap::Reverse => taffy::FlexWrap::WrapReverse,
            },
            grid_template_columns: if stack {
                template(&[GridTrack::fraction(1.)])
            } else {
                template(&self.grid_columns)
            },
            grid_template_rows: if stack {
                template(&[GridTrack::fraction(1.)])
            } else {
                template(&self.grid_rows)
            },
            grid_auto_columns: if matches!(layout, Layout::Grid) {
                vec![self.grid_auto_column.native()]
            } else {
                Vec::new()
            },
            grid_auto_rows: if matches!(layout, Layout::Grid) {
                vec![self.grid_auto_row.native()]
            } else {
                Vec::new()
            },
            grid_auto_flow: match self.grid_flow {
                GridFlow::Row => taffy::GridAutoFlow::Row,
                GridFlow::Column => taffy::GridAutoFlow::Column,
                GridFlow::RowDense => taffy::GridAutoFlow::RowDense,
                GridFlow::ColumnDense => taffy::GridAutoFlow::ColumnDense,
            },
            grid_column: self.grid_column.native(stack_child),
            grid_row: self.grid_row.native(stack_child),
            position: match self.position {
                Position::Relative => taffy::Position::Relative,
                Position::Absolute => taffy::Position::Absolute,
            },
            inset: Rect {
                left: self
                    .left
                    .map(taffy::LengthPercentageAuto::length)
                    .unwrap_or(taffy::LengthPercentageAuto::auto()),
                right: self
                    .right
                    .map(taffy::LengthPercentageAuto::length)
                    .unwrap_or(taffy::LengthPercentageAuto::auto()),
                top: self
                    .top
                    .map(taffy::LengthPercentageAuto::length)
                    .unwrap_or(taffy::LengthPercentageAuto::auto()),
                bottom: self
                    .bottom
                    .map(taffy::LengthPercentageAuto::length)
                    .unwrap_or(taffy::LengthPercentageAuto::auto()),
            },
            max_size: Size {
                width: self
                    .max_width
                    .map(Dimension::length)
                    .unwrap_or(Dimension::auto()),
                height: self
                    .max_height
                    .map(Dimension::length)
                    .unwrap_or(Dimension::auto()),
            },
            flex_grow: self.grow,
            flex_shrink: if matches!(kind, 6 | 7) {
                self.shrink.max(1.)
            } else {
                self.shrink
            },
            min_size: Size {
                width: self
                    .min_width
                    .map(Dimension::length)
                    .unwrap_or(Dimension::length(0.)),
                height: if let Some(height) = self.min_height {
                    Dimension::length(height)
                } else if kind == 8 || (matches!(kind, 0 | 1 | 10) && self.shrink > 0.) {
                    Dimension::length(0.)
                } else {
                    Dimension::auto()
                },
            },
            size: Size {
                width: self
                    .width
                    .map(Dimension::length)
                    .unwrap_or(Dimension::auto()),
                height: self
                    .height
                    .map(Dimension::length)
                    .unwrap_or(Dimension::auto()),
            },
            overflow: if matches!(kind, 6 | 7) {
                taffy::Point {
                    x: Overflow::Hidden,
                    y: Overflow::Scroll,
                }
            } else {
                Default::default()
            },
            ..Default::default()
        };
        if button {
            native.align_items.get_or_insert(taffy::AlignItems::Center);
            native
                .justify_content
                .get_or_insert(taffy::JustifyContent::Center);
            if self.gap == 0. && self.gap_x.is_none() {
                native.gap.width = LengthPercentage::length(6.);
            }
            if self.padding == 0. && self.padding_x.is_none() {
                native.padding.left = LengthPercentage::length(12.);
                native.padding.right = native.padding.left;
            }
            if self.padding == 0. && self.padding_y.is_none() {
                native.padding.top = LengthPercentage::length(6.);
                native.padding.bottom = native.padding.top;
            }
        } else if kind == ICON {
            if self.width.is_none() {
                native.size.width = Dimension::length(18.);
            }
            if self.height.is_none() {
                native.size.height = Dimension::length(18.);
            }
        }
        self.apply_button_target(&mut native, kind, target);
        native
    }

    fn apply_button_target(&self, native: &mut taffy::Style, kind: u32, target: f32) {
        // Desktop push buttons get their intrinsic size from the host. On touch
        // platforms a short title still needs a full-sized activation region.
        if kind != CONTENT_BUTTON && !(target >= 44. && matches!(kind, 3 | RADIO_MARK | CHECK_MARK))
        {
            return;
        }
        if self.min_width.is_none() && (kind == CONTENT_BUTTON || self.width.is_none()) {
            native.min_size.width = Dimension::length(target.min(self.max_width.unwrap_or(target)));
        }
        if self.min_height.is_none() && (kind == CONTENT_BUTTON || self.height.is_none()) {
            native.min_size.height =
                Dimension::length(target.min(self.max_height.unwrap_or(target)));
        }
    }
}

#[repr(C)]
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct HorizontalOverflow {
    pub left: f32,
    pub right: f32,
}

impl HorizontalOverflow {
    fn visit(&mut self, inner: &Inner, layout: NodeId, left: f32, right: f32) {
        use taffy::TraversePartialTree;
        let &(id, kind) = inner.tree.get_node_context(layout).unwrap();
        if inner.nodes[&id].hidden
            || inner.anchors.contains_key(&id)
            || inner.overlays.contains_key(&id)
        {
            return;
        }
        let Some(frame) = inner.previous.get(&id) else {
            return;
        };
        let bounds = inner.tree.layout(layout).unwrap();
        // Frames are absolute border boxes. Inset the allowed interval for
        // descendants once per ancestor, without adding sibling overflows.
        let left = left + bounds.margin.left;
        let right = right - bounds.margin.right;
        self.left = self.left.max(left - frame.x);
        self.right = self.right.max(frame.x + frame.width - right);
        if matches!(kind, 6 | 7 | CONTENT_BUTTON) {
            return;
        }
        for child in inner.tree.child_ids(layout) {
            self.visit(
                inner,
                child,
                left + bounds.padding.left + bounds.border.left,
                right - bounds.padding.right - bounds.border.right,
            );
        }
    }
}

/// Reads the horizontal outsets of the most recent settled layout, or zero
/// before the first layout. No native measurement or layout is performed.
///
/// # Safety
/// Use a live app on its owning thread outside callbacks and a writable output.
#[no_mangle]
pub unsafe extern "C" fn eidos_ui_horizontal_overflow(
    app: *mut Ui,
    out: *mut HorizontalOverflow,
) -> i32 {
    let Some(ui) = app.as_ref() else { return 0 };
    if out.is_null() || ui.owner != thread::current().id() || ui.busy.get() {
        return 0;
    }
    // A read must not run the usual mutating boundary's cross-window notifications.
    let result = catch_unwind(AssertUnwindSafe(|| {
        let inner = ui.inner.borrow();
        let mut overflow = HorizontalOverflow::default();
        if let Some(root) = inner.previous.get(&0) {
            overflow.visit(&inner, inner.nodes[&0].layout, root.x, root.x + root.width);
        }
        overflow
    }));
    let Ok(overflow) = result else { return 0 };
    *out = overflow;
    1
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn max_content_grid_tracks_keep_measured_labels_when_fraction_collapses() {
        let intrinsic = GridTrack::minmax(TrackSize::MaxContent, TrackSize::MaxContent);
        for (width, cap, remaining, label_width) in [(360., 96., 184., 50.), (144., 40., 0., 40.)] {
            let mut ui = fixture();
            let mut ids = Vec::new();
            ui.grid(
                style! {
                    width:width, gap_x:4,
                    grid_columns:vec![intrinsic, GridTrack::fraction(1.), intrinsic, GridTrack::points(64.)]
                },
                |ui| {
                    ids.push(ui.text(|| "Leading".into()).id);
                    ids.push(ui.row(style! {min_width:0, justify_self:Align::Stretch}, |_| {}).id);
                    let label = ui.text(|| "Status".into());
                    label.style(move || style! {character_ellipsis:true, max_width:cap});
                    ids.push(label.id);
                    ids.push(ui.text(|| "Actions".into()).id);
                },
            );
            let f = frames(&mut ui, width, 46.);
            near(f[&ids[0]].width, 50.);
            near(f[&ids[1]].width, remaining);
            near(f[&ids[2]].width, label_width);
            near(f[&ids[3]].x, 50. + remaining + label_width + 12.);
        }
    }
    unsafe extern "C" fn trimmed(_: *mut c_void, _: u32, width: f32, _: f32) -> UiSize {
        // A native label can leave part of its proposal unused after trimming.
        let width = match width {
            40. => 37.,
            96. => 91.,
            w if w < 0. => 135.,
            w => w.min(135.),
        };
        UiSize { width, height: 20. }
    }

    #[test]
    fn max_content_grid_uses_native_trimmed_width_after_cap_changes() {
        let mut ui = fixture();
        let cap = signal(40.);
        let read = cap.clone();
        let mut ids = Vec::new();
        let intrinsic = GridTrack::minmax(TrackSize::MaxContent, TrackSize::MaxContent);
        const TEXT: &str = "123456789 of 987654321";
        ui.grid(
            style! {width:240,gap_x:4,grid_columns:vec![GridTrack::fraction(1.),intrinsic]},
            |ui| {
                ids.push(
                    ui.row(style! {min_width:0,justify_self:Align::Stretch}, |_| {})
                        .id,
                );
                let label = ui.text(|| TEXT.into());
                label.style(move || style! {character_ellipsis:true,max_width:read.get()});
                ids.push(label.id);
            },
        );
        for (limit, expected) in [(40., 37.), (96., 91.), (40., 37.), (160., 135.)] {
            cap.set(limit);
            let f = measured_frames(&mut ui, 240., 46., trimmed);
            near(f[&ids[1]].width, expected);
            near(f[&ids[0]].width, 236. - expected);
            near(f[&ids[1]].x, 240. - expected);
            assert_eq!(ui.inner.borrow().nodes[&ids[1]].text, TEXT);
        }
    }

    #[test]
    fn capped_ellipsis_keeps_uncapped_wrapping_and_fixed_track_behavior() {
        let intrinsic = GridTrack::minmax(TrackSize::MaxContent, TrackSize::MaxContent);
        for (track, style, expected) in [
            (intrinsic, style! {character_ellipsis:true}, 135.),
            (intrinsic, style! {max_width:40}, 40.),
            (
                intrinsic,
                style! {character_ellipsis:true,max_width:44,padding_x:2},
                41.,
            ),
            (
                intrinsic,
                style! {character_ellipsis:true,width:40,max_width:96},
                40.,
            ),
            (
                GridTrack::points(24.),
                style! {character_ellipsis:true,max_width:96,min_width:0,justify_self:Align::Stretch},
                24.,
            ),
        ] {
            let mut ui = fixture();
            let mut id = None;
            ui.grid(style! {width:240,grid_columns:vec![track]}, |ui| {
                let label = ui.text(|| "123456789 of 987654321".into());
                label.style(move || style.clone());
                id = Some(label.id);
            });
            let f = measured_frames(&mut ui, 240., 46., trimmed);
            near(f[&id.unwrap()].width, expected);
        }
    }

    #[test]
    fn short_native_actions_respect_touch_minimums_and_explicit_constraints() {
        for target in [44., 48.] {
            let mut layout = taffy::Style::default();
            Style::default().apply_button_target(&mut layout, 3, target);
            assert_eq!(layout.min_size.width, Dimension::length(target));
            assert_eq!(layout.min_size.height, Dimension::length(target));
            let mut layout = taffy::Style::default();
            style! { width:22, max_height:28 }.apply_button_target(&mut layout, 3, target);
            assert_eq!(layout.min_size.width, Dimension::auto());
            assert_eq!(layout.min_size.height, Dimension::length(28.));
        }
        let mut layout = taffy::Style::default();
        Style::default().apply_button_target(&mut layout, 3, 32.);
        assert_eq!(layout.min_size.height, Dimension::auto());
    }

    #[test]
    fn semantic_roles_respect_overrides_and_restore_defaults() {
        assert_eq!(style! {secondary_text:true}.appearance().mask, 1 << 22);
        assert_eq!(
            style! {secondary_text:true,error_text:true}
                .appearance()
                .mask,
            1 << 20
        );
        assert_eq!(
            style! {secondary_text:true,foreground:0xff00ffffu32}
                .appearance()
                .mask,
            2
        );
        assert_eq!(
            style! {focus_border:true,border_color:0xff00ffffu32}
                .appearance()
                .mask,
            4
        );
        let mut ui = fixture();
        let mut field = None;
        let frame = ui.row(Style::default(), |ui| {
            field = Some(ui.input("Search", signal(String::new())));
        });
        let field = field.unwrap();
        field.plain_input(8, 4);
        let focused = field.focused();
        frame.style(move || style! {border_width:1,focus_border:focused.get()});
        drain(&mut ui);
        for (id, expected) in [(field.id, (1 << 4) | (1 << 23)), (0, 1 << 4)] {
            let mut bytes = [0u8; 12];
            bytes[0] = 1;
            bytes[4..8].copy_from_slice(&id.to_le_bytes());
            assert_eq!(
                unsafe {
                    focus::eidos_ui_focus(
                        &mut ui,
                        Bytes {
                            data: bytes.as_ptr(),
                            len: bytes.len(),
                        },
                    )
                },
                1
            );
            drain(&mut ui);
            let inner = ui.inner.borrow();
            assert_eq!(inner.outgoing.len(), 1);
            let command = &inner.outgoing[0];
            assert_eq!(
                (command.op, command.id, command.appearance.mask),
                (5, frame.id, expected)
            );
        }
    }

    #[test]
    fn semantic_text_treatment_respects_explicit_color() {
        assert_eq!(style! { error_text:true }.appearance().mask, 1 << 20);
        assert_eq!(
            style! { error_text:true, foreground:0xff00ffffu32 }
                .appearance()
                .mask,
            2
        );
        assert_eq!(style! { button_trailing:true }.appearance().mask, 1 << 19);
    }
    unsafe extern "C" fn measure(_: *mut c_void, _: u32, _: f32, _: f32) -> UiSize {
        UiSize {
            width: 50.,
            height: 20.,
        }
    }
    fn frames(ui: &mut Ui, width: f32, height: f32) -> BTreeMap<u32, Frame> {
        measured_frames(ui, width, height, measure)
    }
    fn measured_frames(
        ui: &mut Ui,
        width: f32,
        height: f32,
        measure: Measure,
    ) -> BTreeMap<u32, Frame> {
        let mut out = Frames::default();
        let mut commands = Commands::default();
        for _ in 0..8 {
            assert_eq!(unsafe { eidos_ui_updates(ui, &mut commands) }, 1);
            assert_eq!(
                unsafe {
                    eidos_ui_layout(
                        ui,
                        width,
                        height,
                        Some(measure),
                        std::ptr::null_mut(),
                        &mut out,
                    )
                },
                1,
                "{}",
                ui.error.borrow()
            );
            if ui.inner.borrow().pending.is_empty() {
                return ui.inner.borrow().previous.clone();
            }
        }
        panic!("layout did not settle")
    }
    #[test]
    fn separators_stretch_without_taking_extra_space_or_sending_updates() {
        let mut ui = fixture();
        let mut horizontal = 0;
        let mut vertical = 0;
        ui.column(
            style! {align_self: Align::Stretch, align: Align::Center, padding: 8},
            |ui| {
                horizontal = ui.separator(Orientation::Horizontal).id;
                ui.row(style! {height: 36, align: Align::Center}, |ui| {
                    vertical = ui.separator(Orientation::Vertical).id;
                });
            },
        );
        {
            let inner = ui.inner.borrow();
            for (id, mode) in [(horizontal, 0u32), (vertical, 1)] {
                let command = inner
                    .pending
                    .iter()
                    .find(|c| c.op == 0 && c.id == id)
                    .unwrap();
                let ext = command.native_extension.as_ref().unwrap();
                assert_eq!((ext.name, ext.version), ("dev.eidos.separator", 1));
                assert_eq!(ext.properties, mode.to_le_bytes());
                assert!(inner.nodes[&id].label.is_empty());
            }
        }
        for width in [240., 160., 320.] {
            let rects = frames(&mut ui, width, 120.);
            assert_eq!(
                (rects[&horizontal].width, rects[&horizontal].height),
                (width - 16., 1.)
            );
            assert_eq!((rects[&vertical].width, rects[&vertical].height), (1., 36.));
            assert!(!ui.inner.borrow().outgoing.iter().any(|c| c.op == 8));
        }
    }

    #[test]
    fn reserved_scrollbar_width_tracks_the_native_viewport() {
        let mut ui = fixture();
        let height = signal(120.);
        let read = height.clone();
        let mut nested = 0;
        let mut row = 0;
        let mut trailing = 0;
        let outer = ui.scroll(Style::default(), |ui| {
            row = ui
                .row(style! {height: 32, justify: Justify::End}, |ui| {
                    trailing = ui.button("Action", || {}).id;
                })
                .id;
            nested = ui
                .scroll(style! {height: 48}, |ui| {
                    ui.text(|| "Nested".into());
                })
                .id;
        });
        outer.style(move || style! {height: read.get()});
        let child = |owner| {
            ui.inspect()
                .into_iter()
                .find(|node| node.parent == Some(owner))
                .unwrap()
                .id
        };
        let outer_content = child(outer.id);
        let nested_content = child(nested);
        let check = |ui: &mut Ui, width, nested_width| {
            let f = frames(ui, 480., 300.);
            assert_eq!(f[&outer.id].width, 480.);
            assert_eq!(f[&outer.id].height, height.get());
            assert_eq!(f[&outer_content].width, width);
            assert_eq!(f[&row].width, width);
            assert_eq!(f[&trailing].x + f[&trailing].width, width);
            assert_eq!(f[&nested].width, width);
            assert_eq!(f[&nested_content].width, nested_width);
        };
        check(&mut ui, 480., 480.);
        let set = |ui: &mut Ui, id, width| unsafe { eidos_ui_set_scrollbar_width(ui, id, width) };
        assert_eq!(set(&mut ui, outer.id, 17.), 1);
        check(&mut ui, 463., 463.);
        assert_eq!(set(&mut ui, outer.id, 17.), 1);
        for width in [-1., f32::INFINITY, f32::NAN] {
            assert_eq!(set(&mut ui, outer.id, width), 0);
        }
        assert_eq!(set(&mut ui, row, 17.), 0);
        assert_eq!(set(&mut ui, u32::MAX, 17.), 0);
        {
            let inner = ui.inner.borrow();
            assert!(!inner.tree.dirty(inner.nodes[&0].layout).unwrap());
        }
        check(&mut ui, 463., 463.);
        assert!(ui.inner.borrow().frames.is_empty());
        height.set(144.);
        check(&mut ui, 463., 463.);
        assert_eq!(set(&mut ui, nested, 11.), 1);
        check(&mut ui, 463., 452.);
        assert_eq!(set(&mut ui, outer.id, 0.), 1);
        check(&mut ui, 480., 469.);
        assert_eq!(set(&mut ui, nested, 0.), 1);
        check(&mut ui, 480., 480.);
    }

    #[test]
    fn hidden_stack_collapses_and_restores_grid_without_remounting() {
        let mut ui = fixture();
        let shown = signal(true);
        let stack = ui.stack(style! {height:40}, |ui| {
            ui.text(|| "One".into());
            ui.text(|| "Two".into());
        });
        let read = shown.clone();
        stack.visible(move || read.get());
        let after = ui.text(|| "After".into());
        let original = frames(&mut ui, 400., 300.);
        shown.set(false);
        let collapsed = frames(&mut ui, 400., 300.);
        near(original[&after.id].y - collapsed[&after.id].y, 40.);
        shown.set(true);
        let restored = frames(&mut ui, 400., 300.);
        assert_eq!(original, restored);
        let inner = ui.inner.borrow();
        assert_eq!(
            inner
                .tree
                .style(inner.nodes[&stack.id].layout)
                .unwrap()
                .display,
            Display::Grid
        );
    }
    fn near(actual: f32, expected: f32) {
        assert!((actual - expected).abs() < 0.01, "{actual} != {expected}");
    }
    fn overflow(ui: &mut Ui) -> (f32, f32) {
        let mut out = HorizontalOverflow::default();
        assert_eq!(unsafe { eidos_ui_horizontal_overflow(ui, &mut out) }, 1);
        (out.left, out.right)
    }

    #[test]
    fn horizontal_overflow_preserves_nested_padding_and_cached_layout() {
        for (justify, expected) in [
            (Justify::Start, (0., 30.)),
            (Justify::End, (30., 0.)),
            (Justify::Center, (15., 15.)),
        ] {
            let mut ui = fixture();
            ui.column(style! {padding_x:4}, |ui| {
                ui.row(style! {padding_x:6,justify:justify}, |ui| {
                    ui.text(|| "First".into()).style(|| style! {width:50});
                    ui.text(|| "Second".into()).style(|| style! {width:60});
                });
            });
            assert_eq!(overflow(&mut ui), (0., 0.));
            frames(&mut ui, 100., 80.);
            assert_eq!(overflow(&mut ui), expected);
            let metrics = Metrics::default();
            intrinsic(&mut ui, 130., &metrics);
            assert_eq!(overflow(&mut ui), (0., 0.));
            intrinsic(&mut ui, 100., &metrics);
            let calls = metrics.calls.get();
            assert_eq!(overflow(&mut ui), expected);
            assert_eq!(intrinsic(&mut ui, 100., &metrics).1, 0);
            assert_eq!(overflow(&mut ui), expected);
            assert_eq!(metrics.calls.get(), calls);
            frames(&mut ui, 160., 80.);
            assert_eq!(overflow(&mut ui), (0., 0.));
        }
    }

    #[test]
    fn horizontal_overflow_includes_resolved_border_and_margin_once() {
        let mut ui = fixture();
        let row = ui.row(style! {padding_x:3}, |ui| {
            ui.row(style! {width:100}, |_| {});
        });
        // The public border is paint-only. Exercise actual layout insets directly.
        {
            let mut inner = ui.inner.borrow_mut();
            let parent = inner.nodes[&row.id].layout;
            let child = inner.tree.child_at_index(parent, 0).unwrap();
            let mut style = inner.tree.style(parent).unwrap().clone();
            style.border.left = LengthPercentage::length(1.);
            style.border.right = LengthPercentage::length(2.);
            inner.tree.set_style(parent, style).unwrap();
            let mut style = inner.tree.style(child).unwrap().clone();
            style.margin.left = taffy::LengthPercentageAuto::length(4.);
            style.margin.right = taffy::LengthPercentageAuto::length(5.);
            inner.tree.set_style(child, style).unwrap();
        }
        frames(&mut ui, 100., 80.);
        assert_eq!(overflow(&mut ui), (0., 18.));
        frames(&mut ui, 118., 80.);
        assert_eq!(overflow(&mut ui), (0., 0.));
    }

    #[test]
    fn horizontal_overflow_skips_hidden_and_locally_managed_content() {
        let mut ui = fixture();
        let shown = signal(true);
        let visible = shown.clone();
        let row = ui.row(style! {padding_x:5}, |ui| {
            ui.row(style! {width:130}, |_| {});
        });
        row.visible(move || visible.get());
        ui.scroll(style! {width:110,height:40}, |ui| {
            ui.row(style! {width:500}, |_| {});
        });
        let button = ui.button_content(
            "Action",
            || {},
            |ui| {
                ui.text(|| "Text".into()).style(|| style! {width:500});
            },
        );
        button.style(|| style! {width:80,height:30});
        ui.anchored(&button, AnchorSide::Below, 0., |ui| {
            ui.row(style! {width:500}, |_| {});
        });
        ui.dialog("Details", signal(true), |ui| {
            ui.row(style! {width:500}, |_| {});
        });
        for (show, right) in [(true, 40.), (false, 10.), (true, 40.)] {
            shown.set(show);
            frames(&mut ui, 100., 200.);
            assert_eq!(overflow(&mut ui), (0., right));
        }
    }

    fn fixture() -> Ui {
        Ui::new("Layout", "dev.eidos.layouttests", 400., 300.)
    }
    #[derive(Default)]
    struct Metrics {
        calls: Cell<usize>,
        line_height: Cell<f32>,
    }

    unsafe extern "C" fn wrapped(context: *mut c_void, _: u32, width: f32, _: f32) -> UiSize {
        let metrics = &*(context as *const Metrics);
        metrics.calls.set(metrics.calls.get() + 1);
        let width = if width < 0. {
            180.
        } else {
            width.clamp(1., 180.)
        };
        UiSize {
            width,
            height: (180. / width).ceil() * metrics.line_height.get(),
        }
    }

    fn intrinsic(ui: &mut Ui, width: f32, metrics: &Metrics) -> (f32, usize) {
        let mut out = Frames::default();
        let mut size = UiSize::default();
        assert_eq!(
            unsafe {
                eidos_ui_layout_intrinsic(
                    ui,
                    width,
                    Some(wrapped),
                    metrics as *const _ as *mut c_void,
                    &mut out,
                    &mut size,
                )
            },
            1,
            "{}",
            ui.error.borrow()
        );
        near(size.width, width);
        (size.height, out.len)
    }

    fn drain(ui: &mut Ui) {
        assert_eq!(unsafe { eidos_ui_updates(ui, &mut Commands::default()) }, 1);
    }

    #[test]
    fn macos_selection_foreground_updates_in_place_and_resets() {
        let mut ui = fixture();
        let inherit = signal(false);
        let read = inherit.clone();
        let field = ui.input("Query", signal("draft".into()));
        field.style(move || {
            style! {foreground:0x123456ffu32,macos_inherit_selection_foreground:read.get()}
        });
        drain(&mut ui);
        assert_eq!(ui.inner.borrow().nodes[&field.id].appearance.mask, 2);
        for enabled in [true, false] {
            inherit.set(enabled);
            drain(&mut ui);
            let inner = ui.inner.borrow();
            assert_eq!(inner.outgoing.len(), 1);
            let command = &inner.outgoing[0];
            assert_eq!((command.id, command.op), (field.id, 5));
            assert_eq!(command.appearance.mask, 2 | (u32::from(enabled) << 30));
            assert_eq!(command.appearance.foreground_rgba, 0x123456ff);
            assert_eq!(inner.nodes[&field.id].text, "draft");
        }
    }

    #[test]
    fn macos_select_all_on_submit_only_updates_appearance() {
        let mut ui = fixture();
        let select = signal(false);
        let read = select.clone();
        let field = ui.input("Query", signal("draft".into()));
        field.style(move || {
            style! {foreground:0x123456ffu32,macos_inherit_selection_foreground:true,macos_select_all_on_submit:read.get()}
        });
        let calls = signal(0);
        let count = calls.clone();
        field.on_submit_with_modifiers(move |_| count.update(|n| *n += 1));
        drain(&mut ui);
        let base = 2 | (1 << 30);
        assert_eq!(ui.inner.borrow().nodes[&field.id].appearance.mask, base);
        for (expected, enabled) in [(1, true), (2, false)] {
            select.set(enabled);
            drain(&mut ui);
            {
                let inner = ui.inner.borrow();
                assert_eq!(inner.outgoing.len(), 1);
                let command = &inner.outgoing[0];
                assert_eq!((command.id, command.op), (field.id, 5));
                assert_eq!(command.appearance.mask, base | (u32::from(enabled) << 31));
            }
            assert_eq!(
                unsafe { eidos_ui_event(&mut ui, field.id, 3, Bytes::default(), 1) },
                1
            );
            assert_eq!(calls.get(), expected);
            drain(&mut ui);
            assert!(ui.inner.borrow().outgoing.is_empty());
        }
    }

    #[test]
    fn windows_inner_border_background_updates_in_place_and_resets() {
        let mut ui = fixture();
        let inside = signal(false);
        let read = inside.clone();
        let row = ui.row(Style::default(), |_| {});
        row.style(move || style! {background:0x12345678u32,border_width:1,windows_inner_border_background:read.get()});
        drain(&mut ui);
        let base = 1 | (1 << 4);
        assert_eq!(ui.inner.borrow().nodes[&row.id].appearance.mask, base);
        for active in [true, false] {
            inside.set(active);
            drain(&mut ui);
            let inner = ui.inner.borrow();
            assert_eq!(inner.outgoing.len(), 1);
            let c = &inner.outgoing[0];
            assert_eq!((c.op, c.id), (5, row.id));
            assert_eq!(c.appearance.mask, base | (u32::from(active) << 27));
        }
    }

    #[test]
    fn content_button_centers_an_inherited_glyph_across_enabled_changes() {
        let mut ui = fixture();
        let enabled = signal(true);
        let read = enabled.clone();
        let mut glyph = 0;
        let button = ui.button_content(
            "Open",
            || {},
            |ui| {
                let text = ui.decorative_text(|| "↗".into());
                text.style(|| style! {width:12,height:12,font_size:12});
                glyph = text.id;
            },
        );
        button.style(move || {
            style! {
                width:24, height:24, min_width:24, min_height:24,
                button_variant:ButtonVariant::Plain, padding_x:0, padding_y:0,
                border_width:0, foreground:0x123456ffu32, enabled:read.get()
            }
        });
        for active in [true, false, true] {
            enabled.set(active);
            let layout = frames(&mut ui, 120., 48.);
            let b = layout[&button.id];
            let g = layout[&glyph];
            assert_eq!((b.width, b.height), (24., 24.));
            assert_eq!(
                (g.x - b.x, g.y - b.y, g.width, g.height),
                (6., 6., 12., 12.)
            );
            let inner = ui.inner.borrow();
            let parent = &inner.nodes[&button.id].appearance;
            assert_eq!(parent.enabled, u8::from(active));
            assert_eq!(parent.foreground_rgba, 0x123456ff);
            assert_ne!(parent.mask & (1 << 4), 0);
            assert_eq!(parent.border_width, 0.);
            assert_eq!(inner.nodes[&glyph].appearance.mask & (1 << 1), 0);
        }
    }

    #[test]
    fn heading_and_scaling_are_opt_in_and_remeasure_retained_text() {
        let mut ui = fixture();
        let metrics = Metrics::default();
        metrics.line_height.set(16.);
        let label = ui.text(|| "Section".into());
        let glyph = ui.decorative_text(|| "◆".into());
        ui.text(|| "Body".into());
        label.accessibility_heading(1);
        glyph.windows_disable_text_scaling();
        drain(&mut ui);
        {
            let inner = ui.inner.borrow();
            let options = inner
                .outgoing
                .iter()
                .filter(|c| matches!(c.op, 54 | 55))
                .map(|c| (c.id, c.kind, c.op, c.index))
                .collect::<Vec<_>>();
            assert_eq!(options, [(label.id, 2, 54, 1), (glyph.id, 2, 55, 0)]);
            assert!(inner
                .outgoing
                .iter()
                .any(|c| c.id == label.id && c.op == 0 && c.index == 1));
        }
        intrinsic(&mut ui, 200., &metrics);
        for (op, index) in [(54, 6), (55, 0)] {
            let before = metrics.calls.get();
            if op == 54 {
                label.accessibility_heading(6);
            } else {
                label.windows_disable_text_scaling();
            }
            drain(&mut ui);
            intrinsic(&mut ui, 200., &metrics);
            assert_eq!(metrics.calls.get() > before, op == 55);
            let inner = ui.inner.borrow();
            assert_eq!(inner.outgoing.len(), 1);
            let c = &inner.outgoing[0];
            assert_eq!((c.id, c.kind, c.op, c.index), (label.id, 2, op, index));
        }
    }

    #[test]
    fn headings_reject_invalid_levels_and_decorations() {
        for level in [0, 7, 255] {
            assert!(std::panic::catch_unwind(|| {
                fixture()
                    .text(|| "Title".into())
                    .accessibility_heading(level);
            })
            .is_err());
        }
        assert!(std::panic::catch_unwind(|| {
            fixture()
                .decorative_text(|| "◆".into())
                .accessibility_heading(1);
        })
        .is_err());
    }

    #[test]
    #[should_panic(expected = "expected ui.text")]
    fn scaling_rejects_non_text_controls() {
        fixture()
            .button("Open", || {})
            .windows_disable_text_scaling();
    }

    #[test]
    fn inset_free_labels_remeasure_on_mode_changes_and_keep_identity() {
        let mut ui = fixture();
        let metrics = Metrics::default();
        metrics.line_height.set(16.);
        let mode = signal((false, false));
        let label = ui.text(|| "1 of 20".into());
        label.text_accessible_label(|| "First of twenty".into());
        let read = mode.clone();
        label.style(move || {
            let (tight, tail) = read.get();
            style! {inset_free_text:tight,character_ellipsis:tail,tabular_digits:true}
        });
        drain(&mut ui);
        intrinsic(&mut ui, 200., &metrics);
        for state in [(true, false), (true, true), (false, true), (false, false)] {
            let before = metrics.calls.get();
            mode.set(state);
            drain(&mut ui);
            intrinsic(&mut ui, 200., &metrics);
            assert!(metrics.calls.get() > before);
            let inner = ui.inner.borrow();
            assert_eq!(inner.outgoing.len(), 1);
            let c = &inner.outgoing[0];
            assert_eq!((c.op, c.id), (5, label.id));
            assert_eq!(
                c.appearance.mask,
                (1 << 21) | (u32::from(state.0) << 26) | (u32::from(state.1) << 24)
            );
            assert_eq!(inner.nodes[&label.id].text, "1 of 20");
        }
    }

    #[test]
    fn inset_free_decorations_are_noninteractive_and_keep_explicit_bounds() {
        let mut ui = fixture();
        let glyph = ui.decorative_text(|| "◆".into());
        glyph.style(|| style! {inset_free_text:true,width:18,height:18,shrink:0});
        glyph.request_focus();
        let layout = frames(&mut ui, 120., 48.);
        let frame = layout[&glyph.id];
        assert_eq!((frame.width, frame.height), (18., 18.));
        let inner = ui.inner.borrow();
        assert!(inner.nodes[&glyph.id].decorative);
        assert_eq!(inner.nodes[&glyph.id].appearance.mask, 1 << 26);
        assert!(!inner.outgoing.iter().any(|c| c.op == 13));
    }

    #[test]
    fn middle_ellipsis_retains_text_and_remeasures_when_switching_to_tail() {
        let mut ui = fixture();
        let metrics = Metrics::default();
        metrics.line_height.set(16.);
        let mode = signal(0);
        let read = mode.clone();
        let full = "東京.example.very-long-name.test";
        let label = ui.text(move || full.into());
        label.text_accessible_label(|| "Full site name".into());
        label.style(move || style! {middle_ellipsis: read.get() == 1, character_ellipsis: read.get() == 2, max_width: 96});
        drain(&mut ui);
        assert!(ui
            .inner
            .borrow()
            .outgoing
            .iter()
            .any(|c| c.id == label.id && c.op == 47 && c.text == b"Full site name"));
        intrinsic(&mut ui, 180., &metrics);
        let tail = 1u32 << 24;
        let middle = tail | (1 << 31);
        for (state, mask) in [(1, middle), (2, tail), (1, middle), (0, 0)] {
            let before = metrics.calls.get();
            mode.set(state);
            drain(&mut ui);
            intrinsic(&mut ui, 180., &metrics);
            assert!(metrics.calls.get() > before);
            let inner = ui.inner.borrow();
            assert_eq!(inner.nodes[&label.id].text, full);
            assert_eq!(inner.outgoing.len(), 1);
            let c = &inner.outgoing[0];
            assert_eq!((c.id, c.op, c.appearance.mask), (label.id, 5, mask));
        }
        assert_eq!(style! {middle_ellipsis:true}.appearance_for(4).mask, 0);
        assert_eq!(
            style! {macos_select_all_on_submit:true,character_ellipsis:true}
                .appearance_for(2)
                .mask,
            tail
        );
        assert_eq!(
            style! {middle_ellipsis:true, character_ellipsis:true}
                .appearance_for(2)
                .mask,
            middle
        );
    }

    #[test]
    fn constrained_text_preserves_the_full_value_and_spoken_name() {
        let mut ui = fixture();
        let compact = signal(true);
        let narrow = compact.clone();
        let label = ui.text(|| "１２３４５ / １２３４５６７８".into());
        label.text_accessible_label(|| "Result twelve thousand three hundred forty-five".into());
        label.style(move || style! {character_ellipsis:true,max_width:if narrow.get(){32}else{90}});
        for (state, width) in [(true, 32.), (false, 90.), (true, 32.)] {
            compact.set(state);
            let all = frames(&mut ui, 300., 200.);
            near(all[&label.id].width, width);
            let inner = ui.inner.borrow();
            let node = &inner.nodes[&label.id];
            assert_eq!(node.text, "１２３４５ / １２３４５６７８");
            assert_eq!(node.appearance.mask, 1 << 24);
            if state && inner.outgoing.iter().any(|c| c.op == 0) {
                assert!(inner
                    .outgoing
                    .iter()
                    .any(|c| c.op == 47
                        && c.text == b"Result twelve thousand three hundred forty-five"));
            } else {
                assert!(inner.outgoing.iter().all(|c| !matches!(c.op, 0 | 47)));
            }
        }
    }

    #[test]
    fn overflow_and_placeholder_reset_refresh_metrics_without_replacing_controls() {
        let mut ui = fixture();
        let metrics = Metrics::default();
        metrics.line_height.set(16.);
        let field = ui.input("Query", signal("draft".into()));
        field.plain_input(8, 4);
        let count = ui.text(|| "A changing count".into());
        let trim = signal(false);
        let tint = signal(false);
        let read = trim.clone();
        count.style(move || style! {character_ellipsis:read.get()});
        let read = tint.clone();
        field.style(move || style! {secondary_placeholder:read.get()});
        drain(&mut ui);
        intrinsic(&mut ui, 200., &metrics);
        for (read, id, bit) in [(trim, count.id, 24), (tint, field.id, 25)] {
            for enabled in [true, false] {
                let before = metrics.calls.get();
                read.set(enabled);
                drain(&mut ui);
                intrinsic(&mut ui, 200., &metrics);
                assert!(metrics.calls.get() > before);
                let inner = ui.inner.borrow();
                assert_eq!(inner.outgoing.len(), 1);
                let command = &inner.outgoing[0];
                assert_eq!(
                    (command.id, command.op, command.appearance.mask),
                    (id, 5, u32::from(enabled) << bit)
                );
                assert_eq!(inner.nodes[&field.id].text, "draft");
            }
        }
    }

    #[test]
    fn native_text_metrics_refresh_only_for_presentation_changes() {
        let mut ui = fixture();
        let metrics = Metrics::default();
        metrics.line_height.set(17.);
        let field = ui.input("Query", signal(String::new()));
        let count = ui.text(|| "1 / 12".into());
        let digits = signal(false);
        let read = digits.clone();
        count.style(move || style! {tabular_digits:read.get()});
        let mut measure = || {
            drain(&mut ui);
            intrinsic(&mut ui, 300., &metrics);
            metrics.calls.get()
        };
        let initial = measure();
        assert!(initial > 0);
        count.text_accessible_label(|| "First of twelve".into());
        assert_eq!(measure(), initial);
        field.plain_input(8, 4);
        let plain = measure();
        assert!(plain > initial);
        digits.set(true);
        let tabular = measure();
        assert!(tabular > plain);
        digits.set(false);
        assert!(measure() > tabular);
    }

    #[test]
    fn intrinsic_wraps_at_content_width_and_reuses_measurements() {
        let mut ui = fixture();
        let metrics = Metrics::default();
        metrics.line_height.set(15.);
        let text = signal("Initial");
        let content = text.clone();
        ui.column(style! {padding:10}, |ui| {
            ui.text(move || content.get().into());
        });
        drain(&mut ui);
        assert_eq!(intrinsic(&mut ui, 200., &metrics), (35., 3));
        assert_eq!(intrinsic(&mut ui, 110., &metrics), (50., 3));
        let calls = metrics.calls.get();
        assert_eq!(intrinsic(&mut ui, 110., &metrics), (50., 0));
        assert_eq!(metrics.calls.get(), calls);
        metrics.line_height.set(20.);
        assert_eq!(unsafe { eidos_ui_invalidate_measurements(&mut ui) }, 1);
        assert_eq!(intrinsic(&mut ui, 110., &metrics), (60., 3));
        metrics.line_height.set(25.);
        text.set("Changed");
        drain(&mut ui);
        assert_eq!(intrinsic(&mut ui, 110., &metrics), (70., 3));
        near(frames(&mut ui, 110., 0.)[&0].height, 0.);
        near(intrinsic(&mut ui, 110., &metrics).0, 70.);
        near(frames(&mut ui, 110., 300.)[&0].height, 300.);
    }

    #[test]
    fn hiding_a_row_shrinks_a_cached_root_at_the_same_width() {
        let mut ui = fixture();
        let metrics = Metrics::default();
        metrics.line_height.set(20.);
        let shown = signal(true);
        let visible = shown.clone();
        ui.text(|| "Always".into());
        ui.show_when(
            move || visible.get(),
            |ui| {
                ui.text(|| "Extra".into());
            },
        );
        drain(&mut ui);
        near(intrinsic(&mut ui, 180., &metrics).0, 40.);
        shown.set(false);
        drain(&mut ui);
        near(intrinsic(&mut ui, 180., &metrics).0, 20.);
    }

    #[test]
    fn intrinsic_defers_measurement_until_conditional_rows_are_applied() {
        let mut ui = fixture();
        let metrics = Metrics::default();
        metrics.line_height.set(20.);
        let viewport = ui.viewport();
        ui.text(|| "Always".into());
        ui.show_when(
            move || viewport.get().height == 0. && viewport.get().width <= 180.,
            |ui| {
                ui.text(|| "Extra".into());
            },
        );
        drain(&mut ui);
        for _ in 0..2 {
            assert_eq!(intrinsic(&mut ui, 180., &metrics), (-1., 0));
            assert_eq!(metrics.calls.get(), 0);
        }
        drain(&mut ui);
        near(intrinsic(&mut ui, 180., &metrics).0, 40.);
        assert_eq!(intrinsic(&mut ui, 181., &metrics), (-1., 0));
        drain(&mut ui);
        near(intrinsic(&mut ui, 181., &metrics).0, 20.);
    }

    #[test]
    fn grid_spans_auto_placement_and_fractional_tracks() {
        let mut ui = fixture();
        let mut ids = Vec::new();
        ui.grid(style! {width:300,gap:10,grid_columns:vec![GridTrack::points(100.),GridTrack::fraction(1.)]}, |ui| {
            let first = ui.text(|| "Spanning".into());
            first.style(|| style! {grid_column:GridPlacement::span(2)});
            ids.push(first.id);
            ids.push(ui.text(|| "Second".into()).id);
            ids.push(ui.text(|| "Third".into()).id);
        });
        let f = frames(&mut ui, 400., 300.);
        near(f[&ids[0]].width, 300.);
        near(f[&ids[1]].width, 100.);
        near(f[&ids[1]].y, 30.);
        near(f[&ids[2]].x, 110.);
        near(f[&ids[2]].width, 190.);
    }
    #[test]
    fn minmax_alignment_and_axis_padding_apply_together() {
        let mut ui = fixture();
        let mut ids = Vec::new();
        ui.row(style! {width:300,height:100,gap_x:10,padding_x:20,padding_y:10,align:Align::End,justify:Justify::Center}, |ui| {
            let first=ui.text(|| "A".into());first.style(||style!{width:200,max_width:80});ids.push(first.id);
            let second=ui.text(|| "B".into());second.style(||style!{width:20,min_width:60});ids.push(second.id);
        });
        let f = frames(&mut ui, 400., 300.);
        near(f[&ids[0]].width, 80.);
        near(f[&ids[1]].width, 60.);
        near(f[&ids[0]].x, 75.);
        near(f[&ids[1]].x, 165.);
        near(f[&ids[0]].y, 70.);
    }
    #[test]
    fn wrapping_retains_native_measurement_and_separate_row_gap() {
        let mut ui = fixture();
        let mut ids = Vec::new();
        ui.row(style! {width:140,gap_x:10,gap_y:7,wrap:Wrap::Wrap}, |ui| {
            for _ in 0..3 {
                let child = ui.text(|| "Item".into());
                child.style(|| style! {width:60});
                ids.push(child.id);
            }
        });
        let f = frames(&mut ui, 400., 300.);
        near(f[&ids[1]].x, 70.);
        near(f[&ids[1]].y, 0.);
        near(f[&ids[2]].x, 0.);
        near(f[&ids[2]].y, 27.);
        near(f[&ids[2]].height, 20.);
    }
    #[test]
    fn stack_uses_intrinsic_size_and_absolute_children_do_not_expand_it() {
        let mut ui = fixture();
        let mut ids = Vec::new();
        let stack = ui.stack(style! {width:200}, |ui| {
            let base = ui.text(|| "Base".into());
            base.style(|| style! {width:100,height:60});
            ids.push(base.id);
            let overlay = ui.text(|| "Overlay".into());
            overlay.style(
                || style! {width:80,height:30,align_self:Align::End,justify_self:Align::End},
            );
            ids.push(overlay.id);
            let badge = ui.text(|| "Badge".into());
            badge.style(|| style! {position:Position::Absolute,width:25,height:10,right:5,top:4});
            ids.push(badge.id);
        });
        let f = frames(&mut ui, 400., 300.);
        near(f[&stack.id].height, 60.);
        near(f[&ids[1]].x, 120.);
        near(f[&ids[1]].y, 30.);
        near(f[&ids[2]].x, 170.);
        near(f[&ids[2]].y, 4.);
    }
    #[test]
    fn grid_column_flow_and_more_than_sixteen_tracks() {
        let mut ui = fixture();
        let mut ids = Vec::new();
        ui.grid(style!{grid_columns:vec![GridTrack::points(50.);2],grid_rows:vec![GridTrack::points(20.);2],grid_flow:GridFlow::Column},|ui|{
            for _ in 0..3 {ids.push(ui.text(||"Item".into()).id);}
        });
        let f = frames(&mut ui, 400., 300.);
        near(f[&ids[1]].x, 0.);
        near(f[&ids[1]].y, 20.);
        near(f[&ids[2]].x, 50.);
        near(f[&ids[2]].y, 0.);
        let mut ui = fixture();
        let mut last = 0;
        ui.grid(
            style! {grid_columns:vec![GridTrack::points(10.);20]},
            |ui| {
                for _ in 0..20 {
                    last = ui.text(|| "".into()).id;
                }
            },
        );
        let f = frames(&mut ui, 400., 300.);
        near(f[&last].x, 190.);
    }
    #[test]
    fn viewport_styles_update_once_per_resize_and_keep_grid_flavor() {
        let mut ui = fixture();
        let viewport = ui.viewport();
        let runs = Rc::new(Cell::new(0));
        let count = runs.clone();
        let mut ids = Vec::new();
        let grid = ui.grid(Style::default(), |ui| {
            for _ in 0..2 {
                ids.push(ui.text(|| "Item".into()).id);
            }
        });
        grid.style(move||{count.set(count.get()+1);let size=viewport.get();style!{width:size.width,grid_columns:vec![GridTrack::fraction(1.);if size.width>=300. {2}else{1}]}});
        let f = frames(&mut ui, 400., 300.);
        assert_eq!(runs.get(), 1);
        near(f[&ids[1]].x, 200.);
        frames(&mut ui, 400., 300.);
        assert_eq!(runs.get(), 1);
        let f = frames(&mut ui, 200., 300.);
        assert_eq!(runs.get(), 2);
        near(f[&ids[1]].x, 0.);
        near(f[&ids[1]].y, 20.);
    }
    #[test]
    fn responsive_mounts_wait_for_native_updates_before_measurement() {
        let mut ui = fixture();
        let viewport = ui.viewport();
        let label_viewport = viewport.clone();
        ui.text(move || format!("Width {}", label_viewport.get().width));
        ui.show_when(
            move || viewport.get().width < 300.,
            |ui| {
                ui.text(|| "Narrow control".into());
            },
        );
        let mut commands = Commands::default();
        assert_eq!(unsafe { eidos_ui_updates(&mut ui, &mut commands) }, 1);
        let calls = Cell::new(0usize);
        unsafe extern "C" fn no_new_view(context: *mut c_void, _: u32, _: f32, _: f32) -> UiSize {
            let calls = &*(context as *const Cell<usize>);
            calls.set(calls.get() + 1);
            UiSize {
                width: 50.,
                height: 20.,
            }
        }
        let mut out = Frames::default();
        for _ in 0..2 {
            assert_eq!(
                unsafe {
                    eidos_ui_layout(
                        &mut ui,
                        200.,
                        300.,
                        Some(no_new_view),
                        &calls as *const _ as *mut c_void,
                        &mut out,
                    )
                },
                1
            );
            assert_eq!(out.len, 0);
            assert_eq!(calls.get(), 0);
        }
        assert_eq!(unsafe { eidos_ui_updates(&mut ui, &mut commands) }, 1);
        assert!(
            unsafe { std::slice::from_raw_parts(commands.data, commands.len) }
                .iter()
                .any(|c| c.op == 0 && c.kind == 2)
        );
        let f = frames(&mut ui, 200., 300.);
        let id = ui
            .inspect()
            .iter()
            .find(|n| n.text == "Narrow control")
            .unwrap()
            .id;
        near(f[&id].height, 20.);
        assert_eq!(
            unsafe {
                eidos_ui_layout(
                    &mut ui,
                    250.,
                    300.,
                    Some(no_new_view),
                    &calls as *const _ as *mut c_void,
                    &mut out,
                )
            },
            1
        );
        assert_eq!(out.len, 0);
        assert_eq!(calls.get(), 0);
        assert_eq!(unsafe { eidos_ui_updates(&mut ui, &mut commands) }, 1);
        assert!(
            unsafe { std::slice::from_raw_parts(commands.data, commands.len) }
                .iter()
                .any(|c| c.op == 2)
        );
        frames(&mut ui, 250., 300.);
    }
    #[test]
    fn keyed_grid_reorder_preserves_native_ids_and_local_state() {
        let mut ui = fixture();
        let rows = signal(vec![1u32, 2, 3]);
        let source = rows.clone();
        let mounts = Rc::new(Cell::new(0));
        let created = mounts.clone();
        ui.for_each_keyed_layout(
            Layout::Grid,
            style! {width:300,gap:10,grid_columns:vec![GridTrack::fraction(1.);2]},
            move || source.get(),
            |n| *n,
            move |ui, item| {
                created.set(created.get() + 1);
                let number = item.get();
                let taps = signal(0);
                let count = taps.clone();
                ui.text(move || format!("Item {number}: {}", count.get()));
                ui.button(format!("Choose {number}"), move || taps.update(|n| *n += 1));
            },
        );
        let button = ui
            .inspect()
            .iter()
            .find(|n| n.text == "Choose 1")
            .unwrap()
            .id;
        let wrapper = ui.inner.borrow().nodes[&button].parent.unwrap();
        assert_eq!(
            unsafe { eidos_ui_event(&mut ui, button, 0, Bytes::default(), 0) },
            1
        );
        let before = frames(&mut ui, 400., 300.);
        near(before[&wrapper].x, 0.);
        near(before[&wrapper].y, 0.);
        rows.set(vec![3, 2, 1]);
        let after = frames(&mut ui, 400., 300.);
        assert_eq!(mounts.get(), 3);
        assert!(after[&wrapper].y > 0.);
        assert_eq!(
            ui.inspect()
                .iter()
                .find(|n| n.text == "Choose 1")
                .unwrap()
                .id,
            button
        );
        assert!(ui.inspect().iter().any(|n| n.text == "Item 1: 1"));
        rows.set(vec![4, 1, 3]);
        frames(&mut ui, 400., 300.);
        assert_eq!(mounts.get(), 4);
        assert!(!ui.inspect().iter().any(|n| n.text == "Choose 2"));
        assert_eq!(
            ui.inspect()
                .iter()
                .find(|n| n.text == "Choose 1")
                .unwrap()
                .id,
            button
        );
    }
    #[test]
    fn invalid_geometry_and_track_ranges_are_rejected() {
        for style in [
            style! {gap_x:f32::NAN},
            style! {min_width:20,max_width:10},
            style! {top:f32::INFINITY},
            style! {grid_column:GridPlacement::span(0)},
            style! {grid_row:GridPlacement::at(32767,1)},
            style! {grid_columns:vec![GridTrack::fraction(-1.)]},
            style! {grid_columns:vec![GridTrack::minmax(TrackSize::Fraction(1.),TrackSize::Auto)]},
        ] {
            assert!(
                catch_unwind(AssertUnwindSafe(|| style.native(0, Layout::Grid, false))).is_err()
            );
        }
    }
    #[test]
    fn declarative_grid_and_stack_use_ordinary_native_containers() {
        let mut ui = fixture();
        ui! {ui,grid(grid_columns:vec![GridTrack::fraction(1.)]){stack(){text("Layer");}}}
        assert_eq!(ui.inspect().iter().filter(|n| n.kind == 0).count(), 2);
        assert_eq!(ui.inspect().iter().filter(|n| n.kind == 2).count(), 1);
        assert_eq!(ui.inspect().iter().filter(|n| n.kind == 10).count(), 1);
    }
}
