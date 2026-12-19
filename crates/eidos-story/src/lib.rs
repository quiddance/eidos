//! An interactive component explorer built with native Eidos controls.
extern crate self as eidos_story;
pub mod props;
pub use eidos_story_derive::StoryProps;
pub use props::StoryProps;

#[cfg(feature = "reload")]
mod reload;
#[cfg(feature = "remote")]
mod remote;

#[doc(hidden)]
#[macro_export]
#[cfg(feature = "reload")]
macro_rules! __story_reload { ($($item:item)*) => { $($item)* }; }
#[doc(hidden)]
#[macro_export]
#[cfg(not(feature = "reload"))]
macro_rules! __story_reload {
    ($($item:item)*) => {};
}

mod gallery;
#[cfg(feature = "reload")]
mod live;
mod samples;
mod view;
use eidos::{DesignTokens, Ui};
use std::rc::Rc;

type Preview = Box<dyn Fn(&mut Ui, Option<Guide>)>;

#[derive(Clone)]
struct Guide {
    usage: Rc<str>,
    rust: Rc<str>,
}

#[derive(Clone, Copy, PartialEq, Eq, Default)]
#[cfg_attr(feature = "reload", derive(serde::Serialize, serde::Deserialize))]
enum Inspector {
    #[default]
    Controls,
    Tokens,
    Guide,
}
struct Variant {
    name: String,
    prepare: Box<dyn Fn(bool) -> Preview>,
}

struct Component {
    #[cfg(feature = "reload")]
    id: Option<String>,
    name: String,
    guide: Option<Guide>,
    variants: Vec<Variant>,
}

/// A named group of components in the navigator.
pub struct Collection {
    name: String,
    components: Vec<Component>,
}

type Render<P> = Rc<dyn Fn(&mut Ui, &P)>;
/// Registers named initial states for one component renderer.
pub struct Variants<'a, P> {
    component: &'a mut Component,
    render: Render<P>,
}

impl Collection {
    pub fn component<P: StoryProps + 'static>(
        &mut self,
        name: impl Into<String>,
        render: impl Fn(&mut Ui, &P) + 'static,
    ) -> Variants<'_, P> {
        let name = name.into();
        assert!(
            !name.trim().is_empty() && self.components.iter().all(|c| c.name != name),
            "empty or duplicate component name {name:?}"
        );
        self.components.push(Component {
            #[cfg(feature = "reload")]
            id: None,
            name,
            guide: None,
            variants: Vec::new(),
        });
        Variants {
            component: self.components.last_mut().unwrap(),
            render: Rc::new(render),
        }
    }
}

impl<P: StoryProps + 'static> Variants<'_, P> {
    /// Give this component a catalog-wide identity to keep it selected across renames.
    pub fn id(&mut self, id: impl Into<String>) -> &mut Self {
        #[cfg(feature = "reload")]
        {
            let id = id.into();
            assert!(!id.trim().is_empty(), "empty component ID");
            self.component.id = Some(id);
        }
        #[cfg(not(feature = "reload"))]
        let _ = id;
        self
    }

    /// Adds a usage note and a selectable Rust example to every variant.
    pub fn guide(&mut self, usage: impl Into<Rc<str>>, rust: impl Into<Rc<str>>) -> &mut Self {
        let guide = Guide {
            usage: usage.into(),
            rust: rust.into(),
        };
        for text in [&guide.usage, &guide.rust] {
            assert!(
                !text.trim().is_empty() && !text.contains('\0'),
                "a guide needs a usage note and Rust example"
            );
        }
        assert!(
            guide.rust.len() <= 1_048_532,
            "Rust example exceeds the editor limit"
        );
        self.component.guide = Some(guide);
        self
    }

    /// Calls the factory on selection and reset. Create signals inside the factory
    /// to keep the preview independent of other variants.
    pub fn variant(
        &mut self,
        name: impl Into<String>,
        initial: impl Fn() -> P + 'static,
    ) -> &mut Self {
        let name = name.into();
        assert!(
            !name.trim().is_empty() && self.component.variants.iter().all(|v| v.name != name),
            "empty or duplicate variant name {name:?}"
        );
        let render = self.render.clone();
        self.component.variants.push(Variant {
            name,
            prepare: Box::new(move |editing| {
                // Keep the factory and its signals alive while browsing the theme.
                let props = Rc::new(initial());
                #[cfg(feature = "reload")]
                if editing {
                    reload::bind(props.as_ref());
                }
                let render = render.clone();
                #[cfg(feature = "reload")]
                let inspect = reload::inspect();
                #[cfg(not(feature = "reload"))]
                let inspect = eidos::signal(Inspector::Controls);
                Box::new(move |ui, guide| {
                    let build = |ui: &mut Ui| view::preview(ui, editing, |ui| render(ui, &props));
                    if editing {
                        let usage = ui.track_token_usage(build);
                        view::inspector(ui, props.clone(), inspect.clone(), usage, guide);
                    } else {
                        build(ui);
                    }
                })
            }),
        });
        self
    }
}

impl StoryProps for () {
    fn controls(&self, _: &mut Ui) {}
}

/// A searchable catalog. Mount it as the root of a normal Eidos application.
#[derive(Default)]
pub struct Gallery {
    collections: Vec<Collection>,
    themes: Vec<(String, DesignTokens)>,
}

#[derive(Clone, Copy, PartialEq, Eq, PartialOrd, Ord, Default)]
struct Selection {
    group: usize,
    component: usize,
    variant: Option<usize>,
    reset: u64,
}

impl Gallery {
    pub fn new() -> Self {
        Self::default()
    }

    /// Adds a theme switcher. The first theme is active when the catalog mounts.
    pub fn theme(mut self, name: impl Into<String>, tokens: DesignTokens) -> Self {
        let name = name.into();
        assert!(
            !name.trim().is_empty() && self.themes.iter().all(|(n, _)| *n != name),
            "empty or duplicate theme name {name:?}"
        );
        self.themes.push((name, tokens));
        self
    }

    pub fn collection(
        mut self,
        name: impl Into<String>,
        build: impl FnOnce(&mut Collection),
    ) -> Self {
        let name = name.into();
        assert!(
            !name.trim().is_empty() && self.collections.iter().all(|c| c.name != name),
            "empty or duplicate collection name {name:?}"
        );
        let mut collection = Collection {
            name,
            components: Vec::new(),
        };
        build(&mut collection);
        if collection.components.is_empty() {
            return self;
        }
        for component in &collection.components {
            assert!(
                !component.variants.is_empty(),
                "missing variants for {:?}",
                component.name
            );
        }
        #[cfg(feature = "reload")]
        {
            let mut ids = std::collections::HashSet::new();
            for id in self
                .collections
                .iter()
                .chain([&collection])
                .flat_map(|g| &g.components)
                .filter_map(|c| c.id.as_ref())
            {
                assert!(ids.insert(id), "duplicate component ID {id:?}");
            }
        }
        self.collections.push(collection);
        self
    }

    /// Mounts the explorer in a UI with a bounded viewport.
    pub fn mount(self, ui: &mut Ui) {
        view::mount(self, ui)
    }
}
