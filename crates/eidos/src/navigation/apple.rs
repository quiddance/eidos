//! An Apple container hosts the same keyed page tree as the other backends.
//! The native slot reports the space left after its bars, in logical points.
use super::*;

#[derive(PartialEq)]
struct Pages {
    action: String,
    selected: u32,
    entries: Vec<(String, String, &'static str)>,
}

struct Host<const STACK: bool>;
enum Event {
    Select(u64, usize, bool),
    Size(u32, u32),
}
impl<const STACK: bool> NativeExtension for Host<STACK> {
    const NAME: &'static str = if STACK {
        "dev.eidos.navigation-stack"
    } else {
        "dev.eidos.tab-view"
    };
    const VERSION: u32 = 1;
    type Properties = (u32, u64, Rc<Pages>);
    type Event = Event;
    fn encode((holder, revision, pages): &Self::Properties) -> Vec<u8> {
        assert!(
            pages.entries.len() <= 4096,
            "too many navigation destinations"
        );
        let mut bytes = holder.to_le_bytes().to_vec();
        bytes.extend(revision.to_le_bytes());
        bytes.extend(u32::try_from(pages.entries.len()).unwrap().to_le_bytes());
        bytes.extend(pages.selected.to_le_bytes());
        for (key, title, icon) in &pages.entries {
            assert!(
                !title.contains('\0'),
                "navigation titles cannot contain NUL"
            );
            let fields = [key.as_str(), title.as_str(), *icon];
            for field in fields {
                bytes.extend(u32::try_from(field.len()).unwrap().to_le_bytes());
            }
            for field in fields {
                bytes.extend(field.as_bytes());
            }
        }
        if STACK {
            bytes.extend(u32::try_from(pages.action.len()).unwrap().to_le_bytes());
            bytes.extend(pages.action.as_bytes());
        }
        assert!(
            bytes.len() <= 1_048_576,
            "navigation properties exceed 1 MiB"
        );
        bytes
    }
    fn decode_event(bytes: &[u8]) -> Result<Event, String> {
        if bytes.len() != 20 {
            return Err("invalid navigation event length".into());
        }
        let word = |i: usize| u32::from_le_bytes(bytes[i..i + 4].try_into().unwrap());
        let (a, b) = (word(12), word(16));
        match word(8) {
            kind @ (0 | 2) if b == 0 && (STACK || kind == 0) => Ok(Event::Select(
                u64::from_le_bytes(bytes[..8].try_into().unwrap()),
                a as usize,
                kind == 2,
            )),
            1 if (1..=65536).contains(&a) && (1..=65536).contains(&b) => Ok(Event::Size(a, b)),
            _ => Err("invalid navigation event".into()),
        }
    }
}

fn mount<const STACK: bool>(
    ui: &mut Ui,
    label: String,
    holder: Element,
    read: impl Fn() -> Pages + 'static,
    select: impl Fn(usize, bool) + 'static,
) {
    let size = signal(None::<(u32, u32)>);
    let measured = size.clone();
    holder.style(move || match measured.get() {
        None => fill(),
        Some((w, h)) => {
            style! {position:Position::Absolute,left:0,top:0,width:w as f32,height:h as f32}
        }
    });
    let id = holder.id;
    let read = Rc::new(read);
    let current = read.clone();
    let snapshot = Rc::new(RefCell::new((0u64, None)));
    let sent = snapshot.clone();
    ui.native::<Host<STACK>>(
        label,
        move || {
            let pages = Rc::new(read());
            let mut last = sent.borrow_mut();
            if last.1.as_ref() != Some(&pages) {
                last.0 += 1;
                last.1 = Some(pages.clone());
            }
            (id, last.0, pages)
        },
        move |event| match event {
            Event::Size(w, h) => size.set(Some((w, h))),
            Event::Select(revision, index, action) => {
                let pages = current();
                let matches = {
                    let sent = snapshot.borrow();
                    sent.0 == revision && sent.1.as_deref() == Some(&pages)
                };
                if matches
                    && index < pages.entries.len()
                    && (!action || index == pages.selected as usize)
                {
                    select(index, action);
                }
            }
        },
    )
    .style(|| style! {position:Position::Absolute,left:0,right:0,top:0,bottom:0});
}

pub(super) fn navigation<T: Clone + PartialEq + 'static>(
    ui: &mut Ui,
    stack: NavigationStack<T>,
    render: impl Fn(&mut Ui, &T) + 'static,
) -> Element {
    ui.stack(fill(), |ui| {
        let holder = ui.stack_pages(stack.clone(), true, render);
        let path = stack.pages.clone();
        let handler = stack.action.clone();
        mount::<true>(
            ui,
            "Navigation".into(),
            holder,
            move || {
                let pages = stack.pages.get();
                Pages {
                    action: stack
                        .action
                        .as_ref()
                        .map(|(label, _)| label.clone())
                        .unwrap_or_default(),
                    selected: (pages.len() - 1) as u32,
                    entries: pages
                        .iter()
                        .map(|(id, route)| {
                            (
                                id.to_string(),
                                stack
                                    .title
                                    .as_ref()
                                    .map(|title| title(route))
                                    .unwrap_or_default(),
                                "",
                            )
                        })
                        .collect(),
                }
            },
            move |index, action| {
                if action {
                    if let Some((_, handler)) = &handler {
                        let route = path.with(|pages| pages[index].1.clone());
                        handler(&route);
                    }
                } else if index + 1 < path.with(Vec::len) {
                    path.update(|pages| pages.truncate(index + 1));
                }
            },
        );
    })
}

pub(super) fn tabs(
    ui: &mut Ui,
    label: String,
    state: Signal<ChoiceState>,
    icon: impl Fn(&str) -> Option<Icon> + 'static,
    render: impl Fn(&mut Ui, &str) + 'static,
) -> Element {
    ui.stack(fill(), |ui| {
        let holder = ui.tab_pages(state.clone(), render);
        let read = state.clone();
        mount::<false>(
            ui,
            label,
            holder,
            move || {
                let state = read.get();
                state.validate().expect("invalid tab state");
                let selected = state
                    .items
                    .iter()
                    .position(|item| state.selected.as_ref().is_none_or(|key| key == &item.key))
                    .map_or(u32::MAX, |i| i as u32);
                Pages {
                    action: String::new(),
                    selected,
                    entries: state
                        .items
                        .into_iter()
                        .map(|item| {
                            let symbol = icon(&item.key).map(Icon::name).unwrap_or_default();
                            (item.key, item.label, symbol)
                        })
                        .collect(),
                }
            },
            move |index, _| {
                state.update(|s| s.selected = Some(s.items[index].key.clone()));
            },
        );
    })
}
