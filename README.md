# Eidos

Eidos is a native application framework with a Rust compiler and runtime. Declare your interface and state in an `.eidos` file, generate native source, and build it with the platform SDK.

Applications use AppKit on macOS, UIKit on iPhone and iPad, Win32 controls on Windows, GTK 4 on Linux, and Android platform views. Taffy calculates layout from native control measurements. Signals update the controls that read them.

## Build your first app

Install Rust and Python 3.10 or later. On macOS, install Xcode and select it with `xcode-select`.

From this checkout, generate and build the counter example:

```sh
cargo run -p eidos-cli -- build examples/signals/app.eidos --target macos --out build/counter
python3 scripts/build.py macos build/counter
open build/counter/build/Eidos.app
```

The compiler writes into an empty directory. Use a new output directory when regenerating an app. The native build step can be repeated in the generated directory.

## Declare an interface

An `.eidos` file contains JSON. This counter has a column, a text label, and a native button:

```json
{
  "name": "counter",
  "title": "Counter",
  "width": 640,
  "height": 480,
  "state": {"count": 0},
  "root": {
    "id": "root",
    "kind": "column",
    "style": {"padding": 24, "gap": 12},
    "children": [
      {"id": "label", "kind": "text", "text": "Count: {count}"},
      {
        "id": "add",
        "kind": "button",
        "text": "Add one",
        "on_press": {"kind": "increment", "state": "count"}
      }
    ]
  }
}
```

Rows and columns contain other nodes. Leaves are `text`, `button`, `input`, and `toggle`. Inputs bind to string state; toggles bind to boolean state. Text templates can read state and computed values with `{name}`.

Read the [declaration reference](crates/eidos-compiler/README.md) for fields, actions, and layout rules. The [runtime guide](crates/eidos-runtime/README.md) covers Rust signals, computed values, effects, batches, and native integration.

## Choose a platform

The compiler accepts `macos`, `ios`, `ipados`, `windows`, `linux`, and `android`. Generate sources on any host, then compile them where the required platform toolchain is available.

| Platform | Native toolkit | Build setup |
| --- | --- | --- |
| macOS | AppKit | Xcode and Rust on macOS |
| iOS and iPadOS | UIKit | Xcode, Apple Rust targets, and a simulator or signing identity |
| Windows | Win32 | MSVC C++ tools, Windows SDK, Rust MSVC toolchain, and Python |
| Linux | GTK 4 | C compiler, `pkg-config`, GTK 4 development package, Rust, and Python |
| Android | Platform views | JDK, Android SDK, NDK, and the Rust Android target |

See [platform setup](docs/platforms.md) for commands and signing details.

## Explore the examples

| Example | Learn about |
| --- | --- |
| [Hello world](examples/hello-world) | A minimal declaration and native build |
| [Basic layout](examples/basic-layout) | Rows, columns, spacing, and growth |
| [Signals](examples/signals) | State changes from button actions |
| [Computed values](examples/computed) | Text derived from other state |
| [Bindings](examples/bindings) | Native text input and toggle bindings |
| [Strings](examples/strings) | Unicode and source string escaping |
| [Batching](examples/batch) | Updating several values through the C ABI |
| [Performance lab](examples/performance-lab) | A shared signal updating multiple native labels |
| [Showcase](showcase) | Supported controls in one application |

## Work with generated source

Each build contains the platform adapter, generated native control declarations, a C configuration function, the ABI header, and `eidos-build.json`. The native app links the Rust runtime. It does not load or interpret the `.eidos` file at startup.

Keep the source checkout available when using the CLI: it supplies the native templates and runtime build. Make lasting interface changes in your declaration, since regeneration replaces generated code.

The declaration language describes a fixed control tree and scalar state. Computed declarations are text templates. Dynamic collections, navigation, asynchronous providers, and custom component definitions are outside this API. Use the documented controls and actions when composing an app.

## Measure performance

The [performance guide](benchmarks/README.md) explains how to run the Rust microbenchmarks and interpret their output. Native rendering and display presentation require the platform profiler. An update rate or layout duration alone does not establish a frame-rate guarantee.
