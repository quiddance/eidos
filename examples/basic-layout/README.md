# Rows and columns

A row shares horizontal space between two native labels.

```sh
cargo run -p eidos-cli -- check examples/basic-layout/app.eidos
cargo run -p eidos-cli -- build examples/basic-layout/app.eidos --target macos --out /tmp/eidos-basic-layout
```

Choose `ios`, `ipados`, `windows`, `linux`, or `android` to generate another native target. The output directory must be empty. See the root README for native build commands.
