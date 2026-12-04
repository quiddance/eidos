# Eidos declarations

The compiler reads UTF-8 JSON from `.eidos` files and generates native source. It rejects unknown fields, duplicate names, missing references, cycles in computed values, and incompatible control bindings before generation.

An app declares `name`, `title`, positive `width` and `height`, and one `root` node. Optional `state` and `computed` objects hold named values. Names and node IDs use ASCII letters, digits, and underscores, and cannot start with a digit.

Set the optional `identifier` to choose your app's reverse-DNS platform identity. The generated manifest records the resolved identifier. See [application identity](../../docs/platforms.md#application-identity) for defaults and naming rules.

```json
{
  "name": "counter",
  "title": "Counter",
  "width": 640,
  "height": 480,
  "state": {"count": 0},
  "computed": {"summary": "Count: {count}"},
  "root": {
    "id": "root",
    "kind": "column",
    "style": {"padding": 24, "gap": 12},
    "children": [
      {"id": "label", "kind": "text", "text": "{summary}"},
      {"id": "add", "kind": "button", "text": "Add one",
       "on_press": {"kind": "increment", "state": "count"}}
    ]
  }
}
```

State values are strings, finite numbers, or booleans. Computed values are text templates. A `{name}` reference reads a state or computed value; unmatched braces and undeclared references are errors. Literal braces are not supported in templates. NUL characters are rejected because strings cross a C interface.

Every node has an `id` and `kind`. Node IDs must be unique throughout the app. `column` and `row` accept `children`. `text`, `button`, `input`, and `toggle` are leaves. The maximum tree depth is 64.

`text` provides a label or text template. An `input` requires a `binding` to string state. A `toggle` requires a binding to boolean state and uses `text` as its visible label. Control edits update their bound state. Input and toggle labels are static; template references in their `text` fields are rejected. Input text supplies an accessible label, while the bound string supplies the editable value.

A button accepts one `on_press` action:

| Kind | State type | Value |
| --- | --- | --- |
| `increment` | number | Optional numeric step; defaults to 1 |
| `toggle` | boolean | Omitted |
| `set` | any scalar | Required; must match the state's type |

`style` accepts nonnegative finite `gap`, `padding`, `grow`, `width`, and `height`. Width and height are optional; native measurement supplies intrinsic size when omitted. Dimensions use the platform host's logical coordinate units. Taffy computes node rectangles from these sizes.

```sh
cargo run -p eidos-cli -- check examples/signals/app.eidos
cargo run -p eidos-cli -- build examples/signals/app.eidos --target macos --out /tmp/eidos-counter
```

Targets are `macos`, `ios`, `ipados`, `windows`, `linux`, and `android`. Build generates source and a manifest into an empty directory. Native compilation uses the platform SDK and the scripts described in the root README. Generated apps register a fixed control tree; the declaration file is not loaded at runtime.
