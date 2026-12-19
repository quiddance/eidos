use super::*;

macro_rules! notice {
    ($name:ident) => {
        pub struct $name {
            pub title: String,
            pub message: String,
        }

        impl $name {
            pub fn new(title: impl Into<String>, message: impl Into<String>) -> Self {
                Self {
                    title: title.into(),
                    message: message.into(),
                }
            }
        }
    };
}
notice!(Banner);
notice!(EmptyState);
notice!(ErrorState);

pub struct ProgressSteps {
    labels: Vec<String>,
    current: Signal<usize>,
}

impl ProgressSteps {
    /// The current step is zero-based. An index past the last step marks all steps complete.
    pub fn new(
        labels: impl IntoIterator<Item = impl Into<String>>,
        current: Signal<usize>,
    ) -> Self {
        Self {
            labels: labels.into_iter().map(Into::into).collect(),
            current,
        }
    }
}

#[derive(Clone, Debug, PartialEq)]
pub enum AsyncView<T, E> {
    Loading,
    Success(T),
    Empty,
    Error(E),
}

fn panel(ui: &mut Ui, build: impl FnOnce(&mut Ui)) -> Element {
    let tokens = ui.tokens();
    let element = ui.column(Style::default(), build);
    element.style(move || {
        style! {
            gap: tokens.number("space/small").unwrap_or(8.).max(0.),
            padding: tokens.number("space/inset").unwrap_or(16.).max(0.)
        }
    });
    element
}

fn notice(ui: &mut Ui, title: String, message: String, actions: impl FnOnce(&mut Ui)) -> Element {
    panel(ui, |ui| {
        ui.text(move || title.clone())
            .style(|| style! {font_weight:600});
        ui.text(move || message.clone());
        actions(ui);
    })
}

impl Ui {
    pub fn banner(&mut self, banner: Banner, actions: impl FnOnce(&mut Ui)) -> Element {
        let tokens = self.tokens();
        let root = self.column(Style::default(), |ui| {
            notice(ui, banner.title, banner.message, actions);
        });
        root.style(move || {
            style! {
                background: tokens.color("banner/background").unwrap_or(Color(0x6888b91c)),
                radius: tokens.number("banner/radius").unwrap_or(10.).max(0.)
            }
        });
        root
    }

    pub fn empty_state(&mut self, state: EmptyState, actions: impl FnOnce(&mut Ui)) -> Element {
        notice(self, state.title, state.message, actions)
    }

    pub fn error_state(&mut self, state: ErrorState, retry: impl FnMut() + 'static) -> Element {
        notice(self, state.title, state.message, |ui| {
            ui.button("Retry", retry);
        })
    }

    pub fn progress_steps(&mut self, steps: ProgressSteps) -> Element {
        let count = steps.labels.len();
        panel(self, |ui| {
            if count == 0 {
                return;
            }
            let progress = steps.current.clone();
            ui.progress("Steps completed", move || {
                Progress::Fraction(progress.get().min(count) as f64 / count as f64)
            });
            for (index, label) in steps.labels.into_iter().enumerate() {
                let current = steps.current.clone();
                let active = current.clone();
                ui.text(move || {
                    let status = match index.cmp(&current.get()) {
                        std::cmp::Ordering::Less => "Complete",
                        std::cmp::Ordering::Equal => "Current",
                        std::cmp::Ordering::Greater => "Upcoming",
                    };
                    format!("{} of {count} · {label} · {status}", index + 1)
                })
                .style(move || style! {font_weight:if active.get()==index {600} else {400}});
            }
        })
    }

    /// Read payload signals inside reactive closures to receive updates within the same state.
    pub fn async_view<T: Clone + PartialEq + 'static, E: Clone + PartialEq + 'static>(
        &mut self,
        label: impl Into<String>,
        state: Signal<AsyncView<T, E>>,
        success: impl Fn(&mut Ui, Signal<T>) + 'static,
        empty: impl Fn(&mut Ui) + 'static,
        error: impl Fn(&mut Ui, Signal<E>) + 'static,
        retry: impl Fn() + 'static,
    ) -> Element {
        let label = label.into();
        let retry = Rc::new(retry);
        self.column(Style::default(), |ui| {
            let loading = state.clone();
            ui.show_when(
                move || loading.with(|s| matches!(s, AsyncView::Loading)),
                move |ui| {
                    ui.progress(label.clone(), || Progress::Indeterminate);
                },
            );
            let data = state.clone();
            ui.for_each_keyed(
                move || {
                    data.with(|s| match s {
                        AsyncView::Success(value) => vec![value.clone()],
                        _ => vec![],
                    })
                },
                |_| (),
                success,
            );
            let blank = state.clone();
            ui.show_when(move || blank.with(|s| matches!(s, AsyncView::Empty)), empty);
            ui.for_each_keyed(
                move || {
                    state.with(|s| match s {
                        AsyncView::Error(reason) => vec![reason.clone()],
                        _ => vec![],
                    })
                },
                |_| (),
                move |ui, reason| {
                    let retry = retry.clone();
                    panel(ui, |ui| {
                        error(ui, reason);
                        ui.button("Retry", move || retry());
                    });
                },
            );
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn retry_replaces_error_and_updates_success_in_place() {
        let mut ui = Ui::new("Feedback", "dev.eidos.feedback", 320., 240.);
        let state = signal(AsyncView::Error("Offline"));
        let write = state.clone();
        ui.async_view(
            "Loading",
            state.clone(),
            |ui, value: Signal<&str>| {
                ui.text(move || value.get().into());
            },
            |ui| {
                ui.text(|| "Empty".into());
            },
            |ui, error| {
                ui.text(move || error.get().into());
            },
            move || write.set(AsyncView::Loading),
        );
        let retry = ui
            .inspect()
            .into_iter()
            .find(|n| n.text == "Retry")
            .unwrap()
            .id;
        assert_eq!(
            unsafe { eidos_ui_event(&mut ui, retry, 0, Bytes::default(), 0) },
            1
        );
        assert!(ui.inspect().iter().any(|n| n.label == "Loading"));
        assert!(!ui
            .inspect()
            .iter()
            .any(|n| n.text == "Retry" || n.text == "Offline"));
        state.set(AsyncView::Empty);
        assert!(ui.inspect().iter().any(|n| n.text == "Empty"));
        state.set(AsyncView::Success("One"));
        let id = ui
            .inspect()
            .into_iter()
            .find(|n| n.text == "One")
            .unwrap()
            .id;
        state.set(AsyncView::Success("Two"));
        assert!(ui.inspect().iter().any(|n| n.id == id && n.text == "Two"));
    }

    #[test]
    fn steps_support_completion() {
        let mut ui = Ui::new("Steps", "dev.eidos.steps", 320., 240.);
        let step = signal(0);
        ui.progress_steps(ProgressSteps::new(["Select", "Send"], step.clone()));
        assert!(ui
            .inspect()
            .iter()
            .any(|n| n.text == "1 of 2 · Select · Current"));
        step.set(2);
        assert_eq!(
            ui.inspect()
                .iter()
                .filter(|n| n.text.ends_with("Complete"))
                .count(),
            2
        );
    }
}
