// SPDX-License-Identifier: MIT
#pragma once
#include <aiz/tui/tui_core.h>
#include <algorithm>

namespace aiz::benchgrid {
// Navigation and rendering share the same visible rows. A PCIe row paints
// two lines but has a single cursor and a single benchmark per backend.
struct Row {
  int device;
  std::vector<int> cells;  // Test indices in column order. Empty for a device header.

  bool contains(BenchCursor cursor) const {
    if (device != cursor.device) return false;
    if (cells.empty()) return cursor.test < 0;
    return std::find(cells.begin(), cells.end(), cursor.test) != cells.end();
  }
};

// Reference one visible test per backend so versions stay local to this GPU.
using Columns = std::vector<const BenchSpec*>;

struct Table {
  std::vector<Row> rows;
  std::vector<Columns> columns;
  int available = 0;
  int hidden = 0;
  bool emulated = false;

  explicit Table(const BenchmarkView& view);

  int find(BenchCursor cursor) const {
    for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
      if (rows[i].contains(cursor)) return i;
    }
    return -1;
  }
};

struct Measurement {
  std::wstring name;
  std::wstring unit;
  double divisor = 1;
};

Measurement measurement(BenchMetric metric, bool tx, bool narrow);
std::wstring valueText(const BenchEntry& test, double divisor, bool tx);

}  // namespace aiz::benchgrid
