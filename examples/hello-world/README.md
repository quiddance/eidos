# Hello, Eidos

A text label in a padded column.

```sh
cargo run -p eidos-cli -- check examples/hello-world/app.eidos
cargo run -p eidos-cli -- build examples/hello-world/app.eidos --target macos --out /tmp/eidos-hello-world
```

Choose `ios`, `ipados`, `windows`, `linux`, or `android` to generate another native target. The output directory must be empty. See the root README for native build commands.
