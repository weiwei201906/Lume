#include "bench_budget.h"

import std;
import lume;

namespace {

// A layout pass runs Taitank from the root; 100 passes keep the measurement
// stable without making the benchmark itself slow.
constexpr std::size_t kLayouts = 100;
constexpr float kViewportWidth = 1'000.0F;
constexpr float kViewportHeight = 8'000.0F;

}  // namespace

auto main() -> int {
  auto root = std::make_shared<lume::Column>();
  root->SetWidth(kViewportWidth);
  root->SetHeight(kViewportHeight);
  root->SetAlignItems(lume::AlignItems::kStretch);
  for (std::size_t i = 0; i < lume::bench::kLayoutNodes; ++i) {
    auto child = std::make_shared<lume::Widget>();
    child->SetWidth(100.0F);
    child->SetHeight(4.0F);
    root->AddChild(child);
  }

  // Warm up Taitank: the first passes build its internal layout state.
  for (int i = 0; i < 8; ++i) {
    const float width = i % 2 == 0 ? kViewportWidth : kViewportWidth + 1.0F;
    root->SetWidth(width);
    root->Layout(width, kViewportHeight);
  }

  const auto start = std::chrono::steady_clock::now();
  for (std::size_t i = 0; i < kLayouts; ++i) {
    // Widget::Layout skips a clean tree, so alternate a real width change to
    // force a full Taitank pass on every iteration. Re-setting the same width
    // is now an idempotent no-op and would measure only the idle fast path.
    const float width = i % 2 == 0 ? kViewportWidth : kViewportWidth + 1.0F;
    root->SetWidth(width);
    root->Layout(width, kViewportHeight);
  }
  const auto elapsed = std::chrono::steady_clock::now() - start;
  const auto nanoseconds = std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count();
  const double ns_per_layout = static_cast<double>(nanoseconds) / static_cast<double>(kLayouts);

  bool passed = root->Children().size() == lume::bench::kLayoutNodes;
  passed = lume::bench::PrintBudget("test_bench_layout", "taitank_layout_5k", "ns", ns_per_layout,
                                    lume::bench::kLayoutBudgetNs) &&
           passed;
  return passed ? 0 : 1;
}
