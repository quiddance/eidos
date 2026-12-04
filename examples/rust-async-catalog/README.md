# Async Catalog

Load 1,000 local records on a worker thread while native controls remain available. Progress identifies the active request. Start another request, cancel, unmount the catalog, or enable a failure and retry. Filter the completed records through a virtual list.

Each request owns a bounded UI channel and a cancellation flag. Scope disposal closes delivery and drops pending results. The worker checks cancellation between chunks; progress messages may be dropped when the queue is full, while completion retries. The deliberate chunk delay makes cancellation visible. No network service is required.

```sh
cargo run -p eidos-cli -- build examples/rust-async-catalog --target macos --out build/async-catalog
python3 scripts/build.py macos build/async-catalog
```

See [native integration](../../docs/native-integration.md) for channel and lifecycle behavior, and the [main README](../../README.md) for other target setups.
