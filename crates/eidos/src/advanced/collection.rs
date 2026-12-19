use super::*;

/// Item width and gaps use logical units. The height estimate and overscan are per row.
#[derive(Clone, Copy, Debug)]
pub struct CollectionOptions {
    pub min_item_width: f32,
    pub gap: f32,
    pub estimated_height: f64,
    pub overscan: usize,
}

impl Default for CollectionOptions {
    fn default() -> Self {
        Self {
            min_item_width: 140.,
            gap: 12.,
            estimated_height: 120.,
            overscan: 2,
        }
    }
}

#[derive(Clone, PartialEq)]
struct Band<T> {
    first: usize,
    items: Vec<T>,
    last: bool,
}

impl Ui {
    /// A responsive grid that mounts visible rows plus overscan. The renderer
    /// receives the current item signal. Keep persistent selection in your
    /// model by item key, since cells may move between rows on resize.
    ///
    /// `collection/min-item-width` and `collection/gap` override the options.
    /// The returned virtual list navigates by row index.
    pub fn collection_view<T: Clone + PartialEq + 'static, K: Ord + Clone + 'static>(
        &mut self,
        label: impl Into<String>,
        options: CollectionOptions,
        source: VirtualSource<T, K>,
        render: impl Fn(&mut Ui, Signal<T>) + 'static,
    ) -> VirtualList {
        assert!(options.min_item_width.is_finite() && options.min_item_width > 0.);
        assert!(options.gap.is_finite() && options.gap >= 0.);
        let width = signal(320.);
        let tokens = self.tokens();
        let gap = memo(move || {
            tokens
                .number("collection/gap")
                .filter(|n| *n >= 0.)
                .unwrap_or(options.gap)
        });
        let tokens = self.tokens();
        let space = gap.clone();
        let measured = width.clone();
        let columns = memo(move || {
            let minimum = tokens
                .number("collection/min-item-width")
                .filter(|n| *n > 0.)
                .unwrap_or(options.min_item_width);
            let gap = f64::from(space.get());
            // Taffy's explicit grid uses signed 16-bit line indices.
            let available = f64::from(measured.get());
            (((available + gap) / (f64::from(minimum) + gap)).floor() as usize)
                .clamp(1, i16::MAX as usize - 1)
        });

        let VirtualSource {
            count,
            item,
            key,
            locate,
        } = source;
        let first_key = key.clone();
        let count_snapshot = Rc::new(Cell::new(0));
        let total = count_snapshot.clone();
        let row_width = columns.clone();
        let items_per_row = columns.clone();
        let locate_width = columns.clone();
        let rows = VirtualSource::new(
            move || {
                let len = count();
                count_snapshot.set(len);
                len.div_ceil(row_width.get())
            },
            move |row| {
                let n = items_per_row.get();
                let first = n * row;
                let end = first.saturating_add(n).min(total.get());
                Band {
                    first,
                    items: (first..end).map(|i| item(i)).collect(),
                    last: end == total.get(),
                }
            },
            move |band: &Band<T>| (first_key(&band.items[0]), band.first),
        )
        .with_locator(move |(key, index)| {
            let first = locate.as_ref().and_then(|find| find(key)).unwrap_or(*index);
            Some(first / locate_width.get())
        });

        let render = Rc::new(render);
        let list = self.named_virtual_list(
            label,
            style! {height:260, min_width:0},
            VirtualOptions {
                estimated_height: options.estimated_height,
                overscan: options.overscan,
            },
            rows,
            move |ui, band| {
                let read = band.clone();
                let key = key.clone();
                let render = render.clone();
                let grid = ui.for_each_keyed_layout(
                    Layout::Grid,
                    Style::default(),
                    move || read.with(|row| row.items.clone()),
                    move |value| key(value),
                    move |ui, value| render(ui, value),
                );
                let tracks = columns.clone();
                let spacing = gap.clone();
                grid.style(move || {
                    let n = tracks.get();
                    style! {grid_columns:vec![GridTrack::fraction(1.);n], gap_x:spacing.get()}
                });
                let spacing = gap.clone();
                ui.column(Style::default(), |_| {}).style(move || {
                    let last = band.with(|b| b.last);
                    style! {height:if last {0.} else {spacing.get()}}
                });
            },
        );
        list.observe_width(width);
        list
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    unsafe extern "C" fn measure(_: *mut c_void, _: u32, _: f32, _: f32) -> UiSize {
        UiSize {
            width: 40.,
            height: 40.,
        }
    }

    fn layout(ui: &mut Ui, width: f32) -> BTreeMap<String, Frame> {
        for _ in 0..20 {
            let mut updates = Commands::default();
            let mut frames = Frames::default();
            unsafe {
                assert_eq!(eidos_ui_updates(ui, &mut updates), 1);
                assert_eq!(
                    eidos_ui_layout(
                        ui,
                        width,
                        280.,
                        Some(measure),
                        std::ptr::null_mut(),
                        &mut frames
                    ),
                    1,
                    "{}",
                    ui.error.borrow()
                );
            }
            if ui.inner.borrow().pending.is_empty() {
                let inner = ui.inner.borrow();
                return inner
                    .nodes
                    .iter()
                    .filter(|(_, node)| node.kind == 2)
                    .map(|(id, node)| (node.text.clone(), inner.previous[id]))
                    .collect();
            }
        }
        panic!("collection layout did not settle")
    }

    fn options() -> CollectionOptions {
        CollectionOptions {
            min_item_width: 100.,
            gap: 10.,
            estimated_height: 50.,
            overscan: 1,
        }
    }

    #[test]
    fn responsive_rows_keep_empty_tracks_and_react_to_theme_and_source() {
        let mut ui = Ui::new("Grid", "dev.test.grid", 340., 280.);
        let items = signal(vec![1, 2, 3, 4, 5]);
        ui.collection_view(
            "Gallery",
            options(),
            VirtualSource::signal(items.clone(), |v| *v),
            |ui, value| {
                ui.text(move || value.get().to_string());
            },
        );
        let frames = layout(&mut ui, 320.);
        assert_eq!(frames["1"].width, 100.);
        assert_eq!(frames["3"].x, 220.);
        assert_eq!(frames["4"].x, 0.);
        assert_eq!(frames["4"].y, 50.);
        assert_eq!(frames["4"].width, 100.);
        let frames = layout(&mut ui, 210.);
        assert_eq!(frames["3"].y, 50.);
        let mut theme = DesignTokens::new();
        theme.set("collection/min-item-width", 60.);
        theme.set("collection/gap", 15.);
        ui.set_tokens(theme).unwrap();
        let frames = layout(&mut ui, 210.);
        assert_eq!(frames["3"].x, 150.);
        assert_eq!(frames["4"].y, 55.);
        items.set(vec![2, 3]);
        let frames = layout(&mut ui, 210.);
        assert_eq!(frames.len(), 2);
        assert_eq!(frames["2"].x, 0.);
        items.set(vec![]);
        assert!(layout(&mut ui, 210.).is_empty());
    }

    #[test]
    fn locator_keeps_the_visible_item_when_the_dataset_is_reordered() {
        let mut ui = Ui::new("Grid", "dev.test.grid", 320., 280.);
        let items = signal((0..100).collect::<Vec<_>>());
        let list = ui.collection_view(
            "Gallery",
            options(),
            VirtualSource::signal(items.clone(), |item| *item),
            |ui, item| {
                ui.text(move || item.get().to_string());
            },
        );
        layout(&mut ui, 320.);
        list.scroll_to_index(20);
        assert_eq!(layout(&mut ui, 320.)["60"].y, 0.);
        items.update(|items| items.reverse());
        assert_eq!(layout(&mut ui, 320.)["60"].y, 0.);
    }

    #[test]
    fn lazy_grid_follows_local_width_and_keeps_anchor_after_reflow() {
        let mut ui = Ui::new("Grid", "dev.test.grid", 720., 280.);
        let width = signal(320.);
        let size = width.clone();
        let reads = Rc::new(Cell::new(0));
        let calls = reads.clone();
        let source = VirtualSource::new(
            || 1_000_000,
            move |i| {
                calls.set(calls.get() + 1);
                i
            },
            |v| *v,
        );
        let list = ui.collection_view("Gallery", options(), source, |ui, value| {
            ui.text(move || value.get().to_string());
        });
        list.style(move || style! {width:size.get(),height:160});
        layout(&mut ui, 720.);
        list.scroll_to_index(100);
        let before = layout(&mut ui, 720.);
        assert_eq!(before["300"].y, 0.);
        width.set(210.);
        let after = layout(&mut ui, 720.);
        assert_eq!(after["300"].y, 0.);
        assert_eq!(after["301"].x, 110.);
        assert!(after.len() < 24);
        assert!(reads.get() < 500);
    }
}
