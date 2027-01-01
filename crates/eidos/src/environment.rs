//! Read-only native appearance and motion preferences.
use super::*;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum ColorScheme {
    Light,
    Dark,
}

/// Native preferences, not a guarantee that all native controls use this palette.
/// An unknown field is `None`; absence of the first snapshot is represented by
/// the outer `Option` returned by `Ui::environment`.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Environment {
    pub preferred_color_scheme: Option<ColorScheme>,
    pub reduced_motion: Option<bool>,
}

/// Windows system colors and high contrast preference for custom presentation.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct WindowsPalette {
    pub high_contrast: bool,
    pub foreground: Color,
    pub background: Color,
}

impl Ui {
    /// Observes system palette changes even when the color scheme stays the same.
    /// Returns `None` until the host supplies a Windows palette.
    pub fn windows_palette(&self) -> Memo<Option<WindowsPalette>> {
        let palette = self.inner.borrow().windows_palette.clone();
        memo(move || palette.get())
    }

    /// The active theme's scheme, falling back to the native preference.
    pub fn color_scheme(&self) -> Memo<Option<ColorScheme>> {
        let inner = self.inner.borrow();
        let scheme = inner.theme_scheme.clone();
        let environment = inner.environment.clone();
        memo(move || {
            scheme
                .get()
                .or_else(|| environment.get()?.preferred_color_scheme)
        })
    }

    /// Observes the host's preferences with an ordinary scoped, read-only memo.
    pub fn environment(&self) -> Memo<Option<Environment>> {
        let environment = self.inner.borrow().environment.clone();
        memo(move || environment.get())
    }
}

fn decode(bytes: &[u8]) -> Result<(Environment, Option<WindowsPalette>), String> {
    let word = |offset| u32::from_le_bytes(bytes[offset..offset + 4].try_into().unwrap());
    let palette = match bytes.len() {
        12 if word(0) == 1 => None,
        24 if word(0) == 2 => Some(WindowsPalette {
            high_contrast: match word(12) {
                0 => false,
                1 => true,
                _ => return Err("invalid Windows high contrast preference".into()),
            },
            foreground: Color(word(16)),
            background: Color(word(20)),
        }),
        _ => return Err("invalid environment snapshot version or size".into()),
    };
    let preferred_color_scheme = match word(4) {
        0 => None,
        1 => Some(ColorScheme::Light),
        2 => Some(ColorScheme::Dark),
        _ => return Err("invalid environment color scheme".into()),
    };
    let reduced_motion = match word(8) {
        0 => None,
        1 => Some(false),
        2 => Some(true),
        _ => return Err("invalid environment motion preference".into()),
    };
    Ok((
        Environment {
            preferred_color_scheme,
            reduced_motion,
        },
        palette,
    ))
}

