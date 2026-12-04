# Computed greeting

A computed greeting reads a string signal. Typing into the native input updates the greeting.

```sh
cargo run -p eidos-cli -- check examples/computed/app.eidos
cargo run -p eidos-cli -- build examples/computed/app.eidos --target macos --out /tmp/eidos-computed
```

Choose `ios`, `ipados`, `windows`, `linux`, or `android` to generate another native target. The output directory must be empty. See the root README for native build commands.
