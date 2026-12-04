//! Native-host teardown conformance fixture; deliberately fails its Closing callback.
use eidos::{on_cleanup, Lifecycle, Ui};
use std::sync::atomic::{AtomicUsize, Ordering};
static CLEANED: AtomicUsize = AtomicUsize::new(0);
static CANCELLED: AtomicUsize = AtomicUsize::new(0);
fn app() -> Ui {
    let mut ui = Ui::new(
        "Closing failure fixture",
        "dev.eidos.closingfixture",
        200.,
        100.,
    );
    on_cleanup(|| {
        CLEANED.fetch_add(1, Ordering::SeqCst);
    });
    ui.on_lifecycle(|event| {
        if event == Lifecycle::Closing {
            panic!("intentional Closing failure");
        }
    });
    let sender = ui.channel(1, |_: ()| {});
    std::thread::spawn(move || {
        while !sender.is_closed() {
            let _ = sender.try_send(());
            std::thread::sleep(std::time::Duration::from_millis(1));
        }
        CANCELLED.fetch_add(1, Ordering::SeqCst);
    });
    ui.text(|| "Native owner must survive Closing failure".into());
    ui
}
eidos::app!(app);
#[no_mangle]
pub extern "C" fn eidos_test_cleanup_count() -> usize {
    CLEANED.load(Ordering::SeqCst)
}
#[no_mangle]
pub extern "C" fn eidos_test_cancelled_count() -> usize {
    CANCELLED.load(Ordering::SeqCst)
}
