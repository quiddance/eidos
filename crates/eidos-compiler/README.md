# Prepare a native project

Use the Eidos CLI from the repository root. Give it an application directory or the path to that application's `Cargo.toml`. If your app belongs to a Cargo workspace, point to the member that exports the app.

```sh
cargo run -p eidos-cli -- check examples/rust-task-manager
cargo run -p eidos-cli -- build examples/rust-task-manager --target macos --out build/tasks
python3 scripts/build.py macos build/tasks
```

| Step | What it does | When to repeat it |
| --- | --- | --- |
| `check` | Runs `cargo check` on the Rust package | While editing Rust |
| `build` | Validates package settings and copies the native host, ABI header and declared native assets | After changing metadata, copied sources, host code or the ABI |
| `scripts/build.py` | Compiles the Rust library in release mode and links it to the native host | After any source change |

Choose a new or empty directory for `--out`. The build script writes binaries under `build/` inside that directory. It reads the original Rust sources each time. Edit native sources in your package because the next generation starts from those files.

## Manifest reference

The app must export a static library. Include `rlib` if you also want other Rust crates to import it.

```toml
[lib]
crate-type = ["staticlib", "rlib"]

[package.metadata.eidos]
title = "Counter"
identifier = "com.example.counter"
width = 360
height = 180
```

| Field | Default | Constraints |
| --- | --- | --- |
| `title` | Cargo package name | No NUL characters |
| `identifier` | `dev.eidos.<name>` for ASCII alphanumeric names starting with a letter, otherwise `dev.eidos.encoded.n<hex>` | At least two dot-separated ASCII alphanumeric segments starting with letters. At most 63 characters per segment and 128 overall. |
| `width`, `height` | 800, 600 | Positive finite logical sizes |

Set an explicit reverse-DNS identifier you control before distributing an app. Use the same values in `Ui::new`. The generator rejects unknown settings. See [native source and entry mode](../../docs/native-integration.md#package-native-source) and [Apple signing](../../docs/native-integration.md#apple-signing-and-extensions) for the optional `native` and `apple` tables.

## Select a target

The generator accepts `macos`, `ios`, `ipados`, `windows`, `linux` and `android`. For an iPhone simulator, generate with `--target ios` and run the build script with `ios-simulator`. The same distinction applies to iPad. See [platform setup](../../docs/platforms.md) for SDKs, deployment and launch commands.

## Move a generated project

The build script reads `eidos-build.json` to find the Cargo package, library target, manifest and packaging settings. For apps in the Eidos checkout, manifest paths are relative to the repository root. You can use a matching checkout on another machine. External apps use absolute paths, so regenerate the project if the app moves.

See [your first app](../../docs/getting-started.md) for a complete package and [the CLI source](../eidos-cli/src/main.rs) for argument handling.
