//! Lazily measured variable-height native lists.
use super::*;
use std::collections::HashMap;

#[repr(C)]
#[derive(Clone, Copy, Default, Debug, PartialEq)]
pub struct VirtualInfo {
    pub extent: f64,
    pub offset: f64,
    pub viewport_height: f32,
    pub item_count: u64,
}
/// Estimates apply only until native measurement. No fixed item height is required.
#[derive(Clone, Copy)]
pub struct VirtualOptions {
    pub estimated_height: f64,
    pub overscan: usize,
}
impl Default for VirtualOptions {
    fn default() -> Self {
        Self {
            estimated_height: 48.,
            overscan: 2,
        }
    }
}
/// Indexed access avoids copying or walking the dataset when the viewport scrolls.
pub(super) type KeyLocator<K> = Rc<dyn Fn(&K) -> Option<usize>>;
type RowRenderer<T> = Rc<dyn Fn(&mut Ui, Signal<T>)>;
pub struct VirtualSource<T, K> {
    pub(super) count: Rc<dyn Fn() -> usize>,
    pub(super) item: Rc<dyn Fn(usize) -> T>,
    pub(super) key: Rc<dyn Fn(&T) -> K>,
    pub(super) locate: Option<KeyLocator<K>>,
}
impl<T: 'static, K: 'static> VirtualSource<T, K> {
    /// Read reactive revision signals in `count` to invalidate a lazy provider after mutations.
    pub fn new(
        count: impl Fn() -> usize + 'static,
        item: impl Fn(usize) -> T + 'static,
        key: impl Fn(&T) -> K + 'static,
    ) -> Self {
        Self {
            count: Rc::new(count),
            item: Rc::new(item),
            key: Rc::new(key),
            locate: None,
        }
    }
    /// Restore the same visible key after filtering or reordering. Called only on data changes.
    pub fn with_locator(mut self, locate: impl Fn(&K) -> Option<usize> + 'static) -> Self {
        self.locate = Some(Rc::new(locate));
        self
    }
}
impl<T: Clone + PartialEq + 'static, K: PartialEq + 'static> VirtualSource<T, K> {
    /// A collection signal invalidates automatically. Only visible items are cloned on scroll.
    pub fn signal(items: Signal<Vec<T>>, key: impl Fn(&T) -> K + 'static) -> Self {
        let key = Rc::new(key);
        let count = items.clone();
        let item = items.clone();
        let findkey = key.clone();
        Self {
            count: Rc::new(move || count.with(Vec::len)),
            item: Rc::new(move |i| item.with(|v| v[i].clone())),
            key,
            locate: Some(Rc::new(move |k| {
                items.with(|v| v.iter().position(|item| findkey(item) == *k))
            })),
        }
    }
    /// Memo collections have the same automatic mutation tracking as signals.
    pub fn memo(items: Memo<Vec<T>>, key: impl Fn(&T) -> K + 'static) -> Self {
        let key = Rc::new(key);
        let count = items.clone();
        let item = items.clone();
        let findkey = key.clone();
        Self {
            count: Rc::new(move || count.with(Vec::len)),
            item: Rc::new(move |i| item.with(|v| v[i].clone())),
            key,
            locate: Some(Rc::new(move |k| {
                items.with(|v| v.iter().position(|item| findkey(item) == *k))
            })),
        }
    }
}
struct HeightIndex {
    len: usize,
    estimate: f64,
    actual: HashMap<usize, f64>,
    tree: HashMap<usize, f64>,
}
impl HeightIndex {
    fn new(len: usize, estimate: f64) -> Self {
        Self {
            len,
            estimate,
            actual: HashMap::new(),
            tree: HashMap::new(),
        }
    }
    fn prefix(&self, mut end: usize) -> f64 {
        let mut sum = end as f64 * self.estimate;
        while end > 0 {
            sum += self.tree.get(&end).copied().unwrap_or(0.);
            end &= end - 1;
        }
        sum
    }
    fn set(&mut self, index: usize, height: f64) {
        let previous = self.actual.insert(index, height).unwrap_or(self.estimate);
        let delta = height - previous;
        let mut i = index + 1;
        while i <= self.len {
            *self.tree.entry(i).or_default() += delta;
            i += 1usize << i.trailing_zeros();
        }
    }
    fn at(&self, offset: f64) -> usize {
        if self.len == 0 {
            return 0;
        }
        let mut index = 0;
        let mut sum = 0.;
        let mut bit = 1usize << (usize::BITS - 1 - self.len.leading_zeros());
        while bit > 0 {
            let next = index + bit;
            if next <= self.len {
                let value =
                    bit as f64 * self.estimate + self.tree.get(&next).copied().unwrap_or(0.);
                if sum + value <= offset {
                    sum += value;
                    index = next;
                }
            }
            bit >>= 1;
        }
        index.min(self.len - 1)
    }
}
pub(crate) trait VirtualDriver {
    fn viewport(&self, offset: f64, width: f32, height: f32);
    fn measured(&self, frames: &BTreeMap<u32, Frame>);
    fn scroll_to(&self, index: usize);
    fn reveal(&self, index: usize);
    fn observe_width(&self, width: Signal<f32>);
}
/// A list handle supports programmatic navigation without exposing native identifiers.
#[derive(Clone)]
pub struct VirtualList {
    driver: Weak<dyn VirtualDriver>,
    element: Element,
}
impl VirtualList {
    pub(super) fn observe_width(&self, width: Signal<f32>) {
        if let Some(driver) = self.driver.upgrade() {
            driver.observe_width(width);
        }
    }

