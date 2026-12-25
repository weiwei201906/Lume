#include "test_support.h"

import std;
import lume;

namespace {

struct Counters {
  int init = 0;
  int build = 0;
  int dispose = 0;
};

Counters* g_counters = nullptr;

class Counter;

class CounterState : public lume::State<Counter> {
 public:
  void Increment(int delta) {
    value += delta;
    SetState();
  }

  void SetValue(int next) {
    value = next;
    SetState();
  }

  int value = 0;

 protected:
  void InitState() override {
    ++g_counters->init;
  }

  auto Build() -> std::shared_ptr<lume::Widget> override {
    ++g_counters->build;
    return lume::Text::Build(lume::Widget::Options().WithText(std::to_string(value)));
  }

  void Dispose() override {
    ++g_counters->dispose;
  }
};

class Counter : public lume::StatefulWidget {
 public:
  // RTTI-free reconciliation identity; see Widget::TypeId().
  [[nodiscard]] auto TypeId() const noexcept -> const void* override {
    return TypeTag<Counter>();
  }

  void Increment(int delta = 1) {
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-static-cast-downcast)
    if (auto* state = static_cast<CounterState*>(StateObject()); state != nullptr) {
      state->Increment(delta);
    }
  }

  void SetValue(int value) {
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-static-cast-downcast)
    if (auto* state = static_cast<CounterState*>(StateObject()); state != nullptr) {
      state->SetValue(value);
    }
  }

  auto Value() -> int {
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-static-cast-downcast)
    if (auto* state = static_cast<CounterState*>(StateObject()); state != nullptr) {
      return state->value;
    }
    return -1;
  }

 private:
  auto CreateState() -> std::unique_ptr<lume::StateBase> override {
    return std::make_unique<CounterState>();
  }
};

class SelfReturningState : public lume::State<Counter> {
 protected:
  auto Build() -> std::shared_ptr<lume::Widget> override {
    return Widget().shared_from_this();
  }
};

class SelfReturningCounter : public lume::StatefulWidget {
 private:
  auto CreateState() -> std::unique_ptr<lume::StateBase> override {
    return std::make_unique<SelfReturningState>();
  }
};

class DeferredState : public lume::State<Counter> {
 protected:
  void InitState() override {
    ++g_counters->init;
  }

  auto Build() -> std::shared_ptr<lume::Widget> override {
    ++g_counters->build;
    if (!requested_) {
      requested_ = true;
      SetState();
    }
    return lume::Text::Build(lume::Widget::Options().WithText("deferred"));
  }

  void Dispose() override {
    ++g_counters->dispose;
  }

 private:
  bool requested_ = false;
};

class DeferredCounter : public lume::StatefulWidget {
 private:
  auto CreateState() -> std::unique_ptr<lume::StateBase> override {
    return std::make_unique<DeferredState>();
  }
};

using Clock = std::chrono::steady_clock;

auto ElapsedNanoseconds(Clock::time_point start) -> std::uint64_t {
  return static_cast<std::uint64_t>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start).count());
}

struct BulkResult {
  std::uint64_t schedule_ns = 0;
  std::size_t pending_after_schedule = 0;
  std::size_t built = 0;
  std::size_t rebuilt = 0;
  std::size_t largest_pass = 0;
  std::size_t passes = 0;
};

auto MakeCounterTree(lume::WidgetTree& tree, std::size_t count)
    -> std::vector<std::shared_ptr<Counter>> {
  auto root = std::make_shared<lume::Column>();
  root->SetWidth(400.0F);
  root->SetHeight(400.0F);
  std::vector<std::shared_ptr<Counter>> widgets;
  widgets.reserve(count);
  for (std::size_t index = 0; index < count; ++index) {
    auto widget = std::make_shared<Counter>();
    root->AddChild(widget);
    widgets.push_back(std::move(widget));
  }
  tree.Mount(root);
  return widgets;
}

