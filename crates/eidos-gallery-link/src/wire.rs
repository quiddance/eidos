//! Pointer-free, little-endian Gallery preview batches.
use bincode::Options;
use eidos::{Bytes, Command, DrawCommand, DrawingView, ExtensionView, VirtualInfo};
use serde::{de::DeserializeOwned, Deserialize, Serialize};

pub const LIMIT: usize = 32 * 1024 * 1024;

fn codec() -> impl Options {
    bincode::DefaultOptions::new()
        .with_little_endian()
        .with_fixint_encoding()
        .with_limit(LIMIT as u64)
        .reject_trailing_bytes()
}

pub fn encode<T: Serialize>(value: &T) -> Result<Vec<u8>, String> {
    codec().serialize(value).map_err(|e| e.to_string())
}

pub fn decode<T: DeserializeOwned>(bytes: &[u8]) -> Result<T, String> {
    if bytes.len() > LIMIT {
        return Err("Gallery batch exceeds 32 MiB".into());
    }
    codec().deserialize(bytes).map_err(|e| e.to_string())
}

#[derive(Clone, Default, Debug, PartialEq, Serialize, Deserialize)]
pub struct Input {
    pub generation: u64,
    pub events: Vec<Event>,
}

#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub enum Event {
    Viewport(f32, f32),
    Measured(Vec<(u32, f32, f32, f32, f32)>),
    Invalidate,
    InvalidateNode(u32),
    Action(u32, u32, Vec<u8>, u8),
    Extension(u32, Vec<u8>),
    Environment(Vec<u8>),
    Focus(Vec<u8>),
    Scroll(u32, f64, f32, f32),
    Pointer(Vec<u8>),
    Gesture(Vec<u8>),
    Lifecycle(u32),
    Menu(Vec<u8>),
    Shortcut(Vec<u8>),
}

#[derive(Clone, Default, Debug, PartialEq, Serialize, Deserialize)]
pub struct Update {
    pub generation: u64,
    pub ops: Vec<Op>,
    pub frames: Vec<(u32, f32, f32, f32, f32)>,
    pub measures: Vec<(u32, f32, f32)>,
}

#[derive(Clone, Default, Debug, PartialEq, Serialize, Deserialize)]
pub struct Op {
    pub op: u32,
    pub id: u32,
    pub parent: i32,
    pub kind: u32,
    pub index: u32,
    pub text: Vec<u8>,
    pub label: Vec<u8>,
    pub checked: u8,
    pub appearance: Appearance,
    pub extent: f64,
    pub offset: f64,
    pub viewport_height: f32,
    pub item_count: u64,
    pub width: f32,
    pub height: f32,
    pub drawing: Vec<Draw>,
    pub name: Vec<u8>,
    pub version: u32,
    pub properties: Vec<u8>,
}

#[derive(Clone, Default, Debug, PartialEq, Serialize, Deserialize)]
pub struct Draw {
    pub op: u32,
    pub color: u32,
    pub args: [f32; 8],
    pub text: Vec<u8>,
}

// Keep the two conversions in lockstep and require every ABI field to be handled.
macro_rules! appearance {
    ($($field:ident : $ty:ty),+ $(,)?) => {
        #[derive(Clone, Default, Debug, PartialEq, Serialize, Deserialize)]
        pub struct Appearance {
            $(pub $field: $ty,)+
            pub font_family: Vec<u8>,
        }
        impl Appearance {
            unsafe fn capture(a: eidos::Appearance) -> Self {
                Self { $($field: a.$field,)+ font_family: unsafe { copy(a.font_family) } }
            }
            fn view(&self) -> eidos::Appearance {
                eidos::Appearance { $($field: self.$field,)+ font_family: bytes(&self.font_family) }
            }
        }
    };
}
appearance! {
    mask: u32, background_rgba: u32, foreground_rgba: u32, border_rgba: u32,
    font_size: f32, border_width: f32, corner_radius: f32, opacity: f32,
    enabled: u8, android_elevation: f32, macos_bezel_style: u32,
    hover_background_rgba: u32, font_weight: u32, font_italic: u8,
}

pub fn supported(c: &Command) -> bool {
    (matches!(c.op, 0..=8 | 11..=20 | 24 | 25 | 31..=41 | 45..=47)
        || (c.op == 42 && matches!(c.kind, 20 | 21))
        || (c.op == 43 && c.kind == 3)
        || (c.op == 44 && c.id == 0 && c.kind <= 2))
        && !(c.op == 0 && matches!(c.kind, 12 | 13))
        && !(c.op == 17 && c.kind != 0)
}

unsafe fn copy(b: Bytes) -> Vec<u8> {
    if b.len == 0 {
        return Vec::new();
    }
    unsafe { std::slice::from_raw_parts(b.data, b.len) }.to_vec()
}