/// # Safety
/// `app` must be live and on its owning thread. A non-null snapshot pointer must
/// address `snapshot.len` readable bytes. Call outside borrowed update batches.
#[no_mangle]
pub unsafe extern "C" fn eidos_ui_environment(app: *mut Ui, snapshot: Bytes) -> i32 {
    boundary(app, |ui| {
        if !matches!(snapshot.len, 12 | 24) || snapshot.data.is_null() {
            return Err("environment snapshot must contain 12 or 24 readable bytes".into());
        }
        let (value, colors) = decode(std::slice::from_raw_parts(snapshot.data, snapshot.len))?;
        let (environment, palette) = {
            let inner = ui.inner.borrow();
            if inner.dispatcher.is_closing() {
                return Ok(());
            }
            (inner.environment.clone(), inner.windows_palette.clone())
        };
        batch(|| {
            environment.set(Some(value));
            palette.set(colors);
        });
        Ok(())
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    fn snapshot(version: u32, color: u32, motion: u32) -> [u8; 12] {
        let mut bytes = [0; 12];
        bytes[..4].copy_from_slice(&version.to_le_bytes());
        bytes[4..8].copy_from_slice(&color.to_le_bytes());
        bytes[8..].copy_from_slice(&motion.to_le_bytes());
        bytes
    }
    fn send(ui: &mut Ui, bytes: &[u8]) -> i32 {
        unsafe {
            eidos_ui_environment(
                ui,
                Bytes {
                    data: bytes.as_ptr(),
                    len: bytes.len(),
                },
            )
        }
    }
    fn app() -> Ui {
        Ui::new("Environment", "dev.eidos.environment", 100., 100.)
    }

    #[test]
    fn all_supported_fields_and_unknowns_decode() {
        for color in 0..=2 {
            for motion in 0..=2 {
                let (value, palette) = decode(&snapshot(1, color, motion)).unwrap();
                assert_eq!(palette, None);
                assert_eq!(
                    value.preferred_color_scheme,
                    [None, Some(ColorScheme::Light), Some(ColorScheme::Dark)][color as usize]
                );
                assert_eq!(
                    value.reduced_motion,
                    [None, Some(false), Some(true)][motion as usize]
                );
            }
        }
    }

    fn windows(contrast: u32, foreground: u32) -> Vec<u8> {
        [2, 1, 2, contrast, foreground, 0x12345678]
            .into_iter()
            .flat_map(u32::to_le_bytes)
            .collect()
    }

    #[test]
    fn windows_palette_changes_are_atomic_and_scoped_to_one_host() {
        let mut ui = app();
        let mut peer = app();
        let environment = ui.environment();
        let palette = ui.windows_palette();
        let seen = Rc::new(RefCell::new(Vec::new()));
        let output = seen.clone();
        let _effect = effect(move || output.borrow_mut().push((environment.get(), palette.get())));
        let first = windows(0, 0xabcdef90);
        let second = windows(1, 0xabcdef90);
        let third = windows(1, 0x87654321);
        assert_eq!(send(&mut ui, &first), 1);
        assert_eq!(send(&mut peer, &first), 1);
        assert_eq!(send(&mut ui, &second), 1);
        assert_eq!(send(&mut ui, &third), 1);
        assert_eq!(send(&mut ui, &third), 1);
        assert_eq!(send(&mut ui, &snapshot(1, 1, 2)), 1);
        let env = Some(Environment {
            preferred_color_scheme: Some(ColorScheme::Light),
            reduced_motion: Some(true),
        });
        let colors = |high_contrast, foreground| {
            Some(WindowsPalette {
                high_contrast,
                foreground: Color(foreground),
                background: Color(0x12345678),
            })
        };
        assert_eq!(
            *seen.borrow(),
            [
                (None, None),
                (env, colors(false, 0xabcdef90)),
                (env, colors(true, 0xabcdef90)),
                (env, colors(true, 0x87654321)),
                (env, None),
            ]
        );
        assert_eq!(peer.windows_palette().get(), colors(false, 0xabcdef90));
    }

    #[test]
    fn invalid_and_late_snapshots_leave_the_palette_intact() {
        let mut ui = app();
        let palette = ui.windows_palette();
        let environment = ui.environment();
        assert_eq!(send(&mut ui, &windows(1, 0xfedcba98)), 1);
        let before = (environment.get(), palette.get());
        let invalid = windows(2, 0);
        let mut wrong_version = windows(0, 0);
        wrong_version[..4].copy_from_slice(&1u32.to_le_bytes());
        let mut wrong_motion = windows(0, 0);
        wrong_motion[8] = 3;
        for bytes in [&invalid[..], &invalid[..23], &wrong_version, &wrong_motion] {
            assert_eq!(send(&mut ui, bytes), 0);
            assert_eq!((environment.get(), palette.get()), before);
        }
        assert_eq!(unsafe { eidos_ui_lifecycle(&mut ui, 5) }, 1);
        assert_eq!(send(&mut ui, &windows(0, 0)), 1);
        assert_eq!(send(&mut ui, &snapshot(1, 0, 0)), 1);
        let inner = Rc::downgrade(&ui.inner);
        drop(ui);
        assert!(inner.upgrade().is_none());
        assert_eq!((environment.get(), palette.get()), before);
    }

    #[test]
    fn malformed_snapshots_preserve_the_last_value() {
        let mut ui = app();
        let observed = ui.environment();
        assert_eq!(observed.get(), None);
        assert_eq!(send(&mut ui, &snapshot(1, 1, 2)), 1);
        let before = observed.get();
        for bytes in [
            vec![],
            vec![0; 11],
            vec![0; 13],
            snapshot(2, 1, 2).to_vec(),
            snapshot(1, 3, 2).to_vec(),
            snapshot(1, 1, 3).to_vec(),
        ] {
            assert_eq!(send(&mut ui, &bytes), 0);
            assert_eq!(observed.get(), before);
        }
        assert_eq!(
            unsafe {
                eidos_ui_environment(
                    &mut ui,
                    Bytes {
                        data: std::ptr::null(),
                        len: 12,
                    },
                )
            },
            0
        );
        assert_eq!(observed.get(), before);
    }

    #[test]
    fn snapshots_are_atomic_equal_filtered_and_batch_with_other_state() {
        let mut ui = app();
        let environment = ui.environment();
        let other = signal(0);
        let seen = Rc::new(RefCell::new(Vec::new()));
        let output = seen.clone();
        let read = other.clone();
        let _effect = effect(move || output.borrow_mut().push((environment.get(), read.get())));
        let bytes = snapshot(1, 2, 2);
        batch(|| {
            assert_eq!(send(&mut ui, &bytes), 1);
            other.set(1);
            assert_eq!(send(&mut ui, &bytes), 1);
        });
        assert_eq!(seen.borrow().len(), 2);
        assert_eq!(
            seen.borrow()[1],
            (
                Some(Environment {
                    preferred_color_scheme: Some(ColorScheme::Dark),
                    reduced_motion: Some(true)
                }),
                1
            )
        );
        assert_eq!(send(&mut ui, &bytes), 1);
        assert_eq!(seen.borrow().len(), 2);
        assert_eq!(send(&mut ui, &snapshot(1, 0, 0)), 1);
        assert_eq!(
            seen.borrow().last().unwrap().0,
            Some(Environment {
                preferred_color_scheme: None,
                reduced_motion: None
            })
        );
    }

    #[test]
    fn theme_scheme_overrides_host_changes_until_cleared() {
        let mut ui = app();
        let scheme = ui.color_scheme();
        assert_eq!(scheme.get(), None);
        let mut theme = DesignTokens::new();
        theme.set_color_scheme(Some(ColorScheme::Light));
        ui.set_tokens(theme.clone()).unwrap();
        assert_eq!(scheme.get(), Some(ColorScheme::Light));
        assert_eq!(send(&mut ui, &snapshot(1, 2, 2)), 1);
        assert_eq!(scheme.get(), Some(ColorScheme::Light));
        assert_eq!(ui.environment().get().unwrap().reduced_motion, Some(true));
        ui.set_tokens(theme.clone()).unwrap();
        theme.set_color_scheme(Some(ColorScheme::Dark));
        theme.alias("missing", "broken");
        assert!(ui.set_tokens(theme).is_err());
        assert_eq!(scheme.get(), Some(ColorScheme::Light));
        ui.set_tokens(DesignTokens::new()).unwrap();
        assert_eq!(scheme.get(), Some(ColorScheme::Dark));
        assert_eq!(send(&mut ui, &snapshot(1, 1, 2)), 1);
        assert_eq!(scheme.get(), Some(ColorScheme::Light));
        let inner = ui.inner.borrow();
        let changes: Vec<_> = inner
            .pending
            .iter()
            .filter(|c| c.op == 44)
            .map(|c| (c.id, c.kind))
            .collect();
        assert_eq!(changes, [(0, 1), (0, 0)]);
    }

    #[test]
    fn reduced_motion_stops_only_unknown_rings_and_preserves_identity() {
        let mut ui = app();
        let state = signal(Progress::Indeterminate);
        let read = state.clone();
        let ring = ui.progress_ring("Loading", move || read.get());
        assert_eq!(send(&mut ui, &snapshot(1, 1, 2)), 1);
        assert_eq!(send(&mut ui, &snapshot(1, 2, 2)), 1);
        assert_eq!(send(&mut ui, &snapshot(1, 2, 1)), 1);
        state.set(Progress::Fraction(0.5));
        assert_eq!(send(&mut ui, &snapshot(1, 2, 2)), 1);
        state.set(Progress::Indeterminate);
        let inner = ui.inner.borrow();
        let modes: Vec<_> = inner
            .pending
            .iter()
            .filter(|cmd| cmd.id == ring.id)
            .filter_map(|cmd| {
                cmd.native_extension
                    .as_ref()
                    .map(|ext| (cmd.op, ext.properties[0]))
            })
            .collect();
        assert_eq!(modes, [(0, 1), (8, 4), (8, 1), (8, 0), (8, 4)]);
    }

    #[test]
    fn reactive_mounts_and_child_contexts_do_not_borrow_or_close_the_host() {
        let mut ui = app();
        let environment = ui.environment();
        ui.show_when(
            move || {
                environment
                    .get()
                    .is_some_and(|e| e.reduced_motion == Some(true))
            },
            |ui| {
                ui.text(|| "Reduced motion".into());
            },
        );
        ui.column(Style::default(), |ui| {
            ui.text(|| "Sibling".into());
        });
        let original = ui.inner.borrow().nodes.len();
        assert_eq!(send(&mut ui, &snapshot(1, 1, 2)), 1);
        assert!(ui.inner.borrow().nodes.len() > original);
        assert_eq!(send(&mut ui, &snapshot(1, 1, 1)), 1);
        assert_eq!(ui.inner.borrow().nodes.len(), original);
    }

    #[test]
    fn scoped_observers_retire_and_valid_updates_after_closing_are_ignored() {
        let mut ui = app();
        let scope = Scope::new();
        let count = Rc::new(Cell::new(0));
        let output = count.clone();
        scope.run(|| {
            let environment = ui.environment();
            effect(move || {
                let _ = environment.get();
                output.set(output.get() + 1);
            });
        });
        assert_eq!(send(&mut ui, &snapshot(1, 1, 1)), 1);
        assert_eq!(count.get(), 2);
        drop(scope);
        assert_eq!(send(&mut ui, &snapshot(1, 2, 2)), 1);
        assert_eq!(count.get(), 2);
        let observed = ui.environment();
        let before = observed.get();
        assert_eq!(unsafe { eidos_ui_lifecycle(&mut ui, 5) }, 1);
        assert_eq!(send(&mut ui, &snapshot(1, 0, 0)), 1);
        assert_eq!(observed.get(), before);
        // A retained read-only memo does not retain the native UI tree.
        let inner = Rc::downgrade(&ui.inner);
        drop(ui);
        assert!(inner.upgrade().is_none());
        assert_eq!(observed.get(), before);
    }

    #[test]
    fn wrong_thread_and_reentrant_boundaries_cannot_update_the_snapshot() {
        let mut ui = app();
        let bytes = snapshot(1, 2, 2);
        ui.busy.set(true);
        assert_eq!(send(&mut ui, &bytes), 0);
        ui.busy.set(false);
        let owner = ui.owner;
        ui.owner = std::thread::spawn(|| std::thread::current().id())
            .join()
            .unwrap();
        assert_eq!(send(&mut ui, &bytes), 0);
        ui.owner = owner;
        assert_eq!(ui.environment().get(), None);
    }
}
