#!/usr/bin/env python3
"""Record the concrete Chromium source contracts used by the GTK probe."""
import argparse
import hashlib
import json
from pathlib import Path
p = argparse.ArgumentParser()
p.add_argument('chromium_source', type=Path)
a = p.parse_args()
contracts = {
 'content/public/browser/web_contents.h': ['virtual gfx::NativeView GetNativeView()'],
 'ui/ozone/platform/wayland/host/wayland_window.h': ['void set_parent_window(WaylandWindow* parent_window)', 'WaylandWindow* parent_window()'],
 'ui/ozone/platform/wayland/host/wayland_window.cc': ['root_surface_'],
 'base/message_loop/message_pump_glib.h': ['GMainContext', 'context_'],
}
result = {}
for relative, needles in contracts.items():
 path = a.chromium_source / relative
 text = path.read_text()
 for needle in needles:
  if needle not in text: raise SystemExit(f'Contract changed: {relative}: {needle}')
 result[relative] = {'sha256': hashlib.sha256(path.read_bytes()).hexdigest(),
                     'matches': {needle: text[:text.index(needle)].count('\n') + 1 for needle in needles}}
print(json.dumps({'chromium_embedded': False, 'direct_gtk_parent_supported': False,
                  'shared_glib_context_available': True, 'source_contracts': result}, indent=2))
