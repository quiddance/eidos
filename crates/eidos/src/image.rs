//! Immutable image sources and scoped native image bindings.
use super::*;
use std::sync::Arc;

const MAX_ENCODED: usize = 16 * 1024 * 1024;
const NAME: &str = "dev.eidos.image";
const VERSION: u32 = 1;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum ImageError {
    InvalidData,
    UnsupportedFormat,
    TooLarge,
    ResourceLimit,
    Unavailable,
    Failed,
}
impl std::fmt::Display for ImageError {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        f.write_str(match self {
            Self::InvalidData => "invalid image data",
            Self::UnsupportedFormat => "unsupported image format",
            Self::TooLarge => "image exceeds size limits",
            Self::ResourceLimit => "image resource limit reached",
            Self::Unavailable => "image decoding unavailable",
            Self::Failed => "image decoding failed",
        })
    }
}
impl std::error::Error for ImageError {}
enum Encoded {
    Static(&'static [u8]),
    Owned(Vec<u8>),
}
struct ImageData {
    format: u32,
    encoded: Encoded,
}
/// Immutable encoded PNG/JPEG data. Clones share the source and may cross threads.
#[derive(Clone)]
pub struct ImageSource(Arc<ImageData>);
impl std::fmt::Debug for ImageSource {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        f.debug_struct("ImageSource")
            .field("format", &self.0.format)
            .field("bytes", &self.bytes().len())
            .finish()
    }
}
impl PartialEq for ImageSource {
    fn eq(&self, other: &Self) -> bool {
        Arc::ptr_eq(&self.0, &other.0)
    }
}
impl Eq for ImageSource {}
impl ImageSource {
    pub fn from_static(bytes: &'static [u8]) -> Result<Self, ImageError> {
        Ok(Self(Arc::new(ImageData {
            format: format(bytes)?,
            encoded: Encoded::Static(bytes),
        })))
    }
    pub fn from_bytes(bytes: Vec<u8>) -> Result<Self, ImageError> {
        Ok(Self(Arc::new(ImageData {
            format: format(&bytes)?,
            encoded: Encoded::Owned(bytes),
        })))
    }
    pub(super) fn bytes(&self) -> &[u8] {
        match &self.0.encoded {
            Encoded::Static(bytes) => bytes,
            Encoded::Owned(bytes) => bytes,
        }
    }
    fn key(&self) -> usize {
        Arc::as_ptr(&self.0) as usize
    }
}
fn format(bytes: &[u8]) -> Result<u32, ImageError> {
    if bytes.is_empty() {
        return Err(ImageError::InvalidData);
    }
    if bytes.len() > MAX_ENCODED {
        return Err(ImageError::TooLarge);
    }
    if bytes.starts_with(b"\x89PNG\r\n\x1a\n") {
        Ok(1)
    } else if bytes.starts_with(&[0xff, 0xd8, 0xff]) {
        Ok(2)
    } else {
        Err(ImageError::UnsupportedFormat)
    }
}
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub enum ImageFit {
    #[default]
    Contain,
    Cover,
    Stretch,
}
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Image {
    pub source: ImageSource,
    pub fit: ImageFit,
    pub description: Option<String>,
}
impl Image {
    fn validate(&self) {
        assert!(
            self.description
                .as_ref()
                .is_none_or(|s| s.len() <= 4096 && !s.contains('\0')),
            "image description exceeds 4096 bytes or contains NUL"
        );
    }
}
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum ImageStatus {
    Loading,
    Ready { width: u32, height: u32 },
    Failed(ImageError),
}
struct Resource {
    id: u32,
    source: ImageSource,
    bindings: usize,
}
#[derive(Default)]
pub(super) struct Pool {
    next: u32,
    entries: BTreeMap<usize, Resource>,
    ids: BTreeMap<u32, usize>,
    encoded_bytes: usize,
    pub(super) closed: bool,
}
impl Pool {
    fn acquire(&mut self, source: &ImageSource) -> (u32, Option<OwnedCommand>) {
        let key = source.key();
        if let Some(resource) = self.entries.get_mut(&key) {
            resource.bindings = resource
                .bindings
                .checked_add(1)
                .expect("image binding count exhausted");
            return (resource.id, None);
        }
        self.next = self
            .next
            .checked_add(1)
            .expect("image resource IDs exhausted");
        self.encoded_bytes = self
            .encoded_bytes
            .checked_add(source.bytes().len())
            .expect("image byte count exhausted");
        let id = self.next;
        self.entries.insert(
            key,
            Resource {
                id,
                source: source.clone(),
                bindings: 1,
            },
        );
        self.ids.insert(id, key);
        (
            id,
            Some(OwnedCommand {
                op: 11,
                id,
                index: VERSION,
                kind: source.0.format,
                image_source: Some(source.clone()),
                ..OwnedCommand::default()
            }),
        )
    }
    pub(super) fn release(&mut self, id: u32) -> Option<OwnedCommand> {
        let key = self.ids[&id];
        let resource = self.entries.get_mut(&key).unwrap();
        resource.bindings -= 1;
        if resource.bindings != 0 {
            return None;
        }
        let resource = self.entries.remove(&key).unwrap();
        self.ids.remove(&id);
        self.encoded_bytes -= resource.source.bytes().len();
        Some(OwnedCommand {
            op: 12,
            id,
            ..OwnedCommand::default()
        })
    }
}
pub(super) struct Binding {
    pub(super) resource: u32,
    revision: u64,
    source: ImageSource,
    last: Option<ImageStatus>,
    read: Rc<dyn Fn() -> Image>,
}
fn properties(resource: u32, revision: u64, image: &Image) -> Vec<u8> {
    let description = image.description.as_deref().unwrap_or("");
    let mut bytes = Vec::with_capacity(24 + description.len());
    bytes.extend_from_slice(&resource.to_le_bytes());
    bytes.extend_from_slice(&revision.to_le_bytes());
    bytes.extend_from_slice(
        &(match image.fit {
            ImageFit::Contain => 0u32,
            ImageFit::Cover => 1,
            ImageFit::Stretch => 2,
        })
        .to_le_bytes(),
    );
    bytes.extend_from_slice(&u32::from(image.description.is_none()).to_le_bytes());
    bytes.extend_from_slice(&(description.len() as u32).to_le_bytes());
    bytes.extend_from_slice(description.as_bytes());
    bytes
}
fn decode(bytes: &[u8]) -> Result<(u32, u64, ImageStatus), String> {
    if bytes.len() != 28 {
        return Err("image status requires 28 bytes".into());
    }
    let word = |offset| u32::from_le_bytes(bytes[offset..offset + 4].try_into().unwrap());
    let resource = word(0);
    let revision = u64::from_le_bytes(bytes[4..12].try_into().unwrap());
    let state = word(12);
    let width = word(16);
    let height = word(20);
    let error = word(24);
    if resource == 0 || revision == 0 {
        return Err("image status has zero identity".into());
    }
    let status = match state {
        0 if width == 0 && height == 0 && error == 0 => ImageStatus::Loading,
        1 if (1..=8192).contains(&width)
            && (1..=8192).contains(&height)
            && u64::from(width) * u64::from(height) <= 16_777_216
            && error == 0 =>
        {
            ImageStatus::Ready { width, height }
        }
        2 if width == 0 && height == 0 => ImageStatus::Failed(match error {
            1 => ImageError::InvalidData,
            2 => ImageError::UnsupportedFormat,
            3 => ImageError::TooLarge,
            4 => ImageError::ResourceLimit,
            5 => ImageError::Unavailable,
            6 => ImageError::Failed,
            _ => return Err("invalid image error category".into()),
        }),
        _ => return Err("invalid image status state or dimensions".into()),
    };
    Ok((resource, revision, status))
}
fn observe(
    inner: &Rc<RefCell<Inner>>,
    id: u32,
    bytes: &[u8],
) -> Result<Option<ImageStatus>, String> {
    let (resource, revision, status) = decode(bytes)?;
    let read = {
        let inner = inner.borrow();
        if inner.images.closed {
            return Ok(None);
        }
        let Some(binding) = inner.nodes.get(&id).and_then(|n| n.image.as_ref()) else {
            return Ok(None);
        };
        if binding.resource != resource || binding.revision != revision {
            return Ok(None);
        }
        binding.read.clone()
    };
    // Read the actual signal-derived source, not only the last published native snapshot.
    let current = untrack(|| read());
    current.validate();
    let mut inner = inner.borrow_mut();
    if inner.images.closed {
        return Ok(None);
    }
    let Some(node) = inner.nodes.get_mut(&id) else {
        return Ok(None);
    };
    let Some(binding) = node.image.as_mut() else {
        return Ok(None);
    };
    if binding.resource != resource
        || binding.revision != revision
        || binding.source != current.source
    {
        return Ok(None);
    }
    if binding.last == Some(status)
        || matches!(
            binding.last,
            Some(ImageStatus::Ready { .. } | ImageStatus::Failed(_))
        )
    {
        return Ok(None);
    }
    binding.last = Some(status);
    let layout = node.layout;
    inner.tree.mark_dirty(layout).map_err(|e| e.to_string())?;
    Ok(Some(status))
}
impl Ui {
    #[track_caller]
    pub fn image(
        &mut self,
        read: impl Fn() -> Image + 'static,
        mut on_status: impl FnMut(ImageStatus) + 'static,
    ) -> Element {
        let read: Rc<dyn Fn() -> Image> = Rc::new(read);
        let image = untrack(|| read());
        image.validate();
        let resource = {
            let mut inner = self.inner.borrow_mut();
            assert!(!inner.images.closed, "image host is closed");
            let (id, registration) = inner.images.acquire(&image.source);
            if let Some(command) = registration {
                inner.pending.push(command);
            }
            id
        };
        let snapshot = Rc::new(extension::Snapshot {
            name: NAME,
            version: VERSION,
            properties: properties(resource, 1, &image),
        });
        let weak = Rc::downgrade(&self.inner);
        let identity = Rc::new(Cell::new(0));
        let node_id = identity.clone();
        let element = self.mount_extension(String::new(), snapshot, true, move |bytes| {
            let Some(inner) = weak.upgrade() else {
                return Ok(());
            };
            if let Some(status) = observe(&inner, node_id.get(), bytes)? {
                on_status(status);
            }
            Ok(())
        });
        identity.set(element.id);
        self.inner
            .borrow_mut()
            .nodes
            .get_mut(&element.id)
            .unwrap()
            .image = Some(Binding {
            resource,
            revision: 1,
            source: image.source,
            last: None,
            read: read.clone(),
        });
        let weak = element.inner.clone();
        let id = element.id;
        let subscription = effect(move || {
            let image = read();
            image.validate();
            let Some(inner) = weak.upgrade() else { return };
            let mut inner = inner.borrow_mut();
            if inner.images.closed {
                return;
            }
            let Some(binding) = inner.nodes.get(&id).and_then(|n| n.image.as_ref()) else {
                return;
            };
            let old = binding.resource;
            let changed = binding.source != image.source;
            let revision = if changed {
                binding
                    .revision
                    .checked_add(1)
                    .expect("image binding revisions exhausted")
            } else {
                binding.revision
            };
            let resource = if changed {
                let (resource, registration) = inner.images.acquire(&image.source);
                if let Some(command) = registration {
                    inner.pending.push(command);
                }
                resource
            } else {
                old
            };
            if changed {
                let binding = inner.nodes.get_mut(&id).unwrap().image.as_mut().unwrap();
                binding.resource = resource;
                binding.revision = revision;
                binding.source = image.source.clone();
                binding.last = None;
            }
            extension::set_properties(
                &mut inner,
                id,
                NAME,
                VERSION,
                properties(resource, revision, &image),
            );
            if changed {
                if let Some(release) = inner.images.release(old) {
                    inner.pending.push(release);
                }
            }
        });
        self.inner
            .borrow_mut()
            .nodes
            .get_mut(&id)
            .unwrap()
            .effects
            .push(subscription);
        element
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    static PNG: &[u8] = b"\x89PNG\r\n\x1a\n";
    fn source() -> ImageSource {
        ImageSource::from_static(PNG).unwrap()
    }
    fn image(source: ImageSource) -> Image {
        Image {
            source,
            fit: ImageFit::Contain,
            description: Some("Test image".into()),
        }
    }
    fn status(
        resource: u32,
        revision: u64,
        state: u32,
        width: u32,
        height: u32,
        error: u32,
    ) -> Vec<u8> {
        let mut bytes = resource.to_le_bytes().to_vec();
        bytes.extend(revision.to_le_bytes());
        for value in [state, width, height, error] {
            bytes.extend(value.to_le_bytes());
        }
        bytes
    }
    fn send(ui: &mut Ui, id: u32, bytes: &[u8]) -> i32 {
        unsafe {
            eidos_ui_extension_event(
                ui,
                id,
                Bytes {
                    data: bytes.as_ptr(),
                    len: bytes.len(),
                },
            )
        }
    }
    fn identity(ui: &Ui, id: u32) -> (u32, u64) {
        let inner = ui.inner.borrow();
        let b = inner.nodes[&id].image.as_ref().unwrap();
        (b.resource, b.revision)
    }
    #[test]
    fn sources_are_shared_without_encoded_copies_and_can_cross_threads() {
        fn transferable<T: Send + Sync>() {}
        transferable::<ImageSource>();
        let a = source();
        assert_eq!(a.bytes().as_ptr(), PNG.as_ptr());
        assert_eq!(a, a.clone());
        let bytes = PNG.to_vec();
        let pointer = bytes.as_ptr();
        let owned = ImageSource::from_bytes(bytes).unwrap();
        assert_eq!(owned.bytes().as_ptr(), pointer);
        let mut pool = Pool::default();
        let (id, command) = pool.acquire(&owned);
        let command = command.unwrap();
        assert_eq!(command.view().text.data, pointer);
        assert_eq!(command.view().index, 1);
        assert_eq!(command.view().kind, 1);
        assert!(pool.acquire(&owned).1.is_none());
        assert_eq!(pool.encoded_bytes, PNG.len());
        assert!(pool.release(id).is_none());
        assert_eq!(pool.release(id).unwrap().op, 12);
        assert_eq!(pool.encoded_bytes, 0);
        assert!(pool.acquire(&owned).0 > id);
        assert_eq!(
            ImageSource::from_bytes(vec![]),
            Err(ImageError::InvalidData)
        );
        assert_eq!(
            ImageSource::from_static(b"GIF89a"),
            Err(ImageError::UnsupportedFormat)
        );
        assert_eq!(
            ImageSource::from_bytes(vec![0; MAX_ENCODED + 1]),
            Err(ImageError::TooLarge)
        );
    }
    #[test]
    fn sharing_and_removal_order_keep_resources_alive_until_last_binding() {
        let a = source();
        let visible = signal(true);
        let read = visible.clone();
        let mut ui = Ui::new("Images", "dev.eidos.images", 100., 100.);
        ui.show_when(
            move || read.get(),
            move |ui| {
                let first = a.clone();
                ui.image(move || image(first.clone()), |_| {});
                let second = a.clone();
                ui.image(move || image(second.clone()), |_| {});
            },
        );
        {
            let inner = ui.inner.borrow();
            assert_eq!(inner.pending.iter().filter(|c| c.op == 11).count(), 1);
            assert_eq!(inner.images.entries.values().next().unwrap().bindings, 2);
            let registration = inner.pending.iter().position(|c| c.op == 11).unwrap();
            let binding = inner
                .pending
                .iter()
                .position(|c| c.native_extension.is_some())
                .unwrap();
            assert!(registration < binding);
        }
        visible.set(false);
        let inner = ui.inner.borrow();
        assert!(inner.images.entries.is_empty());
        let release = inner.pending.iter().position(|c| c.op == 12).unwrap();
        let removed = inner
            .pending
            .iter()
            .enumerate()
            .filter(|(_, c)| c.op == 1 && c.kind == 9)
            .map(|(i, _)| i)
            .max()
            .unwrap();
        assert!(release > removed);
        assert_eq!(inner.pending.iter().filter(|c| c.op == 12).count(), 1);
    }
    #[test]
    fn source_revisions_reject_a_b_a_and_pre_effect_stale_status() {
        let a = source();
        let b = ImageSource::from_static(&[0xff, 0xd8, 0xff]).unwrap();
        let model = signal(image(a.clone()));
        let read = model.clone();
        let seen = Rc::new(RefCell::new(Vec::new()));
        let observed = seen.clone();
        let mut ui = Ui::new("Images", "dev.eidos.images", 100., 100.);
        let retained = a.clone();
        ui.image(move || image(retained.clone()), |_| {});
        let node = ui.image(move || read.get(), move |s| observed.borrow_mut().push(s));
        let (resource_a, _) = identity(&ui, node.id);
        batch(|| {
            model.set(image(b.clone()));
            assert_eq!(
                send(&mut ui, node.id, &status(resource_a, 1, 1, 4, 3, 0)),
                1
            );
            assert!(seen.borrow().is_empty());
        });
        model.set(image(a));
        let (resource, revision) = identity(&ui, node.id);
        assert_eq!(resource, resource_a);
        assert_eq!(revision, 3);
        assert_eq!(send(&mut ui, node.id, &status(resource, 1, 1, 4, 3, 0)), 1);
        assert!(seen.borrow().is_empty());
        assert_eq!(
            send(&mut ui, node.id, &status(resource, revision, 0, 0, 0, 0)),
            1
        );
        assert_eq!(
            send(&mut ui, node.id, &status(resource, revision, 1, 4, 3, 0)),
            1
        );
        model.update(|i| {
            i.fit = ImageFit::Cover;
            i.description = None;
        });
        assert_eq!(identity(&ui, node.id), (resource, revision));
        send(&mut ui, node.id, &status(resource, revision, 1, 4, 3, 0));
        send(&mut ui, node.id, &status(resource, revision, 0, 0, 0, 0));
        assert_eq!(
            *seen.borrow(),
            [
                ImageStatus::Loading,
                ImageStatus::Ready {
                    width: 4,
                    height: 3
                }
            ]
        );
    }
    #[test]
    fn disabled_images_observe_and_callbacks_can_remove_their_binding() {
        let visible = signal(true);
        let read = visible.clone();
        let write = visible.clone();
        let id = Rc::new(Cell::new(0));
        let selected = id.clone();
        let mut ui = Ui::new("Images", "dev.eidos.images", 100., 100.);
        ui.show_when(
            move || read.get(),
            move |ui| {
                let source = source();
                let visible = write.clone();
                let node = ui.image(move || image(source.clone()), move |_| visible.set(false));
                node.style(|| style! { enabled: false });
                selected.set(node.id);
            },
        );
        let node = id.get();
        let (resource, revision) = identity(&ui, node);
        assert_eq!(
            send(&mut ui, node, &status(resource, revision, 2, 0, 0, 1)),
            1
        );
        assert!(!visible.get());
        assert!(ui.inner.borrow().images.entries.is_empty());
    }
    #[test]
    fn invalid_current_description_rejects_status_before_effects_run() {
        let model = signal(image(source()));
        let read = model.clone();
        let observed = Rc::new(Cell::new(false));
        let callback = observed.clone();
        let mut ui = Ui::new("Images", "dev.eidos.images", 100., 100.);
        let node = ui.image(move || read.get(), move |_| callback.set(true));
        let (resource, revision) = identity(&ui, node.id);
        batch(|| {
            model.update(|image| image.description = Some("invalid\0description".into()));
            assert_eq!(
                send(&mut ui, node.id, &status(resource, revision, 1, 3, 2, 0)),
                0
            );
            assert!(!observed.get());
            model.update(|image| image.description = Some("Valid description".into()));
        });
        assert_eq!(
            send(&mut ui, node.id, &status(resource, revision, 1, 3, 2, 0)),
            1
        );
        assert!(observed.get());
    }

    #[test]
    fn sibling_construction_contexts_do_not_close_the_pool() {
        let mut ui = Ui::new("Images", "dev.eidos.images", 100., 100.);
        let seen = Rc::new(Cell::new(false));
        let observed = seen.clone();
        let source = source();
        let node = ui.image(move || image(source.clone()), move |_| observed.set(true));
        ui.column(Style::default(), |ui| {
            ui.text(|| "Sibling".into());
        });
        ui.row(Style::default(), |ui| {
            ui.button("Sibling action", || {});
        });
        let (resource, revision) = identity(&ui, node.id);
        assert_eq!(
            send(&mut ui, node.id, &status(resource, revision, 1, 3, 2, 0)),
            1
        );
        assert!(seen.get());
    }
    #[test]
    fn invalid_dimensions_categories_and_payloads_are_rejected_and_close_suppresses_status() {
        for bytes in [
            status(1, 1, 1, 0, 1, 0),
            status(1, 1, 1, 8192, 8192, 0),
            status(1, 1, 2, 0, 0, 7),
            status(1, 1, 0, 1, 0, 0),
            status(0, 1, 0, 0, 0, 0),
            vec![0; 29],
        ] {
            assert!(decode(&bytes).is_err());
        }
        let mut ui = Ui::new("Images", "dev.eidos.images", 100., 100.);
        let source = source();
        let node = ui.image(
            move || image(source.clone()),
            |_| panic!("closed image callback"),
        );
        let (resource, revision) = identity(&ui, node.id);
        ui.inner.borrow_mut().images.closed = true;
        assert_eq!(
            send(&mut ui, node.id, &status(resource, revision, 1, 1, 1, 0)),
            1
        );
    }
}
