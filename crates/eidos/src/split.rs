use super::editor::{revision, EditRevision};
use super::*;
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum SplitAxis {
    Horizontal,
    Vertical,
}
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum SplitPane {
    First,
    Second,
}
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct SplitState {
    pub position: f64,
    pub min_first: f64,
    pub min_second: f64,
    pub collapsed: Option<SplitPane>,
}
impl SplitState {
    pub fn validate(self) -> Result<(), String> {
        if !self.position.is_finite()
            || !(0. ..=1.).contains(&self.position)
            || ![self.min_first, self.min_second]
                .iter()
                .all(|v| v.is_finite() && *v >= 0. && *v <= f32::MAX as f64)
        {
            Err("split requires a finite position and nonnegative representable minima".into())
        } else {
            Ok(())
        }
    }
}
struct SplitExtension;
impl NativeExtension for SplitExtension {
    const NAME: &'static str = "dev.eidos.split-divider";
    const VERSION: u32 = 1;
    type Properties = (u64, SplitAxis, SplitState);
    type Event = (u64, f64);
    fn encode((r, axis, s): &Self::Properties) -> Vec<u8> {
        s.validate().expect("invalid split state");
        let mut b = r.to_le_bytes().to_vec();
        b.extend_from_slice(
            &(if *axis == SplitAxis::Horizontal {
                0u32
            } else {
                1
            })
            .to_le_bytes(),
        );
        b.extend_from_slice(
            &(match s.collapsed {
                None => 0u32,
                Some(SplitPane::First) => 1,
                Some(SplitPane::Second) => 2,
            })
            .to_le_bytes(),
        );
        for v in [s.position, s.min_first, s.min_second] {
            b.extend_from_slice(&v.to_le_bytes());
        }
        b
    }
    fn decode_event(b: &[u8]) -> Result<Self::Event, String> {
        if b.len() != 16 {
            return Err("split event requires 16 bytes".into());
        }
        let p = f64::from_le_bytes(b[8..].try_into().unwrap());
        if !p.is_finite() || !(0. ..=1.).contains(&p) {
            return Err("invalid split position".into());
        }
        Ok((revision(b), p))
    }
}
impl Ui {
    pub fn split(
        &mut self,
        axis: SplitAxis,
        state: Signal<SplitState>,
        mut style: Style,
        first: impl FnOnce(&mut Ui),
        second: impl FnOnce(&mut Ui),
    ) -> Element {
        state.get().validate().expect("invalid split state");
        style.padding = 0.;
        style.padding_x = None;
        style.padding_y = None;
        style.gap = 0.;
        style.gap_x = None;
        style.gap_y = None;
        self.container(
            if axis == SplitAxis::Horizontal { 1 } else { 0 },
            style,
            |ui| {
                let pane = ui.column(Style::default(), first);
                let read = state.clone();
                pane.style(move || pane_style(axis, read.get(), SplitPane::First));
                let rev = Rc::new(RefCell::new(EditRevision::default()));
                let observed = rev.clone();
                let read = state.clone();
                let write = state.clone();
                ui.native::<SplitExtension>(
                    "Resize panes",
                    move || {
                        let s = read.get();
                        let r = observed.borrow_mut().observe(&s);
                        (r, axis, s)
                    },
                    move |(r, p)| {
                        let mut s = write.get();
                        let mut rev = rev.borrow_mut();
                        if rev.observe(&s) != r {
                            return;
                        }
                        s.position = p;
                        s.collapsed = None;
                        if rev.state.as_ref() != Some(&s) {
                            rev.accept(&s);
                            drop(rev);
                            write.set(s);
                        }
                    },
                )
                .style(move || {
                    if axis == SplitAxis::Horizontal {
                        style! {width:8,shrink:0,min_width:0,min_height:0}
                    } else {
                        style! {height:8,shrink:0,min_width:0,min_height:0}
                    }
                });
                let pane = ui.column(Style::default(), second);
                pane.style(move || pane_style(axis, state.get(), SplitPane::Second));
            },
        )
    }
}
fn pane_style(axis: SplitAxis, s: SplitState, pane: SplitPane) -> Style {
    s.validate().expect("invalid split state");
    let hidden = s.collapsed == Some(pane);
    let basis = if hidden {
        0.
    } else {
        match pane {
            SplitPane::First => s.min_first,
            SplitPane::Second => s.min_second,
        }
    } as f32;
    let grow = if hidden {
        0.
    } else if s.collapsed.is_some() {
        1.
    } else {
        match pane {
            SplitPane::First => s.position,
            SplitPane::Second => 1. - s.position,
        }
    } as f32;
    let mut style = style! {grow:grow,shrink:1,min_width:0,min_height:0,radius:0,enabled:!hidden,opacity:if hidden{0.}else{1.}};
    if axis == SplitAxis::Horizontal {
        style.width = Some(basis);
    } else {
        style.height = Some(basis);
    }
    style
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn actual_taffy_split_minima_shrink_nested_and_collapse() {
        let state = signal(SplitState {
            position: 0.25,
            min_first: 100.,
            min_second: 200.,
            collapsed: None,
        });
        let mut ui = Ui::new("Split", "dev.eidos.test", 708., 300.);
        let split = ui.split(
            SplitAxis::Horizontal,
            state.clone(),
            style! {grow:1},
            |ui| {
                ui.input("Retained", signal("text".into()));
            },
            |ui| {
                ui.split(
                    SplitAxis::Vertical,
                    signal(SplitState {
                        position: 0.5,
                        min_first: 40.,
                        min_second: 60.,
                        collapsed: None,
                    }),
                    style! {grow:1},
                    |_| {},
                    |_| {},
                );
            },
        );
        let ids: Vec<_> = {
            let i = ui.inner.borrow();
            i.tree
                .children(i.nodes[&split.id].layout)
                .unwrap()
                .iter()
                .map(|n| i.tree.get_node_context(*n).unwrap().0)
                .collect()
        };
        for (width, expected) in [(708., 200.), (158., 50.)] {
            let mut commands = Commands::default();
            unsafe { eidos_ui_updates(&mut ui, &mut commands) };
            let mut frames = Frames::default();
            assert_eq!(
                unsafe {
                    eidos_ui_layout(
                        &mut ui,
                        width,
                        300.,
                        None,
                        std::ptr::null_mut(),
                        &mut frames,
                    )
                },
                1
            );
            if frames.len == 0 {
                unsafe {
                    eidos_ui_updates(&mut ui, &mut commands);
                    eidos_ui_layout(
                        &mut ui,
                        width,
                        300.,
                        None,
                        std::ptr::null_mut(),
                        &mut frames,
                    );
                }
            }
            let i = ui.inner.borrow();
            let first = i.tree.layout(i.nodes[&ids[0]].layout).unwrap();
            assert!((first.size.width - expected).abs() < 0.1);
        }
        let count = ui.inspect().len();
        state.update(|s| s.collapsed = Some(SplitPane::First));
        assert_eq!(ui.inspect().len(), count);
        assert_eq!(ui.inner.borrow().nodes[&ids[0]].appearance.enabled, 0);
        state.update(|s| s.collapsed = None);
        assert_eq!(ui.inspect().len(), count);
    }
}
