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

## Separate tint opacity from field grouping

Keep the separate template overlay mounted in all four captures. Use the same probe-enabled binary, window appearance, scale, content, selection, shadow and layout proposal. Create a fresh host for each cell of the comparison.

| Capture | Template opacity | Plain input |
| --- | --- | --- |
| A | Image view | Original host |
| B | Tint | Original host |
| C | Image view | Separate representable |
| D | Tint | Separate representable |

Compare A with B and C with D to isolate tint. Compare A with C and B with D to isolate field grouping. Repeat with the same state and verify that each capture reproduces before attributing a difference. An empty field helps isolate the image. A populated field with the same selection on both sides helps isolate text.

Use the template’s automation ID for `tintOpacityFor`. The probe multiplies the existing native tint alpha by the image view’s own opacity. Ancestor opacity stays on the mirror. It keeps the same native color provider and image. This tests which stage applies opacity. SwiftUI can still rasterize its own primary foreground differently.

For the input experiment, include `InputCompositionProbe.swift`. Apply the final snapshot, measure the host and set the root frame to the final size. Prepare the following values once on the main thread in the fixture owner, before the root enters a window.

```swift
let probe = EidosTemplateProbe(
    host: host,
    tintOpacityFor: useTint ? iconID : nil
)
let isolated = separateField
    ? EidosIsolatedInput(host: host, automationID: fieldID)
    : nil
precondition(!separateField || isolated != nil)
```

Mount both overlays directly over the same root before adding the shared shadow.

```swift
surface
    .overlay { isolated }
    .overlay { EidosTemplateOverlay(probe: probe) }
```

After mounting, call `probe.refresh()` outside view updates and allow SwiftUI to settle. In addition to the attachment counts, check `probe.tintOpacityCount == (useTint ? 1 : 0)` and, for C and D, `isolated?.isAligned == true`. A missing or ambiguous symbol ID, missing tint or fully opaque image will give zero tint overrides. Reject that sample. Check the field editor selection and ink independently.

The field test moves the original plain `ui.input` into its own representable. It requires a unique automation ID and an unmounted, laid-out, unedited field with no scroll container or translucent ancestor. It excludes secure inputs and search fields. The input leaves the Eidos root hierarchy, so root-based focus routing, accessibility order and interaction checks are outside this experiment. Use static synthetic data. By default, keep the host and size fixed until teardown. Dismantle the overlays and discard the host after the capture.

### Retain the field across layout changes

For C and D, prepare the input once before mounting. Keep that instance, the same field and the same window throughout the sequence.

```swift
let isolated = EidosIsolatedInput(host: host, automationID: inputID, tracksLayout: true)!
```

After each snapshot, size the root and both overlays to the final fitted size. If a row grows beyond the proposed width, use its fitted width. Call `isolated.refresh()` and `probe.refresh()` outside the SwiftUI update. Allow the main queue and SwiftUI layout to settle before sampling.

Compare `currentFrame` with the expected native field rectangle in root coordinates, including the editor outset. `originalFrame` stays fixed. Reject a sample if `isAligned` stays false. A detached, replaced, hidden or clipped field cannot provide a reliable comparison.

Tracking never requests focus or restores selection. For a selected-text sample, check `isolated.activeSelection` against the expected UTF-16 range. A nil result means the geometry is unsettled, the field has no active editor or the editor has marked text. Skip that sample and record the failure. Use the ordinary grouped host for keyboard and IME tests.

### Compare semantic colors

Start each run with a fresh host and the same fitted layout. Change one switch at a time, then try both together.

```swift
let probe = EidosTemplateProbe(host: host, tintOpacityFor: iconID,
                               usesSwiftUIPrimary: primary)
let isolated = EidosIsolatedInput(host: host, automationID: inputID,
                                  tracksLayout: true,
                                  usesControlTextColor: controlInk)!
```

With `primary` enabled, the targeted template uses SwiftUI’s primary color with the image opacity applied once. After layout, check `probe.swiftUIPrimaryCount` against the number of visible targeted overrides. Expect zero when the target is clipped or the switch is off.

With `controlInk` enabled, the isolated field uses AppKit’s control text color. Omit any explicit foreground and check `isolated.usesControlTextColor` after each update. Keep the Rust style `macos_inherit_selection_foreground: true` fixed across runs to test the same text color inside the selection. Check the active editor and selection independently.

### Separate drawing order from color

Keep the same field, image tint, panel size and shadow. For the first comparison, put the whole template overlay below the isolated input by swapping their two overlay modifiers. To move just one template below the field, use a complementary pair with the same probe and unique automation ID.

```swift
surface
    .overlay { EidosTemplateOverlay(probe: probe, partition: .only(iconID)) }
    .overlay { isolated }
    .overlay { EidosTemplateOverlay(probe: probe, partition: .excluding(iconID)) }
```

For a control with the same number of layers, put the input first, followed by the two template partitions in the same order. Create a fresh fixture per ordering. Each template must appear in exactly one overlay. Keep checking the total mounted count, tint overrides, field geometry and selection. A clipped template stays absent from both partitions. If you need to test the effect of field color, keep the ordering fixed and change only `usesControlTextColor`.

### Observe the initial focus request

When a snapshot requests focus before mounting, prepare the tracked field in the same main-thread turn. Pass `waitForInitialFocus: true` alongside `tracksLayout: true`. This holds only an existing request for that field until both siblings share an active key window. It never creates a request, activates a window or retries a refused attempt. Keep the original deadline and editor checks.

Read `isolated.focusDiagnostics` just after preparation, after attachment, after activation and at capture or timeout. It reports flags and state names without text, identifiers or selection ranges.

- `initial=armed` means the probe found the original pending request. An initial `idle` means there was no matching request to hold.
- `waitedAttachment` and `waitedActivation` show which conditions delayed delivery. Check `root`, `field`, `same`, `key` and `active` for current readiness.
- `accepted` records editor ownership immediately after the attempt. If `editor=false` later, the field lost the editor. A `refused` attempt never acquired it.
- `cancelled=true` indicates invalidation, for example a replacement request, detach, loss of activation, or a conflicting editor.

Use the regular host to qualify keyboard routing, accessibility and real input methods.
