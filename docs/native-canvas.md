# Draw on a native GPU surface

Use the [eidos-canvas crate](../crates/eidos-canvas) for a window-sized scene or a texture you plan to read back. It has its own Cargo workspace. Add a path dependency to your native renderer. Keep it outside any WebAssembly dependency graph. For small diagrams inside buttons and rows, use the regular Eidos drawing control instead.

## Try a frame without a window

This example needs a GPU adapter. It runs inside an async function that returns `Result<(), String>`.

```rust
use eidos_canvas::{Gpu, Scene, kurbo::Rect, peniko::Color};

let mut gpu = Gpu::offscreen(320, 240).await?;
let mut scene = Scene::new(320, 240);
scene.set_paint(Color::from_rgb8(34, 56, 78));
scene.fill_rect(&Rect::new(0., 0., 320., 240.));
gpu.submit(&scene)?;
let rgba = gpu.pixels()?;
assert_eq!(rgba.len(), 320 * 240 * 4);
```

Use the same scene builder for both targets. Pass physical pixels to the scene and apply the view scale once. The offscreen size stays fixed. A window follows the size of each submitted scene. Readback waits for the device and returns tightly packed RGBA rows. Keep it out of interactive draws.

Each GPU owns its image bindings. Call `image(id, width, height, bytes)` with RGBA8 data. Use the same ID to replace a texture or call `image(id, 0, 0, &[])` to remove it. Recreate resources when attaching another surface.

## Attach a window

Call `unsafe { Gpu::attach(kind, display, window).await? }` on the UI thread. Keep both handles valid on that thread until you drop the GPU. The host supplies handles and dimensions. Eidos asks wgpu for an adapter compatible with the surface and selects an unorm surface format so encoded scene colors stay intact.

| Host | Kind | Display | Window | Enabled backends |
| --- | --- | --- | --- | --- |
| Apple | 1 | null | CAMetalLayer | Metal |
| Windows | 2 | HINSTANCE | HWND | DX12, Vulkan |
| Linux Wayland | 3 | wl_display | wl_surface | Vulkan |
| Linux X11 | 4 | Display pointer | XID as a handle | Vulkan |
| Android | 5 | null | ANativeWindow | Vulkan |

Skip draws at zero size. A timeout or occluded window skips a frame. Request another draw when the view becomes visible. Eidos retries a stale or lost surface during acquisition. Handle a returned error by detaching and offering to reopen the view. Backend availability depends on the host and driver.

On Apple platforms link the [EidosCanvas Swift package](../crates/eidos-canvas/apple) with Swift 6.2 or later. Own one `CanvasSurface` per view. Pass the renderer's attach and detach callbacks. Use the frame's returned width, height and scale together. Stop outstanding work and call `close()` before removing the view. Never save the frame's renderer pointer past close.

## Resize and recover

On Apple platforms, call `prepare` again when the view moves to a different
display or changes size. Supply the current logical bounds and backing scale.
The longer edge is capped at 8192 pixels. Use the returned scale for both
axes and keep pointer locations in logical points. Invalid geometry leaves
the last valid frame in place. If attachment fails, the layer comes out of
the hierarchy and the next valid call can retry.

A lost surface can still use the same device. A lost device requires a new
renderer. Once wgpu reports device loss, `image`, `submit` and `pixels` return
an error. Stop drawing, close the surface, prepare it again and upload the
images from your document. Keep your own image data. A cached image size
describes the previous upload and cannot tell you whether a device is usable.
If reopening fails, let the user retry. Avoid a redraw loop.

See the [macOS checks and measurements](../benchmarks/results/2026-12-25-folio/)
for an example using a native document renderer.

## Color and numeric controls

Call `ui.color_panel(panel, callback)` for a 268-point HSV editor. Provide `ColorChoice` with packed sRGB and a whole percentage, swatches and up to eight recent colors. A preview includes the draft and whether the typed values are valid. Update the drawing only from valid previews. Commit on acceptance, restore on dismissal and keep persistence in the host. Only enable the sampler when your host can handle `SampleScreen`.

The macOS host registers `registerColorGradient()` and `registerStepTrack()` on an Eidos native registry before mounting the corresponding controls. Other hosts need adapters for `dev.eidos.color-gradient` and `dev.eidos.step-track` version 1. Expose the values, adjustment actions and keyboard focus to assistive technology. For a content button with a changing value, call `button_accessible_label` with a closure that reads the same signals as its artwork.
