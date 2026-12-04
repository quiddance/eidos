# Native bindings

An input and toggle write to string and boolean signals. The summary displays their current values.

```sh
cargo run -p eidos-cli -- check examples/bindings/app.eidos
cargo run -p eidos-cli -- build examples/bindings/app.eidos --target macos --out /tmp/eidos-bindings
```

Choose `ios`, `ipados`, `windows`, `linux`, or `android` to generate another native target. The output directory must be empty. See the root README for native build commands.
