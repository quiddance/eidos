# Profile form

Enter a name and email, choose whether to subscribe to the newsletter and accept the terms. Try typing into the optional notes section before closing it. Closing the notes section disposes its local state. Opening it creates a fresh section. Reset batches the field updates.

In [src/lib.rs](src/lib.rs), `memo` computes the validation message and `Submission` holds the submitted name, email and newsletter choice. Notes stay local to the optional section.

Submit requires a nonempty name, an email containing `@`, and consent. Submission updates the local preview. It does not send data or store it on disk.

## Run on macOS

```sh
cargo run -p eidos-cli -- build examples/rust-form --target macos --out build/form
python3 scripts/build.py macos build/form
open build/form/build/Eidos.app
```

[Platform setup](../../docs/platforms.md) · [All examples](../README.md)
