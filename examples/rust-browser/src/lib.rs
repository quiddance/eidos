use eidos::{batch, signal, style, ui, NativeExtension, Signal, Ui};

pub struct ChromiumPage;

#[derive(Clone, Debug, PartialEq)]
pub enum Action {
    Idle,
    Navigate(String),
    Back,
    Forward,
    Reload,
    Stop,
}

#[derive(Clone, Debug, PartialEq)]
pub struct Command {
    pub sequence: u64,
    pub action: Action,
}

impl Command {
    fn issue(&mut self, action: Action) {
        self.sequence = self
            .sequence
            .checked_add(1)
            .expect("command sequence exhausted");
        self.action = action;
    }
}

#[derive(Clone, Debug, Default, PartialEq)]
pub struct PageState {
    pub loading: bool,
    pub can_go_back: bool,
    pub can_go_forward: bool,
    pub url: String,
    pub title: String,
    pub error: String,
}

impl NativeExtension for ChromiumPage {
    const NAME: &'static str = "dev.eidos.experimental.chromium.page";
    const VERSION: u32 = 2;
    type Properties = Command;
    type Event = PageState;

    fn encode(command: &Command) -> Vec<u8> {
        let (opcode, url) = match &command.action {
            Action::Idle => (0, ""),
            Action::Navigate(url) => (1, url.as_str()),
            Action::Back => (2, ""),
            Action::Forward => (3, ""),
            Action::Reload => (4, ""),
            Action::Stop => (5, ""),
        };
        let mut bytes = vec![opcode];
        bytes.extend(command.sequence.to_le_bytes());
        bytes.extend(
            u32::try_from(url.len())
                .expect("URL too long")
                .to_le_bytes(),
        );
        bytes.extend(url.as_bytes());
        bytes
    }

    fn decode_event(mut bytes: &[u8]) -> Result<PageState, String> {
        fn string(bytes: &mut &[u8]) -> Result<String, String> {
            let prefix = bytes.get(..4).ok_or("missing string length")?;
            let length = u32::from_le_bytes(prefix.try_into().unwrap()) as usize;
            *bytes = &bytes[4..];
            let value = bytes.get(..length).ok_or("truncated string")?;
            let value = std::str::from_utf8(value)
                .map_err(|_| "invalid UTF-8")?
                .to_owned();
            *bytes = &bytes[length..];
            Ok(value)
        }
        let flags = *bytes.first().ok_or("missing page flags")?;
        if flags & !7 != 0 {
            return Err("unknown page flags".into());
        }
        bytes = &bytes[1..];
        let state = PageState {
            loading: flags & 1 != 0,
            can_go_back: flags & 2 != 0,
            can_go_forward: flags & 4 != 0,
            url: string(&mut bytes)?,
            title: string(&mut bytes)?,
            error: string(&mut bytes)?,
        };
        if !bytes.is_empty() {
            return Err("trailing page event bytes".into());
        }
        Ok(state)
    }
}

fn action(command: &Signal<Command>, action: Action) -> impl FnMut() {
    let command = command.clone();
    move || command.update(|value| value.issue(action.clone()))
}

fn file_url(path: &std::path::Path) -> String {
    // Escape file-path bytes so spaces, # and Unicode survive URL parsing.
    let encoded: String = path
        .to_string_lossy()
        .bytes()
        .map(|byte| {
            if byte.is_ascii_alphanumeric() || b"/-._~".contains(&byte) {
                (byte as char).to_string()
            } else {
                format!("%{byte:02X}")
            }
        })
        .collect();
    format!("file://{encoded}")
}

fn local_page(name: &str) -> String {
    std::env::var("EIDOS_EXPERIMENT_PAGES")
        .map(|directory| file_url(&std::path::Path::new(&directory).join(name)))
        .unwrap_or_else(|_| "about:blank".into())
}

