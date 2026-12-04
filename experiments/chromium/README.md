# Chromium integration experiments

The macOS experiment embeds the full Aven Chromium engine's native page view in an Eidos native extension. Chromium owns process startup and its event loop; Eidos supplies the surrounding controls. It requires a compatible existing Aven engine bundle and bridge header, not a system WebView or CEF.

```sh
python3 experiments/chromium/macos/run.py \
  --engine-app /path/to/Aven.app \
  --bridge-header /path/to/AvenBridge.h \
  --out build/chromium-run
```

Use a fresh output directory on APFS. The runner clones the bundle and component libraries without hard links, replaces only the copied UI library, signs that copy locally, and launches its executable directly with a separate profile and crash directory. It must run outside a restrictive process sandbox so Chromium's helper processes can start. It does not modify or launch the installed application. The example opens a local HTML page and navigates to another page through an Eidos button.

The adapter targets Chromium 158.0.8127.18 and bridge version 40. Browser security, distribution, downloads, permissions, and mobile engine entitlements need separate integration. Engine-specific bridges remain application code. The current copied engine reaches its teardown watchdog after navigation and exits with code 2; orderly full-engine shutdown remains unresolved. The runner reports navigation and shutdown separately and returns failure when shutdown fails.

## Linux GTK 4 and Wayland

```sh
python3 experiments/chromium/linux/run_probe.py
python3 experiments/chromium/linux/inspect_contract.py /path/to/chromium/src
```

The GTK probe runs native actions and GLib timers and obtains the current Wayland display and surface. It does not embed Chromium. The source inspector records the matching Chromium header contracts and hashes.

Chromium `WebContents::GetNativeView` exposes its own native view type. Ozone's Wayland parent API takes another `WaylandWindow`, while GTK exposes a borrowed `wl_surface`. Those objects cannot be substituted for one another. Chromium has a GLib message pump, so event-loop integration is available, but it does not provide the missing surface attachment.

`linux/attachment_contract.cc` expresses these type boundaries against Chromium headers. It requires Chromium build flags and generated headers and has not been compiled here. A compositor/surface transport with input and lifetime forwarding is a possible next implementation, and is not implemented here.
