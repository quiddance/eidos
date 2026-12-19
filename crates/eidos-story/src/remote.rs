//! One catalog per loaded library. The driver always calls us on its owner thread.
use eidos::{Bytes, Ui};
use eidos_gallery_link::{host::Host, wire};
use std::cell::RefCell;
use std::panic::{catch_unwind, AssertUnwindSafe};

#[derive(Default)]
struct Preview {
    generation: Option<u64>,
    host: Host,
    output: Vec<u8>,
}

thread_local! {
    static PREVIEW: RefCell<Preview> = RefCell::default();
}

// The caller owns a live app for this generation and keeps the input readable
// until return. Output is borrowed until the next step on this thread.
#[no_mangle]
pub unsafe extern "C" fn eidos_gallery_step_v1(
    app: *mut Ui,
    generation: u64,
    input: Bytes,
) -> Bytes {
    let result = catch_unwind(AssertUnwindSafe(|| -> Result<Bytes, String> {
        if app.is_null() || input.len > wire::LIMIT || (input.len != 0 && input.data.is_null()) {
            return Err("Invalid Gallery input".into());
        }
        let input = if input.len == 0 {
            wire::Input {
                generation,
                events: Vec::new(),
            }
        } else {
            wire::decode(unsafe { std::slice::from_raw_parts(input.data, input.len) })?
        };
        PREVIEW.with_borrow_mut(|preview| {
            if preview.generation != Some(generation) {
                preview.host = Host::default();
                preview.generation = Some(generation);
            }
            if input.generation != generation {
                return Ok(Bytes::default());
            }
            let update = unsafe { preview.host.step(app, input)? };
            if update.frames.is_empty() && update.ops.is_empty() && update.measures.is_empty() {
                return Ok(Bytes::default());
            }
            preview.output = wire::encode(&update)?;
            Ok(Bytes {
                data: preview.output.as_ptr(),
                len: preview.output.len(),
            })
        })
    }));
    result
        .unwrap_or_else(|_| Err("Gallery preview panicked".into()))
        .unwrap_or_else(|error| {
            eprintln!("Gallery: {error}");
            Bytes {
                data: std::ptr::null(),
                len: 1,
            }
        })
}
