use super::*;

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct TextRange {
    pub start: u32,
    pub end: u32,
}
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct TextStyle {
    pub bold: bool,
    pub italic: bool,
    pub underline: bool,
    pub strikethrough: bool,
    pub foreground: Option<Color>,
}
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct TextRun {
    pub range: TextRange,
    pub style: TextStyle,
}
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct EditorState {
    pub text: String,
    pub selection: TextRange,
    pub composition: Option<TextRange>,
    pub runs: Vec<TextRun>,
    pub read_only: bool,
}
impl EditorState {
    pub fn plain(text: impl Into<String>) -> Self {
        Self {
            text: text.into().replace("\r\n", "\n").replace('\r', "\n"),
            selection: TextRange::default(),
            composition: None,
            runs: vec![],
            read_only: false,
        }
    }
    pub fn validate(&self) -> Result<(), String> {
        if self.text.contains(['\0', '\r'])
            || self.runs.len() > 4096
            || 44 + self.text.len() + 16 * self.runs.len() > 1_048_576
        {
            return Err("editor text/runs exceed bounds or contain NUL/CR".into());
        }
        let mut endpoints = vec![self.selection.start, self.selection.end];
        if self.selection.start > self.selection.end {
            return Err("reversed editor selection".into());
        }
        if let Some(r) = self.composition {
            if r.start > r.end {
                return Err("reversed editor composition".into());
            }
            endpoints.extend([r.start, r.end]);
        }
        let mut end = 0;
        for run in &self.runs {
            if run.range.start >= run.range.end || run.range.start < end {
                return Err("editor runs must be sorted and disjoint".into());
            }
            endpoints.extend([run.range.start, run.range.end]);
            end = run.range.end;
        }
        endpoints.sort_unstable();
        endpoints.dedup();
        let mut pending = endpoints.into_iter().peekable();
        let mut offset = 0;
        for c in self.text.chars() {
            if pending.peek() == Some(&offset) {
                pending.next();
            }
            offset += c.len_utf16() as u32;
            if pending.peek().is_some_and(|p| *p < offset) {
                return Err("editor range splits a UTF-16 scalar".into());
            }
        }
        if pending.peek() == Some(&offset) {
            pending.next();
        }
        if pending.next().is_some() {
            return Err("editor range exceeds text".into());
        }
        Ok(())
    }
    /// Changes only the attributes modified by `edit`, retaining attributes outside the range.
    pub fn format(
        &mut self,
        range: TextRange,
        mut edit: impl FnMut(&mut TextStyle),
    ) -> Result<(), String> {
        self.validate()?;
        let mut probe = self.clone();
        probe.selection = range;
        probe.composition = None;
        probe.validate()?;
        if range.start == range.end {
            return Ok(());
        }
        let mut points = BTreeSet::from([range.start, range.end]);
        for run in &self.runs {
            points.insert(run.range.start);
            points.insert(run.range.end);
        }
        let points: Vec<_> = points.into_iter().collect();
        let mut runs: Vec<TextRun> = vec![];
        let mut run_index = 0;
        for pair in points.windows(2) {
            let (start, end) = (pair[0], pair[1]);
            while self
                .runs
                .get(run_index)
                .is_some_and(|r| r.range.end <= start)
            {
                run_index += 1;
            }
            let mut style = self
                .runs
                .get(run_index)
                .filter(|r| r.range.start <= start && r.range.end >= end)
                .map(|r| r.style)
                .unwrap_or_default();
            if start >= range.start && end <= range.end {
                edit(&mut style);
            }
            if style == TextStyle::default() {
                continue;
            }
            if let Some(last) = runs
                .last_mut()
                .filter(|r| r.range.end == start && r.style == style)
            {
                last.range.end = end;
            } else {
                runs.push(TextRun {
                    range: TextRange { start, end },
                    style,
                });
            }
        }
        probe = self.clone();
        probe.runs = runs;
        probe.validate()?;
        self.runs = probe.runs;
        Ok(())
    }
}