    /// Scrolls only as far as necessary to bring the row into view.
    pub fn reveal(&self, index: usize) {
        if let Some(driver) = self.driver.upgrade() {
            driver.reveal(index)
        }
    }
    pub fn scroll_to_index(&self, index: usize) {
        if let Some(driver) = self.driver.upgrade() {
            driver.scroll_to(index);
        }
    }
    pub fn style(&self, read: impl Fn() -> Style + 'static) {
        self.element.style(read);
    }
}
struct Row<T> {
    id: u32,
    index: usize,
    value: Signal<T>,
    _scope: Scope,
}
struct State<T, K> {
    index: HeightIndex,
    rows: BTreeMap<K, Row<T>>,
    offset: f64,
    width: f32,
    height: f32,
    last: Option<VirtualInfo>,
    target: Option<usize>,
    reveal: Option<usize>,
    native_viewport: bool,
    width_signal: Option<Signal<f32>>,
    stick_to_bottom: bool,
}
struct Driver<T, K> {
    token_usage: Option<TokenUsage>,
    inner: Weak<RefCell<Inner>>,
    id: u32,
    options: VirtualOptions,
    source: VirtualSource<T, K>,
    render: RowRenderer<T>,
    state: RefCell<State<T, K>>,
}
impl<T: Clone + PartialEq + 'static, K: Ord + Clone + 'static> Driver<T, K> {
    fn set_viewport(&self, offset: f64, width: f32, height: f32, native: bool) {
        let changed_width = {
            let mut state = self.state.borrow_mut();
            let old_end = (state.index.prefix(state.index.len) - state.height as f64).max(0.);
            if native {
                // A result can be highlighted before its native viewport is
                // measured. Keep it visible until the user scrolls away.
                if state.native_viewport && (state.offset - offset).abs() > 0.5 {
                    state.reveal = None;
                }
                state.stick_to_bottom =
                    (old_end > 0. || state.stick_to_bottom) && (offset - old_end).abs() <= 0.5;
            }
            let anchor = state.index.at(offset);
            let within = offset - state.index.prefix(anchor);
            if (state.width - width).abs() > 0.01 {
                let len = state.index.len;
                state.index = HeightIndex::new(len, self.options.estimated_height);
                state.offset = state.index.prefix(anchor) + within;
            } else {
                state.offset = offset;
            }
            state.native_viewport |= native;
            let changed = (state.width != width)
                .then(|| state.width_signal.clone())
                .flatten();
            state.width = width;
            state.height = height;
            state.target = None;
            changed
        };
        // A collection can regroup its rows synchronously when its native
        // client width changes. Never hold the driver borrow across that write.
        if let Some(measured) = changed_width {
            measured.set(width);
        }
        untrack(|| self.reconcile());
    }
    fn model(&self, count: usize) {
        assert!(
            count <= 1_000_000_000,
            "virtual list count exceeds one billion"
        );
        {
            let mut state = self.state.borrow_mut();
            let anchor = state.index.at(state.offset);
            let within = state.offset - state.index.prefix(anchor);
            let key = state
                .rows
                .iter()
                .find(|(_, r)| r.index == anchor)
                .map(|(k, _)| k.clone());
            let anchor = key
                .as_ref()
                .and_then(|key| self.source.locate.as_ref().and_then(|f| f(key)))
                .unwrap_or(anchor)
                .min(count.saturating_sub(1));
            state.stick_to_bottom = false;
            state.reveal = None;
            state.index = HeightIndex::new(count, self.options.estimated_height);
            state.offset = state.index.prefix(anchor) + within;
            state.target = None;
        }
        self.reconcile();
    }
    fn reconcile(&self) {
        batch(|| self.reconcile_inner());
    }
    fn reconcile_inner(&self) {
        let Some(inner) = self.inner.upgrade() else {
            return;
        };
        let mut state = self.state.borrow_mut();
        let count = state.index.len;
        let max = (state.index.prefix(count) - state.height as f64).max(0.);
        if let Some(index) = state.reveal {
            let start = state.index.prefix(index);
            let end = state.index.prefix(index + 1);
            let height = f64::from(state.height);
            state.offset = state.offset.clamp((end - height).min(start), start);
        } else if state.stick_to_bottom {
            state.offset = max;
        }
        state.offset = state.offset.clamp(0., max);
        let first = state
            .index
            .at(state.offset)
            .saturating_sub(self.options.overscan);
        let end = if count == 0 {
            0
        } else {
            (state.index.at(state.offset + state.height as f64) + 1 + self.options.overscan)
                .min(count)
        };
        let values: Vec<_> = (first..end)
            .map(|i| {
                let value = (self.source.item)(i);
                ((self.source.key)(&value), i, value)
            })
            .collect();
        let keys: BTreeSet<_> = values.iter().map(|(key, _, _)| key.clone()).collect();
        assert_eq!(
            keys.len(),
            values.len(),
            "duplicate visible virtual-list keys"
        );
        let removed: Vec<_> = state
            .rows
            .keys()
            .filter(|key| !keys.contains(*key))
            .cloned()
            .collect();
        for key in removed {
            let row = state.rows.remove(&key).unwrap();
            remove_nodes(&inner, row.id);
            drop(row);
        }
        let mut geometry_changed = false;
        for (position, (key, index, value)) in values.into_iter().enumerate() {
            if let Some(row) = state.rows.get_mut(&key) {
                row.index = index;
                row.value.set(value);
            } else {
                let scope = Scope::detached();
                let value = signal(value);
                let mut ui = Ui::context(inner.clone(), self.id, self.token_usage.clone());
                let element = ui.create(
                    0,
                    Some(self.id),
                    Style::default(),
                    String::new(),
                    String::new(),
                    false,
                    None,
                );
                let mut row_ui = Ui::context(inner.clone(), element.id, self.token_usage.clone());
                scope.run(|| (self.render)(&mut row_ui, value.clone()));
                state.rows.insert(
                    key.clone(),
                    Row {
                        id: element.id,
                        index,
                        value,
                        _scope: scope,
                    },
                );
            }
            let row = &state.rows[&key];
            let id = row.id;
            let top = (state.index.prefix(index) - state.offset) as f32;
            let mut inner = inner.borrow_mut();
            let layout = inner.nodes[&id].layout;
            let mut style = inner.tree.style(layout).unwrap().clone();
            style.position = taffy::Position::Absolute;
            style.inset.left = taffy::LengthPercentageAuto::length(0.);
            style.inset.top = taffy::LengthPercentageAuto::length(top);
            style.size.width = Dimension::length(state.width);
            style.flex_shrink = 0.;
            if inner.tree.style(layout).unwrap() != &style {
                inner.tree.set_style(layout, style).unwrap();
                geometry_changed = true;
            }
            let parent = inner.nodes[&self.id].layout;
            let children = inner.tree.children(parent).unwrap();
            if children.get(position) != Some(&layout) {
                inner.tree.remove_child(parent, layout).unwrap();
                inner
                    .tree
                    .insert_child_at_index(parent, position, layout)
                    .unwrap();
                inner.pending.push(OwnedCommand {
                    op: 4,
                    id,
                    parent: self.id as i32,
                    index: position as u32,
                    ..Default::default()
                });
            }
        }
        let info = VirtualInfo {
            extent: state.index.prefix(count),
            offset: state.offset,
            viewport_height: state.height,
            item_count: count as u64,
        };
        if state.last != Some(info) || geometry_changed {
            state.last = Some(info);
            inner.borrow_mut().pending.push(OwnedCommand {
                op: 6,
                id: self.id,
                virtual_info: info,
                ..Default::default()
            });
        }
    }
}
impl<T: Clone + PartialEq + 'static, K: Ord + Clone + 'static> VirtualDriver for Driver<T, K> {
    fn viewport(&self, offset: f64, width: f32, height: f32) {
        self.set_viewport(offset, width, height, true);
    }
    fn measured(&self, frames: &BTreeMap<u32, Frame>) {
        let Some(viewport) = frames.get(&self.id) else {
            return;
        };
        {
            let mut state = self.state.borrow_mut();
            if !state.native_viewport
                && ((state.width - viewport.width).abs() > 0.01 || state.height != viewport.height)
            {
                let offset = state.offset;
                drop(state);
                self.set_viewport(offset, viewport.width, viewport.height, false);
                return;
            }
            let anchor = state.index.at(state.offset);
            let within = state.offset - state.index.prefix(anchor);
            let heights: Vec<_> = state
                .rows
                .values()
                .filter_map(|row| {
                    frames
                        .get(&row.id)
                        .map(|f| (row.index, f.height.max(1.) as f64))
                })
                .collect();
            let mut changed = false;
            for (index, height) in heights {
                let old = state
                    .index
                    .actual
                    .get(&index)
                    .copied()
                    .unwrap_or(state.index.estimate);
                if (old - height).abs() > 0.01 {
                    state.index.set(index, height);
                    changed = true;
                }
            }
            if !changed {
                return;
            }
            let anchor_height = state
                .index
                .actual
                .get(&anchor)
                .copied()
                .unwrap_or(state.index.estimate);
            state.offset = state.index.prefix(anchor) + within.min((anchor_height - 0.01).max(0.));
            if let Some(target) = state.target {
                state.offset = state
                    .index
                    .prefix(target.min(state.index.len.saturating_sub(1)));
            }
        }
        untrack(|| self.reconcile());
    }
    fn observe_width(&self, width: Signal<f32>) {
        let current = {
            let mut state = self.state.borrow_mut();
            state.width_signal = Some(width.clone());
            state.width
        };
        width.set(current);
    }
    fn reveal(&self, index: usize) {
        {
            let mut state = self.state.borrow_mut();
            if index >= state.index.len {
                return;
            }
            state.reveal = Some(index);
            state.target = None;
            state.stick_to_bottom = false;
            if state.index.prefix(index) >= state.offset
                && state.index.prefix(index + 1) <= state.offset + f64::from(state.height)
            {
                return;
            }
        }
        untrack(|| self.reconcile());
    }
    fn scroll_to(&self, index: usize) {
        {
            let mut state = self.state.borrow_mut();
            let index = index.min(state.index.len.saturating_sub(1));
            state.offset = state.index.prefix(index);
            state.target = Some(index);
            state.reveal = None;
            state.stick_to_bottom = false;
        }
        untrack(|| self.reconcile());
    }
}
impl Ui {
    /// Mount only the visible variable-height rows and a small overscan margin.
    #[track_caller]
    pub fn virtual_list<T: Clone + PartialEq + 'static, K: Ord + Clone + 'static>(
        &mut self,
        style: Style,
        options: VirtualOptions,
        source: VirtualSource<T, K>,
        render: impl Fn(&mut Ui, Signal<T>) + 'static,
    ) -> VirtualList {
        self.named_virtual_list("Virtual list", style, options, source, render)
    }

