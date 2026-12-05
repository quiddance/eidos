# Native environment preferences

`Ui::environment()` returns a read-only `Memo<Option<Environment>>`. Read it in text, styles or other reactive properties just like an ordinary memo. Native notifications update it on the UI thread; no polling is needed.

```rust
use eidos::ColorScheme;

let environment = ui.environment();
ui.text(move || match environment.get() {
    None => "Waiting for native preferences".into(),
    Some(value) => match value.preferred_color_scheme {
        Some(ColorScheme::Dark) => "Dark preferred".into(),
        Some(ColorScheme::Light) => "Light preferred".into(),
        None => "Color preference unknown".into(),
    },
});
```

The outer `None` means the host has not supplied its first snapshot. Once a snapshot arrives, each field can independently be unknown:

| Field | Values |
| --- | --- |
| `preferred_color_scheme` | `Some(ColorScheme::Light)`, `Some(ColorScheme::Dark)`, or `None` |
| `reduced_motion` | `Some(true)` to reduce motion, `Some(false)` when allowed, or `None` |

Choose a fallback for unknown values. For example, use a neutral custom palette and keep optional motion static until the host reports that it is allowed. Equal snapshots do not notify effects again. Both fields change together, so an effect never observes half of a native snapshot. Observers created in a conditional scope stop when that scope unmounts. Closing the host stops environment updates.

## Using the preferences

Color preference does not guarantee that every native control uses that palette. Use it to choose colors for custom presentation; native controls retain their platform appearance and accessibility behavior. This API observes preferences and does not change system settings.

Apple reports the effective appearance of the host view, including overrides supplied by an embedding app. Android reports configuration night mode; the generated app theme currently stays light. Windows observes the native UISettings preference without automatically recoloring Win32 controls. GTK reports color preference on version 4.20 or later; older supported GTK versions return `None`.

GTK uses the reduced-motion preference on version 4.22 or later and falls back to its animation-enabled setting on older versions.

Reduced motion is a policy for optional visual motion. Keep activity information visible when replacing animation with a static presentation. On Android 13 (API 33) and later, the value follows `ValueAnimator.areAnimatorsEnabled` and its duration-scale notifications. On API 26 through 32, the host reads the animator duration setting and conservatively reduces optional motion while power saver is active. This older-platform policy does not claim that every native animator is disabled. If the duration setting is unavailable, motion remains unknown unless power saver is known to be active. An unknown value is distinct from permission to animate.

The API does not expose a universal text-scale multiplier. Native text scaling can vary by text style or size; use native text measurement and flexible layout instead of multiplying font sizes by a guessed factor.

[Environment Lab](../examples/rust-environment-lab/README.md) uses the real native snapshot to choose a custom palette and switch a progress preview between native indeterminate animation and a static state.