// Native observations become the comparison baseline before their signal echo runs.
pub(super) struct EditRevision<T> {
    pub value: u64,
    pub state: Option<T>,
    pub serial: u64,
}
impl<T> Default for EditRevision<T> {
    fn default() -> Self {
        Self {
            value: 0,
            state: None,
            serial: 0,
        }
    }
}
impl<T: Clone + PartialEq> EditRevision<T> {
    pub fn observe(&mut self, state: &T) -> u64 {
        if self.state.as_ref() != Some(state) {
            self.value = self
                .value
                .checked_add(1)
                .expect("control revision exhausted");
            self.state = Some(state.clone());
            self.serial = 0;
        }
        self.value
    }
    pub fn accept(&mut self, state: &T) {
        self.state = Some(state.clone());
    }
}
pub(super) fn word(bytes: &[u8], at: usize) -> u32 {
    u32::from_le_bytes(bytes[at..at + 4].try_into().unwrap())
}
pub(super) fn revision(bytes: &[u8]) -> u64 {
    u64::from_le_bytes(bytes[..8].try_into().unwrap())
}
struct EditorExtension;
impl NativeExtension for EditorExtension {
    const NAME: &'static str = "dev.eidos.editor";
    const VERSION: u32 = 1;
    type Properties = (u64, EditorState);
    type Event = (u64, u64, EditorState);
    fn encode((revision, state): &Self::Properties) -> Vec<u8> {
        state.validate().expect("invalid editor state");
        let mut b = revision.to_le_bytes().to_vec();
        b.extend_from_slice(&0u64.to_le_bytes());
        let composition = state.composition.unwrap_or(TextRange {
            start: u32::MAX,
            end: u32::MAX,
        });
        for v in [
            u32::from(state.read_only),
            state.selection.start,
            state.selection.end,
            composition.start,
            composition.end,
            state.text.len() as u32,
            state.runs.len() as u32,
        ] {
            b.extend_from_slice(&v.to_le_bytes());
        }
        b.extend_from_slice(state.text.as_bytes());
        for r in &state.runs {
            let s = r.style;
            let flags = u32::from(s.bold)
                | (u32::from(s.italic) << 1)
                | (u32::from(s.underline) << 2)
                | (u32::from(s.strikethrough) << 3)
                | (u32::from(s.foreground.is_some()) << 4);
            for v in [
                r.range.start,
                r.range.end,
                flags,
                s.foreground.map_or(0, |c| c.0),
            ] {
                b.extend_from_slice(&v.to_le_bytes());
            }
        }
        b
    }
    fn decode_event(b: &[u8]) -> Result<Self::Event, String> {
        if b.len() < 44 || b.len() > 1_048_576 {
            return Err("invalid editor payload length".into());
        }
        let (len, count) = (word(b, 36) as usize, word(b, 40) as usize);
        if count > 4096
            || 44usize
                .checked_add(len)
                .and_then(|n| n.checked_add(count * 16))
                != Some(b.len())
            || word(b, 16) > 1
        {
            return Err("invalid editor header".into());
        }
        let rev = revision(b);
        let serial = u64::from_le_bytes(b[8..16].try_into().unwrap());
        if rev == 0 || serial == 0 {
            return Err("editor event requires revision and serial".into());
        }
        let composition = match (word(b, 28), word(b, 32)) {
            (u32::MAX, u32::MAX) => None,
            (start, end) => Some(TextRange { start, end }),
        };
        let mut state = EditorState {
            text: std::str::from_utf8(&b[44..44 + len])
                .map_err(|_| "invalid editor UTF-8")?
                .into(),
            selection: TextRange {
                start: word(b, 20),
                end: word(b, 24),
            },
            composition,
            runs: vec![],
            read_only: word(b, 16) == 1,
        };
        for at in (44 + len..b.len()).step_by(16) {
            let flags = word(b, at + 8);
            let color = word(b, at + 12);
            if flags & !31 != 0 || flags & 16 == 0 && color != 0 {
                return Err("invalid editor run flags/color".into());
            }
            state.runs.push(TextRun {
                range: TextRange {
                    start: word(b, at),
                    end: word(b, at + 4),
                },
                style: TextStyle {
                    bold: flags & 1 != 0,
                    italic: flags & 2 != 0,
                    underline: flags & 4 != 0,
                    strikethrough: flags & 8 != 0,
                    foreground: (flags & 16 != 0).then_some(Color(color)),
                },
            });
        }
        state.validate()?;
        Ok((rev, serial, state))
    }
}
impl Ui {
    pub fn editor(&mut self, label: impl Into<String>, state: Signal<EditorState>) -> Element {
        let revision = Rc::new(RefCell::new(EditRevision::default()));
        let observed = revision.clone();
        let read = state.clone();
        self.native::<EditorExtension>(
            label,
            move || {
                let s = read.get();
                s.validate().expect("invalid editor state");
                let r = observed.borrow_mut().observe(&s);
                (r, s)
            },
            move |(r, serial, next)| {
                let current = state.get();
                let mut tracker = revision.borrow_mut();
                if tracker.observe(&current) != r
                    || serial <= tracker.serial
                    || next.read_only != current.read_only
                    || current.read_only && (next.text != current.text || next.runs != current.runs)
                {
                    return;
                }
                tracker.serial = serial;
                tracker.accept(&next);
                drop(tracker);
                if current != next {
                    state.set(next);
                }
            },
        )
    }
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn plain_normalizes_line_endings_and_direct_states_reject_cr() {
        assert_eq!(EditorState::plain("a\r\nb\rc\n").text, "a\nb\nc\n");
        let mut state = EditorState::plain("a");
        state.text = "a\rb".into();
        assert!(state.validate().is_err());
    }
    #[test]
    fn unicode_ranges_and_formatting_preserve_other_attributes() {
        let mut s = EditorState::plain("a😀z");
        s.selection = TextRange { start: 1, end: 2 };
        assert!(s.validate().is_err());
        s.selection = TextRange { start: 1, end: 3 };
        s.format(s.selection, |v| v.bold = true).unwrap();
        s.format(TextRange { start: 0, end: 4 }, |v| v.italic = true)
            .unwrap();
        assert_eq!(s.runs.len(), 3);
        assert!(s.runs[1].style.bold && s.runs[1].style.italic);
        let mut b = EditorExtension::encode(&(1, s.clone()));
        b[8..16].copy_from_slice(&1u64.to_le_bytes());
        assert_eq!(EditorExtension::decode_event(&b).unwrap().2, s);
        b.push(0);
        assert!(EditorExtension::decode_event(&b).is_err());
    }