    /// Supplies a name for assistive technologies along with the virtual rows.
    #[track_caller]
    pub fn named_virtual_list<T: Clone + PartialEq + 'static, K: Ord + Clone + 'static>(
        &mut self,
        label: impl Into<String>,
        style: Style,
        options: VirtualOptions,
        source: VirtualSource<T, K>,
        render: impl Fn(&mut Ui, Signal<T>) + 'static,
    ) -> VirtualList {
        let label = label.into();
        assert!(!label.trim().is_empty(), "a virtual list needs a name");
        assert!(
            options.estimated_height.is_finite()
                && options.estimated_height >= 1.
                && options.estimated_height <= f32::MAX as f64 / (options.overscan as f64 + 2.),
            "virtual estimate must be positive and fit rebased native geometry"
        );
        assert!(options.overscan <= 100, "overscan exceeds 100 rows");
        let element = self.create(
            7,
            Some(self.parent),
            style,
            String::new(),
            label,
            false,
            None,
        );
        let driver = Rc::new(Driver {
            token_usage: self.token_usage.clone(),
            inner: element.inner.clone(),
            id: element.id,
            options,
            source,
            render: Rc::new(render),
            state: RefCell::new(State {
                index: HeightIndex::new(0, options.estimated_height),
                rows: BTreeMap::new(),
                offset: 0.,
                width: 320.,
                height: 480.,
                last: None,
                target: None,
                reveal: None,
                native_viewport: false,
                width_signal: None,
                stick_to_bottom: false,
            }),
        });
        let erased: Rc<dyn VirtualDriver> = driver.clone();
        self.inner
            .borrow_mut()
            .nodes
            .get_mut(&element.id)
            .unwrap()
            .virtual_state = Some(erased.clone());
        let observer = effect(move || {
            let count = (driver.source.count)();
            untrack(|| driver.model(count));
        });
        element.retain(observer);
        VirtualList {
            driver: Rc::downgrade(&erased),
            element,
        }
    }
}
/// # Safety
/// App must be live on its owning thread; the host must finish applying borrowed batches first.
#[no_mangle]
pub unsafe extern "C" fn eidos_ui_scroll(
    app: *mut Ui,
    id: u32,
    offset: f64,
    width: f32,
    height: f32,
) -> i32 {
    boundary(app, |ui| {
        if !offset.is_finite()
            || offset < 0.
            || !width.is_finite()
            || !height.is_finite()
            || width < 0.
            || height < 0.
        {
            return Err("invalid virtual viewport".into());
        }
        let driver = ui
            .inner
            .borrow()
            .nodes
            .get(&id)
            .and_then(|n| n.virtual_state.clone())
            .ok_or("not a virtual list")?;
        driver.viewport(offset, width, height);
        Ok(())
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    unsafe extern "C" fn measure(_: *mut c_void, id: u32, width: f32, _: f32) -> UiSize {
        UiSize {
            width: width.max(1.),
            height: if width < 300. {
                80.
            } else {
                20. + (id % 4) as f32 * 10.
            },
        }
    }
    fn settle(ui: &mut Ui, width: f32) {
        for _ in 0..20 {
            let mut commands = Commands::default();
            assert_eq!(unsafe { eidos_ui_updates(ui, &mut commands) }, 1);
            let mut frames = Frames::default();
            assert_eq!(
                unsafe {
                    eidos_ui_layout(
                        ui,
                        width,
                        480.,
                        Some(measure),
                        std::ptr::null_mut(),
                        &mut frames,
                    )
                },
                1
            );
            if ui.inner.borrow().pending.is_empty() {
                return;
            }
        }
        panic!("layout did not converge");
    }
    #[test]
    fn sparse_index_finds_offsets_and_uses_measured_heights() {
        let mut h = HeightIndex::new(1_000_000, 40.);
        h.set(3, 80.);
        h.set(999_999, 10.);
        assert_eq!(h.prefix(4), 200.);
        assert_eq!(h.at(199.), 3);
        assert_eq!(h.at(200.), 4);
        assert_eq!(h.at(h.prefix(h.len) - 1.), 999_999);
        assert!(h.tree.len() < 50);
    }
    #[test]
    fn million_rows_mount_only_a_window_and_remeasure_width() {
        let reads = Rc::new(Cell::new(0));
        let r = reads.clone();
        let mut ui = Ui::new("virtual", "dev.eidos.virtual", 360., 480.);
        let list = ui.virtual_list(
            Style {
                grow: 1.,
                ..Default::default()
            },
            VirtualOptions::default(),
            VirtualSource::new(
                || 1_000_000,
                move |i| {
                    r.set(r.get() + 1);
                    i
                },
                |i| *i,
            ),
            |ui, item| {
                ui.text(move || format!("Row {}", item.get()));
            },
        );
        settle(&mut ui, 360.);
        assert!(ui.inspect().len() < 100);
        assert!(reads.get() < 200);
        list.scroll_to_index(999_999);
        settle(&mut ui, 360.);
        assert!(ui.inspect().iter().any(|n| n.text == "Row 999999"));
        assert!(ui.inspect().len() < 100);
        assert!(ui
            .inner
            .borrow()
            .previous
            .values()
            .all(|f| f.y.abs() < 2000.));
        let anchor = ui
            .inner
            .borrow()
            .previous
            .values()
            .filter(|f| {
                f.y <= 0. && f.y + f.height > 0. && ui.inner.borrow().nodes[&f.id].kind == 2
            })
            .map(|f| f.id)
            .next()
            .unwrap();
        settle(&mut ui, 240.);
        assert!(ui.inspect().iter().any(|n| n.id == anchor));
        assert!(ui.inspect().len() < 100);
    }
    #[test]
    fn signal_collection_preserves_visible_key_and_local_state_on_reorder() {
        let values = signal((0..100).collect::<Vec<usize>>());
        let mounts = Rc::new(Cell::new(0));
        let m = mounts.clone();
        let mut ui = Ui::new("virtual", "dev.eidos.virtual", 360., 480.);
        let list = ui.virtual_list(
            Style {
                grow: 1.,
                ..Default::default()
            },
            VirtualOptions::default(),
            VirtualSource::signal(values.clone(), |i| *i),
            move |ui, item| {
                m.set(m.get() + 1);
                ui.text(move || format!("Key {}", item.get()));
            },
        );
        settle(&mut ui, 360.);
        list.scroll_to_index(50);
        settle(&mut ui, 360.);
        let id = ui.inspect().iter().find(|n| n.text == "Key 50").unwrap().id;
        values.update(|v| v.insert(0, 1000));
        settle(&mut ui, 360.);
        assert_eq!(
            ui.inspect().iter().find(|n| n.text == "Key 50").unwrap().id,
            id
        );
        values.update(|v| v.reverse());
        settle(&mut ui, 360.);
        assert_eq!(
            ui.inspect().iter().find(|n| n.text == "Key 50").unwrap().id,
            id
        );
        assert!(mounts.get() < 150);
    }
    #[test]
    fn repeated_scroll_disposes_rows_and_empty_source_clears_native_views() {
        let count = signal(1000);
        let live = Rc::new(Cell::new(0usize));
        let live_rows = live.clone();
        let c = count.clone();
        let mut ui = Ui::new("virtual", "dev.eidos.virtual", 360., 480.);
        let list = ui.virtual_list(
            Style {
                grow: 1.,
                ..Default::default()
            },
            VirtualOptions::default(),
            VirtualSource::new(move || c.get(), |i| i, |i| *i),
            move |ui, item| {
                live_rows.set(live_rows.get() + 1);
                let live = live_rows.clone();
                on_cleanup(move || live.set(live.get() - 1));
                ui.text(move || item.get().to_string());
            },
        );
        for index in (0..1000).step_by(23) {
            list.scroll_to_index(index);
            settle(&mut ui, 360.);
            assert!(live.get() < 40);
            assert!(ui.inspect().len() < 100);
        }
        count.set(0);
        settle(&mut ui, 360.);
        assert_eq!(live.get(), 0);
        assert_eq!(ui.inspect().len(), 2);
    }
    #[test]
    fn equal_total_height_changes_still_request_a_second_layout_pass() {
        let mut ui = Ui::new("virtual", "dev.eidos.virtual", 360., 480.);
        ui.virtual_list(
            Style {
                grow: 1.,
                ..Default::default()
            },
            VirtualOptions::default(),
            VirtualSource::new(|| 2, |i| i, |i| *i),
            |ui, item| {
                ui.text(move || item.get().to_string());
            },
        );
        settle(&mut ui, 360.);
        let driver = ui
            .inner
            .borrow()
            .nodes
            .values()
            .find_map(|n| n.virtual_state.clone())
            .unwrap();
        let mut frames = ui.inner.borrow().previous.clone();
        let rows: Vec<_> = ui
            .inner
            .borrow()
            .nodes
            .iter()
            .filter(|(_, n)| n.parent == Some(1))
            .map(|(&id, _)| id)
            .collect();
        let first = frames[&rows[0]].height;
        let second = frames[&rows[1]].height;
        frames.get_mut(&rows[0]).unwrap().height = second;
        frames.get_mut(&rows[1]).unwrap().height = first;
        ui.inner.borrow_mut().pending.clear();
        driver.measured(&frames);
        assert!(ui
            .inner
            .borrow()
            .pending
            .iter()
            .any(|command| command.op == 6));
    }
    #[test]
    fn native_client_viewport_remains_authoritative_with_scrollbar_gutter() {
        let mut ui = Ui::new("virtual", "dev.eidos.virtual", 360., 480.);
        ui.virtual_list(
            Style {
                grow: 1.,
                ..Default::default()
            },
            VirtualOptions::default(),
            VirtualSource::new(|| 1000, |i| i, |i| *i),
            |ui, item| {
                ui.text(move || item.get().to_string());
            },
        );
        settle(&mut ui, 360.);
        assert_eq!(unsafe { eidos_ui_scroll(&mut ui, 1, 0., 343., 480.) }, 1);
        settle(&mut ui, 360.);
        for node in ui
            .inner
            .borrow()
            .nodes
            .values()
            .filter(|n| n.parent == Some(1))
        {
            assert_eq!(
                ui.inner
                    .borrow()
                    .tree
                    .layout(node.layout)
                    .unwrap()
                    .size
                    .width,
                343.
            );
        }
        assert_eq!(unsafe { eidos_ui_scroll(&mut ui, 1, 0., 223., 480.) }, 1);
        settle(&mut ui, 240.);
        for node in ui
            .inner
            .borrow()
            .nodes
            .values()
            .filter(|n| n.parent == Some(1))
        {
            assert_eq!(
                ui.inner
                    .borrow()
                    .tree
                    .layout(node.layout)
                    .unwrap()
                    .size
                    .width,
                223.
            );
        }
    }
    #[test]
    fn collapsing_anchor_clamps_the_offset_inside_that_row() {
        let mut ui = Ui::new("virtual", "dev.eidos.virtual", 360., 480.);
        ui.virtual_list(
            Style {
                grow: 1.,
                ..Default::default()
            },
            VirtualOptions::default(),
            VirtualSource::new(|| 100, |i| i, |i| *i),
            |ui, item| {
                ui.text(move || item.get().to_string());
            },
        );
        settle(&mut ui, 360.);
        let driver = ui.inner.borrow().nodes[&1].virtual_state.clone().unwrap();
        let mut frames = ui.inner.borrow().previous.clone();
        let row = ui
            .inner
            .borrow()
            .nodes
            .iter()
            .find(|(_, n)| n.parent == Some(1))
            .map(|(&id, _)| id)
            .unwrap();
        frames.get_mut(&row).unwrap().height = 400.;
        driver.measured(&frames);
        driver.viewport(350., 360., 480.);
        frames.get_mut(&row).unwrap().height = 20.;
        driver.measured(&frames);
        let offset = ui
            .inner
            .borrow()
            .pending
            .iter()
            .rev()
            .find(|c| c.op == 6)
            .unwrap()
            .virtual_info
            .offset;
        assert!(offset < 20., "collapsed anchor offset {offset}");
    }
    #[test]
    fn wrapped_text_and_button_rows_fit_and_do_not_overlap() {
        unsafe extern "C" fn measure(
            context: *mut c_void,
            id: u32,
            width: f32,
            _height: f32,
        ) -> UiSize {
            let values = &*(context as *const BTreeMap<u32, (u32, usize)>);
            let (kind, len) = values[&id];
            UiSize {
                width: width.max(1.),
                height: if kind == 3 {
                    34.
                } else {
                    ((len as f32 * 7.) / width.max(1.)).ceil() * 17.
                },
            }
        }
        fn check(ui: &mut Ui, width: f32) {
            for _ in 0..30 {
                let mut commands = Commands::default();
                assert_eq!(unsafe { eidos_ui_updates(ui, &mut commands) }, 1);
                let data: BTreeMap<_, _> = ui
                    .inspect()
                    .iter()
                    .map(|n| (n.id, (n.kind, n.text.len())))
                    .collect();
                let mut frames = Frames::default();
                assert_eq!(
                    unsafe {
                        eidos_ui_layout(
                            ui,
                            width,
                            480.,
                            Some(measure),
                            &data as *const _ as *mut c_void,
                            &mut frames,
                        )
                    },
                    1
                );
                if ui.inner.borrow().pending.is_empty() {
                    break;
                }
            }
            assert!(
                ui.inner.borrow().pending.is_empty(),
                "row measurement did not settle"
            );
            let inner = ui.inner.borrow();
            let mut rows: Vec<_> = inner
                .nodes
                .iter()
                .filter(|(_, n)| n.parent == Some(1))
                .map(|(&id, _)| inner.previous[&id])
                .collect();
            rows.sort_by(|a, b| a.y.total_cmp(&b.y));
            for pair in rows.windows(2) {
                assert!(
                    pair[0].y + pair[0].height <= pair[1].y + 0.01,
                    "rows overlap: {:?}",
                    pair
                );
            }
            for (&id, node) in &inner.nodes {
                if let Some(parent) = node.parent {
                    if inner.nodes[&parent].parent == Some(1) {
                        let child = inner.previous[&id];
                        let row = inner.previous[&parent];
                        assert!(
                            child.y + child.height <= row.y + row.height + 0.01,
                            "child {:?} exceeds row {:?}",
                            child,
                            row
                        );
                    }
                }
            }
        }
        let expanded = signal(false);
        let e = expanded.clone();
        let mut ui = Ui::new("rows", "dev.eidos.rows", 360., 480.);
        ui.virtual_list(
            Style {
                grow: 1.,
                ..Default::default()
            },
            VirtualOptions::default(),
            VirtualSource::new(|| 1000, |i| i, |i| *i),
            move |ui, item| {
                let expanded = e.clone();
                ui.text(move || {
                    "Variable height native row. "
                        .repeat(item.get() % 4 + 1 + if expanded.get() { 8 } else { 0 })
                })
                .style(|| Style {
                    padding: 4.,
                    font_size: Some(14.),
                    ..Default::default()
                });
                ui.button("Expand / collapse record", || {});
            },
        );
        check(&mut ui, 360.);
        expanded.set(true);
        check(&mut ui, 360.);
        check(&mut ui, 240.);
    }
    #[test]
    fn native_end_tracks_unknown_tall_rows_then_expansion_and_resize() {
        unsafe extern "C" fn tall(context: *mut c_void, _: u32, _: f32, _: f32) -> UiSize {
            UiSize {
                width: 200.,
                height: *(context as *const f32),
            }
        }
        fn settle_tall(ui: &mut Ui, height: f32, width: f32) {
            for _ in 0..50 {
                let mut commands = Commands::default();
                assert_eq!(unsafe { eidos_ui_updates(ui, &mut commands) }, 1);
                let mut frames = Frames::default();
                assert_eq!(
                    unsafe {
                        eidos_ui_layout(
                            ui,
                            width,
                            480.,
                            Some(tall),
                            &height as *const _ as *mut c_void,
                            &mut frames,
                        )
                    },
                    1
                );
                if ui.inner.borrow().pending.is_empty() {
                    return;
                }
            }
            panic!("tall list did not settle");
        }
        fn end_info(ui: &Ui) -> VirtualInfo {
            let inner = ui.inner.borrow();
            inner
                .outgoing
                .iter()
                .rev()
                .find(|c| c.op == 6)
                .unwrap()
                .virtual_info
        }
        let mut fitting = Ui::new("fit", "dev.eidos.fit", 360., 480.);
        fitting.virtual_list(
            Style {
                grow: 1.,
                ..Default::default()
            },
            VirtualOptions::default(),
            VirtualSource::new(|| 2, |i| i, |i| *i),
            |ui, item| {
                ui.text(move || item.get().to_string());
            },
        );
        assert_eq!(
            unsafe { eidos_ui_scroll(&mut fitting, 1, 0., 360., 480.) },
            1
        );
        settle_tall(&mut fitting, 1000., 360.);
        assert_eq!(
            end_info(&fitting).offset,
            0.,
            "Initially fitting list must stay at its beginning"
        );
        let mut ui = Ui::new("end", "dev.eidos.end", 360., 480.);
        ui.virtual_list(
            Style {
                grow: 1.,
                ..Default::default()
            },
            VirtualOptions::default(),
            VirtualSource::new(|| 50, |i| i, |i| *i),
            |ui, item| {
                ui.text(move || format!("Row {}", item.get()));
            },
        );
        settle_tall(&mut ui, 1000., 360.);
        let info = end_info(&ui);
        assert_eq!(
            unsafe { eidos_ui_scroll(&mut ui, 1, info.extent - 480., 360., 480.) },
            1
        );
        settle_tall(&mut ui, 1000., 360.);
        assert!(ui.inspect().iter().any(|n| n.text == "Row 49"));
        let info = end_info(&ui);
        assert!(
            (info.offset - (info.extent - 480.)).abs() < 0.01,
            "native End lost bottom anchor: {:?}",
            info
        );
        for height in [1500., 100.] {
            assert_eq!(unsafe { eidos_ui_invalidate_measurements(&mut ui) }, 1);
            settle_tall(&mut ui, height, 360.);
            let info = end_info(&ui);
            assert!((info.offset - (info.extent - 480.)).abs() < 0.01);
        }
        let info = end_info(&ui);
        assert_eq!(
            unsafe { eidos_ui_scroll(&mut ui, 1, info.offset, 240., 480.) },
            1
        );
        settle_tall(&mut ui, 1000., 240.);
        let info = end_info(&ui);
        assert!((info.offset - (info.extent - 480.)).abs() < 0.01);
        assert_eq!(unsafe { eidos_ui_scroll(&mut ui, 1, 0., 240., 480.) }, 1);
        settle_tall(&mut ui, 1000., 240.);
        assert_eq!(
            end_info(&ui).offset,
            0.,
            "Home must release bottom anchoring"
        );
    }
    #[test]
    fn model_reorder_at_bottom_preserves_the_visible_key_instead_of_sticking_to_end() {
        let values = signal((0..100usize).collect::<Vec<_>>());
        let mut ui = Ui::new("reorder", "dev.eidos.reorder", 360., 480.);
        ui.virtual_list(
            Style {
                grow: 1.,
                ..Default::default()
            },
            VirtualOptions::default(),
            VirtualSource::signal(values.clone(), |i| *i),
            |ui, item| {
                ui.text(move || format!("Key {}", item.get()));
            },
        );
        settle(&mut ui, 360.);
        let info = ui
            .inner
            .borrow()
            .outgoing
            .iter()
            .rev()
            .find(|c| c.op == 6)
            .unwrap()
            .virtual_info;
        assert_eq!(
            unsafe { eidos_ui_scroll(&mut ui, 1, info.extent - 480., 360., 480.) },
            1
        );
        settle(&mut ui, 360.);
        let anchor = ui
            .inner
            .borrow()
            .nodes
            .iter()
            .find_map(|(&id, n)| {
                let f = ui.inner.borrow().previous[&id];
                (n.kind == 2 && f.y <= 0. && f.y + f.height > 0.).then_some(id)
            })
            .unwrap();
        values.update(|rows| rows.reverse());
        settle(&mut ui, 360.);
        assert!(ui.inspect().iter().any(|n| n.id == anchor));
        let frame = ui.inner.borrow().previous[&anchor];
        assert!(
            frame.y <= 0. && frame.y + frame.height > 0.,
            "Stable-key anchor left viewport after reorder"
        );
    }
}
