use super::gallery::{Browser, Page};
use super::*;
use eidos::{signal, untrack, Bytes, Signal};
use std::{cell::RefCell, collections::BTreeMap, panic::catch_unwind};

type Values = BTreeMap<String, String>;
type ReadField = Box<dyn Fn(&mut Values)>;

#[derive(Default)]
pub struct Fields {
    saved: Values,
    reads: Vec<ReadField>,
}
impl Fields {
    pub(crate) fn add<T: Clone + PartialEq + 'static>(
        &mut self,
        name: &str,
        value: Signal<T>,
        encode: fn(T) -> String,
        decode: impl FnOnce(&str) -> Option<T>,
    ) {
        let key = format!("{name}:{}", std::any::type_name::<T>());
        let initial = untrack(|| value.get());
        if let Some(v) = self.saved.remove(&key).as_deref().and_then(decode) {
            value.set(v);
        }
        self.reads.push(Box::new(move |out| {
            let current = value.get();
            if current != initial {
                out.insert(key.clone(), encode(current));
            }
        }));
    }
}

#[derive(Default, serde::Serialize, serde::Deserialize)]
struct State {
    group: String,
    component: String,
    id: Option<String>,
    unique: bool,
    variant: Option<String>,
    theme: Option<String>,
    expanded: bool,
    query: String,
    #[serde(default)]
    inspector: Inspector,
    #[serde(default)]
    page: Page,
    #[serde(default)]
    token_filter: String,
    values: Values,
}
#[derive(Default)]
struct Session {
    owner: Rc<()>,
    pending: Option<State>,
    snapshot: Option<Box<dyn Fn() -> (Selection, State)>>,
    active: Option<Selection>,
    fields: Fields,
    inspector: Option<Signal<Inspector>>,
}
thread_local! {
    static SESSION:RefCell<Session> = RefCell::default();
    static OUTPUT:RefCell<Vec<u8>> = RefCell::default();
}

fn named<'a>(book: &'a Gallery, name: &'a str) -> impl Iterator<Item = (usize, usize)> + 'a {
    book.collections
        .iter()
        .enumerate()
        .flat_map(move |(g, group)| {
            group
                .components
                .iter()
                .enumerate()
                .filter_map(move |(c, item)| (item.name == name).then_some((g, c)))
        })
}

fn resolve(book: &Gallery, state: &State) -> (Selection, bool) {
    let group = book.collections.iter().position(|g| g.name == state.group);
    let found = if let Some(id) = &state.id {
        book.collections.iter().enumerate().find_map(|(g, group)| {
            group
                .components
                .iter()
                .position(|c| c.id.as_ref() == Some(id))
                .map(|c| (g, c))
        })
    } else {
        let mut matches = named(book, &state.component);
        let first = matches.next();
        if state.unique && matches.next().is_none() {
            first
        } else {
            named(book, &state.component).find(|(g, _)| Some(*g) == group)
        }
    };
    let (group, component) = found.unwrap_or((group.unwrap_or(0), 0));
    let mut selection = Selection {
        group,
        component,
        variant: Some(0),
        reset: 0,
    };
    if found.is_none() {
        return (selection, false);
    }
    let variants = &book.collections[group].components[component].variants;
    if let Some(name) = &state.variant {
        if let Some(i) = variants.iter().position(|v| &v.name == name) {
            selection.variant = Some(i);
            return (selection, true);
        }
    } else if variants.len() > 1 {
        selection.variant = None;
    }
    (selection, false)
}

// The registered callback is owned by this UI, including in direct builders
// where no enclosing reactive scope exists.
pub(super) fn attach(ui: &Ui) {
    struct Owner(std::rc::Weak<()>);
    impl Drop for Owner {
        fn drop(&mut self) {
            if self.0.upgrade().is_some() {
                let _ = SESSION.try_with(|session| session.take());
                let _ = OUTPUT.try_with(|output| output.take());
            }
        }
    }
    let owner = Owner(SESSION.with_borrow(|live| Rc::downgrade(&live.owner)));
    ui.on_lifecycle(move |_| {
        let _ = &owner;
    });
}

pub(super) fn begin(book: &Gallery) -> (Selection, bool, String, usize, Browser) {
    SESSION.with_borrow_mut(|live| {
        let state = std::mem::take(live).pending.unwrap_or_default();
        let (selected, compatible) = resolve(book, &state);
        let theme = book
            .themes
            .iter()
            .position(|(n, _)| Some(n) == state.theme.as_ref())
            .unwrap_or(0);
        live.active = Some(selected);
        if compatible {
            live.fields.saved = state.values;
        }
        live.inspector = Some(signal(state.inspector));
        let browser = Browser::new(state.page, state.token_filter);
        (selected, state.expanded, state.query, theme, browser)
    })
}

