# Strings and Unicode

This example displays quotes, backslashes, multilingual text, and an editable multiline signal. Control appearance depends on the native platform; the input itself is a single-line control.

```sh
cargo run -p eidos-cli -- check examples/strings/app.eidos
cargo run -p eidos-cli -- build examples/strings/app.eidos --target macos --out /tmp/eidos-strings
```