fn app() -> Ui {
    let mut ui = Ui::new("Eidos Browser", "dev.eidos.browser", 1100., 800.);
    let home = std::env::var("EIDOS_BROWSER_HOME").unwrap_or_else(|_| local_page("first.html"));
    let address = signal(home.clone());
    let command = signal(Command {
        sequence: 1,
        action: Action::Navigate(home),
    });
    let page = signal(PageState::default());
    let mounted = signal(true);
    let go = {
        let (address, command) = (address.clone(), command.clone());
        move || {
            let url = address.get().trim().to_owned();
            if !url.is_empty() {
                command.update(|value| value.issue(Action::Navigate(url)));
            }
        }
    };
    let toggle_page = {
        let (mounted, command, address, page) = (
            mounted.clone(),
            command.clone(),
            address.clone(),
            page.clone(),
        );
        move || {
            batch(|| {
                if !mounted.get() {
                    command.update(|value| value.issue(Action::Navigate(address.get())));
                    page.set(PageState::default());
                }
                mounted.update(|value| *value = !*value);
            })
        }
    };
    ui! { ui,
        column(padding: 12, gap: 8, grow: 1) {
            text("Eidos Browser • single tab");
            rust {
                let (back, forward, loading) = (page.clone(), page.clone(), page.clone());
                let (active, open) = (mounted.clone(), mounted.clone());
                ui.row(style! {gap:8}, |ui| {
                    ui.button("Back", action(&command, Action::Back)).style(move || style! {enabled:active.get() && back.get().can_go_back});
                    ui.button("Forward", action(&command, Action::Forward)).style(move || style! {enabled:open.get() && forward.get().can_go_forward});
                    let (open, loaded) = (mounted.clone(), page.clone());
                    ui.button("Reload", action(&command, Action::Reload)).style(move || style! {enabled:open.get() && !loaded.get().url.is_empty()});
                    let open = mounted.clone();
                    ui.button("Stop", action(&command, Action::Stop)).style(move || style! {enabled:open.get() && loading.get().loading});
                    ui.button("Close / open tab", toggle_page);
                });
                let open = mounted.clone();
                ui.row(style! {gap:8}, |ui| {
                    ui.input("Address", address.clone()).style(|| style! {grow:1});
                    ui.button("Go", go).style(move || style! {enabled:open.get()});
                });
                let read = page.clone();
                ui.text(move || {
                    let state = read.get();
                    if state.title.is_empty() { "Untitled page".into() } else { state.title }
                });
                let (read, open) = (page.clone(), mounted.clone());
                ui.text(move || {
                    let state = read.get();
                    if !open.get() { "Tab closed".into() }
                    else if !state.error.is_empty() { format!("Error: {}", state.error) }
                    else if state.loading { format!("Loading {}", state.url) }
                    else { format!("Ready: {}", state.url) }
                });
                let (read, write, address) = (command.clone(), page.clone(), address.clone());
                ui.show_when(move || mounted.get(), move |ui| {
                    ui.style(|| style! {grow:1});
                    let (read, write, address) = (read.clone(), write.clone(), address.clone());
                    ui.native::<ChromiumPage>("Browser page", move || read.get(), move |next| batch(|| {
                        let previous = write.get();
                        if !next.url.is_empty() && previous.url != next.url { address.set(next.url.clone()); }
                        write.set(next);
                    })).style(|| style! {grow:1});
                }).style(|| style! {grow:1});
            }
        }
    }
    ui
}
eidos::app!(app);