/// Copies a command before the native batch expires.
///
/// # Safety
/// All nonempty byte fields and drawing arrays must be valid and readable for
/// the duration of this call, including the text of each drawing command.
pub unsafe fn capture(c: &Command) -> Op {
    let draws = if c.drawing.len == 0 {
        &[]
    } else {
        unsafe { std::slice::from_raw_parts(c.drawing.commands, c.drawing.len) }
    };
    Op {
        op: c.op,
        id: c.id,
        parent: c.parent,
        kind: c.kind,
        index: c.index,
        text: unsafe { copy(c.text) },
        label: unsafe { copy(c.label) },
        checked: c.checked,
        appearance: unsafe { Appearance::capture(c.appearance) },
        extent: c.virtual_info.extent,
        offset: c.virtual_info.offset,
        viewport_height: c.virtual_info.viewport_height,
        item_count: c.virtual_info.item_count,
        width: c.drawing.width,
        height: c.drawing.height,
        drawing: draws
            .iter()
            .map(|d| Draw {
                op: d.op,
                color: d.color,
                args: d.args,
                text: unsafe { copy(d.text) },
            })
            .collect(),
        name: unsafe { copy(c.native_extension.name) },
        version: c.native_extension.version,
        properties: unsafe { copy(c.native_extension.properties) },
    }
}

fn bytes(data: &[u8]) -> Bytes {
    Bytes {
        data: data.as_ptr(),
        len: data.len(),
    }
}

/// Returned ABI views borrow the payloads in both ops and draws. Keep both
/// unchanged until the host has finished applying the entire batch.
pub fn views(ops: &[Op], draws: &mut Vec<Vec<DrawCommand>>) -> Vec<Command> {
    draws.clear();
    ops.iter()
        .map(|c| {
            let commands = c
                .drawing
                .iter()
                .map(|d| DrawCommand {
                    op: d.op,
                    color: d.color,
                    args: d.args,
                    text: bytes(&d.text),
                })
                .collect::<Vec<_>>();
            let drawing = DrawingView {
                width: c.width,
                height: c.height,
                commands: commands.as_ptr(),
                len: commands.len(),
            };
            if !commands.is_empty() {
                draws.push(commands);
            }
            Command {
                op: c.op,
                id: c.id,
                parent: c.parent,
                kind: c.kind,
                index: c.index,
                text: bytes(&c.text),
                label: bytes(&c.label),
                checked: c.checked,
                appearance: c.appearance.view(),
                virtual_info: VirtualInfo {
                    extent: c.extent,
                    offset: c.offset,
                    viewport_height: c.viewport_height,
                    item_count: c.item_count,
                },
                drawing,
                native_extension: ExtensionView {
                    name: bytes(&c.name),
                    version: c.version,
                    properties: bytes(&c.properties),
                },
            }
        })
        .collect()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn round_trip_owns_all_nested_buffers() {
        let mut update = Update {
            generation: 7,
            frames: vec![(1, 2., 3., 4., 5.)],
            measures: vec![(1, 12., -1.)],
            ops: vec![
                Op {
                    text: b"hello".to_vec(),
                    label: b"title".to_vec(),
                    name: b"control".to_vec(),
                    properties: vec![0, 255, 0],
                    appearance: Appearance {
                        font_family: b"Georgia".to_vec(),
                        font_size: 16.,
                        ..Default::default()
                    },
                    drawing: vec![Draw {
                        text: b"canvas".to_vec(),
                        ..Default::default()
                    }],
                    item_count: u64::MAX,
                    ..Default::default()
                };
                24
            ],
        };
        let packed = encode(&update).unwrap();
        let decoded = decode::<Update>(&packed).unwrap();
        let mut draws = Vec::new();
        let commands = views(&decoded.ops, &mut draws);
        let copied: Vec<_> = commands.iter().map(|c| unsafe { capture(c) }).collect();
        drop(decoded);
        drop(draws);
        assert_eq!(copied, update.ops);
        update.ops = copied;
        assert_eq!(packed, encode(&update).unwrap());
    }

    #[test]
    fn strict_input_format() {
        let input = Input {
            generation: 123,
            events: vec![Event::Action(3, 1, b"ab".to_vec(), 0)],
        };
        let mut packet = encode(&input).unwrap();
        assert_eq!(&packet[..8], &123u64.to_le_bytes());
        assert_eq!(decode::<Input>(&packet).unwrap(), input);
        assert!(decode::<Input>(&packet[1..]).is_err());
        packet.push(0);
        assert!(decode::<Input>(&packet).is_err());
        assert!(decode::<Input>(&[255; 16]).is_err());
        assert!(decode::<Input>(&vec![0; LIMIT + 1]).is_err());
    }

    #[test]
    fn excludes_sensitive_controls_and_services() {
        for (op, kind, expected) in [
            (0, 12, false),
            (0, 13, false),
            (0, 14, true),
            (9, 0, false),
            (21, 0, false),
            (31, 0, true),
            (35, 15, true),
            (36, 0, true),
            (37, 15, true),
            (17, 0, true),
            (17, 1, false),
            (38, 1, true),
            (39, 3, true),
            (15, 0, true),
            (16, 0, true),
            (40, 17, true),
            (41, 15, true),
            (42, 0, false),
            (42, 20, true),
            (42, 21, true),
            (43, 3, true),
            (43, 12, false),
            (44, 0, true),
            (44, 1, true),
            (44, 2, true),
            (44, 3, false),
        ] {
            assert_eq!(
                supported(&Command {
                    op,
                    kind,
                    ..Default::default()
                }),
                expected
            );
        }
        assert_eq!(unsafe { capture(&Command::default()) }, Op::default());
    }
}
