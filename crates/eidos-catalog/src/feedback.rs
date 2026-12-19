use eidos::{
    signal, style, AsyncView, Banner, ButtonVariant, EmptyState, ErrorState, ProgressSteps, Signal,
    Ui, Wrap,
};
use eidos_story::{Collection, StoryProps};

#[derive(StoryProps)]
struct Example {
    #[story(label = "Show details")]
    details: Signal<bool>,
    #[story(skip)]
    alternate: bool,
}

impl Example {
    fn new(alternate: bool) -> Self {
        Self {
            details: signal(true),
            alternate,
        }
    }
    fn hint(&self, ui: &mut Ui, text: &'static str) {
        let details = self.details.clone();
        ui.show_when(
            move || details.get(),
            move |ui| {
                ui.text(move || text.into())
                    .style(|| style! {font_size:13,opacity:0.75});
            },
        );
    }
}

fn banner(ui: &mut Ui, p: &Example) {
    let visible = signal(true);
    let read = visible.clone();
    let restore = visible.clone();
    let (title, message) = if p.alternate {
        ("Storage nearly full", "Free space before uploading.")
    } else {
        ("Changes saved", "Your draft is up to date.")
    };
    ui.show_when(
        move || read.get(),
        move |ui| {
            let write = visible.clone();
            ui.banner(Banner::new(title, message), |ui| {
                ui.button("Dismiss", move || write.set(false));
            });
        },
    );
    let hidden = restore.clone();
    ui.show_when(
        move || !hidden.get(),
        move |ui| {
            let write = restore.clone();
            ui.button("Show banner", move || write.set(true));
        },
    );
    p.hint(ui, "Dismiss the notice to hide it.");
}
fn steps(ui: &mut Ui, p: &Example) {
    let step = signal(if p.alternate { 2 } else { 0 });
    ui.progress_steps(ProgressSteps::new(
        ["Choose", "Review", "Send"],
        step.clone(),
    ));
    let reset = step.clone();
    ui.row(style! {gap:8,wrap:Wrap::Wrap}, |ui| {
        ui.button("Start over", move || reset.set(0)).style(|| style!{min_width:92,min_height:44});
        let read = step.clone();
        ui.button("Next step", move || step.update(|i| *i = (*i + 1).min(3)))
            .style(move || style! {enabled:read.get()<3, min_width:104, min_height:44, button_variant:ButtonVariant::Prominent});
    });
    p.hint(ui, "Advance past Send to complete all steps.");
}
fn empty(ui: &mut Ui, p: &Example) {
    let (title, message, action, result) = if p.alternate {
        (
            "No matches",
            "Try a broader search.",
            "Clear filters",
            "All drafts",
        )
    } else {
        (
            "No drafts",
            "Start with a blank page.",
            "Create draft",
            "Untitled draft",
        )
    };
    let blank = signal(true);
    let read = blank.clone();
    let write = blank.clone();
    ui.show_when(
        move || read.get(),
        move |ui| {
            let write = write.clone();
            ui.empty_state(EmptyState::new(title, message), |ui| {
                ui.button(action, move || write.set(false));
            });
        },
    );
    ui.show_when(
        move || !blank.get(),
        move |ui| {
            ui.text(move || result.into());
        },
    );
    p.hint(ui, "Use the action to populate the list.");
}
fn error(ui: &mut Ui, p: &Example) {
    let attempts = signal(0);
    let limit = if p.alternate { 2 } else { 1 };
    let read = attempts.clone();
    let write = attempts.clone();
    ui.show_when(
        move || read.get() < limit,
        move |ui| {
            let write = write.clone();
            ui.error_state(
                ErrorState::new("Sync failed", "The server timed out."),
                move || write.update(|n| *n += 1),
            );
        },
    );
    ui.text(move || {
        if attempts.get() == limit {
            "Synced".into()
        } else {
            format!("Retries: {}", attempts.get())
        }
    });
    p.hint(
        ui,
        if p.alternate {
            "The second retry succeeds."
        } else {
            "Retry to finish syncing."
        },
    );
}
fn asynchronous(ui: &mut Ui, p: &Example) {
    let state = signal(if p.alternate {
        AsyncView::Error("Connection lost")
    } else {
        AsyncView::Loading
    });
    let retry = state.clone();
    ui.async_view(
        "Loading drafts",
        state.clone(),
        |ui, data: Signal<&str>| {
            ui.text(move || data.get().into());
        },
        |ui| {
            ui.text(|| "No drafts yet".into());
        },
        |ui, error| {
            ui.text(move || error.get().into());
        },
        move || retry.set(AsyncView::Success("Recovered draft")),
    );
    ui.row(style! {gap:12,wrap:Wrap::Wrap}, |ui| {
        for (label, next) in [
            ("Load", AsyncView::Loading),
            ("Success", AsyncView::Success("Project outline")),
            ("Empty", AsyncView::Empty),
            ("Fail", AsyncView::Error("Connection lost")),
        ] {
            let write = state.clone();
            ui.button(label, move || write.set(next.clone()))
                .style(|| style! {min_width:64,min_height:44});
        }
    });
    p.hint(ui, "Choose Fail, then Retry to recover the draft.");
}

