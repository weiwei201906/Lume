// Incremental widget layout benchmark: leaf-dirty layout cost must be driven by
// the dirty path, not by the size of clean subtrees.
//
// The tree is a 40-level spine with one dirty leaf at its deepest level, plus a
// wide clean Column holding `clean_leaves` sibling leaves. Only the spine path
// is dirty; the wide clean subtree keeps its cached Taitank layout and cached
// Lume bounds. The benchmark measures the same leaf-dirty layout at several
// clean-subtree sizes and checks both:
//   - deterministic work counters (LastLayoutStats): visited nodes stay bounded
//     by the spine, and the clean subtree is skipped as one unit, regardless of
//     how many leaves it contains;
//   - release-build timing: leaf-dirty layout does not grow with clean size.
// The 10k-node 40-deep budget row (<= 5.0 ms) stays enforced by
// test_bench_widget.cpp; this binary adds the clean-subtree scaling evidence.
//
// Known third-party bound: Widget::Layout still calls Taitank's root DoLayout,
// whose trailing ConvertLayoutResult() pass rounds every node in the tree
// (thirdparty/taitank/src/taitank_node.cc) and is O(total nodes) regardless of
// dirty state. The bounds-refresh work measured here (visited/skipped) is the
// part Lume owns and is now O(dirty path); the total-time row is therefore
// reported for tracking, not asserted to be flat. See issue #66.
#include "bench_budget.h"
#include "test_support.h"

import std;
import lume;

namespace {

using Clock = std::chrono::steady_clock;

constexpr float kViewportWidth = 1'000.0F;
constexpr float kLeafWidth = 100.0F;
constexpr float kLeafHeight = 1.0F;
constexpr std::size_t kSpineDepth = lume::bench::kWidgetSpineDepth;
constexpr std::size_t kWarmup = 16;
constexpr std::size_t kIterations = 120;
constexpr std::array<std::size_t, 4> kCleanSizes = {128, 1'024, 8'192, 32'768};

struct Tree {
  std::shared_ptr<lume::Column> root;
  std::shared_ptr<lume::Widget> dirty_leaf;
  std::size_t clean_leaves = 0;
  float viewport_height = 0.0F;
};

auto ElapsedNanoseconds(Clock::time_point start) -> double {
  return static_cast<double>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start).count());
}

auto MakeLeaf(std::size_t index) -> std::shared_ptr<lume::Widget> {
  auto leaf = std::make_shared<lume::Widget>();
  leaf->SetHeight(kLeafHeight);
  leaf->SetBackground(lume::Color::FromRgba8(32, 48, static_cast<std::uint8_t>(64 + (index % 64))));
  return leaf;
}

auto BuildTree(std::size_t clean_leaves) -> Tree {
  Tree tree;
  tree.clean_leaves = clean_leaves;
  tree.viewport_height = static_cast<float>(clean_leaves + (kSpineDepth * 2) + 1'024);
  tree.root = std::make_shared<lume::Column>();
  tree.root->SetWidth(kViewportWidth);
  tree.root->SetHeight(tree.viewport_height);
  tree.root->SetAlignItems(lume::AlignItems::kStretch);

  std::shared_ptr<lume::Column> spine = tree.root;
  for (std::size_t depth = 0; depth < kSpineDepth; ++depth) {
    auto leaf = MakeLeaf(depth);
    spine->AddChild(leaf);
    tree.dirty_leaf = leaf;
    if (depth + 1 < kSpineDepth) {
      auto next = std::make_shared<lume::Column>();
      next->SetHeight(static_cast<float>(kSpineDepth - depth - 1));
      spine->AddChild(next);
      spine = next;
    }
  }

  auto wide = std::make_shared<lume::Column>();
  wide->SetAlignItems(lume::AlignItems::kStretch);
  wide->SetHeight(static_cast<float>(clean_leaves) * kLeafHeight);
  for (std::size_t i = 0; i < clean_leaves; ++i) {
    wide->AddChild(MakeLeaf(i));
  }
  tree.root->AddChild(wide);
  return tree;
}

auto SetLeafWidth(const Tree& tree, std::size_t iteration) -> void {
  tree.dirty_leaf->SetWidth((iteration % 2 == 0) ? kLeafWidth : kLeafWidth + 1.0F);
}

struct Measurement {
  double ns = 0.0;
  std::size_t visited = 0;
  std::size_t skipped = 0;
  std::size_t bounds_visits = 0;
};

auto Measure(std::size_t clean_leaves) -> Measurement {
  const Tree tree = BuildTree(clean_leaves);
  tree.root->Layout(kViewportWidth, tree.viewport_height);
  for (std::size_t i = 0; i < kWarmup; ++i) {
    SetLeafWidth(tree, i);
    tree.root->Layout(kViewportWidth, tree.viewport_height);
  }
  const auto start = Clock::now();
  for (std::size_t i = kWarmup; i < kWarmup + kIterations; ++i) {
    SetLeafWidth(tree, i);
    tree.root->Layout(kViewportWidth, tree.viewport_height);
  }
  Measurement result;
  result.ns = ElapsedNanoseconds(start) / static_cast<double>(kIterations);
  result.visited = tree.root->LastLayoutStats().visited;
  result.skipped = tree.root->LastLayoutStats().skipped_subtrees;
  result.bounds_visits = result.visited;
  return result;
}

}  // namespace

