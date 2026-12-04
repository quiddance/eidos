# Preparing native projects

The compiler prepares a native project from a Rust application manifest. It reads Cargo metadata, checks the application library and package identity, and copies the target's native host. The Rust compiler expands `ui!` and compiles application logic; Eidos does not load a serialized UI tree.

```sh
cargo run -p eidos-cli -- check examples/rust-task-manager/Cargo.toml
cargo run -p eidos-cli -- build examples/rust-task-manager/Cargo.toml --target macos --out /tmp/eidos-tasks
python3 scripts/build.py macos /tmp/eidos-tasks
```

The output directory must be empty. Targets are `macos`, `ios`, `ipados`, `windows`, `linux`, and `android`. Native builds require their platform SDKs.

A library target must include `staticlib`. Package settings live in `[package.metadata.eidos]`: `title`, `identifier`, `width`, and `height`. Unknown settings are errors. Window dimensions must be finite and positive. Identifiers contain at least two letter-led alphanumeric segments, no segment longer than 63 characters, and no more than 128 characters overall.

When omitted, the title uses the package name and the initial size is 800 by 600. Alphanumeric package names use `dev.eidos.<name>` as their default identifier. Other names use a deterministic hex-encoded suffix. Set an explicit reverse-DNS identifier for an application intended for distribution.

`eidos-build.json` records packaging metadata and the Cargo manifest, package, and library target. It is a build artifact, not a runtime UI format. Manifest paths inside this repository are relative so the prepared project can be built in another checkout, including a platform VM.
