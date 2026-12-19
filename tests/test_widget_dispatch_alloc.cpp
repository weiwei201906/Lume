// Captured pointer dispatch must not allocate on its steady path.
//
// BuildChain pins the target and its ancestors with shared_ptr before any
// callback runs, so a callback may remove the target or an ancestor and
// bubbling still completes. Shallow chains stay in an inline buffer; the old
// unconditional vector growth allocated on every captured move/up/cancel even
// at shallow depth. This binary counts global new to keep captured drags at
// depth 8 allocation-free after warm-up.
#include "bench_alloc.h"
#include "test_support.h"

import std;
import lume;

namespace {

constexpr std::size_t kDragDepth = 8;
constexpr std::size_t kDragMoves = 16;
constexpr std::size_t kWarmupDrags = 8;
constexpr std::size_t kMeasuredDrags = 32;

// Reports moves as handled so the full dispatch loop runs for every move.
class MoveSink : public lume::Widget {
 public:
  auto OnPointerEvent(const lume::PointerEvent& event) -> bool override {
    if (event.action == lume::PointerAction::kMove) {
      ++moves;
      return true;
    }
    return false;
  }

  int moves = 0;
};

auto MakePointer(lume::PointerAction action, float x, float y) -> lume::PointerEvent {
  lume::PointerEvent event;
  event.action = action;
  event.button = lume::PointerButton::kLeft;
  event.x = x;
  event.y = y;
  return event;
}

struct DragTree {
  std::shared_ptr<lume::Widget> root;
  std::shared_ptr<MoveSink> sink;
};

// A root-to-leaf chain with kDragDepth ancestors above the captured sink.
auto MakeDragTree() -> DragTree {
  DragTree result;
  result.root = std::make_shared<lume::Column>();
  result.root->SetWidth(300.0F);
  result.root->SetHeight(300.0F);
  std::shared_ptr<lume::Widget> parent = result.root;
  for (std::size_t depth = 0; depth < kDragDepth; ++depth) {
    auto child = std::make_shared<lume::Column>();
    child->SetWidth(300.0F);
    child->SetHeight(300.0F);
    parent->AddChild(child);
    parent = std::move(child);
  }
  result.sink = std::make_shared<MoveSink>();
  result.sink->SetWidth(300.0F);
  result.sink->SetHeight(300.0F);
  parent->AddChild(result.sink);
  return result;
}

// One captured drag: press, moves, release. Each drag dispatches kDragMoves + 2
// events through BuildChain.
void Drag(lume::WidgetTree& tree) {
  (void)tree.DispatchPointer(MakePointer(lume::PointerAction::kDown, 10.0F, 10.0F));
  for (std::size_t index = 0; index < kDragMoves; ++index) {
    const float offset = 20.0F + static_cast<float>(index);
    (void)tree.DispatchPointer(MakePointer(lume::PointerAction::kMove, offset, 20.0F));
  }
  (void)tree.DispatchPointer(MakePointer(lume::PointerAction::kUp, 20.0F, 20.0F));
}

LUME_TEST(captured_drag_at_depth_eight_allocates_zero_after_warmup) {
  const DragTree drag_tree = MakeDragTree();
  lume::WidgetTree tree;
  tree.Mount(drag_tree.root);
  drag_tree.root->Layout(300.0F, 300.0F);
  LUME_CHECK_EQ(drag_tree.sink->Bounds().Width(), 300.0F);

  // Warm up the capture path and any lazy standard-library state.
  for (std::size_t drag = 0; drag < kWarmupDrags; ++drag) {
    Drag(tree);
  }
  LUME_CHECK_EQ(drag_tree.sink->moves, static_cast<int>(kDragMoves * kWarmupDrags));

  const bool counter_available = lume::bench::AllocationCounterAvailable();
  lume::bench::ResetAllocations();
  lume::bench::SetAllocationCounting(counter_available);
  for (std::size_t drag = 0; drag < kMeasuredDrags; ++drag) {
    Drag(tree);
  }
  lume::bench::SetAllocationCounting(false);
  const std::size_t allocations = lume::bench::AllocationCount();
  LUME_CHECK_EQ(drag_tree.sink->moves,
                static_cast<int>(kDragMoves * (kWarmupDrags + kMeasuredDrags)));

  std::println(
      "test_widget_dispatch_alloc name=drag_depth8_allocations value={} operations={} "
      "counter={} status={}",
      allocations, kMeasuredDrags, counter_available ? "active" : "unavailable",
      (!counter_available || allocations == 0) ? "pass" : "fail");
  // The counter is unavailable on platforms whose link order keeps the
  // standard-library allocation operators; report rather than fail there.
  LUME_CHECK(!counter_available || allocations == 0);
  tree.Unmount();
}

}  // namespace

auto main() -> int {
  return lume::test::RunAll();
}
