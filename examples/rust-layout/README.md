# Eidos Layout

Build the Rust application and native host:

```sh
cargo run -p eidos-cli -- build examples/rust-layout/Cargo.toml --target macos --out /tmp/eidos-layout
python3 scripts/build.py macos /tmp/eidos-layout
```

Choose another target to prepare the corresponding native host.
