# Layout Lab

Layout Lab uses the shared layout API with native buttons, toggles and text. Resize its window or rotate the device to change the native viewport. Below 520 logical pixels, its grid uses one column. At wider sizes, **Three grid columns** switches between two and three columns, and **Span first card** lets the first card cover two tracks.

Choose a card to increment its local tap count. **Add card**, **Remove last card** and **Reverse cards** change the keyed collection. Retained cards keep their controls and counts when reordered or resized. Switching away from Grid unmounts the panel, so switching back creates fresh local counters.

Choose **Wrapping row** to inspect flex wrapping. **Wrap items** controls line breaks; **Center items** changes the horizontal alignment. With wrapping disabled, items can extend beyond the available width. Each item remains an ordinary native button.

Choose **Stack** for an in-flow content layer and an absolutely positioned badge. The content determines the stack's size; the badge does not add to it. Card and row heights come from native measurement.

Build from the repository root after completing [platform setup](../../docs/platforms.md):

```sh
python3 scripts/review-apps.py macos --app layout-lab
open 'build/review-apps/macos/Eidos Layout Lab.app'
```

The launcher also accepts `ios-simulator`, `ipados-simulator`, `windows`, `linux` and `android`. Use `--device` for simulator or Android installation. The application identifier is `dev.eidos.layoutlab`.

See [Layout](../../docs/layout.md) for track sizing, alignment, placement and reactive styles.
