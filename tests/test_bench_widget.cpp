// Widget-path benchmarks: deep-tree leaf-dirty layout, idle layout, PaintTree
// paint, and the steady-state allocation contract.
//
// The tree is exactly bench::kWidgetNodes widgets: a spine of
// bench::kWidgetSpineDepth nested Columns with one leaf per level, plus a wide
// clean Column subtree holding the remaining leaves. Widths stay auto (root
// alignItems is stretch) so the geometry follows the root; heights are
// explicit so Taitank can cache clean subtrees.
//
// Resizing the deepest spine leaf invalidates every spine ancestor while the
// wide subtree and its 9919 leaves stay cache-hot in Taitank. The widget-level
// bounds refresh is incremental: it walks only the dirty spine path and skips
// the clean wide subtree as one unit. This row therefore measures Taitank's
// relayout plus the dirty-path bounds refresh; see
// tests/test_bench_widget_incremental.cpp for the clean-subtree scaling
// evidence and the remaining Taitank full-tree rounding bound.
//
// Steady-state allocations are measured on the unchanged-tree frame path: the
// idle layout fast path and PaintTree into a reused Frame. Taitank allocates
// per-container flex lines whenever a dirty subtree actually recomputes, so
// the leaf-dirty layout count is printed as an informational row rather than
// being part of the zero-allocation promise. Budgets are enforced only in
// optimized builds; allocation checks apply in both profiles.
#include "bench_alloc.h"
#include "bench_budget.h"
#include "test_support.h"

import std;
import lume;

