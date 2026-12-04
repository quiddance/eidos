#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "eidos_ui.h"
#include <windows.h>
#include <algorithm>
#include <gdiplus.h>
#include <string>
#include <map>
#include <memory>
#include <vector>
#pragma comment(lib, "gdiplus.lib")
struct NativeDrawing {
  float width = 0, height = 0;
  std::vector<EidosDrawCommand> commands;
  std::vector<std::wstring> texts;
  std::map<float, std::shared_ptr<Gdiplus::Font>> fonts;
  std::map<uint32_t, std::shared_ptr<Gdiplus::SolidBrush>> brushes;
  std::map<std::pair<uint32_t, float>, std::shared_ptr<Gdiplus::Pen>> pens;
  std::shared_ptr<Gdiplus::StringFormat> format;
  void set(const EidosDrawing &source) {
    width = source.width;
    height = source.height;
    commands.clear();
    texts.clear();
    fonts.clear();
    brushes.clear();
    pens.clear();
    format.reset();
    if (source.len)
      commands.assign(source.commands, source.commands + source.len);
    for (const auto &c : commands) {
      switch (c.op) {
      case EIDOS_DRAW_FILL_RECT:
      case EIDOS_DRAW_FILL_ROUND_RECT:
      case EIDOS_DRAW_FILL_ELLIPSE:
      case EIDOS_DRAW_PATH_FILL:
      case EIDOS_DRAW_TEXT:
        if (!brushes.count(c.color))
          brushes[c.color] =
              std::make_shared<Gdiplus::SolidBrush>(color(c.color));
        break;
      case EIDOS_DRAW_STROKE_RECT:
      case EIDOS_DRAW_STROKE_ROUND_RECT:
      case EIDOS_DRAW_STROKE_ELLIPSE:
      case EIDOS_DRAW_PATH_STROKE:
      case EIDOS_DRAW_LINE: {
        float width = c.op == EIDOS_DRAW_PATH_STROKE         ? c.args[0]
                      : c.op == EIDOS_DRAW_STROKE_ROUND_RECT ? c.args[5]
                                                             : c.args[4];
        auto key = std::make_pair(c.color, width);
        if (!pens.count(key))
          pens[key] = std::make_shared<Gdiplus::Pen>(color(c.color), width);
        break;
      }
      }
      if (c.op == EIDOS_DRAW_TEXT && !format)
        format = std::make_shared<Gdiplus::StringFormat>(
            Gdiplus::StringFormat::GenericTypographic());
      if (c.op == EIDOS_DRAW_TEXT && !fonts.count(c.args[2]))
        fonts[c.args[2]] = std::make_shared<Gdiplus::Font>(
            L"Segoe UI", c.args[2], Gdiplus::FontStyleRegular,
            Gdiplus::UnitPixel);
      int len = c.text.len ? MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                                                 (const char *)c.text.data,
                                                 (int)c.text.len, nullptr, 0)
                           : 0;
      std::wstring value(len, L'\0');
      if (len)
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                            (const char *)c.text.data, (int)c.text.len,
                            value.data(), len);
      texts.push_back(std::move(value));
    }
  }
  static Gdiplus::Color color(uint32_t c) {
    return Gdiplus::Color(c & 255, c >> 24, (c >> 16) & 255, (c >> 8) & 255);
  }
  static void rounded(Gdiplus::GraphicsPath &p, const float *a) {
    float r = std::min(a[4], std::min(a[2], a[3]) / 2), d = 2 * r;
    if (r <= 0) {
      p.AddRectangle(Gdiplus::RectF(a[0], a[1], a[2], a[3]));
      return;
    }
    p.AddArc(a[0], a[1], d, d, 180.f, 90.f);
    p.AddArc(a[0] + a[2] - d, a[1], d, d, 270.f, 90.f);
    p.AddArc(a[0] + a[2] - d, a[1] + a[3] - d, d, d, 0.f, 90.f);
    p.AddArc(a[0], a[1] + a[3] - d, d, d, 90.f, 90.f);
    p.CloseFigure();
  }
  void paint(Gdiplus::Graphics &g, float actualWidth,
             float actualHeight) const {
    if (width <= 0 || height <= 0 || actualWidth <= 0 || actualHeight <= 0)
      return;
    auto initial = g.Save();
    g.SetClip(Gdiplus::RectF(0, 0, actualWidth, actualHeight));
    float scale = std::min(actualWidth / width, actualHeight / height);
    g.TranslateTransform((actualWidth - width * scale) / 2,
                         (actualHeight - height * scale) / 2);
    g.ScaleTransform(scale, scale);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
    std::vector<Gdiplus::GraphicsState> stack;
    Gdiplus::GraphicsPath path(Gdiplus::FillModeWinding);
    Gdiplus::PointF current{}, begin{};
    for (size_t i = 0; i < commands.size(); i++) {
      const auto &c = commands[i];
      const float *a = c.args;
      switch (c.op) {
      case EIDOS_DRAW_SAVE:
        stack.push_back(g.Save());
        break;
      case EIDOS_DRAW_RESTORE:
        if (!stack.empty()) {
          g.Restore(stack.back());
          stack.pop_back();
        }
        break;
      case EIDOS_DRAW_TRANSFORM: {
        Gdiplus::Matrix m(a[0], a[1], a[2], a[3], a[4], a[5]);
        g.MultiplyTransform(&m);
        break;
      }
      case EIDOS_DRAW_CLIP_RECT:
        g.SetClip(Gdiplus::RectF(a[0], a[1], a[2], a[3]),
                  Gdiplus::CombineModeIntersect);
        break;
      case EIDOS_DRAW_FILL_RECT:
        g.FillRectangle(brushes.at(c.color).get(), a[0], a[1], a[2], a[3]);
        break;
      case EIDOS_DRAW_STROKE_RECT:
        g.DrawRectangle(pens.at({c.color, a[4]}).get(), a[0], a[1], a[2], a[3]);
        break;
      case EIDOS_DRAW_FILL_ROUND_RECT:
      case EIDOS_DRAW_STROKE_ROUND_RECT: {
        Gdiplus::GraphicsPath p;
        rounded(p, a);
        if (c.op == EIDOS_DRAW_FILL_ROUND_RECT)
          g.FillPath(brushes.at(c.color).get(), &p);
        else {
          g.DrawPath(pens.at({c.color, a[5]}).get(), &p);
        }
        break;
      }
      case EIDOS_DRAW_FILL_ELLIPSE:
        g.FillEllipse(brushes.at(c.color).get(), a[0], a[1], a[2], a[3]);
        break;
      case EIDOS_DRAW_STROKE_ELLIPSE:
        g.DrawEllipse(pens.at({c.color, a[4]}).get(), a[0], a[1], a[2], a[3]);
        break;
      case EIDOS_DRAW_PATH_BEGIN:
        path.Reset();
        path.SetFillMode(Gdiplus::FillModeWinding);
        break;
      case EIDOS_DRAW_PATH_MOVE:
        path.StartFigure();
        current = begin = Gdiplus::PointF(a[0], a[1]);
        break;
      case EIDOS_DRAW_PATH_LINE:
        path.AddLine(current, Gdiplus::PointF(a[0], a[1]));
        current = Gdiplus::PointF(a[0], a[1]);
        break;
      case EIDOS_DRAW_PATH_QUAD: {
        Gdiplus::PointF end(a[2], a[3]);
        path.AddBezier(current,
                       Gdiplus::PointF(current.X + (a[0] - current.X) * 2 / 3,
                                       current.Y + (a[1] - current.Y) * 2 / 3),
                       Gdiplus::PointF(end.X + (a[0] - end.X) * 2 / 3,
                                       end.Y + (a[1] - end.Y) * 2 / 3),
                       end);
        current = end;
        break;
      }
      case EIDOS_DRAW_PATH_CUBIC:
        path.AddBezier(current, Gdiplus::PointF(a[0], a[1]),
                       Gdiplus::PointF(a[2], a[3]),
                       Gdiplus::PointF(a[4], a[5]));
        current = Gdiplus::PointF(a[4], a[5]);
        break;
      case EIDOS_DRAW_PATH_CLOSE:
        path.CloseFigure();
        current = begin;
        break;
      case EIDOS_DRAW_PATH_FILL:
        g.FillPath(brushes.at(c.color).get(), &path);
        path.Reset();
        path.SetFillMode(Gdiplus::FillModeWinding);
        break;
      case EIDOS_DRAW_PATH_STROKE:
        g.DrawPath(pens.at({c.color, a[0]}).get(), &path);
        path.Reset();
        path.SetFillMode(Gdiplus::FillModeWinding);
        break;
      case EIDOS_DRAW_PATH_CLIP:
        g.SetClip(&path, Gdiplus::CombineModeIntersect);
        path.Reset();
        path.SetFillMode(Gdiplus::FillModeWinding);
        break;
      case EIDOS_DRAW_LINE:
        g.DrawLine(pens.at({c.color, a[4]}).get(), a[0], a[1], a[2], a[3]);
        break;
      case EIDOS_DRAW_TEXT: {
        if (texts[i].empty())
          break;
        g.DrawString(texts[i].c_str(), (int)texts[i].size(),
                     fonts.at(a[2]).get(), Gdiplus::PointF(a[0], a[1]),
                     format.get(), brushes.at(c.color).get());
        break;
      }
      }
    }
    g.Restore(initial);
  }
};
