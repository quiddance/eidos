//! Design tokens shared by every component in a UI.
use super::*;

/// A text style in logical units. Omitted fields use the native control's font.
#[derive(Clone, Debug, PartialEq)]
pub struct Font {
    pub size: f32,
    pub family: Option<Rc<str>>,
    pub weight: Option<u32>,
    pub italic: Option<bool>,
}

impl Font {
    pub fn system(size: f32) -> Self {
        Self {
            size,
            family: None,
            weight: None,
            italic: None,
        }
    }

    pub fn family(mut self, family: impl Into<Rc<str>>) -> Self {
        self.family = Some(family.into());
        self
    }

    pub fn weight(mut self, weight: u32) -> Self {
        self.weight = Some(weight);
        self
    }

    pub fn italic(mut self, italic: bool) -> Self {
        self.italic = Some(italic);
        self
    }
}

pub(super) fn valid_family(value: &str) -> bool {
    !value.trim().is_empty() && !value.chars().any(char::is_control)
}

#[derive(Clone, Debug, PartialEq)]
pub enum TokenValue {
    Color(Color),
    Number(f32),
    String(Rc<str>),
    Boolean(bool),
    Font(Font),
}

impl TokenValue {
    fn valid(&self) -> bool {
        match self {
            Self::Number(value) => value.is_finite(),
            Self::String(value) => !value.contains('\0'),
            Self::Font(font) => {
                font.size.is_finite()
                    && font.size > 0.
                    && font.weight.is_none_or(|w| (1..=1000).contains(&w))
                    && font.family.as_deref().is_none_or(valid_family)
            }
            _ => true,
        }
    }
}

macro_rules! token_types {
    ($($method:ident: $ty:ty => $variant:ident),*) => {$(
        impl From<$ty> for TokenValue {
            fn from(value: $ty) -> Self { Self::$variant(value) }
        }
        impl Tokens {
            #[doc = "Reads a token reactively. Returns None for an absent name or a different type."]
            pub fn $method(&self, name: &str) -> Option<$ty> {
                match self.get(name)? {
                    TokenValue::$variant(value) => Some(value),
                    _ => None,
                }
            }
        }
    )*};
}
token_types!(
    color: Color => Color,
    number: f32 => Number,
    string: Rc<str> => String,
    boolean: bool => Boolean,
    font: Font => Font
);
impl From<&str> for TokenValue {
    fn from(value: &str) -> Self {
        Self::String(value.into())
    }
}
impl From<String> for TokenValue {
    fn from(value: String) -> Self {
        Self::String(value.into())
    }
}

#[derive(Clone, Debug)]
enum Definition {
    Value(TokenValue),
    Alias(String),
}

/// A theme definition. Aliases may precede their targets.
#[derive(Clone, Debug, Default)]
pub struct DesignTokens {
    definitions: BTreeMap<String, Definition>,
    scheme: Option<ColorScheme>,
}

impl DesignTokens {
    pub fn new() -> Self {
        Self::default()
    }

    /// Selects a native appearance for this theme. Pass `None` to follow the host.
    pub fn set_color_scheme(&mut self, scheme: Option<ColorScheme>) {
        self.scheme = scheme;
    }

    pub fn set(&mut self, name: impl Into<String>, value: impl Into<TokenValue>) {
        self.definitions
            .insert(name.into(), Definition::Value(value.into()));
    }

    pub fn alias(&mut self, name: impl Into<String>, target: impl Into<String>) {
        self.definitions
            .insert(name.into(), Definition::Alias(target.into()));
    }

    // Resolve once per theme change, without recursing through imported aliases.
    fn resolve(&self) -> Result<BTreeMap<String, TokenValue>, String> {
        let mut resolved = BTreeMap::<String, TokenValue>::new();
        for name in self.definitions.keys() {
            if name.trim().is_empty() || name.contains('\0') {
                return Err(format!("invalid token name {name:?}"));
            }
            let mut path = BTreeSet::new();
            let mut current = name;
            let value = loop {
                if let Some(value) = resolved.get(current) {
                    break value.clone();
                }
                if !path.insert(current) {
                    return Err(format!("token alias cycle through {current:?}"));
                }
                match self.definitions.get(current) {
                    Some(Definition::Value(value)) if value.valid() => break value.clone(),
                    Some(Definition::Value(_)) => {
                        return Err(format!("invalid token value for {current:?}"))
                    }
                    Some(Definition::Alias(target)) => current = target,
                    None => return Err(format!("token {name:?} refers to missing {current:?}")),
                }
            };
            for key in path {
                resolved.insert(key.clone(), value.clone());
            }
        }
        Ok(resolved)
    }
}

