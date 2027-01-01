use eidos::{signal, style, ui, Align, Ui};

fn details(title: &'static str) -> Ui {
    let mut ui = Ui::new(title, "dev.eidos.embedded", 360., 160.);
    let message = signal(String::new());
    let incoming = message.clone();
    #[cfg(target_os = "windows")]
    let ready = signal(false);
    #[cfg(target_os = "windows")]
    let loaded = ready.clone();
    ui.on_snapshot(move |bytes| {
        let text = std::str::from_utf8(bytes).map_err(|error| error.to_string())?;
        if text.contains('\0') {
            return Err("A label cannot contain NUL".into());
        }
        #[cfg(target_os = "windows")]
        loaded.set(text != "Loading…");
        incoming.set(text.to_owned());
        Ok(())
    });
    #[cfg(target_os = "windows")]
    let feedback = message.clone();
    #[cfg(target_os = "windows")]
    let shortcut = message.clone();
    #[cfg(target_os = "windows")]
    let palette = message.clone();
    #[cfg(target_os = "windows")]
    let expanded = message.clone();
    let visible = message.clone();
    let status = message.clone();
    let intents = ui.host_intents();
    ui! { ui,
        column(padding: 12, gap: 8) {
            rust {
                #[cfg(target_os = "windows")]
                {
                    let empty = message.clone();
                    ui.style(move || style! {
                        padding: 12, gap: 8, radius: 6, border_width: 1,
                        border_color: 0x00000000u32, background: 0x4772b51au32,
                        windows_inner_border_background: empty.with(|text| text.is_empty())
                    });
                }
                let heading = ui.text(move || title.to_owned());
                #[cfg(target_os = "windows")]
                {
                    let detail = message.clone();
                    heading.accessibility_heading(2);
                    heading.automation_id("details.heading");
                    heading.tooltip(|| "Summary".into());
                    heading.accessible_details(move || detail.with(|text| match text.as_str() {
                        "" => ("Ready".into(), String::new()),
                        "clear" => Default::default(),
                        _ => ("Available".into(), "Read message".into()),
                    }));
                }
                heading.style(|| style! {
                    inset_free_text:true, character_ellipsis:true, align_self:Align::Start
                });
                heading.text_accessible_label(move || {
                    if status.get().is_empty() {
                        String::new()
                    } else {
                        format!("{title}, message available")
                    }
                });
            }
            show_when(move || !visible.get().is_empty(), move |ui: &mut Ui| {
                let message = message.clone();
                let label = ui.selectable_text(move || message.get());
                label.center_text();
                label.automation_id("details.message");
            });
            rust {
                let refresh = move || { intents.send(b"refresh"); };
                #[cfg(not(target_os = "windows"))]
                let button = ui.button("Refresh", refresh);
                #[cfg(target_os = "windows")]
                let button = {
                    let button = ui.button_content("Refresh", refresh, |ui| {
                        ui.text(|| "Refresh".into());
                        ui.decorative_text(|| "↻".into()).windows_disable_text_scaling();
                    });
                    button.style(move || {
                        let enabled = ready.get();
                        let mut style = style! {button_variant:eidos::ButtonVariant::Plain, enabled:enabled};
                        style.foreground = if !palette.with(String::is_empty) {
                            Some(eidos::Color(0x385a7ccc))
                        } else if !enabled {
                            Some(eidos::Color(0x183452ff))
                        } else {
                            None
                        };
                        style
                    });
                    button.button_feedback(move || feedback.with(|text| text.is_empty()).then_some(
                        eidos::ButtonFeedback {
                            hover: eidos::Color(0x10203040),
                            pressed: eidos::Color(0x50607080),
                            ..Default::default()
                        }
                    ));
                    button.tooltip(|| "Reload".into());
                    let help = shortcut.clone();
                    button.button_accessible_hint(move || help.with(|text| match text.as_str() {
                        "" => "Check for updates".into(),
                        "clear" => String::new(),
                        _ => "Check again".into(),
                    }));
                    button.windows_accelerator_key(move || shortcut.with(|text| match text.as_str() {
                        "" => "Ctrl+R".into(),
                        "clear" => String::new(),
                        _ => "Ctrl+Shift+R".into(),
                    }));
                    button
                };
                button.automation_id("details.refresh");
                #[cfg(target_os = "windows")]
                ui.show_when(move || expanded.with(|value| value == "More details"), |ui| {
                    ui.scroll(style! {height: 72, align_self: Align::Stretch}, |ui| {
                        ui.button_content("Inspect", || {}, |ui| { ui.text(|| "Inspect".into()); })
                            .automation_id("details.inspect");
                        ui.text(|| "Additional information".into()).style(|| style! {height: 120});
                    });
                });
            }
        }
    }
    ui
}
fn app() -> Ui {
    details("Overview")
}
eidos::app!(app);

#[no_mangle]
pub extern "C" fn details_create() -> *mut Ui {
    eidos::create_app(|| details("Details"))
}

