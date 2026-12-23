//! Searchable selection, commands and virtualized collections.
use super::*;
use std::cell::OnceCell;
mod collection;
pub use collection::*;
mod search;
mod timeline;
pub use search::*;
mod tree;
pub use tree::*;
mod table;
pub use table::*;

const UP: u8 = 1;
const DOWN: u8 = 2;
const LEFT: u8 = 4;
const RIGHT: u8 = 8;

pub(super) struct KeyBinding {
    mask: u8,
    invoke: Rc<dyn Fn(u8)>,
}

pub(super) fn key_event(ui: &Ui, id: u32, text: Bytes, key: u8) -> Result<(), String> {
    if text.len != 0 || !matches!(key, UP | DOWN | LEFT | RIGHT) {
        return Err("invalid navigation direction".into());
    }
    let inner = ui.inner.borrow();
    let Some(binding) = inner.navigation_keys.get(&id) else {
        return Ok(());
    };
    if binding.mask & key == 0 || inner.dispatcher.is_closing() {
        return Ok(());
    }
    let mut current = Some(id);
    while let Some(node) = current.and_then(|id| inner.nodes.get(&id)) {
        if node.appearance.mask & 128 != 0 && node.appearance.enabled == 0 {
            return Ok(());
        }
        current = node.parent;
    }
    let invoke = binding.invoke.clone();
    drop(inner);
    invoke(key);
    Ok(())
}

impl Element {
    fn navigation_keys(&self, mask: u8, invoke: impl Fn(u8) + 'static) {
        let Some(inner) = self.inner.upgrade() else {
            return;
        };
        let mut inner = inner.borrow_mut();
        let id = self.id;
        let kind = inner.nodes[&id].kind;
        inner.navigation_keys.insert(
            id,
            KeyBinding {
                mask,
                invoke: Rc::new(invoke),
            },
        );
        inner.pending.push(OwnedCommand {
            op: 40,
            id,
            kind,
            index: mask as u32,
            ..Default::default()
        });
    }
    /// Keep a content button's spoken name in sync with its visible value.
    pub fn button_accessible_label(&self, read: impl Fn() -> String + 'static) {
        if let Some(inner) = self.inner.upgrade() {
            assert_eq!(inner.borrow().nodes[&self.id].kind, CONTENT_BUTTON);
        }
        self.item_info(move || (read(), 3, false));
    }

    fn item_info(&self, read: impl Fn() -> (String, u32, bool) + 'static) {
        let weak = self.inner.clone();
        let id = self.id;
        let mut previous = None;
        self.retain(effect(move || {
            let value = read();
            if previous.as_ref() == Some(&value) {
                return;
            }
            previous = Some(value.clone());
            let (label, index, checked) = value;
            assert!(
                !label.contains('\0') && !label.trim().is_empty(),
                "an item needs an accessible name"
            );
            if let Some(inner) = weak.upgrade() {
                let mut inner = inner.borrow_mut();
                let Some(node) = inner.nodes.get_mut(&id) else {
                    return;
                };
                node.label.clone_from(&label);
                inner.pending.push(OwnedCommand {
                    op: 41,
                    id,
                    kind: CONTENT_BUTTON,
                    label,
                    index,
                    checked,
                    ..Default::default()
                });
            }
        }));
    }
}

#[derive(Clone, Default)]
struct RowFocus {
    list: Rc<OnceCell<VirtualList>>,
    targets: Rc<RefCell<BTreeMap<String, Element>>>,
}
impl RowFocus {
    fn register(&self, key: String, button: &Element) {
        self.targets
            .borrow_mut()
            .insert(key.clone(), button.clone());
        let targets = Rc::downgrade(&self.targets);
        on_cleanup(move || {
            if let Some(targets) = targets.upgrade() {
                targets.borrow_mut().remove(&key);
            }
        });
    }
    fn go(&self, index: usize, key: &str) {
        if let Some(list) = self.list.get() {
            list.reveal(index);
        }
        if let Some(button) = self.targets.borrow().get(key) {
            button.request_focus();
        }
    }
}

fn valid_key(key: &str) -> bool {
    !key.is_empty() && !key.contains('\0')
}

#[cfg(test)]
mod tests;