// Mounts count independent Counter widgets, calls SetState on every one, and
// drains the build queue. Only the scheduling loop is timed; rebuild counts
// are relative to the mount build that already happened.
auto ScheduleAndBuildBulkCounters(std::size_t count) -> BulkResult {
  BulkResult result;
  Counters counters;
  g_counters = &counters;
  auto tree = lume::WidgetTree();
  auto widgets = MakeCounterTree(tree, count);
  const int builds_at_mount = counters.build;

  const auto start = Clock::now();
  for (const auto& widget : widgets) {
    widget->Increment(1);
  }
  result.schedule_ns = ElapsedNanoseconds(start);
  result.pending_after_schedule = tree.PendingBuilds();

  // The pass snapshot is capped at 1024, so a bulk schedule needs several
  // Build calls to drain. The guard bounds a pathological no-progress loop.
  for (std::size_t pass = 0; pass <= count && tree.PendingBuilds() > 0; ++pass) {
    const std::size_t built = tree.Build();
    ++result.passes;
    result.built += built;
    result.largest_pass = std::max(result.largest_pass, built);
  }
  result.rebuilt = static_cast<std::size_t>(counters.build - builds_at_mount);
  tree.Unmount();
  g_counters = nullptr;
  return result;
}

LUME_TEST(mount_builds_once_and_unmount_disposes) {
  Counters counters;
  g_counters = &counters;
  auto tree = lume::WidgetTree();
  auto root = std::make_shared<Counter>();

  LUME_CHECK(root->BuiltChild() == nullptr);
  tree.Mount(root);
  LUME_CHECK_EQ(counters.init, 1);
  LUME_CHECK_EQ(counters.build, 1);
  LUME_CHECK(root->BuiltChild() != nullptr);
  LUME_CHECK_EQ(tree.Build(), std::size_t{0});
  LUME_CHECK_EQ(counters.build, 1);

  tree.Unmount();
  LUME_CHECK_EQ(counters.dispose, 1);
  LUME_CHECK(root->BuiltChild() == nullptr);

  // Reattaching creates a fresh State, as documented for this thin layer.
  tree.Mount(root);
  LUME_CHECK_EQ(counters.init, 2);
  LUME_CHECK_EQ(counters.build, 2);
  LUME_CHECK_EQ(root->Value(), 0);
  tree.Unmount();
  LUME_CHECK_EQ(counters.dispose, 2);
  g_counters = nullptr;
}

LUME_TEST(set_state_coalesces_and_rebuilds) {
  Counters counters;
  g_counters = &counters;
  auto tree = lume::WidgetTree();
  auto root = std::make_shared<Counter>();
  tree.Mount(root);
  const auto first_child = root->BuiltChild();
  LUME_CHECK(first_child != nullptr);

  root->Increment(1);
  root->Increment(2);
  root->Increment(3);
  LUME_CHECK_EQ(tree.PendingBuilds(), std::size_t{1});
  LUME_CHECK_EQ(tree.Build(), std::size_t{1});
  LUME_CHECK_EQ(counters.build, 2);
  LUME_CHECK_EQ(root->Value(), 6);
  // Retained reconciliation: the built Text keeps its identity and is updated
  // in place instead of being unmounted and replaced.
  LUME_CHECK(root->BuiltChild() == first_child);
  LUME_CHECK_EQ(tree.PendingBuilds(), std::size_t{0});
  auto text = lume::test::Cast<lume::Text>(root->BuiltChild());
  LUME_CHECK(text != nullptr);
  if (text != nullptr) {
    LUME_CHECK_EQ(text->Value(), std::string{"6"});
  }
  tree.Unmount();
  g_counters = nullptr;
}

LUME_TEST(set_state_before_mount_and_after_unmount_is_ignored) {
  Counters counters;
  g_counters = &counters;
  auto tree = lume::WidgetTree();
  auto root = std::make_shared<Counter>();
  root->Increment(5);  // no State yet
  LUME_CHECK_EQ(root->Value(), -1);

  tree.Mount(root);
  LUME_CHECK_EQ(root->Value(), 0);
  tree.Unmount();
  root->Increment(5);  // no State now
  LUME_CHECK_EQ(root->Value(), -1);
  LUME_CHECK_EQ(counters.init, 1);
  LUME_CHECK_EQ(counters.dispose, 1);
  g_counters = nullptr;
}

LUME_TEST(set_state_during_build_is_deferred) {
  Counters counters;
  g_counters = &counters;
  auto tree = lume::WidgetTree();
  auto root = std::make_shared<DeferredCounter>();
  tree.Mount(root);
  LUME_CHECK_EQ(counters.build, 1);
  LUME_CHECK_EQ(tree.PendingBuilds(), std::size_t{1});

  LUME_CHECK_EQ(tree.Build(), std::size_t{1});
  LUME_CHECK_EQ(counters.build, 2);
  LUME_CHECK_EQ(tree.PendingBuilds(), std::size_t{0});
  tree.Unmount();
  g_counters = nullptr;
}

