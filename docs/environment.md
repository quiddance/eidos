# Native environment preferences

`Ui::environment()` returns a read-only `Memo<Option<Environment>>`. Read it inside a text or style closure. The host updates it on the UI thread when native preferences change.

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

The outer `None` means the host has not supplied its first snapshot. Even after it arrives, the host may know only one of the preferences.

| Field | Values |
| --- | --- |
| `preferred_color_scheme` | `Some(ColorScheme::Light)`, `Some(ColorScheme::Dark)`, or `None` |
| `reduced_motion` | `Some(true)` to reduce motion, `Some(false)` when allowed, or `None` |

Choose a fallback for unknown values. For example, use a neutral custom palette and keep optional motion static until the host reports that it is allowed. Equal snapshots do not notify effects again. Both fields change together, so an effect never observes half of a native snapshot. Observers created in a conditional scope stop when that scope unmounts. Closing the host stops environment updates.

## Using the preferences

For custom drawing and styles, read `ui.color_scheme().get()` inside a reactive closure. It returns the [theme's explicit scheme](design-systems.md#switch-between-light-and-dark) when set and the host preference otherwise. The environment snapshot still reports what the platform supplies. Neither API changes system settings.

### Platform behavior

Apple reports the effective appearance of the host view, including overrides supplied by an embedding app. Android reports configuration night mode. Windows reports the effective XAML theme and the system animation preference. GTK reports color preference on version 4.20 or later. Older supported GTK versions return `None`.

GTK shares native theme settings across windows on the same display within an app. The last standalone window to request a scheme controls native styling until it closes or clears its override. Embedded GTK views leave the containing app's settings alone.

GTK uses the reduced-motion preference on version 4.22 or later and falls back to its animation-enabled setting on older versions.

If you turn off a spinner, keep an activity label visible so users know the operation is still running. On Android 13 (API 33) and later, the value follows `ValueAnimator.areAnimatorsEnabled` and its duration-scale notifications. On API 26 through 32, the host reads the animator duration setting and conservatively reduces optional motion while power saver is active. This older-platform policy does not claim that every native animator is disabled. If the duration setting is unavailable, motion remains unknown unless power saver is known to be active. An unknown value is distinct from permission to animate.

### Text size

The API does not expose a universal text-scale multiplier. Native text scaling can vary by text style or size. Let the host measure the text and leave room for it to wrap with a [flexible layout](layout.md#rows-and-columns).

[Environment Lab](../examples/rust-environment-lab/README.md) uses these preferences to choose a custom palette and switch a progress preview between native indeterminate animation and a static state.
