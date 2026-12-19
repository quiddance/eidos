use super::*;

struct Children {
    load: Box<dyn Fn() -> Vec<TreeNode>>,
    cached: OnceCell<Vec<TreeNode>>,
}

/// Keys identify nodes across the entire tree, including collapsed branches.
#[derive(Clone)]
pub struct TreeNode {
    key: String,
    label: String,
    children: Option<Rc<Children>>,
}
impl PartialEq for TreeNode {
    fn eq(&self, other: &Self) -> bool {
        self.key == other.key
            && self.label == other.label
            && match (&self.children, &other.children) {
                (None, None) => true,
                (Some(a), Some(b)) => Rc::ptr_eq(a, b),
                _ => false,
            }
    }
}
impl TreeNode {
    pub fn leaf(key: impl Into<String>, label: impl Into<String>) -> Self {
        Self {
            key: key.into(),
            label: label.into(),
            children: None,
        }
    }
    /// Loads children on first expansion and reuses them while this node lives.
    pub fn branch(
        key: impl Into<String>,
        label: impl Into<String>,
        load: impl Fn() -> Vec<TreeNode> + 'static,
    ) -> Self {
        Self {
            children: Some(Rc::new(Children {
                load: Box::new(load),
                cached: OnceCell::new(),
            })),
            ..Self::leaf(key, label)
        }
    }
}

pub struct TreeView {
    label: String,
    roots: Box<dyn Fn() -> Vec<TreeNode>>,
    selected: Signal<Option<String>>,
    expanded: Signal<BTreeSet<String>>,
}
impl TreeView {
    pub fn new(label: impl Into<String>, roots: impl Fn() -> Vec<TreeNode> + 'static) -> Self {
        Self {
            label: label.into(),
            roots: Box::new(roots),
            selected: signal(None),
            expanded: signal(BTreeSet::new()),
        }
    }
    pub fn selection(mut self, selected: Signal<Option<String>>) -> Self {
        self.selected = selected;
        self
    }
    pub fn expanded(mut self, expanded: Signal<BTreeSet<String>>) -> Self {
        self.expanded = expanded;
        self
    }
}

#[derive(Clone, PartialEq)]
struct Entry {
    key: String,
    label: String,
    depth: usize,
    branch: bool,
    open: bool,
}
fn flatten(nodes: &[TreeNode], expanded: &BTreeSet<String>) -> Vec<Entry> {
    let mut entries = Vec::new();
    let mut keys = BTreeSet::new();
    let mut pending: Vec<_> = nodes.iter().rev().map(|node| (node, 0)).collect();
    while let Some((node, depth)) = pending.pop() {
        assert!(
            valid_key(&node.key)
                && keys.insert(&node.key)
                && !node.label.trim().is_empty()
                && !node.label.contains('\0'),
            "tree nodes need unique keys and names"
        );
        let open = node.children.is_some() && expanded.contains(&node.key);
        entries.push(Entry {
            key: node.key.clone(),
            label: node.label.clone(),
            depth,
            branch: node.children.is_some(),
            open,
        });
        if let Some(children) = node.children.as_ref().filter(|_| open) {
            let children = children
                .cached
                .get_or_init(|| untrack(|| (children.load)()));
            pending.extend(children.iter().rev().map(|node| (node, depth + 1)));
        }
    }
    entries
}
fn toggle(expanded: &Signal<BTreeSet<String>>, key: &str) {
    expanded.update(|set| {
        if !set.remove(key) {
            set.insert(key.to_owned());
        }
    });
}