LUME_TEST(build_marks_paint_dirty_and_forces_a_frame) {
  Counters counters;
  g_counters = &counters;
  auto tree = lume::WidgetTree();
  auto root = std::make_shared<Counter>();
  tree.Mount(root);

  lume::FrameGovernor governor;
  const auto before = lume::GlobalSceneGeneration().Value();
  governor.RecordPainted(before);
  LUME_CHECK(tree.Build() == 0);
  LUME_CHECK(!governor.ShouldPaint(lume::GlobalSceneGeneration().Value(), false, 0));

  root->Increment(1);
  const auto after_set_state = lume::GlobalSceneGeneration().Value();
  LUME_CHECK(after_set_state > before);
  LUME_CHECK(tree.Build() == 1);
  LUME_CHECK(governor.ShouldPaint(lume::GlobalSceneGeneration().Value(), false, 0));
  tree.Unmount();
  g_counters = nullptr;
}

LUME_TEST(invalid_build_outputs_are_rejected) {
  auto tree = lume::WidgetTree();
  auto root = std::make_shared<SelfReturningCounter>();
  // Returning the owning StatefulWidget from its own State::Build() is an
  // invalid child. Debug builds surface the programming error as a throw;
  // release builds fail closed by latching it and dropping the child.
  bool threw = false;
  try {
    tree.Mount(root);
  } catch (const std::invalid_argument& error) {
    threw = true;
    LUME_CHECK(std::string_view{error.what()}.contains("self=1"));
  }
  LUME_CHECK_EQ(threw, lume::WidgetTree::BuildErrorsPropagate());
  LUME_CHECK(root->BuiltChild() == nullptr);
  if (!threw) {
    // Release: the invalid self-child is counted and dropped, and the build
    // pass completes normally (an invalid-child diagnostic is not a latched
    // build error; duplicate keys are the throwing boundary).
    LUME_CHECK(!tree.BuildFailed());
    LUME_CHECK(tree.BuildError().empty());
    LUME_CHECK_EQ(tree.BuildErrors(), std::size_t{0});
    LUME_CHECK_EQ(tree.Build(), std::size_t{0});
    LUME_CHECK_EQ(tree.BuildErrors(), std::size_t{0});
  }
  tree.Unmount();
  LUME_CHECK(!tree.BuildFailed());
}

LUME_TEST(parent_retains_cached_child_state) {
  Counters counters;
  g_counters = &counters;

  class Panel;

  class PanelState : public lume::State<Panel> {
   public:
    void Rebuild() {
      SetState();
    }

    std::shared_ptr<Counter> BuildChild() {
      return child_;
    }

   protected:
    auto Build() -> std::shared_ptr<lume::Widget> override {
      if (child_ == nullptr) {
        child_ = std::make_shared<Counter>();
      }
      return child_;
    }

   private:
    std::shared_ptr<Counter> child_;
  };

  class Panel : public lume::StatefulWidget {
   public:
    void Rebuild() {
      // NOLINTNEXTLINE(cppcoreguidelines-pro-type-static-cast-downcast)
      if (auto* state = static_cast<PanelState*>(StateObject()); state != nullptr) {
        state->Rebuild();
      }
    }

    auto Child() -> std::shared_ptr<Counter> {
      // NOLINTNEXTLINE(cppcoreguidelines-pro-type-static-cast-downcast)
      if (auto* state = static_cast<PanelState*>(StateObject()); state != nullptr) {
        return state->BuildChild();
      }
      return nullptr;
    }

   private:
    auto CreateState() -> std::unique_ptr<lume::StateBase> override {
      return std::make_unique<PanelState>();
    }
  };

  auto tree = lume::WidgetTree();
  auto root = std::make_shared<Panel>();
  tree.Mount(root);
  const auto child = root->Child();
  LUME_CHECK(child != nullptr);
  LUME_CHECK_EQ(counters.init, 1);
  const int builds_before = counters.build;
  root->Rebuild();
  LUME_CHECK_EQ(tree.Build(), std::size_t{1});
  LUME_CHECK_EQ(counters.init, 1);
  LUME_CHECK_EQ(counters.build, builds_before);
  LUME_CHECK(root->Child() == child);
  tree.Unmount();
  g_counters = nullptr;
}

