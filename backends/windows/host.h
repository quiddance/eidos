#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "canvas.h"
#include "eidos_ui.h"
#include "native_extensions.h"
#include <deque>
#include <atomic>
#include <algorithm>
#include <array>
#include <map>
#include <memory>
#include <string>
#include <tuple>
#include <unordered_map>
#include <windows.h>
struct EidosServices;
namespace eidos_images { struct Pool; }
namespace eidos_environment { struct Observation; }
namespace eidos_focus { struct Observation; }
namespace eidos_shortcuts { struct Coordinator; }
namespace eidos_menus { struct Coordinator; }
namespace eidos_interactions { struct Coordinator; }
namespace eidos_transfers { struct Coordinator; }
struct EidosHost {
  struct ExtensionToken {
    EidosHost *host;
    uint32_t id;
    bool live = true;
  };
  struct ExtensionEvent {
    uint32_t id;
    bool invalidate;
    std::vector<uint8_t> bytes;
  };
  struct WakeToken {
    HWND window;
    UINT_PTR generation;
  };
  struct Node {
    uint32_t id, kind;
    int32_t parent;
    HWND view;
    EidosFrame frame{};
    int scroll = 0;
    int64_t content = -1;
    EidosAppearance appearance{};
    HFONT customFont = nullptr;
    std::shared_ptr<void> fontOwner;
    HBRUSH background = nullptr;
    WNDPROC original = nullptr;
    EidosVirtual virtualInfo{};
    NativeDrawing drawing;
    float sentWidth = -1, sentHeight = -1;
    bool viewportPending = false;
    bool pointerActive = false;
    double requestedOffset = 0;
    double wheelRemainder = 0;
    bool measurementValid = false;
    LONG measuredWidth = 0;
    EidosUiSize measuredSize{};
    EidosNativeView native{};
    std::unique_ptr<ExtensionToken> extensionToken;
  };
  std::shared_ptr<EidosServices> services;
  std::shared_ptr<eidos_images::Pool> images;
  std::unique_ptr<eidos_environment::Observation> environment;
  std::shared_ptr<eidos_focus::Observation> focus;
  std::shared_ptr<eidos_shortcuts::Coordinator> shortcuts;
  std::shared_ptr<eidos_menus::Coordinator> menus;
  std::shared_ptr<eidos_interactions::Coordinator> interactions;
  std::shared_ptr<eidos_transfers::Coordinator> transfers;
  EidosUi *app;
  HWND root;
  HFONT font = nullptr;
  // Keep one reusable size; mounted controls retain their own shared owners.
  std::shared_ptr<void> recentFont;
  int recentFontHeight = 0;
  using TextMeasureKey =
      std::tuple<std::wstring, LONG,
                 std::array<unsigned char, sizeof(LOGFONTW)>>;
  std::map<TextMeasureKey, EidosUiSize> textMeasures;
  size_t textMeasureBytes = 0;
  EidosNativeRegistry registry;
  std::deque<ExtensionEvent> extensionEvents;
  WakeToken wakeToken{};
  bool embedded = false;
  bool stopped = false;
  bool applying = false;
  bool settling = false;
  bool pumping = false;
  bool pending = false;
  bool builtinStateDirty = false;
  ULONG_PTR graphicsToken = 0;
  std::unordered_map<uint32_t, Node> nodes;
  EidosHost(HWND, EidosUi *, const EidosNativeRegistry * = nullptr,
            bool embedded = false);
  void shutdown() noexcept;
  void disposeExtension(Node &);
  static void emitExtension(void *, EidosBytes);
  static void invalidateExtension(void *);
  ~EidosHost();
  Node &lookup(uint32_t);
  void create(const EidosCommand &);
  void remove(const EidosCommand *, size_t);
  void flush();
  void layout();
  void refreshMetrics();
  void changed(HWND, int);
  void scroll(uint32_t, int, int);
  void place(Node &);
  void updateScroll(Node &);
  void appearance(Node &, EidosAppearance);
  void syncBuiltinState();
  void clip(Node &);
  COLORREF backgroundColor(const Node &) const;
  HBRUSH color(HWND, HDC);
  void paint(Node &, HDC, bool);
  void release(Node &);
  void schedule();
  void pump();
  void pointer(Node &, UINT, WPARAM, LPARAM);
};