impl Ui {
    /// Mounts only the visible portion of the expanded hierarchy.
    pub fn tree_view(&mut self, tree: TreeView) -> VirtualList {
        let TreeView {
            label,
            roots,
            selected,
            expanded,
        } = tree;
        let roots = memo(roots);
        let open = expanded.clone();
        let entries = memo(move || roots.with(|nodes| open.with(|set| flatten(nodes, set))));
        let source = VirtualSource::memo(entries.clone(), |e| e.key.clone());
        let focus = RowFocus::default();
        let navigation = focus.clone();
        let list = self.named_virtual_list(
            label,
            style! {height:260,min_width:0},
            VirtualOptions::default(),
            source,
            move |ui, entry| {
                let node = entry.get();
                let selected = selected.clone();
                let expanded = expanded.clone();
                let entries = entries.clone();
                let navigation = navigation.clone();
                ui.row(style! {align:Align::Center}, |ui| {
                    let tokens = ui.tokens();
                    let item = entry.clone();
                    ui.column(Style::default(), |_| {}).style(move || {
                        let step = tokens.number("tree/indent").unwrap_or(16.).clamp(0., 48.);
                        style! {width:step*item.with(|v|v.depth.min(10) as f32),shrink:1}
                    });
                    let branch = entry.clone();
                    let change = expanded.clone();
                    let target = node.key.clone();
                    let title = entry.clone();
                    ui.column(style! {width:layout::button_target()}, |ui| {
                        ui.show_when(
                            move || branch.with(|v| v.branch),
                            move |ui| {
                                let key = target.clone();
                                let toggle_set = change.clone();
                                let title = title.clone();
                                let info = title.clone();
                                let arrow = ui.button_content(
                                    title.with(|v| format!("Toggle {}", v.label)),
                                    move || toggle(&toggle_set, &key),
                                    |ui| {
                                        ui.stack(style! { width:14, height:14 }, |ui| {
                                            for (name, expanded) in [("disclosure-end", false), ("disclosure-down", true)] {
                                                let entry = title.clone();
                                                ui.symbol(name, String::new()).style(move || {
                                                    let visible = entry.with(|v| v.open == expanded);
                                                    style! { width:14, height:14, opacity:if visible {1.} else {0.} }
                                                });
                                            }
                                        });
                                    },
                                );
                                arrow.item_info(move || {
                                    info.with(|v| (format!("Toggle {}", v.label), 2, v.open))
                                });
                                arrow.style(|| {
                                    style! {button_variant: ButtonVariant::Plain, padding_x: 0}
                                });
                            },
                        );
                    });
                    ui.column(style! {grow:1,shrink:1}, |ui| {
                        let read = selected.clone();
                        let write = selected.clone();
                        let current = node.key.clone();
                        let clicked = current.clone();
                        let name = entry.clone();
                        let row = ui.list_item_content(
                            node.label.clone(),
                            move || read.with(|s| s.as_ref() == Some(&current)),
                            move || write.set(Some(clicked.clone())),
                            |ui| {
                                ui.text(move || name.with(|v| v.label.clone()))
                                    .style(|| style! {shrink:1});
                            },
                        );
                        row.item_info(move || {
                            entry.with(|v| (v.label.clone(), if v.branch { 2 } else { 1 }, v.open))
                        });
                        navigation.register(node.key.clone(), &row);
                        row.navigation_keys(UP | DOWN | LEFT | RIGHT, move |key| {
                            let action = entries.with(|rows| {
                                let index = rows.iter().position(|r| r.key == node.key)?;
                                let here = &rows[index];
                                let next = match key {
                                    UP => index.checked_sub(1)?,
                                    DOWN => index + 1,
                                    LEFT if here.open => return Some(None),
                                    LEFT => {
                                        rows[..index].iter().rposition(|r| r.depth < here.depth)?
                                    }
                                    RIGHT if here.branch && !here.open => return Some(None),
                                    RIGHT
                                        if rows
                                            .get(index + 1)
                                            .is_some_and(|r| r.depth > here.depth) =>
                                    {
                                        index + 1
                                    }
                                    _ => return None,
                                };
                                Some(Some((next, rows.get(next)?.key.clone())))
                            });
                            match action {
                                Some(None) => toggle(&expanded, &node.key),
                                Some(Some((i, key))) => {
                                    selected.set(Some(key.clone()));
                                    navigation.go(i, &key);
                                }
                                None => {}
                            }
                        });
                    });
                });
            },
        );

        let _ = focus.list.set(list.clone());
        list
    }
}
