#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "eidos_ui.h"
#include <string>
#include <unordered_map>
#include <windows.h>
struct EidosHost {
  struct Node {
    uint32_t id, kind;
    int32_t parent;
    HWND view;
    EidosFrame frame{};
    int scroll = 0;
    int64_t content = -1;
    EidosAppearance appearance{};
    HFONT customFont = nullptr;
    HBRUSH background = nullptr;
    WNDPROC original = nullptr;
  };
  EidosUi *app;
  HWND root;
  HFONT font = nullptr;
  bool applying = false;
  std::unordered_map<uint32_t, Node> nodes;
  EidosHost(HWND, EidosUi *);
  ~EidosHost();
  Node &lookup(uint32_t);
  void create(const EidosCommand &);
  void remove(uint32_t);
  void flush();
  void layout();
  void refreshMetrics();
  void changed(HWND, int);
  void scroll(uint32_t, int, int);
  void place(Node &);
  void updateScroll(Node &);
  void appearance(Node &, EidosAppearance);
  void clip(Node &);
  COLORREF backgroundColor(const Node &) const;
  HBRUSH color(HWND, HDC);
  void paint(Node &, HDC, bool);
  void release(Node &);
};
