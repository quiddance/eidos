# Batched writes

The C runtime API groups signal writes with `eidos_begin_batch` and `eidos_end_batch`. Computed values and view observers receive the completed batch. Match every begin call with an end call on the same thread.

On macOS:

```sh
cargo build -p eidos-runtime
cc examples/batch/main.c -Iinclude target/debug/libeidos_runtime.a -framework Security -framework CoreFoundation -liconv -o /tmp/eidos-batch
/tmp/eidos-batch
```

The example prints `Grace Hopper`. Batch operations are available through the runtime API; the declaration format currently assigns one action to each button.