pub(super) fn watch(
    book: Rc<Gallery>,
    selected: Signal<Selection>,
    expanded: Signal<bool>,
    query: Signal<String>,
    theme: Signal<usize>,
    themes: Vec<String>,
    browser: Browser,
) {
    SESSION.with_borrow_mut(|live| {
        live.snapshot = Some(Box::new(move || {
            let s = selected.get();
            let mut state = State {
                theme: themes.get(theme.get()).cloned(),
                expanded: expanded.get(),
                query: query.get(),
                page: browser.page.get(),
                token_filter: browser.filter.get(),
                ..Default::default()
            };
            if let Some(group) = book.collections.get(s.group) {
                let component = &group.components[s.component];
                state.group = group.name.clone();
                state.component = component.name.clone();
                state.unique = named(&book, &component.name).count() == 1;
                state.id = component.id.clone();
                state.variant = s.variant.map(|i| component.variants[i].name.clone());
            }
            (s, state)
        }))
    });
}
pub(super) fn detail(s: Selection) {
    SESSION.with_borrow_mut(|live| {
        if live.active.replace(s) != Some(s) {
            live.fields = Fields::default();
        }
    });
}
pub(super) fn bind(props: &impl StoryProps) {
    let mut fields = SESSION.with_borrow_mut(|live| std::mem::take(&mut live.fields));
    fields.reads.clear();
    props.bind_reload(&mut fields);
    fields.saved.clear();
    SESSION.with_borrow_mut(|live| live.fields = fields);
}
pub(super) fn inspect() -> Signal<Inspector> {
    SESSION.with_borrow(|live| live.inspector.clone().unwrap())
}

#[no_mangle]
pub extern "C" fn eidos_story_save_v1() -> Bytes {
    catch_unwind(|| {
        let data = SESSION.with_borrow(|live| {
            untrack(|| {
                let (s, mut state) = live.snapshot.as_ref()?();
                state.inspector = live.inspector.as_ref()?.get();
                if live.active == Some(s) {
                    for read in &live.fields.reads {
                        read(&mut state.values);
                    }
                }
                serde_json::to_vec(&state).ok()
            })
        })?;
        Some(OUTPUT.with_borrow_mut(|out| {
            *out = data;
            Bytes {
                data: out.as_ptr(),
                len: out.len(),
            }
        }))
    })
    .ok()
    .flatten()
    .unwrap_or(Bytes {
        data: std::ptr::null(),
        len: 0,
    })
}

// The caller keeps data readable for len bytes until this call returns.
#[no_mangle]
pub unsafe extern "C" fn eidos_story_restore_v1(bytes: Bytes) -> i32 {
    catch_unwind(|| {
        let pending = if bytes.len == 0 {
            None
        } else if bytes.data.is_null() || bytes.len > isize::MAX as usize {
            return 0;
        } else {
            let Ok(state) = serde_json::from_slice(unsafe {
                std::slice::from_raw_parts(bytes.data, bytes.len)
            }) else {
                return 0;
            };
            Some(state)
        };
        SESSION.with_borrow_mut(|live| live.pending = pending);
        1
    })
    .unwrap_or(0)
}

#[cfg(test)]
mod tests {
    use super::*;
    use eidos::{Color, Scope};

    fn book() -> Gallery {
        Gallery::new()
            .collection("A", |g| {
                g.component("First", |_, _| {}).variant("One", || ());
            })
            .collection("B", |g| {
                g.component("Second", |_, _| {}).variant("One", || ());
                g.component("Moved", |_, _| {})
                    .id("stable")
                    .variant("One", || ())
                    .variant("Two", || ());
            })
    }

