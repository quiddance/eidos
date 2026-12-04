# Profile form

A native form with name and email inputs, consent and newsletter toggles, a conditional notes section, and a submission preview. Closing the notes section disposes its local state; opening it creates a fresh section. Reset batches the field updates.

```sh
cargo run -p eidos-cli -- build examples/rust-form/Cargo.toml --target macos --out /tmp/eidos-profile
python3 scripts/build.py macos /tmp/eidos-profile
```

Submit requires a nonempty name, an email containing `@`, and consent. Submission updates the local preview; it does not send data or store it on disk.