pub fn register(group: &mut Collection) {
    group
        .component("Banner", banner)
        .id("feedback.banner")
        .guide(
            "Use a short notice with a native action. Tab to Dismiss and press Space.",
            r#"let visible = signal(true);
let read = visible.clone();
ui.show_when(move || read.get(), move |ui| {
    let write = visible.clone();
    ui.banner(Banner::new("Saved", "Your draft is up to date."), |ui| {
        ui.button("Dismiss", move || write.set(false));
    });
});"#,
        )
        .variant("Saved", || Example::new(false))
        .variant("Warning", || Example::new(true));
    group
        .component("Progress steps", steps)
        .id("feedback.steps")
        .guide(
            "Use a zero-based step index. Native text labels include each step's status.",
            r#"let step = signal(0);
ui.progress_steps(ProgressSteps::new(["Choose", "Send"], step.clone()));
ui.button("Next", move || step.update(|n| *n = (*n + 1).min(2)));"#,
        )
        .variant("Start", || Example::new(false))
        .variant("Final step", || Example::new(true));
    group
        .component("Empty state", empty)
        .id("feedback.empty")
        .guide(
            "Explain why the list is empty. Offer a native button for the next action.",
            r#"let drafts = signal(Vec::<String>::new());
let read = drafts.clone();
ui.show_when(move || read.with(Vec::is_empty), move |ui| {
    let write = drafts.clone();
    ui.empty_state(EmptyState::new("No drafts", "Start a new draft."), |ui| {
        ui.button("Create", move || write.update(|v| v.push("Untitled".into())));
    });
});"#,
        )
        .variant("First visit", || Example::new(false))
        .variant("Filtered", || Example::new(true));
    group
        .component("Error state", error)
        .id("feedback.error")
        .guide(
            "Connect the native Retry button to the failed operation. Press Space when focused.",
            r#"let attempts = signal(0);
let count = attempts.clone();
ui.error_state(ErrorState::new("Sync failed", "Request timed out."), move || {
    attempts.update(|n| *n += 1);
});
ui.text(move || format!("Retries: {}", count.get()));"#,
        )
        .variant("Timeout", || Example::new(false))
        .variant("Two retries", || Example::new(true));
    group.component("Async view",asynchronous).id("feedback.async")
        .guide("Set Loading to show native progress. Read the result signal inside a reactive text closure.",r#"let state = signal(AsyncView::Error("Offline"));
let retry = state.clone();
ui.async_view("Loading drafts", state,
    |ui, data: Signal<&str>| { ui.text(move || data.get().into()); },
    |ui| { ui.text(|| "No drafts".into()); },
    |ui, error| { ui.text(move || error.get().into()); },
    move || retry.set(AsyncView::Success("Recovered draft")),
);"#)
        .variant("Loading",||Example::new(false)).variant("Offline",||Example::new(true));
}
