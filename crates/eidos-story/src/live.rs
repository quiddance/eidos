//! Optional token-file overrides for the first catalog theme in watch mode.
use eidos::{Color, DesignTokens, SendError, Signal, Tokens, Ui};
use eidos_figma::Literal;
use std::{cell::RefCell, fs, path::PathBuf, rc::Rc, sync::mpsc, thread, time::Duration};

type Entries = Vec<(String, Literal)>;

fn overlay(base: &DesignTokens, entries: Entries) -> Result<DesignTokens, String> {
    let mut updated = base.clone();
    for (key, value) in entries {
        match value {
            Literal::Alias(target) => updated.alias(key, target),
            Literal::Color(c) => updated.set(key, Color(c)),
            Literal::Number(n) => updated.set(key, n),
            Literal::Boolean(b) => updated.set(key, b),
            Literal::Text(s) => updated.set(key, s),
        }
    }
    // A mistyped override must not invalidate a component's typed lookups.
    let original = Tokens::default();
    original.replace(base.clone())?;
    let next = Tokens::default();
    next.replace(updated.clone())?;
    for key in original.names() {
        if std::mem::discriminant(&original.get(&key).unwrap())
            != std::mem::discriminant(&next.get(&key).unwrap())
        {
            return Err(format!("token {key:?} changed type"));
        }
    }
    Ok(updated)
}

pub(super) fn watch(
    ui: &Ui,
    themes: &[(String, DesignTokens)],
    selected: Signal<usize>,
) -> Option<Rc<RefCell<DesignTokens>>> {
    let path = PathBuf::from(std::env::var_os("EIDOS_STORY_TOKENS")?);
    let mode = std::env::var("EIDOS_STORY_MODE")
        .ok()
        .filter(|s| !s.is_empty());
    let tokens = ui.tokens();
    let base = themes.first().map(|(_, t)| t.clone()).unwrap_or_else(|| {
        let mut base = DesignTokens::new();
        for (name, value) in tokens.entries() {
            base.set(name, value);
        }
        base
    });
    let read = |s: &str| eidos_figma::parse(s, mode.as_deref());
    let initial = fs::read_to_string(&path).ok();
    let mut current = base.clone();
    if let Some(text) = &initial {
        match read(text).and_then(|entries| overlay(&base, entries)) {
            Ok(tokens) => current = tokens,
            Err(e) => eprintln!("Gallery tokens: {e}"),
        }
    }
    let result = Rc::new(RefCell::new(current));
    let save = result.clone();
    if selected.get() == 0 {
        tokens
            .replace(save.borrow().clone())
            .expect("invalid theme");
    }
    let sender = ui.channel(1, move |entries: Entries| match overlay(&base, entries) {
        Ok(updated) => {
            if selected.get() == 0 {
                tokens.replace(updated.clone()).expect("validated theme");
            }
            *save.borrow_mut() = updated;
        }
        Err(e) => eprintln!("Gallery tokens: {e}"),
    });
    // Closing the surface drops the channel handler and the stop sender. Never
    // wait for a filesystem read on the native UI thread.
    let (stop, stopped) = mpsc::channel::<()>();
    ui.on_lifecycle(move |_| {
        let _ = &stop;
    });
    thread::spawn(move || {
        let mut previous = initial;
        while let Err(mpsc::RecvTimeoutError::Timeout) =
            stopped.recv_timeout(Duration::from_millis(200))
        {
            let text = match fs::read_to_string(&path) {
                Ok(text) => text,
                Err(_) => continue, // Can disappear briefly during an atomic save.
            };
            if Some(&text) == previous.as_ref() {
                continue;
            }
            match eidos_figma::parse(&text, mode.as_deref()) {
                Ok(entries) => match sender.try_send(entries) {
                    Ok(()) => {}
                    Err(SendError::Full(_)) => continue,
                    Err(SendError::Closed(_)) => break,
                },
                Err(e) => eprintln!("Gallery tokens: {e}"),
            }
            previous = Some(text);
        }
    });
    Some(result)
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn file_edits_keep_aliases_and_reject_type_changes() {
        let mut base = DesignTokens::new();
        base.set("size", 8.);
        base.alias("inset", "size");
        let next = overlay(&base, vec![("size".into(), Literal::Number(14.))]).unwrap();
        let tokens = Tokens::default();
        tokens.replace(next).unwrap();
        assert_eq!(tokens.number("inset"), Some(14.));
        assert!(overlay(&base, vec![("size".into(), Literal::Boolean(true))]).is_err());
    }
}