LUME_TEST(bulk_set_state_schedules_linearly_and_rebuilds_once_per_widget) {
  constexpr std::array<std::size_t, 3> kCounts = {1024, 2048, 4096};
  constexpr int kTrials = 5;
  std::array<std::uint64_t, 3> best_ns{};
  best_ns.fill(std::numeric_limits<std::uint64_t>::max());
  // Interleave the sizes across trials so a slow spell cannot bias only the
  // largest queue, and keep the best sample to reject scheduler noise.
  for (int trial = 0; trial < kTrials; ++trial) {
    for (std::size_t index = 0; index < kCounts.size(); ++index) {
      const std::size_t count = kCounts.at(index);
      const std::size_t expected_passes = (count + 1023) / 1024;
      const BulkResult result = ScheduleAndBuildBulkCounters(count);
      LUME_CHECK_EQ(result.pending_after_schedule, count);
      LUME_CHECK_EQ(result.built, count);
      LUME_CHECK_EQ(result.rebuilt, count);
      LUME_CHECK_EQ(result.largest_pass, std::size_t{1024});
      LUME_CHECK_EQ(result.passes, expected_passes);
      best_ns.at(index) = std::min(best_ns.at(index), result.schedule_ns);
    }
  }
  const double per_item_1k = static_cast<double>(best_ns.at(0)) / 1024.0;
  const double per_item_2k = static_cast<double>(best_ns.at(1)) / 2048.0;
  const double per_item_4k = static_cast<double>(best_ns.at(2)) / 4096.0;
  std::println(
      "test_widget_state: bulk SetState best ns/item: N=1024 {:.1f}, N=2048 {:.1f}, N=4096 {:.1f}",
      per_item_1k, per_item_2k, per_item_4k);
  // Linear scheduling keeps the per-item cost roughly flat across a 4x size
  // increase. The old linear dedupe scan grew the per-item cost about
  // fourfold over the same range (quadratic total).
  LUME_CHECK(per_item_4k <= per_item_1k * 2.5);
}

LUME_TEST(repeated_set_state_is_constant_time_regardless_of_queue_position) {
  constexpr std::size_t kWidgets = 4096;
  constexpr std::size_t kRepeats = 20000;
  constexpr int kTrials = 5;
  Counters counters;
  g_counters = &counters;
  auto tree = lume::WidgetTree();
  auto widgets = MakeCounterTree(tree, kWidgets);
  const int builds_at_mount = counters.build;
  for (const auto& widget : widgets) {
    widget->Increment(1);
  }
  LUME_CHECK_EQ(tree.PendingBuilds(), kWidgets);

  auto measure = [&widgets](std::size_t index) -> std::uint64_t {
    const auto start = Clock::now();
    for (std::size_t repeat = 0; repeat < kRepeats; ++repeat) {
      widgets.at(index)->Increment(1);
    }
    return ElapsedNanoseconds(start);
  };

  std::uint64_t first_best = std::numeric_limits<std::uint64_t>::max();
  std::uint64_t last_best = std::numeric_limits<std::uint64_t>::max();
  for (int trial = 0; trial < kTrials; ++trial) {
    // Interleave the measurements so a slow trial cannot bias only one end.
    first_best = std::min(first_best, measure(0));
    last_best = std::min(last_best, measure(kWidgets - 1));
  }
  std::println("test_widget_state: repeated SetState x{} ns: front={} back={}", kRepeats,
               first_best, last_best);
  LUME_CHECK_EQ(tree.PendingBuilds(), kWidgets);
  // Dedupe is O(1) regardless of queue position. The old linear scan made the
  // last queued widget cost kWidgets times more than the first; only scheduler
  // noise is allowed on top of the same per-call cost.
  LUME_CHECK(last_best <= ((first_best * 3) + 1'000'000));

  std::size_t total_built = 0;
  while (tree.PendingBuilds() > 0) {
    total_built += tree.Build();
  }
  LUME_CHECK_EQ(total_built, kWidgets);
  LUME_CHECK_EQ(static_cast<std::size_t>(counters.build - builds_at_mount), kWidgets);
  tree.Unmount();
  g_counters = nullptr;
}