#[derive(Default)]
struct Store {
    host: Weak<RefCell<Inner>>,
    values: BTreeMap<String, TokenValue>,
    readers: BTreeMap<String, Signal<Option<TokenValue>>>,
    names: Option<Signal<Vec<String>>>,
    revision: Option<Signal<u64>>,
}

/// A live handle to a UI's tokens. Clones share subscriptions across components.
#[derive(Clone, Default)]
pub struct Tokens(Rc<RefCell<Store>>, Option<TokenUsage>);

struct Usage {
    store: Weak<RefCell<Store>>,
    counts: RefCell<BTreeMap<String, usize>>,
    revision: Signal<u64>,
}

/// Token reads made by a component and its currently mounted descendants.
#[derive(Clone)]
pub struct TokenUsage(Rc<Usage>);

impl TokenUsage {
    /// Returns the sorted, distinct names as requested, without expanding aliases.
    pub fn names(&self) -> Vec<String> {
        self.0.revision.get();
        // A static read can outlive its definition after a theme switch.
        let Some(store) = self.0.store.upgrade() else {
            return Vec::new();
        };
        let mut store = store.borrow_mut();
        let Store { values, names, .. } = &mut *store;
        names
            .get_or_insert_with(|| signal(values.keys().cloned().collect()))
            .with(|_| {
                self.0
                    .counts
                    .borrow()
                    .keys()
                    .filter(|key| values.contains_key(*key))
                    .cloned()
                    .collect()
            })
    }

    fn record(&self, name: &str) {
        let name = name.to_owned();
        let first = {
            let mut counts = self.0.counts.borrow_mut();
            let count = counts.entry(name.clone()).or_default();
            *count += 1;
            *count == 1
        };
        // A style can switch tokens on its next run. Each read lasts only as
        // long as its current effect run or the static builder's mount scope.
        let usage = Rc::downgrade(&self.0);
        eidos_state::try_on_cleanup(move || {
            let Some(usage) = usage.upgrade() else { return };
            let mut counts = usage.counts.borrow_mut();
            let count = counts.get_mut(&name).unwrap();
            *count -= 1;
            if *count == 0 {
                counts.remove(&name);
                drop(counts);
                usage.revision.update(|r| *r = r.wrapping_add(1));
            }
        });
        if first {
            self.0.revision.update(|r| *r = r.wrapping_add(1));
        }
    }
}

impl Tokens {
    pub(super) fn attach(&self, host: &Rc<RefCell<Inner>>) {
        self.0.borrow_mut().host = Rc::downgrade(host);
    }

    /// Returns the full resolved theme and subscribes to any change. Use a
    /// typed getter when a component needs only a few individual values.
    pub fn entries(&self) -> BTreeMap<String, TokenValue> {
        let mut store = self.0.borrow_mut();
        store.revision.get_or_insert_with(|| signal(0)).get();
        store.values.clone()
    }

    /// Returns the sorted names, tracking additions and removals for inspectors.
    pub fn names(&self) -> Vec<String> {
        let mut store = self.0.borrow_mut();
        let Store { values, names, .. } = &mut *store;
        names
            .get_or_insert_with(|| signal(values.keys().cloned().collect()))
            .get()
    }

    /// Subscribes to this name, including when the token is currently absent.
    pub fn get(&self, name: &str) -> Option<TokenValue> {
        let mut store = self.0.borrow_mut();
        let Store {
            readers, values, ..
        } = &mut *store;
        let value = match readers.get(name) {
            Some(reader) => reader.get(),
            None => {
                let reader = signal(values.get(name).cloned());
                let value = reader.get();
                readers.insert(name.to_owned(), reader);
                value
            }
        };
        drop(store);
        if let Some(usage) = &self.1 {
            if value.is_some() {
                usage.record(name);
            }
        }
        value
    }

