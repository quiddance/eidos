# Eidos Hello

Build the Rust application and native host:

```sh
cargo run -p eidos-cli -- build examples/rust-hello/Cargo.toml --target macos --out /tmp/eidos-hello
python3 scripts/build.py macos /tmp/eidos-hello
```

Choose another target to prepare the corresponding native host.
