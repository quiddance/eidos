//! Place an absolute sibling after Taffy has measured the anchor and its content.
use super::*;

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub enum AnchorSide {
    Above,
    #[default]
    Below,
    Left,
    Right,
}

#[derive(Clone, Copy)]
pub(super) struct Anchor {
    pub(super) id: u32,
    pub(super) side: AnchorSide,
    pub(super) gap: f32,
}

impl Anchor {
    pub(super) fn place(self, parent: Frame, frames: &BTreeMap<u32, Frame>, frame: &mut Frame) {
        let target = frames[&self.id];
        let vertical = matches!(self.side, AnchorSide::Above | AnchorSide::Below);
        let before = matches!(self.side, AnchorSide::Above | AnchorSide::Left);
        let axis = |start: f32, extent: f32, origin: f32, size: f32, length: f32, main: bool| {
            let offset = origin - start;
            let position = if main {
                let leading = offset - self.gap;
                let trailing = extent - offset - size - self.gap;
                let prefer_leading = if before {
                    leading >= length || leading >= trailing
                } else {
                    trailing < length && leading > trailing
                };
                if prefer_leading {
                    leading - length
                } else {
                    offset + size + self.gap
                }
            } else {
                offset + (size - length) / 2.
            };
            start + position.clamp(0., (extent - length).max(0.))
        };
        frame.x = axis(
            parent.x,
            parent.width,
            target.x,
            target.width,
            frame.width,
            !vertical,
        );
        frame.y = axis(
            parent.y,
            parent.height,
            target.y,
            target.height,
            frame.height,
            vertical,
        );
    }
}

impl Ui {
    /// Positions an out-of-flow column next to an earlier sibling. The column
    /// flips sides when the requested side lacks space and shifts toward the
    /// parent's bounds. Keep its content within the size of the parent.
    /// This only places views. Use the platform menu or dialog APIs for native
    /// presentation, focus management, and dismissal.
    #[track_caller]
    pub fn anchored(
        &mut self,
        target: &Element,
        side: AnchorSide,
        gap: f32,
        build: impl FnOnce(&mut Ui),
    ) -> Element {
        assert!(gap.is_finite() && gap >= 0., "invalid anchor gap");
        assert!(
            target.inner.ptr_eq(&Rc::downgrade(&self.inner))
                && self
                    .inner
                    .borrow()
                    .nodes
                    .get(&target.id)
                    .is_some_and(|node| node.parent == Some(self.parent)),
            "anchor must be a mounted sibling"
        );
        let overlay = self.column(style! {position: Position::Absolute}, |_| {});
        self.inner.borrow_mut().anchors.insert(
            overlay.id,
            Anchor {
                id: target.id,
                side,
                gap,
            },
        );
        build(&mut Ui::context(
            self.inner.clone(),
            overlay.id,
            self.token_usage.clone(),
        ));
        overlay
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn follows_anchor_flips_at_edges_and_positions_descendants() {
        let mut ui = Ui::new("Anchor", "dev.test.anchor", 200., 140.);
        let x = signal(168.);
        let left = x.clone();
        let target = ui.button("Menu", || {});
        target.style(move || style! {position: Position::Absolute, left: left.get(), top: 108., width: 30., height: 24.});
        let overlay = ui.anchored(&target, AnchorSide::Below, 4., |ui| {
            ui.style(|| style! {width: 90., height: 32., padding: 4});
            ui.icon(Icon::Add);
        });
        let icon = ui
            .inspect()
            .into_iter()
            .find(|n| n.kind == ICON)
            .unwrap()
            .id;
        let mut layout = |height| {
            assert_eq!(
                unsafe { eidos_ui_updates(&mut ui, &mut Commands::default()) },
                1
            );
            let mut frames = Frames::default();
            assert_eq!(
                unsafe {
                    eidos_ui_layout(
                        &mut ui,
                        200.,
                        height,
                        None,
                        std::ptr::null_mut(),
                        &mut frames,
                    )
                },
                1
            );
            let inner = ui.inner.borrow();
            let panel = inner.previous[&overlay.id];
            let child = inner.previous[&icon];
            assert_eq!((child.x, child.y), (panel.x + 4., panel.y + 4.));
            (panel.x, panel.y)
        };
        assert_eq!(layout(140.), (110., 72.));
        x.set(20.);
        assert_eq!(layout(200.), (0., 136.));
    }

    #[test]
    #[should_panic(expected = "mounted sibling")]
    fn rejects_foreign_anchor_even_when_ids_collide() {
        let mut a = Ui::new("A", "dev.test.a", 100., 100.);
        let mut b = Ui::new("B", "dev.test.b", 100., 100.);
        let button = a.button("A", || {});
        b.button("B", || {});
        b.anchored(&button, AnchorSide::Left, 0., |_| {});
    }
}
