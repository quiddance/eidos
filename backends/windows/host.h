#pragma once
#include "eidos.h"
#include <string>
#include <vector>
#include <windows.h>
struct EidosHost {
  struct Node {
    uint32_t id, kind;
    int32_t parent, action;
    HWND view;
    std::string binding, state, argument;
  };
  EidosApp *app;
  HWND root;
  HFONT font = nullptr;
  bool applying = false;
  std::vector<Node> nodes;
  EidosHost(HWND root);
  ~EidosHost();
  void node(uint32_t, int32_t, uint32_t, const char *, const char *, int32_t,
            const char *, const char *);
  Node &lookup(uint32_t);
  void flush();
  void layout();
  void refreshMetrics();
  void changed(uint32_t, int);
};
void buildUI(EidosHost &);
