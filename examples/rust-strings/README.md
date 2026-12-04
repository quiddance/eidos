# Eidos Strings

Build the Rust application and native host:

```sh
cargo run -p eidos-cli -- build examples/rust-strings/Cargo.toml --target macos --out /tmp/eidos-strings
python3 scripts/build.py macos /tmp/eidos-strings
```

Choose another target to prepare the corresponding native host.
