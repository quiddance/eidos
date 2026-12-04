//! Single-threaded dynamic dependency tracking. Callbacks may read the graph but may not mutate it.
use std::collections::{BTreeMap, BTreeSet};
pub type Id = usize;
type Compute = Box<dyn Fn(&mut Reactive) -> String>;
type Effect = Box<dyn FnMut(&mut Reactive)>;
struct Node {
    value: String,
    compute: Option<Compute>,
    effect: Option<Effect>,
    deps: BTreeMap<Id, String>,
    users: BTreeSet<Id>,
    dirty: bool,
}
#[derive(Default)]
pub struct Reactive {
    nodes: BTreeMap<Id, Node>,
    next: Id,
    tracking: Option<Id>,
    depth: usize,
    flushing: bool,
    pending: BTreeSet<Id>,
    evaluating: BTreeSet<Id>,
}
#[derive(Default)]
pub struct Scope {
    nodes: Vec<Id>,
    cleanup: Vec<Box<dyn FnOnce()>>,
}
impl Scope {
    pub fn own(&mut self, id: Id) -> Id {
        self.nodes.push(id);
        id
    }
    pub fn on_cleanup(&mut self, f: impl FnOnce() + 'static) {
        self.cleanup.push(Box::new(f));
    }
    pub fn dispose(self, g: &mut Reactive) {
        for id in self.nodes.into_iter().rev() {
            g.dispose(id);
        }
        for f in self.cleanup.into_iter().rev() {
            f();
        }
    }
}
impl Reactive {
    fn assert_mutation_allowed(&self) {
        assert!(
            self.evaluating.is_empty(),
            "reactive callbacks cannot mutate the graph"
        );
    }
    fn initialize(&mut self, id: Id) -> Id {
        self.nodes.get_mut(&id).unwrap().dirty = true;
        let result = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| self.evaluate(id)));
        if let Err(error) = result {
            self.dispose(id);
            std::panic::resume_unwind(error);
        }
        id
    }
    fn insert(&mut self, value: String, compute: Option<Compute>, effect: Option<Effect>) -> Id {
        self.assert_mutation_allowed();
        let id = self.next;
        self.next = self.next.checked_add(1).expect("reactive ID exhaustion");
        self.nodes.insert(
            id,
            Node {
                value,
                compute,
                effect,
                deps: BTreeMap::new(),
                users: BTreeSet::new(),
                dirty: false,
            },
        );
        id
    }
    pub fn signal(&mut self, value: impl Into<String>) -> Id {
        self.insert(value.into(), None, None)
    }
    pub fn computed(&mut self, f: impl Fn(&mut Self) -> String + 'static) -> Id {
        let id = self.insert(String::new(), Some(Box::new(f)), None);
        self.initialize(id)
    }
    pub fn effect(&mut self, f: impl FnMut(&mut Self) + 'static) -> Id {
        let id = self.insert(String::new(), None, Some(Box::new(f)));
        self.initialize(id)
    }
    pub fn get(&mut self, id: Id) -> String {
        self.evaluate(id);
        let value = self
            .nodes
            .get(&id)
            .expect("disposed reactive node")
            .value
            .clone();
        if let Some(reader) = self.tracking {
            assert_ne!(reader, id, "reactive cycle");
            self.nodes
                .get_mut(&reader)
                .unwrap()
                .deps
                .insert(id, value.clone());
            self.nodes.get_mut(&id).unwrap().users.insert(reader);
        }
        value
    }
    pub fn set(&mut self, id: Id, value: impl Into<String>) {
        self.assert_mutation_allowed();
        let n = self.nodes.get_mut(&id).expect("disposed reactive node");
        assert!(n.compute.is_none() && n.effect.is_none(), "not a signal");
        let value = value.into();
        if n.value == value {
            return;
        }
        n.value = value;
        self.invalidate(id);
        self.flush();
    }
    fn invalidate(&mut self, id: Id) {
        let users: Vec<_> = self.nodes[&id].users.iter().copied().collect();
        for user in users {
            let n = self.nodes.get_mut(&user).unwrap();
            if !n.dirty {
                n.dirty = true;
                if n.effect.is_some() {
                    self.pending.insert(user);
                }
                self.invalidate(user);
            }
        }
    }
    fn evaluate(&mut self, id: Id) {
        if !self.nodes.get(&id).expect("disposed reactive node").dirty {
            return;
        }
        assert!(self.evaluating.insert(id), "reactive cycle");
        let previous = self.tracking;
        self.tracking = None;
        let result = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
            let deps = self.nodes[&id].deps.clone();
            for dep in deps.keys() {
                self.evaluate(*dep);
            }
            if !deps.is_empty()
                && deps
                    .iter()
                    .all(|(dep, value)| self.nodes[dep].value == *value)
            {
                self.nodes.get_mut(&id).unwrap().dirty = false;
                return;
            }
            for dep in deps.keys() {
                self.nodes.get_mut(dep).unwrap().users.remove(&id);
            }
            self.nodes.get_mut(&id).unwrap().deps.clear();
            self.tracking = Some(id);
            let compute = self.nodes.get_mut(&id).unwrap().compute.take();
            if let Some(f) = compute {
                let value = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| f(self)));
                self.nodes.get_mut(&id).unwrap().compute = Some(f);
                match value {
                    Ok(value) => self.nodes.get_mut(&id).unwrap().value = value,
                    Err(e) => std::panic::resume_unwind(e),
                }
            }
            let effect = self.nodes.get_mut(&id).unwrap().effect.take();
            if let Some(mut f) = effect {
                let result = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| f(self)));
                self.nodes.get_mut(&id).unwrap().effect = Some(f);
                if let Err(e) = result {
                    std::panic::resume_unwind(e);
                }
            }
            self.nodes.get_mut(&id).unwrap().dirty = false;
        }));
        self.tracking = previous;
        self.evaluating.remove(&id);
        if let Err(e) = result {
            if self.nodes[&id].effect.is_some() {
                self.nodes.get_mut(&id).unwrap().dirty = false;
            }
            std::panic::resume_unwind(e);
        }
    }
    pub fn begin_batch(&mut self) {
        self.assert_mutation_allowed();
        self.depth += 1;
    }
    pub fn end_batch(&mut self) {
        self.assert_mutation_allowed();
        assert!(self.depth > 0, "unbalanced batch");
        self.depth -= 1;
        self.flush();
    }
    pub fn batch(&mut self, f: impl FnOnce(&mut Self)) {
        self.begin_batch();
        let result = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| f(self)));
        self.end_batch();
        if let Err(e) = result {
            std::panic::resume_unwind(e);
        }
    }
    fn flush(&mut self) {
        if self.depth > 0 || self.flushing {
            return;
        }
        self.flushing = true;
        let result = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
            while let Some(id) = self.pending.pop_first() {
                self.evaluate(id);
            }
        }));
        self.flushing = false;
        if let Err(e) = result {
            std::panic::resume_unwind(e);
        }
    }
    /// Disposes this node and its subscribers. IDs are never reused.
    pub fn dispose(&mut self, id: Id) {
        self.assert_mutation_allowed();
        if let Some(node) = self.nodes.remove(&id) {
            for dep in node.deps.keys() {
                if let Some(n) = self.nodes.get_mut(dep) {
                    n.users.remove(&id);
                }
            }
            self.pending.remove(&id);
            for user in node.users {
                self.dispose(user);
            }
        }
    }
    pub fn node_count(&self) -> usize {
        self.nodes.len()
    }
}
#[cfg(test)]
mod tests {
    use super::*;
    use std::{cell::RefCell, rc::Rc};
    #[test]
    fn diamond_batch_independence_disposal() {
        let mut g = Reactive::default();
        let a = g.signal("1");
        let unrelated = g.signal("x");
        let b = g.computed(move |g| format!("b{}", g.get(a)));
        let c = g.computed(move |g| format!("c{}", g.get(a)));
        let values = Rc::new(RefCell::new(Vec::new()));
        let out = values.clone();
        let e = g.effect(move |g| out.borrow_mut().push(format!("{}{}", g.get(b), g.get(c))));
        g.set(unrelated, "y");
        g.set(a, "1");
        assert_eq!(values.borrow().len(), 1);
        g.batch(|g| {
            g.set(a, "2");
            g.set(a, "3");
        });
        assert_eq!(&*values.borrow(), &["b1c1", "b3c3"]);
        g.dispose(e);
        g.set(a, "4");
        assert_eq!(values.borrow().len(), 2);
    }
    #[test]
    fn dynamic_dependencies_and_equality() {
        let mut g = Reactive::default();
        let select = g.signal("a");
        let a = g.signal("one");
        let b = g.signal("two");
        let c = g.computed(move |g| {
            if g.get(select) == "a" {
                g.get(a)
            } else {
                g.get(b)
            }
        });
        assert_eq!(g.get(c), "one");
        g.set(select, "b");
        assert_eq!(g.get(c), "two");
        assert!(!g.nodes[&a].users.contains(&c));
        let fixed = g.computed(move |g| {
            g.get(b);
            "fixed".into()
        });
        let calls = Rc::new(RefCell::new(0));
        let out = calls.clone();
        g.effect(move |g| {
            g.get(fixed);
            *out.borrow_mut() += 1;
        });
        g.set(b, "three");
        assert_eq!(*calls.borrow(), 1);
    }
    #[test]
    fn repeated_scope_reclaims_nodes() {
        let mut g = Reactive::default();
        let done = Rc::new(RefCell::new(0));
        for _ in 0..1000 {
            let mut scope = Scope::default();
            let a = scope.own(g.signal("x"));
            scope.own(g.effect(move |g| {
                g.get(a);
            }));
            let d = done.clone();
            scope.on_cleanup(move || *d.borrow_mut() += 1);
            scope.dispose(&mut g);
            assert_eq!(g.node_count(), 0);
        }
        assert_eq!(*done.borrow(), 1000);
    }
    #[test]
    fn panic_restores_tracking() {
        let mut g = Reactive::default();
        let a = g.signal("0");
        let e = g.effect(move |g| {
            assert_ne!(g.get(a), "1");
        });
        assert!(std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| g.set(a, "1"))).is_err());
        assert_eq!(g.tracking, None);
        assert!(!g.flushing);
        g.set(a, "2");
        g.dispose(e);
        g.set(a, "3");
    }
}

#[cfg(test)]
mod callback_tests {
    use super::*;
    #[test]
    fn callback_mutations_fail_before_changing_graph() {
        let mut graph = Reactive::default();
        let source = graph.signal("1");
        for action in 0..4 {
            let result = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
                graph.effect(move |g| {
                    g.get(source);
                    match action {
                        0 => g.set(source, "2"),
                        1 => g.dispose(source),
                        2 => {
                            g.signal("new");
                        }
                        _ => g.begin_batch(),
                    }
                });
            }));
            assert!(result.is_err());
            assert_eq!(graph.get(source), "1");
            assert_eq!(graph.node_count(), 1);
        }
        graph.set(source, "3");
        assert_eq!(graph.get(source), "3");
    }
}