namespace {

using Clock = std::chrono::steady_clock;

constexpr float kViewportWidth = 1'000.0F;
constexpr float kViewportHeight = 12'000.0F;
constexpr float kPaintViewportWidth = 1'200.0F;
constexpr float kLeafWidth = 100.0F;
constexpr float kLeafHeight = 1.0F;

constexpr std::size_t kLeafDirtyWarmup = 16;
constexpr std::size_t kLeafDirtyLayouts = 200;
constexpr std::size_t kIdleWarmup = 1'000;
constexpr std::size_t kIdleLayouts = 1'000'000;
constexpr std::size_t kPaintWarmup = 8;
constexpr std::size_t kPaintFrames = 100;
constexpr std::size_t kAllocationOperations = 32;

struct Tree {
  std::shared_ptr<lume::Column> root;
  std::shared_ptr<lume::Widget> dirty_leaf;
  std::size_t nodes = 0;
  std::size_t leaves = 0;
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

auto BuildTree() -> Tree {
  Tree tree;
  tree.root = std::make_shared<lume::Column>();
  tree.root->SetWidth(kViewportWidth);
  tree.root->SetHeight(kViewportHeight);
  tree.root->SetAlignItems(lume::AlignItems::kStretch);
  tree.nodes = 1;

  std::shared_ptr<lume::Column> spine = tree.root;
  for (std::size_t depth = 0; depth < lume::bench::kWidgetSpineDepth; ++depth) {
    auto leaf = MakeLeaf(depth);
    spine->AddChild(leaf);
    ++tree.nodes;
    ++tree.leaves;
    tree.dirty_leaf = leaf;
    if (depth + 1 < lume::bench::kWidgetSpineDepth) {
      auto next = std::make_shared<lume::Column>();
      // Explicit height lets Taitank cache clean spine levels; width stays auto
      // so the tree follows the root viewport.
      next->SetHeight(static_cast<float>(lume::bench::kWidgetSpineDepth - depth - 1));
      spine->AddChild(next);
      ++tree.nodes;
      spine = next;
    }
  }

  auto wide = std::make_shared<lume::Column>();
  wide->SetAlignItems(lume::AlignItems::kStretch);
  tree.root->AddChild(wide);
  ++tree.nodes;
  const std::size_t clean_leaves = lume::bench::kWidgetNodes - tree.nodes;
  wide->SetHeight(static_cast<float>(clean_leaves) * kLeafHeight);
  for (std::size_t i = 0; i < clean_leaves; ++i) {
    wide->AddChild(MakeLeaf(i));
    ++tree.nodes;
    ++tree.leaves;
  }
  return tree;
}

// Taitank ignores SetWidth when the value is unchanged and the widget style
// setter caches the last value, so the dirty loop alternates between two sizes
// to force a real relayout on every iteration.
auto SetLeafWidth(const Tree& tree, std::size_t iteration) -> void {
  tree.dirty_leaf->SetWidth((iteration % 2 == 0) ? kLeafWidth : kLeafWidth + 1.0F);
}

// Paints one frame into the caller-owned frame. BeginPass clears the command
// buffer and applies the high-water arena, so a warmed-up frame does not
// allocate.
auto PaintFrame(const Tree& tree, lume::Frame& frame) -> void {
  frame.BeginPass(lume::Frame::kCommandBudgetDefault);
  lume::PaintContext context(frame);
  tree.root->PaintTree(context);
}

}  // namespace

auto main() -> int {
  const Tree tree = BuildTree();
  LUME_CHECK_EQ(tree.nodes, lume::bench::kWidgetNodes);
  LUME_CHECK_EQ(tree.leaves, lume::bench::kWidgetNodes - lume::bench::kWidgetSpineDepth - 1);
  LUME_CHECK(tree.dirty_leaf != nullptr);

  // The first layout builds Taitank's caches for the whole tree.
  tree.root->Layout(kViewportWidth, kViewportHeight);
  LUME_CHECK(tree.dirty_leaf->Bounds().Width() > 0.0F);

  // ---- Deep-tree leaf-dirty layout ---------------------------------------
  for (std::size_t i = 0; i < kLeafDirtyWarmup; ++i) {
    SetLeafWidth(tree, i);
    tree.root->Layout(kViewportWidth, kViewportHeight);
  }
  const auto leaf_start = Clock::now();
  for (std::size_t i = kLeafDirtyWarmup; i < kLeafDirtyWarmup + kLeafDirtyLayouts; ++i) {
    SetLeafWidth(tree, i);
    tree.root->Layout(kViewportWidth, kViewportHeight);
  }
  const double leaf_dirty_ns =
      ElapsedNanoseconds(leaf_start) / static_cast<double>(kLeafDirtyLayouts);

  // ---- Idle layout -------------------------------------------------------
  // The leaf-dirty loop left the tree clean; an unchanged Layout call must
  // take the fast path without touching Taitank or refreshing bounds.
  for (std::size_t i = 0; i < kIdleWarmup; ++i) {
    tree.root->Layout(kViewportWidth, kViewportHeight);
  }
  const auto idle_start = Clock::now();
  for (std::size_t i = 0; i < kIdleLayouts; ++i) {
    tree.root->Layout(kViewportWidth, kViewportHeight);
  }
  const double idle_ns = ElapsedNanoseconds(idle_start) / static_cast<double>(kIdleLayouts);

  // ---- PaintTree paint ---------------------------------------------------
  lume::Frame frame;
  frame.viewport = lume::Size{kPaintViewportWidth, kViewportHeight};
  for (std::size_t i = 0; i < kPaintWarmup; ++i) {
    PaintFrame(tree, frame);
  }
  // Only the opaque leaves emit commands; container backgrounds are
  // transparent. This validates the paint pass covers the whole tree.
  LUME_CHECK_EQ(frame.commands.size(), tree.leaves);
  const auto paint_start = Clock::now();
  for (std::size_t i = 0; i < kPaintFrames; ++i) {
    PaintFrame(tree, frame);
  }
  const double paint_ns = ElapsedNanoseconds(paint_start) / static_cast<double>(kPaintFrames);
  LUME_CHECK_EQ(frame.commands.size(), tree.leaves);

  // ---- Steady-state allocations -----------------------------------------
  // The tree is clean here: the last paint did not dirty it and the leaf-dirty
  // loop ended with Layout. These paths must not allocate after warm-up.
  const bool counter_available = lume::bench::AllocationCounterAvailable();

  lume::bench::ResetAllocations();
  lume::bench::SetAllocationCounting(counter_available);
  for (std::size_t i = 0; i < kAllocationOperations; ++i) {
    tree.root->Layout(kViewportWidth, kViewportHeight);
  }
  lume::bench::SetAllocationCounting(false);
  const std::size_t idle_allocations = lume::bench::AllocationCount();

  lume::bench::ResetAllocations();
  lume::bench::SetAllocationCounting(counter_available);
  for (std::size_t i = 0; i < kAllocationOperations; ++i) {
    PaintFrame(tree, frame);
  }
  lume::bench::SetAllocationCounting(false);
  const std::size_t paint_allocations = lume::bench::AllocationCount();

  lume::bench::ResetAllocations();
  lume::bench::SetAllocationCounting(counter_available);
  for (std::size_t i = 0; i < kAllocationOperations; ++i) {
    tree.root->Layout(kViewportWidth, kViewportHeight);
    PaintFrame(tree, frame);
  }
  lume::bench::SetAllocationCounting(false);
  const std::size_t steady_state_allocations = lume::bench::AllocationCount();

  // A dirty relayout makes Taitank rebuild flex lines on the spine path. This
  // is tracked for visibility, not enforced: only the unchanged-tree frame
  // path is part of the zero-allocation promise.
  lume::bench::ResetAllocations();
  lume::bench::SetAllocationCounting(counter_available);
  for (std::size_t i = 0; i < kAllocationOperations; ++i) {
    SetLeafWidth(tree, i);
    tree.root->Layout(kViewportWidth, kViewportHeight);
  }
  lume::bench::SetAllocationCounting(false);
  const std::size_t leaf_dirty_allocations = lume::bench::AllocationCount();

  bool passed = true;
  passed = lume::bench::PrintBudget("test_bench_widget", "widget_leaf_dirty_layout", "ns",
                                    leaf_dirty_ns, lume::bench::kWidgetLeafDirtyLayoutBudgetNs) &&
           passed;
  passed = lume::bench::PrintBudget("test_bench_widget", "widget_idle_layout", "ns", idle_ns,
                                    lume::bench::kWidgetIdleLayoutBudgetNs) &&
           passed;
  passed = lume::bench::PrintBudget("test_bench_widget", "widget_paint_tree", "ns", paint_ns,
                                    lume::bench::kWidgetPaintTreeBudgetNs) &&
           passed;
  passed = lume::bench::PrintAllocations("test_bench_widget", "widget_idle_layout_allocations",
                                         idle_allocations, counter_available) &&
           passed;
  passed = lume::bench::PrintAllocations("test_bench_widget", "widget_paint_tree_allocations",
                                         paint_allocations, counter_available) &&
           passed;
  passed =
      lume::bench::PrintAllocations("test_bench_widget", "widget_steady_state_frame_allocations",
                                    steady_state_allocations, counter_available) &&
      passed;
  lume::bench::PrintAllocationInfo("test_bench_widget", "widget_leaf_dirty_layout_allocations",
                                   leaf_dirty_allocations, kAllocationOperations,
                                   counter_available);
  return passed ? lume::test::ExitCode() : 1;
}
