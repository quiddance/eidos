#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "eidos_ui.h"
#include <windows.h>
#undef GetCurrentTime
#include <algorithm>
#include <cmath>
#include <cstring>
#include <objidl.h>

#include <gdiplus.h>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Media.Imaging.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Storage.Streams.h>
#pragma comment(lib, "gdiplus.lib")
namespace eidos_canvas {
namespace xaml = winrt::Microsoft::UI::Xaml;
struct GraphicsSession {
  ULONG_PTR token{};
  GraphicsSession() {
    Gdiplus::GdiplusStartupInput input;
    if (Gdiplus::GdiplusStartup(&token, &input, nullptr) != Gdiplus::Ok)
      throw std::runtime_error("Canvas startup failed");
  }
  ~GraphicsSession() { Gdiplus::GdiplusShutdown(token); }
};
struct Drawing {
  GraphicsSession session;
  xaml::XamlRoot::Changed_revoker scaleChanged;
  double lastScale = 0, lastWidth = 0, lastHeight = 0;
  bool dirty = true;
  // Only untransformed moving fills have a safe, bounded damage rectangle.
  struct Damage {
    double left, top, right, bottom;
    void include(const float *args) {
      left = std::min(left, double(args[0]));
      top = std::min(top, double(args[1]));
      right = std::max(right, double(args[0]) + args[2]);
      bottom = std::max(bottom, double(args[1]) + args[3]);
    }
  };
  std::optional<Damage> damage;
  xaml::Controls::Image image;
  xaml::Media::Imaging::WriteableBitmap bitmap{nullptr};
  void render(xaml::Controls::Canvas const &canvas) {
    double w = canvas.ActualWidth(), h = canvas.ActualHeight();
    auto root = canvas.XamlRoot();
    double scale = root ? root.RasterizationScale() : 1.;
    lastScale = scale;
    if (w <= 0 || h <= 0)
      return;
    if (w != lastWidth)
      image.Width(w);
    if (h != lastHeight)
      image.Height(h);
    lastWidth = w;
    lastHeight = h;
    scale =
        std::min({scale, 8192. / w, 8192. / h, std::sqrt(16777216. / (w * h))});
    int pw = std::max(1, int(std::ceil(w * scale))),
        ph = std::max(1, int(std::ceil(h * scale)));
    bool resize =
        !bitmap || bitmap.PixelWidth() != pw || bitmap.PixelHeight() != ph;
    if (!resize && !dirty)
      return;
    if (resize)
      bitmap = xaml::Media::Imaging::WriteableBitmap(pw, ph);
    auto buffer = bitmap.PixelBuffer();
    Gdiplus::Rect clip(0, 0, pw, ph);
    if (!resize && damage && width > 0 && height > 0) {
      double zoom = std::min(pw / double(width), ph / double(height));
      double x = (pw - width * zoom) / 2, y = (ph - height * zoom) / 2;
      // Include the antialiased edges at both the old and new positions.
      int x0 = int(
          std::clamp(std::floor(x + zoom * damage->left) - 2, 0., double(pw)));
      int y0 = int(
          std::clamp(std::floor(y + zoom * damage->top) - 2, 0., double(ph)));
      int x1 = int(
          std::clamp(std::ceil(x + zoom * damage->right) + 2, 0., double(pw)));
      int y1 = int(
          std::clamp(std::ceil(y + zoom * damage->bottom) + 2, 0., double(ph)));
      if (x1 > x0 && y1 > y0)
        clip = {x0, y0, x1 - x0, y1 - y0};
    }
    damage.reset();
    auto pixels = buffer.data();
    for (int row = clip.Y; row < clip.Y + clip.Height; ++row)
      std::memset(pixels + (row * pw + clip.X) * 4, 0, clip.Width * 4);

    {
      Gdiplus::Bitmap target(pw, ph, pw * 4, PixelFormat32bppPARGB,
                             buffer.data());
      Gdiplus::Graphics graphics(&target);
      graphics.SetClip(clip);
      paint(graphics, float(pw), float(ph));
    }
    bitmap.Invalidate();
    if (resize)
      image.Source(bitmap);
    dirty = false;
  }

