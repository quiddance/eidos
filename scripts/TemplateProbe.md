# Compare template composition on macOS

Use this probe in a static SwiftUI capture fixture. It lets you compare a single embedded AppKit tree with the same tree drawing its decorative template images in separate SwiftUI representables. Both runs use one Eidos host.

Compile the macOS host Swift sources with `-D EIDOS_COMPOSITION_PROBE`. Include `TemplateProbe.swift` and `TemplateOverlay.swift` when you supply an explicit source list. The normal host build excludes the API. The Rust archive and C header stay the same.

Keep one probe in the coordinator that owns the host.

```swift
let probe = EidosTemplateProbe(host: host)
```

Keep the existing representable that mounts `host.root`. Place the overlay directly on it, inside the shared background, padding and shadow. The overlay and the root must have the same bounds and window.

```swift
surface.overlay { EidosTemplateOverlay(probe: probe) }
```

Use the same probe-enabled binary for both captures. Omit the overlay in the grouped run. After the window attaches and layout settles, call `probe.refresh()` on the main thread outside SwiftUI view updates. Allow SwiftUI to mount the representables before checking the counts. Repeat after a native appearance change.

- Check that `probe.templateCount` equals the expected number of visible decorative templates.
- Check that `probe.mountedCount` is zero in the grouped run and equals the expected count in the separate run.
- Verify the rendered images, button actions and accessibility tree independently. Counts only confirm attachment.

The original controls keep their layout, focus, accessibility and event handlers. An attached mirror draws the same registered image with its native tint and accumulated opacity. The original symbol skips drawing until the mirror detaches. Call `probe.close()` before dismantling the fixture. Closing the host also closes its probe.

Use flat, nonoverlapping content. Named images, system fallbacks, partially clipped images, scroll content and rotated views stay in the native tree. The overlay draws above the surface. It cannot reproduce arbitrary masks, overlapping siblings, live tracking or animation timing. SwiftUI controls the final compositing passes.