    #[test]
    fn selection_tracks_identity_and_falls_back_without_edits() {
        let book = book();
        let mut state = State {
            group: "A".into(),
            component: "Old".into(),
            id: Some("stable".into()),
            variant: Some("Two".into()),
            ..Default::default()
        };
        let (s, ok) = resolve(&book, &state);
        assert!(ok && (s.group, s.component, s.variant) == (1, 1, Some(1)));
        state.id = None;
        state.unique = true;
        state.component = "Moved".into();
        assert!(resolve(&book, &state).0 == s);
        state.variant = None;
        assert_eq!(resolve(&book, &state).0.variant, None);
        state.variant = Some("Gone".into());
        let (s, ok) = resolve(&book, &state);
        assert!(!ok && s.variant == Some(0) && s.component == 1);
        state.group = "B".into();
        state.component = "Gone".into();
        let (s, ok) = resolve(&book, &state);
        assert!(!ok && s.group == 1 && s.component == 0);
        assert!(!resolve(&Gallery::new(), &state).1);
    }

    #[test]
    fn duplicate_names_stay_in_the_original_group() {
        let catalog = Gallery::new()
            .collection("Empty", |_| {})
            .collection("One", |g| {
                g.component("Button", |_, _| {}).variant("Idle", || ());
            })
            .collection("Two", |g| {
                g.component("Label", |_, _| {}).variant("Idle", || ());
                g.component("Button", |_, _| {})
                    .variant("Busy", || ())
                    .variant("Idle", || ());
            });
        let mut state = State {
            group: "Two".into(),
            component: "Button".into(),
            variant: Some("Idle".into()),
            ..Default::default()
        };
        for unique in [true, false] {
            state.unique = unique;
            let (s, compatible) = resolve(&catalog, &state);
            assert!(compatible && (s.group, s.component, s.variant) == (1, 1, Some(1)));
        }
        state.group = "Removed".into();
        assert!(!resolve(&catalog, &state).1);
    }

    #[derive(StoryProps)]
    struct Props {
        name: Signal<String>,
        color: Signal<Color>,
        count: Signal<i32>,
        enabled: Signal<bool>,
        #[story(skip)]
        hidden: Signal<bool>,
    }
    fn props(enabled: bool) -> Props {
        Props {
            name: signal(String::new()),
            color: signal(Color(0)),
            count: signal(2),
            enabled: signal(enabled),
            hidden: signal(false),
        }
    }

    #[test]
    fn incompatible_fields_keep_new_defaults() {
        eidos::Scope::new().run(|| {
            #[derive(StoryProps)]
            struct Updated {
                #[story(min = 1, max = 5)]
                count: Signal<i32>,
                name: Signal<bool>,
            }
            let mut fields = Fields::default();
            fields.saved.insert("count:i32".into(), "6".into());
            fields.saved.insert(
                format!("name:{}", std::any::type_name::<String>()),
                "true".into(),
            );
            let updated = Updated {
                count: signal(2),
                name: signal(false),
            };
            updated.bind_reload(&mut fields);
            assert_eq!(updated.count.get(), 2);
            assert!(!updated.name.get());
        });
    }

    #[test]
    fn round_trip_preserves_only_edits_until_reset() {
        Scope::new().run(|| {
            let catalog = Rc::new(book());
            begin(&catalog);
            let s = Selection {
                group: 1,
                component: 1,
                variant: Some(1),
                reset: 0,
            };
            let query = signal(String::new());
            watch(
                catalog.clone(),
                signal(s),
                signal(true),
                query.clone(),
                signal(0),
                vec![],
                Browser::new(Page::Group(samples::Category::Colors), "ink".into()),
            );
            detail(s);
            let first = props(false);
            bind(&first);
            query.set("new".into());
            inspect().set(Inspector::Tokens);
            first.name.set("edit".into());
            first.count.set(-99);
            first.color.set(Color(0x12345678));
            first.hidden.set(true);
            let bytes = eidos_story_save_v1();
            assert!(bytes.len > 0);
            assert_eq!(unsafe { eidos_story_restore_v1(bytes) }, 1);
            let (selected, open, query, _, browser) = begin(&catalog);
            assert_eq!(browser.page.get(), Page::Group(samples::Category::Colors));
            assert_eq!(browser.filter.get(), "ink");
            assert!(
                selected == s && open && inspect().get() == Inspector::Tokens && query == "new"
            );
            detail(selected);
            let second = props(true);
            bind(&second);
            assert_eq!(second.count.get(), -99);
            assert_eq!(second.name.get(), "edit");
            assert_eq!(second.color.get(), Color(0x12345678));
            assert!(second.enabled.get() && !second.hidden.get());
            detail(Selection {
                reset: 1,
                ..selected
            });
            let third = props(false);
            bind(&third);
            assert_eq!(third.count.get(), 2);
            begin(&Gallery::new());
            assert_eq!(eidos_story_save_v1().len, 0);
        });
    }
}