    #[test]
    fn composition_and_selection_are_independent_but_ordered() {
        let mut state = EditorState::plain("a😀z");
        state.selection = TextRange { start: 4, end: 4 };
        state.composition = Some(TextRange { start: 1, end: 3 });
        assert!(state.validate().is_ok());
        state.composition = Some(TextRange { start: 3, end: 1 });
        assert!(state.validate().is_err());
    }
    #[test]
    fn large_ascii_with_few_ranges() {
        let mut s = EditorState::plain("a".repeat(900_000));
        s.selection = TextRange {
            start: 899_999,
            end: 900_000,
        };
        assert!(s.validate().is_ok());
        s.selection.end += 1;
        assert!(s.validate().is_err());
    }
    #[test]
    fn native_echo_stale_serial_read_only_and_queued_application_change() {
        let state = signal(EditorState::plain("a"));
        let mut ui = Ui::new("Editor", "dev.eidos.test", 400., 300.);
        let e = ui.editor("Document", state.clone());
        let send = |ui: &mut Ui, r: u64, serial: u64, s: EditorState| {
            let mut b = EditorExtension::encode(&(r, s));
            b[8..16].copy_from_slice(&serial.to_le_bytes());
            unsafe {
                eidos_ui_extension_event(
                    ui,
                    e.id,
                    Bytes {
                        data: b.as_ptr(),
                        len: b.len(),
                    },
                )
            }
        };
        assert_eq!(send(&mut ui, 1, 1, EditorState::plain("b")), 1);
        assert_eq!(send(&mut ui, 1, 2, EditorState::plain("c")), 1);
        assert_eq!(state.get().text, "c");
        send(&mut ui, 1, 1, EditorState::plain("bad"));
        assert_eq!(state.get().text, "c");
        batch(|| {
            state.set(EditorState::plain("external"));
            send(&mut ui, 1, 3, EditorState::plain("stale"));
        });
        assert_eq!(state.get().text, "external");
        state.update(|s| s.read_only = true);
        let mut bad = state.get();
        bad.text = "bad".into();
        send(&mut ui, 3, 1, bad);
        assert_eq!(state.get().text, "external");
    }
}