#[cfg(test)]
mod tests {
    use super::*;
    fn event() -> Vec<u8> {
        let mut bytes = vec![7];
        for value in ["file:///first.html", "Page λ", ""] {
            bytes.extend((value.len() as u32).to_le_bytes());
            bytes.extend(value.as_bytes());
        }
        bytes
    }
    #[test]
    fn navigation_retains_page_and_close_rejects_stale_events() {
        let scope = eidos::Scope::new();
        scope.run(|| {
            let mut ui = app();
            let page_id = ui.inspect().iter().find(|node| node.kind == 9).unwrap().id;
            let reload = ui
                .inspect()
                .iter()
                .find(|node| node.text == "Reload")
                .unwrap()
                .id;
            let toggle = ui
                .inspect()
                .iter()
                .find(|node| node.text == "Close / open tab")
                .unwrap()
                .id;
            let mut updates = eidos::Commands::default();
            assert_eq!(unsafe { eidos::eidos_ui_updates(&mut ui, &mut updates) }, 1);
            assert_eq!(
                unsafe { eidos::eidos_ui_event(&mut ui, reload, 0, eidos::Bytes::default(), 0) },
                0
            );
            assert_eq!(unsafe { eidos::eidos_ui_updates(&mut ui, &mut updates) }, 1);
            assert_eq!(
                updates.len, 0,
                "Reload must preserve pending initial navigation"
            );
            let snapshot = event();
            assert_eq!(
                unsafe {
                    eidos::eidos_ui_extension_event(
                        &mut ui,
                        page_id,
                        eidos::Bytes {
                            data: snapshot.as_ptr(),
                            len: snapshot.len(),
                        },
                    )
                },
                1
            );
            assert_eq!(unsafe { eidos::eidos_ui_updates(&mut ui, &mut updates) }, 1);
            assert_eq!(
                unsafe { eidos::eidos_ui_event(&mut ui, reload, 0, eidos::Bytes::default(), 0) },
                1
            );
            assert_eq!(unsafe { eidos::eidos_ui_updates(&mut ui, &mut updates) }, 1);
            let changes = unsafe { std::slice::from_raw_parts(updates.data, updates.len) };
            assert!(changes
                .iter()
                .any(|command| command.op == 8 && command.id == page_id));
            assert_eq!(
                ui.inspect().iter().find(|node| node.kind == 9).unwrap().id,
                page_id
            );
            assert_eq!(
                unsafe { eidos::eidos_ui_event(&mut ui, toggle, 0, eidos::Bytes::default(), 0) },
                1
            );
            assert!(!ui.inspect().iter().any(|node| node.kind == 9));
            let bytes = event();
            assert_eq!(
                unsafe {
                    eidos::eidos_ui_extension_event(
                        &mut ui,
                        page_id,
                        eidos::Bytes {
                            data: bytes.as_ptr(),
                            len: bytes.len(),
                        },
                    )
                },
                0
            );
            assert_eq!(
                unsafe { eidos::eidos_ui_event(&mut ui, toggle, 0, eidos::Bytes::default(), 0) },
                1
            );
            assert_ne!(
                ui.inspect().iter().find(|node| node.kind == 9).unwrap().id,
                page_id
            );
        });
    }
    #[test]
    fn local_urls_escape_path_delimiters_and_utf8() {
        assert_eq!(
            file_url(std::path::Path::new("/tmp/a #λ/first.html")),
            "file:///tmp/a%20%23%CE%BB/first.html"
        );
    }
    #[test]
    fn command_layout_and_repeated_actions() {
        let mut command = Command {
            sequence: 1,
            action: Action::Navigate("about:blank".into()),
        };
        let bytes = ChromiumPage::encode(&command);
        assert_eq!(bytes[0], 1);
        assert_eq!(&bytes[1..9], &1u64.to_le_bytes());
        assert_eq!(&bytes[9..13], &11u32.to_le_bytes());
        assert_eq!(&bytes[13..], b"about:blank");
        for opcode in 2..=5 {
            command.issue(
                [Action::Back, Action::Forward, Action::Reload, Action::Stop][opcode - 2].clone(),
            );
            let bytes = ChromiumPage::encode(&command);
            assert_eq!(bytes.len(), 13);
            assert_eq!(bytes[0], opcode as u8);
        }
        let before = ChromiumPage::encode(&command);
        command.issue(Action::Stop);
        assert_ne!(before, ChromiumPage::encode(&command));
    }
    #[test]
    fn snapshot_validation_rejects_truncation_flags_utf8_and_trailing_bytes() {
        let bytes = event();
        let page = ChromiumPage::decode_event(&bytes).unwrap();
        assert!(page.loading && page.can_go_back && page.can_go_forward);
        assert_eq!(page.title, "Page λ");
        for length in 0..bytes.len() {
            assert!(ChromiumPage::decode_event(&bytes[..length]).is_err());
        }
        let mut bad = bytes.clone();
        bad[0] = 8;
        assert!(ChromiumPage::decode_event(&bad).is_err());
        let mut bad = bytes.clone();
        bad[5] = 255;
        assert!(ChromiumPage::decode_event(&bad).is_err());
        let mut bad = bytes;
        bad.push(0);
        assert!(ChromiumPage::decode_event(&bad).is_err());
    }
}