  float width = 0, height = 0;
  std::vector<EidosDrawCommand> commands;
  std::vector<std::wstring> texts;
  std::map<float, std::shared_ptr<Gdiplus::Font>> fonts;
  std::map<uint32_t, std::shared_ptr<Gdiplus::SolidBrush>> brushes;
  std::map<std::pair<uint32_t, float>, std::shared_ptr<Gdiplus::Pen>> pens;
  std::shared_ptr<Gdiplus::StringFormat> format;
  void set(const EidosDrawing &source) {
    // Geometry-only animation can reuse the previous display list and paints.
    // Text and strokes may change strings or pen widths, so rebuild those
    // lists.
    if (width == source.width && height == source.height &&
        commands.size() == source.len) {
      bool simple = !dirty;
      size_t i = 0;
      for (; i < source.len; ++i) {
        auto &old = commands[i];
        const auto &next = source.commands[i];
        if (old.op != next.op || old.color != next.color ||
            next.op == EIDOS_DRAW_TEXT)
          break;
        simple &= next.op == EIDOS_DRAW_FILL_RECT ||
                  next.op == EIDOS_DRAW_FILL_ROUND_RECT ||
                  next.op == EIDOS_DRAW_FILL_ELLIPSE;
        if (std::memcmp(old.args, next.args, sizeof(old.args)) == 0)
          continue;
        if (next.op != EIDOS_DRAW_FILL_RECT &&
            next.op != EIDOS_DRAW_FILL_ROUND_RECT &&
            next.op != EIDOS_DRAW_FILL_ELLIPSE)
          break;
        if (simple) {
          if (!damage)
            damage = Damage{old.args[0], old.args[1], old.args[0], old.args[1]};
          damage->include(old.args);
          damage->include(next.args);
        }
        std::memcpy(old.args, next.args, sizeof(old.args));
        dirty = true;
      }
      if (i == source.len) {
        if (!simple)
          damage.reset();
        return;
      }
    }
    dirty = true;
    damage.reset();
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
    for (auto &c : commands) {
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
      if (c.op != EIDOS_DRAW_TEXT)
        continue;
      if (!format)
        format = std::make_shared<Gdiplus::StringFormat>(
            Gdiplus::StringFormat::GenericTypographic());
      if (!fonts.count(c.args[2]))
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
      c.text = {}; // The Rust batch is borrowed only during set().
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
    g.SetClip(Gdiplus::RectF(0, 0, actualWidth, actualHeight),
              Gdiplus::CombineModeIntersect);
    float scale = std::min(actualWidth / width, actualHeight / height);
    g.TranslateTransform((actualWidth - width * scale) / 2,
                         (actualHeight - height * scale) / 2);
    g.ScaleTransform(scale, scale);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
    std::vector<Gdiplus::GraphicsState> stack;
    std::optional<Gdiplus::GraphicsPath> pathStorage;
    auto path = [&]() -> Gdiplus::GraphicsPath & {
      if (!pathStorage)
        pathStorage.emplace(Gdiplus::FillModeWinding);
      return *pathStorage;
    };
    size_t textIndex = 0;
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
        path().Reset();
        path().SetFillMode(Gdiplus::FillModeWinding);
        break;
      case EIDOS_DRAW_PATH_MOVE:
        path().StartFigure();
        current = begin = Gdiplus::PointF(a[0], a[1]);
        break;
      case EIDOS_DRAW_PATH_LINE:
        path().AddLine(current, Gdiplus::PointF(a[0], a[1]));
        current = Gdiplus::PointF(a[0], a[1]);
        break;
      case EIDOS_DRAW_PATH_QUAD: {
        Gdiplus::PointF end(a[2], a[3]);
        path().AddBezier(
            current,
            Gdiplus::PointF(current.X + (a[0] - current.X) * 2 / 3,
                            current.Y + (a[1] - current.Y) * 2 / 3),
            Gdiplus::PointF(end.X + (a[0] - end.X) * 2 / 3,
                            end.Y + (a[1] - end.Y) * 2 / 3),
            end);
        current = end;
        break;
      }
      case EIDOS_DRAW_PATH_CUBIC:
        path().AddBezier(current, Gdiplus::PointF(a[0], a[1]),
                         Gdiplus::PointF(a[2], a[3]),
                         Gdiplus::PointF(a[4], a[5]));
        current = Gdiplus::PointF(a[4], a[5]);
        break;
      case EIDOS_DRAW_PATH_CLOSE:
        path().CloseFigure();
        current = begin;
        break;
      case EIDOS_DRAW_PATH_FILL:
        g.FillPath(brushes.at(c.color).get(), &path());
        path().Reset();
        path().SetFillMode(Gdiplus::FillModeWinding);
        break;
      case EIDOS_DRAW_PATH_STROKE:
        g.DrawPath(pens.at({c.color, a[0]}).get(), &path());
        path().Reset();
        path().SetFillMode(Gdiplus::FillModeWinding);
        break;
      case EIDOS_DRAW_PATH_CLIP:
        g.SetClip(&path(), Gdiplus::CombineModeIntersect);
        path().Reset();
        path().SetFillMode(Gdiplus::FillModeWinding);
        break;
      case EIDOS_DRAW_LINE:
        g.DrawLine(pens.at({c.color, a[4]}).get(), a[0], a[1], a[2], a[3]);
        break;
      case EIDOS_DRAW_TEXT: {
        const auto &text = texts[textIndex++];
        if (text.empty())
          break;
        g.DrawString(text.c_str(), (int)text.size(), fonts.at(a[2]).get(),
                     Gdiplus::PointF(a[0], a[1]), format.get(),
                     brushes.at(c.color).get());
        break;
      }
      }
    }
    g.Restore(initial);
  }
};

} // namespace eidos_canvas
struct NativeDrawing {
  std::shared_ptr<eidos_canvas::Drawing> drawing;
  void replace(winrt::Microsoft::UI::Xaml::Controls::Canvas const &canvas,
               EidosDrawing source) {
    namespace xaml = winrt::Microsoft::UI::Xaml;
    if (!drawing) {
      drawing = std::make_shared<eidos_canvas::Drawing>();
      drawing->image.IsHitTestVisible(false);
      drawing->image.Stretch(xaml::Media::Stretch::Fill);
      canvas.Children().Append(drawing->image);
      auto render = [weak = std::weak_ptr(drawing),
                     element = winrt::make_weak(canvas)](auto const &,
                                                         auto const &) {
        auto view = element.get();
        if (auto d = weak.lock(); view && d)
          d->render(view);
      };
      canvas.SizeChanged(render);
      canvas.Loaded([weak = std::weak_ptr(drawing),
                     element = winrt::make_weak(canvas)](auto const &,
                                                         auto const &) {
        auto view = element.get();
        auto d = weak.lock();
        if (!d || !view)
          return;
        if (auto root = view.XamlRoot()) {
          d->scaleChanged =
              root.Changed(winrt::auto_revoke, [weak, element](auto const &root,
                                                               auto const &) {
                auto view = element.get();
                auto d = weak.lock();
                if (view && d && d->lastScale != root.RasterizationScale())
                  d->render(view);
              });
        }
        d->render(view);
      });
      canvas.Unloaded(
          [weak = std::weak_ptr(drawing)](auto const &, auto const &) {
            if (auto d = weak.lock()) {
              d->dirty = true;
              d->damage.reset();
              d->scaleChanged.revoke();
            }
          });
    }
    drawing->set(source);
    drawing->render(canvas);
  }
};
