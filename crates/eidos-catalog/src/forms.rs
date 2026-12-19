use eidos::{signal, style, ButtonVariant, Field, Form, Signal, Ui};
use eidos_story::{Collection, StoryProps};

#[derive(StoryProps)]
struct Example {
    show_hint: Signal<bool>,
    #[story(skip)]
    alternate: bool,
}
impl Example {
    fn first() -> Self {
        Self {
            show_hint: signal(true),
            alternate: false,
        }
    }
    fn second() -> Self {
        Self {
            show_hint: signal(true),
            alternate: true,
        }
    }
    fn hint(&self, ui: &mut Ui, text: &'static str) {
        let show = self.show_hint.clone();
        ui.show_when(
            move || show.get(),
            move |ui| {
                ui.text(move || text.into())
                    .style(|| style! {font_size:13, opacity:0.76});
            },
        );
    }
}

fn profile(ui: &mut Ui, props: &Example) {
    let name = signal(if props.alternate {
        "Ada".to_owned()
    } else {
        String::new()
    });
    let form = Form::new(name, |v| {
        if v.trim().is_empty() {
            Err("Enter a display name")
        } else {
            Ok(())
        }
    });
    let saved = signal(false);
    ui.column(style! {gap:12}, |ui| {
        let check = form.clone();
        let field = ui.field(
            Field::new("Display name")
                .required(true)
                .error(move || check.validate().err().map(str::to_owned)),
            |ui, label| ui.input(label, form.value()),
        );
        let submit = form.clone();
        let status = saved.clone();
        let save = move || status.set(submit.submit(|_| {}).is_ok());
        field.on_submit(save.clone());
        ui.button_group(|ui| {
            let valid = form.clone();
            ui.button("Save", save).style(move || {
                style! {
                    button_variant:ButtonVariant::Prominent, min_height:44, min_width:88,
                    enabled:valid.validate().is_ok()
                }
            });
            let reset = form.clone();
            let status = saved.clone();
            ui.button("Revert", move || {
                reset.reset();
                status.set(false);
            })
            .style(|| style! {min_height:44,min_width:76});
        });
        let valid = form.clone();
        ui.show_when(
            move || valid.validate().is_ok(),
            move |ui| {
                let form = form.clone();
                let saved = saved.clone();
                ui.text(move || {
                    if form.is_dirty() {
                        "Unsaved changes"
                    } else if saved.get() {
                        "Saved"
                    } else {
                        "No changes"
                    }
                    .into()
                });
            },
        );
        props.hint(ui, "Revert restores the last saved name.");
    });
}

fn topics(ui: &mut Ui, props: &Example) {
    let tags = signal(if props.alternate {
        vec!["Design".into(), "Rust".into()]
    } else {
        vec![]
    });
    ui.tag_input("Topics", tags);
    props.hint(ui, "Press Return to add a topic.");
}
fn delivery(ui: &mut Ui, props: &Example) {
    let selected = signal(props.alternate);
    ui.radio_group(
        "Delivery",
        [(false, "Standard"), (true, "Express")],
        selected,
    );
    props.hint(ui, "Choose one shipping speed.");
}
fn channels(ui: &mut Ui, props: &Example) {
    let selected = signal(if props.alternate {
        vec![1, 2, 3]
    } else {
        vec![1]
    });
    ui.checkbox_group(
        "Channels",
        [(1, "Email"), (2, "SMS"), (3, "Push")],
        selected,
    );
    props.hint(
        ui,
        "Select all fills a partial selection. Press it again to clear it.",
    );
}
fn password(ui: &mut Ui, props: &Example) {
    if option_env!("EIDOS_PREVIEW_PLATFORM").is_some() {
        ui.text(|| "Open the Gallery locally to try password entry.".into());
        return;
    }
    let password = signal(String::new());
    ui.password_field("Password", password.clone());
    if props.alternate {
        let confirm = signal(String::new());
        ui.password_field("Confirm password", confirm.clone());
        ui.text(move || {
            if confirm.get().is_empty() {
                "Repeat your password"
            } else if password.get() == confirm.get() {
                "Passwords match"
            } else {
                "Passwords differ"
            }
            .into()
        });
    }
    props.hint(ui, "Use a sample password here.");
}

pub fn register(group: &mut Collection) {
    group.component("Form",profile).id("forms.form")
        .guide("Bind an input to the form value. Press Return to save a valid name. Revert restores the last saved value.",
        r#"let form = Form::new(signal(String::new()), |v| {
    if v.trim().is_empty() { Err("Enter a name") } else { Ok(()) }
});
let saved = signal(String::new());
ui.input("Name", form.value()).on_submit(move || {
    let _ = form.submit(|name| saved.set(name.clone()));
});"#)
        .variant("Required",Example::first).variant("Edit profile",Example::second);
    group
        .component("Tag input", topics)
        .id("forms.tags")
        .guide(
            "Press Return or use Add tag. The field trims spaces and skips duplicate tags.",
            r#"ui.tag_input("Topics", signal(vec!["Design".to_owned()]));"#,
        )
        .variant("Empty", Example::first)
        .variant("With topics", Example::second);
    group
        .component("Radio group", delivery)
        .id("forms.radio")
        .guide(
            "Bind one value to the group. Activate a native radio button to change the selection.",
            r#"ui.radio_group("Delivery", [(1, "Standard"), (2, "Express")], signal(1));"#,
        )
        .variant("Standard", Example::first)
        .variant("Express", Example::second);
    group.component("Checkbox group",channels).id("forms.checkbox")
        .guide("Bind the selected keys to a vector. The native Select all control shows a mixed state when only some options are checked.",
        r#"ui.checkbox_group("channels", [(1, "Email"), (2, "SMS")], signal(vec![1]));"#)
        .variant("Mixed",Example::first).variant("All selected",Example::second);
    group.component("Password field",password).id("forms.password")
        .guide("Try this locally. Show password reveals the text on screen. Both modes hide the value from UI inspection.",
        r#"ui.password_field("Password", signal(String::new()));"#)
        .variant("Sign in",Example::first).variant("Confirm password",Example::second);
}
