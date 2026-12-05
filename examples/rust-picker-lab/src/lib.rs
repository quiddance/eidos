use eidos::{
    batch, signal, style, ui, CivilDate, Color, DatePickerState, TimeOfDay, TimePickerState, Ui,
    Wrap,
};
fn date() -> DatePickerState {
    DatePickerState {
        value: CivilDate {
            year: 2026,
            month: 12,
            day: 5,
        },
        min: CivilDate {
            year: 2020,
            month: 1,
            day: 1,
        },
        max: CivilDate {
            year: 2030,
            month: 12,
            day: 31,
        },
    }
}
fn time() -> TimePickerState {
    TimePickerState {
        value: TimeOfDay {
            hour: 9,
            minute: 30,
        },
        min: TimeOfDay { hour: 0, minute: 0 },
        max: TimeOfDay {
            hour: 23,
            minute: 59,
        },
    }
}
fn app() -> Ui {
    let mut app = Ui::new("Eidos Picker Lab", "dev.eidos.pickerlab", 480., 760.);
    let day = signal(date());
    let clock = signal(time());
    let color = signal(Color::rgb(0x3269d9));
    let enabled = signal(true);
    app.scroll(style!{grow:1},|ui|{
        ui.column(style!{padding:16,gap:12},|ui|{
            ui!{ui,text("Picker Lab").style(||style!{font_size:24});toggle("Enable pickers",enabled.clone());}
            let active=enabled.clone();
            ui.column(style!{gap:12},|ui|{
                ui!{ui,date_picker("Date",day.clone());time_picker("Time",clock.clone());color_picker("Color",color.clone());}
            }).style(move||style!{gap:12,enabled:active.get()});
            let state=day.clone();ui.text(move||{let d=state.get().value;format!("Date: {:04}-{:02}-{:02}",d.year,d.month,d.day)});
            let state=clock.clone();ui.text(move||{let t=state.get().value;format!("Time: {:02}:{:02}",t.hour,t.minute)});
            let state=color.clone();ui.text(move||format!("Color: #{:06X}",state.get().0>>8));
            let state=color.clone();ui.text(||"Color preview".into()).style(move||style!{background:state.get().0,foreground:0xffffffffu32,padding:12});
            let state=day.clone();ui.text(move||{let d=state.get();format!("Date bounds: {:04}-{:02}-{:02} to {:04}-{:02}-{:02}",d.min.year,d.min.month,d.min.day,d.max.year,d.max.month,d.max.day)});
            let state=clock.clone();ui.text(move||{let t=state.get();format!("Time bounds: {:02}:{:02} to {:02}:{:02}",t.min.hour,t.min.minute,t.max.hour,t.max.minute)});
            ui.row(style!{gap:8,wrap:Wrap::Wrap},|ui|{
                let state=day.clone();ui.button("Limit to December",move||state.update(|s|{s.min=CivilDate{year:2026,month:12,day:1};s.max=CivilDate{year:2026,month:12,day:31};s.value=s.value.clamp(s.min,s.max);}));
                let state=clock.clone();ui.button("Working hours",move||state.update(|s|{s.min=TimeOfDay{hour:9,minute:0};s.max=TimeOfDay{hour:17,minute:0};s.value=s.value.clamp(s.min,s.max);}));
                ui.button("Reset settings",move||batch(||{day.set(date());clock.set(time());color.set(Color::rgb(0x3269d9));}));
            });
        });
    });
    app
}
eidos::app!(app);
