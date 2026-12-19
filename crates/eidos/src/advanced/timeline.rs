use super::*;

impl Ui {
    /// Presents events in source order with a continuous track. Supply a
    /// localized timestamp with [Ui::timeline_caption] and any native content.
    /// Use stable event keys to preserve mounted controls across insertions.
    pub fn timeline<T: Clone + PartialEq + 'static, K: Ord + Clone + 'static>(
        &mut self,
        label: impl Into<String>,
        source: VirtualSource<T, K>,
        render: impl Fn(&mut Ui, Signal<T>) + 'static,
    ) -> VirtualList {
        let scheme = self.color_scheme();
        self.named_virtual_list(
            label,
            style! { height: 260, min_width: 0 },
            VirtualOptions { estimated_height: 76., ..Default::default() },
            source,
            move |ui, event| {
                let scheme = scheme.clone();
                let tokens = ui.tokens();
                let inset = memo(move || tokens.number("timeline/gap").unwrap_or(18.).max(0.) / 2.);
                ui.row(style! { gap: 10, align: Align::Stretch }, |ui| {
                    // Empty layout nodes keep the decoration out of the tab order.
                    ui.column(style! { width: 14, min_height: 20 }, |ui| {
                        let tokens = ui.tokens();
                        ui.column(Style::default(), |_| {}).style(move || {
                            let track = tokens.color("timeline/track").unwrap_or(Color(0x80889555));
                            style! { width: 2, grow: 1, background: track, align_self: Align::Center }
                        });
                        let tokens = ui.tokens();
                        let top = inset.clone();
                        ui.column(Style::default(), |_| {}).style(move || {
                            let color = tokens.color("timeline/marker").unwrap_or_else(|| {
                                match scheme.get() {
                                    Some(ColorScheme::Dark) => Color::rgb(0x89baff),
                                    _ => Color::rgb(0x2767b6),
                                }
                            });
                            style! {
                                position: Position::Absolute, left: 2, top: top.get() + 3.,
                                width: 10, height: 10, radius: 5, background: color
                            }
                        });
                    });
                    ui.column(Style::default(), |ui| render(ui, event)).style(move || {
                        style! { grow: 1, shrink: 1, min_width: 0, padding_y: inset.get(), gap: 4 }
                    });
                });
            },
        )
    }

    /// A secondary text label for the event time or a short status.
    pub fn timeline_caption(&mut self, read: impl Fn() -> String + 'static) -> Element {
        let tokens = self.tokens();
        let text = self.text(read);
        text.style(move || {
            let mut style = Style::caption(&tokens);
            style.font_weight.get_or_insert(500);
            style.foreground = tokens.color("timeline/caption");
            if style.foreground.is_none() {
                style.opacity = Some(0.76);
            }
            style
        });
        text
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn timeline_reads_a_window_and_preserves_event_identity() {
        let mut ui = Ui::new("History", "dev.test.history", 320., 480.);
        let rows = signal(vec![(1, "Created"), (2, "Published")]);
        let view = ui.timeline(
            "History",
            VirtualSource::signal(rows.clone(), |row| row.0),
            |ui, event| {
                let caption = event.clone();
                ui.timeline_caption(move || format!("Day {}", caption.get().0));
                ui.text(move || event.get().1.into());
            },
        );
        let id = |name: &str| {
            ui.inspect()
                .into_iter()
                .find(|n| n.text == name)
                .unwrap()
                .id
        };
        let first = id("Created");
        let second = id("Published");
        rows.set(vec![(2, "Released"), (1, "Created")]);
        assert_eq!(id("Created"), first);
        assert_eq!(id("Released"), second);
        let mut theme = DesignTokens::new();
        theme.set("timeline/caption", Color::rgb(0x234567));
        theme.set("timeline/marker", Color::rgb(0xff4400));
        ui.set_tokens(theme).unwrap();
        let caption = id("Day 2");
        assert_eq!(
            ui.inner.borrow().nodes[&caption].appearance.foreground_rgba,
            0x234567ff
        );
        assert_eq!(
            ui.inner
                .borrow()
                .nodes
                .values()
                .filter(|node| node.appearance.background_rgba == 0xff4400ff)
                .count(),
            2
        );
        rows.set(Vec::new());
        view.reveal(0);
        assert_eq!(ui.inspect().len(), 2);
    }

    #[test]
    fn track_follows_measured_rows_on_a_narrow_viewport() {
        unsafe extern "C" fn measure(_: *mut c_void, _: u32, _: f32, _: f32) -> UiSize {
            UiSize {
                width: 120.,
                height: 20.,
            }
        }
        let mut ui = Ui::new("History", "dev.test.timeline", 180., 400.);
        ui.timeline(
            "Events",
            VirtualSource::new(|| 3, |i| i, |i| *i),
            |ui, row| {
                let row = row.get();
                ui.timeline_caption(move || format!("Step {row}"));
                if row == 1 {
                    ui.text(|| "More detail".into());
                }
            },
        );
        let mut settled = false;
        for _ in 0..12 {
            let mut commands = Commands::default();
            let mut frames = Frames::default();
            unsafe {
                assert_eq!(eidos_ui_updates(&mut ui, &mut commands), 1);
                assert_eq!(
                    eidos_ui_layout(
                        &mut ui,
                        180.,
                        400.,
                        Some(measure),
                        std::ptr::null_mut(),
                        &mut frames
                    ),
                    1
                );
            }
            if ui.inner.borrow().pending.is_empty() {
                settled = true;
                break;
            }
        }
        assert!(settled);
        let inner = ui.inner.borrow();
        let tracks = inner
            .nodes
            .iter()
            .filter(|(_, n)| n.appearance.background_rgba == 0x80889555)
            .map(|(id, _)| inner.previous[id])
            .collect::<Vec<_>>();
        assert_eq!(tracks.len(), 3);
        assert!(tracks[1].height > tracks[0].height);
        for pair in tracks.windows(2) {
            assert_eq!(pair[0].y + pair[0].height, pair[1].y);
        }
        for (id, _) in inner.nodes.iter().filter(|(_, n)| n.kind == 2) {
            let frame = inner.previous[id];
            assert!(frame.x >= 24. && frame.x + frame.width <= 180.);
        }
    }

    #[test]
    fn long_timeline_mounts_only_visible_events() {
        let mut ui = Ui::new("History", "dev.test.timeline", 320., 480.);
        let source = VirtualSource::new(|| 1_000_000, |i| i, |i| *i);
        let list = ui.timeline("Events", source, |ui, row| {
            ui.text(move || format!("Event {}", row.get()));
        });
        list.scroll_to_index(400_000);
        let nodes = ui.inspect();
        assert!(nodes.iter().any(|n| n.text == "Event 400000"));
        assert!(nodes.iter().filter(|n| n.kind == 2).count() < 20);
    }
}
