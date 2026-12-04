#pragma once
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>
// Independent baseline height index and visible-range implementation.
namespace baseline {
inline std::string caption(size_t index, bool expanded) {
  std::string text = "Row " + std::to_string(index) + ": ";
  for (size_t i = 0; i < index % 4 + 1 + (expanded ? 8 : 0); i++)
    text += "Variable height native row. ";
  return text;
}
inline uint64_t now() {
  return (uint64_t)std::chrono::duration_cast<std::chrono::nanoseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}
struct Heights {
  size_t count;
  std::unordered_map<size_t, double> tree, measured;
  explicit Heights(size_t n) : count(n) {}
  double prefix(size_t n) const {
    double result = n * 48.;
    for (; n; n -= n & -n) {
      auto it = tree.find(n);
      if (it != tree.end())
        result += it->second;
    }
    return result;
  }
  size_t index(double offset) const {
    size_t result = 0, step = 1;
    double sum = 0;
    while (step <= count / 2)
      step *= 2;
    for (; step; step /= 2) {
      size_t next = result + step;
      if (next > count)
        continue;
      auto it = tree.find(next);
      double block = step * 48. + (it == tree.end() ? 0 : it->second);
      if (sum + block <= offset) {
        result = next;
        sum += block;
      }
    }
    return std::min(result, count - 1);
  }
  double height(size_t i) const {
    auto it = measured.find(i);
    return it == measured.end() ? 48. : it->second;
  }
  bool set(size_t i, double value) {
    double delta = value - height(i);
    measured[i] = value;
    if (std::abs(delta) < .01)
      return false;
    for (size_t j = i + 1; j <= count; j += j & -j)
      tree[j] += delta;
    return true;
  }
  void reset() {
    tree.clear();
    measured.clear();
  }
};
template <class Platform> struct List {
  Platform &platform;
  Heights heights;
  double offset = 0;
  int width = 360;
  size_t expanded = SIZE_MAX;
  bool expandedValue = false;
  size_t maxMounted = 0;
  std::map<size_t, typename Platform::Row> rows;
  std::set<size_t> dirty;
  List(Platform &p, size_t count) : platform(p), heights(count) {}
  ~List() {
    for (auto &entry : rows)
      platform.remove(entry.second);
  }
  void layout() {
    offset = std::max(
        0.,
        std::min(offset, std::max(0., heights.prefix(heights.count) - 480)));
    size_t anchor = heights.index(offset);
    double inside = offset - heights.prefix(anchor);
    for (unsigned pass = 0; pass < 16; pass++) {
      size_t first = heights.index(offset);
      first = first > 2 ? first - 2 : 0;
      size_t last = std::min(heights.count, heights.index(offset + 480) + 3);
      for (auto it = rows.begin(); it != rows.end();)
        if (it->first < first || it->first >= last) {
          platform.remove(it->second);
          it = rows.erase(it);
        } else
          ++it;
      bool changed = false;
      for (size_t i = first; i < last; i++) {
        auto it = rows.find(i);
        if (it == rows.end())
          it = rows.emplace(i, platform.create(
                                   caption(i, i == expanded && expandedValue)))
                   .first;
        if (!heights.measured.count(i) || dirty.erase(i))
          changed |= heights.set(i, platform.measure(it->second, width));
      }
      offset = heights.prefix(anchor) + inside;
      if (!changed)
        break;
    }
    platform.begin_layout(width, 480, heights.prefix(heights.count), offset);
    for (auto &entry : rows)
      platform.place(entry.second, heights.prefix(entry.first) - offset, width,
                     heights.height(entry.first));
    platform.layout(width, 480);
  }
  void step(unsigned operation, unsigned sample) {
    if (operation == 0)
      offset += 80;
    if (operation == 1)
      offset =
          heights.prefix((size_t)(heights.count * (sample % 2 ? .25 : .75)));
    if (operation == 2) {
      size_t i = heights.index(offset);
      if (expanded != i) {
        expanded = i;
        expandedValue = false;
      }
      expandedValue = !expandedValue;
      auto it = rows.find(i);
      if (it != rows.end())
        platform.text(it->second, caption(i, expandedValue));
      dirty.insert(i);
    }
    if (operation == 3) {
      size_t anchor = heights.index(offset);
      double inside = offset - heights.prefix(anchor);
      width = sample % 2 ? 360 : 240;
      heights.reset();
      offset = heights.prefix(anchor) + inside;
    }
    layout();
  }
};
inline void values(const uint64_t *samples) {
  printf("[");
  for (unsigned i = 0; i < 200; i++)
    printf("%s%llu", i ? "," : "", (unsigned long long)samples[i]);
  printf("]");
}
template <class Platform> void run(Platform &platform, const char *name) {
  printf("{");
  platform.environment();
  printf("\"implementation\":\"%s\",\"unit\":\"ns\",\"warmup\":20,\"samples\":"
         "200,\"presentation_measured\":false,\"list\":[",
         name);
  bool comma = false;
  const char *names[] = {"forward", "jump", "expand", "resize"};
  for (size_t count : {1000, 100000, 1000000})
    for (unsigned op = 0; op < 4; op++) {
      List<Platform> list(platform, count);
      list.layout();
      uint64_t samples[200];
      for (unsigned i = 0; i < 220; i++) {
        auto start = now();
        list.step(op, i);
        auto elapsed = now() - start;
        list.maxMounted = std::max(list.maxMounted, list.rows.size());
        if (i >= 20)
          samples[i - 20] = elapsed;
      }
      printf("%s{\"records\":%zu,\"operation\":\"%s\",\"viewport\":[%.9g,480],"
             "\"max_mounted_rows\":%zu,\"max_native_views\":%zu,\"raw\":",
             comma ? "," : "", count, names[op],
             platform.viewport_width(list.width), list.maxMounted,
             list.maxMounted * 3 + 2);
      values(samples);
      printf("}");
      comma = true;
    }
  printf("],\"drawing\":[");
  comma = false;
  for (size_t count : {100, 1000, 10000}) {
    uint64_t samples[200];
    for (unsigned i = 0; i < 220; i++) {
      auto start = now();
      platform.paint(count, i);
      auto elapsed = now() - start;
      if (i >= 20)
        samples[i - 20] = elapsed;
    }
    printf("%s{\"groups\":%zu,\"bitmap\":[800,600],\"raw\":", comma ? "," : "",
           count);
    values(samples);
    printf("}");
    comma = true;
  }
  puts("]}");
}
} // namespace baseline