    /// Validates the whole theme before notifying readers of changed names in one batch.
    pub fn replace(&self, theme: DesignTokens) -> Result<(), String> {
        let values = theme.resolve()?;
        batch(|| {
            let mut store = self.0.borrow_mut();
            if let Some(host) = store.host.upgrade() {
                let mut inner = host.borrow_mut();
                if untrack(|| inner.theme_scheme.get()) != theme.scheme {
                    inner.theme_scheme.set(theme.scheme);
                    inner.pending.push(OwnedCommand {
                        op: 44,
                        kind: match theme.scheme {
                            None => 0,
                            Some(ColorScheme::Light) => 1,
                            Some(ColorScheme::Dark) => 2,
                        },
                        ..Default::default()
                    });
                }
            }
            for (name, reader) in &store.readers {
                reader.set(values.get(name).cloned());
            }
            if let Some(names) = &store.names {
                names.set(values.keys().cloned().collect());
            }
            if let Some(revision) = &store.revision {
                if store.values != values {
                    revision.update(|r| *r = r.wrapping_add(1));
                }
            }
            store.values = values;
        });
        Ok(())
    }
}

impl Ui {
    /// Returns the same handle in nested components, keyed rows and conditional branches.
    pub fn tokens(&self) -> Tokens {
        Tokens(
            self.inner.borrow().tokens.0.clone(),
            self.token_usage.clone(),
        )
    }

    /// Observes reads through token handles acquired inside this builder.
    /// Nested containers and branches inherit the observer. Handles acquired
    /// outside the builder continue to use the same theme without reporting reads.
    pub fn track_token_usage(&mut self, build: impl FnOnce(&mut Ui)) -> TokenUsage {
        let usage = TokenUsage(Rc::new(Usage {
            store: Rc::downgrade(&self.inner.borrow().tokens.0),
            counts: RefCell::default(),
            revision: signal(0),
        }));
        let mut context = Ui::context(self.inner.clone(), self.parent, Some(usage.clone()));
        build(&mut context);
        usage
    }