LUME_TEST(build_pass_is_capped_and_popped_builds_can_be_requeued) {
  constexpr std::size_t kWidgets = 1025;
  Counters counters;
  g_counters = &counters;
  auto tree = lume::WidgetTree();
  auto widgets = MakeCounterTree(tree, kWidgets);
  const int builds_at_mount = counters.build;
  for (const auto& widget : widgets) {
    widget->Increment(1);
  }
  LUME_CHECK_EQ(tree.PendingBuilds(), kWidgets);

  // One pass builds at most 1024 and snapshots the queue before it runs.
  LUME_CHECK_EQ(tree.Build(), std::size_t{1024});
  LUME_CHECK_EQ(tree.PendingBuilds(), std::size_t{1});
  // The popped widget is no longer marked queued: scheduling it again appends
  // it behind the deferred tail instead of being dropped as a duplicate.
  widgets.front()->Increment(1);
  LUME_CHECK_EQ(tree.PendingBuilds(), std::size_t{2});
  LUME_CHECK_EQ(tree.Build(), std::size_t{2});
  LUME_CHECK_EQ(tree.PendingBuilds(), std::size_t{0});
  LUME_CHECK_EQ(static_cast<std::size_t>(counters.build - builds_at_mount), kWidgets + 1);
  auto text = lume::test::Cast<lume::Text>(widgets.front()->BuiltChild());
  LUME_CHECK(text != nullptr);
  if (text != nullptr) {
    LUME_CHECK_EQ(text->Value(), std::string{"2"});
  }
  tree.Unmount();
  g_counters = nullptr;
}

LUME_TEST(queued_state_cleans_up_on_detach_and_reattach) {
  Counters counters;
  g_counters = &counters;
  auto tree = lume::WidgetTree();
  auto root = std::make_shared<lume::Column>();
  root->SetWidth(100.0F);
  root->SetHeight(100.0F);
  auto first = std::make_shared<Counter>();
  auto second = std::make_shared<Counter>();
  root->AddChild(first);
  root->AddChild(second);
  tree.Mount(root);
  LUME_CHECK_EQ(counters.build, 2);

  first->Increment(1);
  second->Increment(2);
  LUME_CHECK_EQ(tree.PendingBuilds(), std::size_t{2});

  // Detaching a queued subtree drops its pending build and clears its queued
  // marker; the remaining sibling stays queued.
  root->RemoveChild(first);
  LUME_CHECK_EQ(tree.PendingBuilds(), std::size_t{1});
  LUME_CHECK_EQ(tree.Build(), std::size_t{1});
  LUME_CHECK_EQ(second->Value(), 2);
  LUME_CHECK_EQ(counters.build, 3);

  // Reattaching creates a fresh State; its mount build must not be skipped by
  // a stale queued marker, and a later SetState must schedule again.
  root->AddChild(first);
  LUME_CHECK_EQ(first->Value(), 0);
  LUME_CHECK_EQ(counters.build, 4);
  LUME_CHECK_EQ(tree.PendingBuilds(), std::size_t{0});
  first->Increment(7);
  LUME_CHECK_EQ(tree.PendingBuilds(), std::size_t{1});
  LUME_CHECK_EQ(tree.Build(), std::size_t{1});
  auto text = lume::test::Cast<lume::Text>(first->BuiltChild());
  LUME_CHECK(text != nullptr);
  if (text != nullptr) {
    LUME_CHECK_EQ(text->Value(), std::string{"7"});
  }
  LUME_CHECK_EQ(counters.build, 5);
  tree.Unmount();
  g_counters = nullptr;
}

LUME_TEST(queued_state_cleans_up_on_unmount) {
  Counters counters;
  g_counters = &counters;
  auto tree = lume::WidgetTree();
  auto root = std::make_shared<Counter>();
  tree.Mount(root);
  root->Increment(1);
  LUME_CHECK_EQ(tree.PendingBuilds(), std::size_t{1});

  // Unmounting drops pending builds and clears their queued markers; the
  // remounted widget's fresh State must be able to schedule a rebuild again.
  tree.Unmount();
  LUME_CHECK_EQ(tree.PendingBuilds(), std::size_t{0});
  tree.Mount(root);
  LUME_CHECK_EQ(root->Value(), 0);
  LUME_CHECK_EQ(tree.PendingBuilds(), std::size_t{0});
  root->Increment(5);
  LUME_CHECK_EQ(tree.PendingBuilds(), std::size_t{1});
  LUME_CHECK_EQ(tree.Build(), std::size_t{1});
  auto text = lume::test::Cast<lume::Text>(root->BuiltChild());
  LUME_CHECK(text != nullptr);
  if (text != nullptr) {
    LUME_CHECK_EQ(text->Value(), std::string{"5"});
  }
  tree.Unmount();
  g_counters = nullptr;
}

}  // namespace

auto main() -> int {
  return lume::test::RunAll();
}