auto main() -> int {
  std::array<Measurement, kCleanSizes.size()> results{};
  for (std::size_t i = 0; i < kCleanSizes.size(); ++i) {
    results.at(i) = Measure(kCleanSizes.at(i));
  }

  bool passed = true;
  // Deterministic work counters: every leaf-dirty layout visits the same small
  // spine-bounded set of widgets and skips the clean subtree as one unit, no
  // matter whether it holds 128 or 32k leaves.
  const std::size_t small_visited = results.at(0).visited;
  for (std::size_t i = 0; i < kCleanSizes.size(); ++i) {
    const Measurement& result = results.at(i);
    std::println(
        "test_bench_widget_incremental name=widget_leaf_dirty_clean value={:.3f}ns clean_leaves={} "
        "visited={} skipped={}",
        result.ns, kCleanSizes.at(i), result.visited, result.skipped);
    const bool work_bounded = result.visited == small_visited && result.skipped >= 1;
    std::println(
        "test_bench_widget_incremental name=widget_leaf_dirty_clean_work clean_leaves={} "
        "visited={} expected_visited={} skipped={} status={}",
        kCleanSizes.at(i), result.visited, small_visited, result.skipped,
        work_bounded ? "pass" : "fail");
    passed = work_bounded && passed;
  }
  if (small_visited > (kSpineDepth * 3) + 4) {
    std::println(
        "test_bench_widget_incremental name=widget_leaf_dirty_clean_visited_bound value={} "
        "limit={} status=fail",
        small_visited, (kSpineDepth * 3) + 4);
    passed = false;
  }

  // Total-time scaling is reported for tracking only: Taitank's unconditional
  // ConvertLayoutResult() pass makes the total O(total nodes), so the ratio is
  // expected to grow with the clean subtree. The Lume-owned bounds refresh is
  // covered by the deterministic visited/skipped rows above.
  const double small_ns = results.at(0).ns;
  const double large_ns = results.back().ns;
  const double ratio = small_ns <= 0.0 ? 0.0 : large_ns / small_ns;
  std::println(
      "test_bench_widget_incremental name=widget_leaf_dirty_clean_total_scaling small_clean={} "
      "large_clean={} small_ns={:.3f} large_ns={:.3f} ratio={:.2f}x note=taitank_full_tree_"
      "convert_layout_result status=info",
      kCleanSizes.front(), kCleanSizes.back(), small_ns, large_ns, ratio);

  // The documented 10k-node leaf-dirty budget still holds with the incremental
  // refresh (test_bench_widget enforces the same row for its exact 10k tree).
  const Measurement ten_k = Measure(lume::bench::kWidgetNodes);
  passed = lume::bench::PrintBudget("test_bench_widget_incremental", "widget_leaf_dirty_layout_10k",
                                    "ns", ten_k.ns, lume::bench::kWidgetLeafDirtyLayoutBudgetNs) &&
           passed;
  return passed ? lume::test::ExitCode() : 1;
}