    /// Installs a theme for this UI. Other windows and embedded surfaces are independent.
    pub fn set_tokens(&self, theme: DesignTokens) -> Result<(), String> {
        self.tokens().replace(theme)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn theme() -> DesignTokens {
        let mut tokens = DesignTokens::new();
        tokens.alias("text", "accent");
        tokens.alias("accent", "blue");
        tokens.set("blue", Color::rgb(0x123456));
        tokens.set("inset", 8.);
        tokens.set(
            "body",
            Font::system(14.).family("Georgia").weight(500).italic(true),
        );
        tokens
    }

    #[test]
    fn usage_follows_live_style_dependencies_without_recording_inspector_reads() {
        let mut ui = Ui::new("A", "dev.eidos.a", 360., 540.);
        ui.set_tokens(theme()).unwrap();
        let alternate = signal(false);
        let read = alternate.clone();
        let usage = ui.track_token_usage(|ui| {
            ui.tokens().number("inset");
            ui.tokens().color("absent");
            ui.column(Style::default(), |ui| {
                let tokens = ui.tokens();
                ui.text(|| "Title".into()).style(move || {
                    let name = if read.get() { "accent" } else { "text" };
                    style! { foreground: tokens.color(name).unwrap_or(Color(0)) }
                });
            });
        });
        let reported = signal(Vec::<String>::new());
        let out = reported.clone();
        let tokens = ui.tokens();
        let _inspector = effect(move || {
            out.set(usage.names());
            tokens.font("body");
        });
        assert_eq!(reported.get(), ["inset", "text"]);
        alternate.set(true);
        assert_eq!(reported.get(), ["accent", "inset"]);
        ui.set_tokens(DesignTokens::new()).unwrap();
        assert!(reported.get().is_empty());
        ui.set_tokens(theme()).unwrap();
        assert_eq!(reported.get(), ["accent", "inset"]);
    }

    #[test]
    fn usage_drops_duplicate_reads_only_when_the_last_row_unmounts() {
        let mut ui = Ui::new("A", "dev.eidos.a", 360., 540.);
        ui.set_tokens(theme()).unwrap();
        let visible = signal(false);
        let rows = signal(vec![1, 2]);
        let read = visible.clone();
        let items = rows.clone();
        let usage = ui.track_token_usage(|ui| {
            ui.show_when(
                move || read.get(),
                move |ui| {
                    let items = items.clone();
                    ui.for_each_keyed(
                        move || items.get(),
                        |id| *id,
                        |ui, _| {
                            ui.tokens().number("inset");
                            let tokens = ui.tokens();
                            ui.text(move || format!("{:?}", tokens.font("body")));
                        },
                    );
                },
            );
        });
        assert!(usage.names().is_empty());
        visible.set(true);
        assert_eq!(usage.names(), ["body", "inset"]);
        rows.set(vec![2]);
        assert_eq!(usage.names(), ["body", "inset"]);
        rows.set(vec![]);
        assert!(usage.names().is_empty());
        rows.set(vec![3]);
        assert_eq!(usage.names(), ["body", "inset"]);
        visible.set(false);
        assert!(usage.names().is_empty());
    }

    #[test]
    fn aliases_require_resolvable_values_and_preserve_previous_theme_on_error() {
        let tokens = Tokens::default();
        tokens.replace(theme()).unwrap();
        for mut invalid in [theme(), DesignTokens::new()] {
            invalid.alias("accent", "text");
            assert!(tokens.replace(invalid).is_err());
        }
        for value in [
            TokenValue::Number(f32::NAN),
            Font::system(14.).weight(0).into(),
            Font::system(14.).family("bad\0name").into(),
        ] {
            let mut invalid = theme();
            invalid.set("wrong", value);
            assert!(tokens.replace(invalid).is_err());
        }
        assert_eq!(tokens.color("text"), Some(Color::rgb(0x123456)));
        assert_eq!(tokens.number("text"), None);
    }

    #[test]
    fn subscribers_see_one_consistent_snapshot_and_only_changed_names_run() {
        let tokens = Tokens::default();
        let t = tokens.clone();
        let log = Rc::new(RefCell::new(Vec::new()));
        let out = log.clone();
        let _track = effect(move || out.borrow_mut().push((t.color("text"), t.number("inset"))));
        let mut next = theme();
        tokens.replace(next.clone()).unwrap();
        next.set("unrelated", true);
        tokens.replace(next.clone()).unwrap();
        next.set("blue", Color(0));
        next.set("inset", 16.);
        tokens.replace(next).unwrap();
        tokens.replace(DesignTokens::new()).unwrap();
        assert_eq!(
            *log.borrow(),
            [
                (None, None),
                (Some(Color::rgb(0x123456)), Some(8.)),
                (Some(Color(0)), Some(16.)),
                (None, None)
            ]
        );
    }

    #[test]
    fn nested_components_share_tokens_and_native_batches_own_family_bytes() {
        let mut ui = Ui::new("A", "dev.eidos.a", 360., 540.);
        ui.set_tokens(theme()).unwrap();
        let other = Ui::new("B", "dev.eidos.b", 360., 540.);
        assert!(other.tokens().font("body").is_none());
        ui.show_when(
            || true,
            |ui| {
                let tokens = ui.tokens();
                ui.text(|| "Body".to_owned()).style(move || {
                    let Some(font) = tokens.font("body") else {
                        return Style::default();
                    };
                    style! { font: font, padding: tokens.number("inset").unwrap() }
                });
            },
        );
        let mut next = theme();
        next.set(
            "body",
            Font::system(14.)
                .family("Helvetica")
                .weight(500)
                .italic(true),
        );
        ui.set_tokens(next).unwrap();
        ui.set_tokens(DesignTokens::new()).unwrap();
        let mut commands = Commands::default();
        assert_eq!(unsafe { eidos_ui_updates(&mut ui, &mut commands) }, 1);
        let styles: Vec<_> = unsafe { std::slice::from_raw_parts(commands.data, commands.len) }
            .iter()
            .filter(|c| c.op == 5)
            .map(|c| c.appearance)
            .collect();
        assert_eq!(styles.len(), 3);
        for (style, expected) in styles.iter().zip(["Georgia", "Helvetica"]) {
            let family = style.font_family;
            assert_eq!(
                unsafe { std::slice::from_raw_parts(family.data, family.len) },
                expected.as_bytes()
            );
            assert_eq!(
                (style.mask, style.font_weight, style.font_italic),
                (8 | 1024 | 2048 | 4096, 500, 1)
            );
        }
        assert_eq!((styles[2].mask, styles[2].font_family.len), (0, 0));
    }
}