#[cfg(target_os = "macos")]
#[no_mangle]
pub extern "C" fn input_bounds_create() -> *mut Ui {
    eidos::create_app(|| {
        let mut ui = Ui::new("Field alignment", "dev.eidos.fields", 360., 96.);
        let preserve = signal(true);
        let update = preserve.clone();
        let hide_on_submit = signal(false);
        let hide = hide_on_submit.clone();
        let visible = signal(true);
        let show = visible.clone();
        let show_on_submit = visible.clone();
        ui.on_snapshot(move |bytes| {
            update.set(bytes == b"preserve");
            hide.set(bytes == b"hide-on-submit");
            show.set(true);
            Ok(())
        });
        ui.column(style! {padding: 12, gap: 8, align: Align::Stretch}, |ui| {
            let ordinary = ui.input("Title", signal("Sample".to_owned()));
            ordinary.plain_input(0, 0);
            ordinary.automation_id("ordinary");
            let ordinary_intents = ui.host_intents();
            let accept_tab = preserve.clone();
            let completion = ui.host_intents();
            ordinary.on_plain_tab(move || accept_tab.get() && completion.send(b"completion"));
            ordinary.on_submit_once_with_modifiers(move |keys| {
                ordinary_intents.send(if keys.alt {
                    b"alternate".as_slice()
                } else {
                    b"ordinary"
                });
            });
            let aligned = ui.input("Subtitle", signal("Sample".to_owned()));
            aligned.plain_input_content_bounds(0, 0);
            aligned.automation_id("aligned");
            let intents = ui.host_intents();
            aligned.visible(move || visible.get());
            aligned.on_submit_with_modifiers(move |_| {
                intents.send(b"aligned");
                if hide_on_submit.get() {
                    show_on_submit.set(false);
                }
            });
            let inherit = preserve.clone();
            aligned.style(move || {
                style! {
                    macos_label_foreground:true, macos_inherit_selection_foreground:inherit.get(),
                    macos_select_all_on_submit:true
                }
            });
            let magnifier = ui.template_icon("inspect", eidos::Icon::Search);
            magnifier.automation_id("decorative.search");
            magnifier
                .style(|| style! {width:16, height:16, opacity:0.8, macos_label_foreground:true});
            let named = ui.labeled_icon(eidos::Icon::Search, "Search tools");
            named.automation_id("named.search");
            named.style(|| style! {width:16, height:16});
            let action = ui.button_content(
                "Inspect",
                || {},
                |ui| {
                    ui.template_icon("inspect", eidos::Icon::Search)
                        .style(|| style! {width:16, height:16});
                },
            );
            action.style(move || {
                style! {
                    enabled:false, apple_preserve_disabled_content:preserve.get(),
                    macos_label_foreground:true, button_variant:eidos::ButtonVariant::Plain
                }
            });
        });
        ui
    })
}

#[cfg(target_os = "macos")]
#[no_mangle]
pub extern "C" fn overflow_create() -> *mut Ui {
    eidos::create_app(|| {
        let mut ui = Ui::new("Overflow", "dev.eidos.overflow", 240., 64.);
        ui.row(style! {padding: 12, gap: 8}, |ui| {
            for title in ["First", "Last"] {
                ui.text(move || title.to_owned())
                    .style(|| style! {width: 80, min_width: 80});
            }
        });
        ui
    })
}

#[cfg(target_os = "macos")]
#[no_mangle]
pub extern "C" fn switch_admission_create() -> *mut Ui {
    eidos::create_app(|| {
        let mut ui = Ui::new("Switch events", "dev.eidos.switch", 180., 64.);
        let mounted = signal(true);
        let enabled = signal(true);
        let show = mounted.clone();
        let allow = enabled.clone();
        ui.on_snapshot(move |bytes| {
            show.set(bytes != b"removed");
            allow.set(bytes == b"enabled");
            Ok(())
        });
        ui.show_when(
            move || mounted.get(),
            move |ui| {
                let intents = ui.host_intents();
                let control = ui.switch_with_action("Alerts", signal(false), move |checked| {
                    intents.send(if checked { "on" } else { "off" });
                });
                let read = enabled.clone();
                control.style(move || style! { enabled: read.get() });
            },
        );
        ui
    })
}

#[cfg(target_os = "macos")]
#[no_mangle]
pub extern "C" fn scroll_viewport_create() -> *mut Ui {
    eidos::create_app(|| {
        let mut ui = Ui::new("Scroll viewport", "dev.eidos.viewport", 480., 300.);
        ui.scroll(style! { grow: 1, shrink: 1, min_height: 0 }, |ui| {
            ui.text(|| "Viewport heading".into());
            ui.row(style! { gap: 8 }, |ui| {
                ui.text(|| "Action".into()).style(|| style! { grow: 1 });
                ui.button("Trailing", || {});
            });
            ui.column(style! { min_height: 600 }, |_| {});
        });
        ui
    })
}
