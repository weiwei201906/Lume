// Per-tree widget state isolation: paint generations, focus/click state, the
// legacy static compatibility helpers, and the thread-ownership counters.
// Two trees (including trees on two different threads) must not affect each
// other, and no process-global mutable focus/click/tree state is shared.
#include "test_support.h"

import std;
import lume;

namespace {

using Options = lume::Widget::Options;

auto MakeChar(char32_t character) -> lume::KeyEvent {
  lume::KeyEvent event;
  event.action = lume::KeyAction::kChar;
  event.character = character;
  return event;
}

auto MakeFocusableCard(float width, float height) -> std::shared_ptr<lume::Widget> {
  auto card = std::make_shared<lume::Widget>();
  card->SetWidth(width);
  card->SetHeight(height);
  card->SetFocusable(true);
  card->SetOnClick([] {});
  return card;
}

class Counter;

class CounterState : public lume::State<Counter> {
 public:
  int value = 0;

 protected:
  auto Build() -> std::shared_ptr<lume::Widget> override {
    return lume::Text::Build(Options().WithText(std::to_string(value)));
  }
};

class Counter : public lume::StatefulWidget {
 public:
  void Increment() {
    if (auto* state = StatePtr(); state != nullptr) {
      ++state->value;
      state->SetState();
    }
  }

  [[nodiscard]] auto CurrentValue() -> int {
    const auto* state = StatePtr();
    return state == nullptr ? -1 : state->value;
  }

 private:
  [[nodiscard]] auto StatePtr() -> CounterState* {
    // RTTI is disabled; CreateState() always returns CounterState.
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-static-cast-downcast)
    return static_cast<CounterState*>(StateObject());
  }

  auto CreateState() -> std::unique_ptr<lume::StateBase> override {
    return std::make_unique<CounterState>();
  }
};

LUME_TEST(per_tree_generation_is_isolated) {
  auto root_a = std::make_shared<lume::Column>();
  root_a->SetWidth(100.0F);
  root_a->SetHeight(100.0F);
  auto leaf_a = std::make_shared<lume::Widget>();
  leaf_a->SetWidth(10.0F);
  leaf_a->SetHeight(10.0F);
  root_a->AddChild(leaf_a);

  auto root_b = std::make_shared<lume::Column>();
  root_b->SetWidth(100.0F);
  root_b->SetHeight(100.0F);
  auto leaf_b = std::make_shared<lume::Widget>();
  leaf_b->SetWidth(10.0F);
  leaf_b->SetHeight(10.0F);
  root_b->AddChild(leaf_b);

  lume::WidgetTree tree_a;
  lume::WidgetTree tree_b;
  tree_a.Mount(root_a);
  tree_b.Mount(root_b);
  tree_a.Root()->Layout(100.0F, 100.0F);
  tree_b.Root()->Layout(100.0F, 100.0F);
  LUME_CHECK(tree_a.IsOwnerThread());
  LUME_CHECK(tree_b.IsOwnerThread());
  LUME_CHECK(tree_a.OwnerThread() == std::this_thread::get_id());
  LUME_CHECK_EQ(tree_a.ThreadViolations(), std::size_t{0});
  LUME_CHECK_EQ(tree_b.ThreadViolations(), std::size_t{0});

  const std::uint64_t a0 = tree_a.Generation();
  const std::uint64_t b0 = tree_b.Generation();
  const std::uint64_t epoch0 = lume::GlobalSceneGeneration().Value();

  // Paint change in tree A bumps only tree A (and the thread's compatibility
  // epoch used by Application's frame loop).
  leaf_a->SetBackground(lume::Color::FromRgba8(10, 20, 30));
  LUME_CHECK(tree_a.Generation() > a0);
  LUME_CHECK_EQ(tree_b.Generation(), b0);
  LUME_CHECK(lume::GlobalSceneGeneration().Value() > epoch0);

  // Layout change in tree B bumps only tree B.
  const std::uint64_t a1 = tree_a.Generation();
  const std::uint64_t b1 = tree_b.Generation();
  leaf_b->SetWidth(50.0F);
  LUME_CHECK(tree_b.Generation() > b1);
  LUME_CHECK_EQ(tree_a.Generation(), a1);

  // A detached widget is not owned by any tree: it advances only the
  // thread-local compatibility epoch.
  auto detached = std::make_shared<lume::Widget>();
  detached->SetWidth(20.0F);
  detached->SetHeight(20.0F);
  const std::uint64_t a2 = tree_a.Generation();
  const std::uint64_t b2 = tree_b.Generation();
  const std::uint64_t epoch1 = lume::GlobalSceneGeneration().Value();
  detached->SetBackground(lume::Color::FromRgba8(40, 50, 60));
  LUME_CHECK(lume::GlobalSceneGeneration().Value() > epoch1);
  LUME_CHECK_EQ(tree_a.Generation(), a2);
  LUME_CHECK_EQ(tree_b.Generation(), b2);

  // No change means no generation bump on either tree.
  LUME_CHECK_EQ(tree_a.Generation(), a2);
  LUME_CHECK_EQ(tree_b.Generation(), b2);

  tree_a.Unmount();
  tree_b.Unmount();
  LUME_CHECK_EQ(tree_a.ThreadViolations(), std::size_t{0});
  LUME_CHECK_EQ(tree_b.ThreadViolations(), std::size_t{0});
}

LUME_TEST(static_compatibility_helpers_are_thread_scoped) {
  auto root_a = std::make_shared<lume::Column>();
  root_a->SetWidth(200.0F);
  root_a->SetHeight(100.0F);
  auto card_a = MakeFocusableCard(100.0F, 50.0F);
  root_a->AddChild(card_a);

  lume::WidgetTree tree_a;
  tree_a.Mount(root_a);
  tree_a.Root()->Layout(200.0F, 100.0F);
  card_a->RequestFocus();
  tree_a.SetClickTarget(card_a.get());
  LUME_CHECK(lume::Widget::Focused() == card_a);
  LUME_CHECK(lume::Widget::IsFocused(card_a.get()));
  LUME_CHECK(lume::Widget::ClickTarget() == card_a.get());

  const std::uint64_t main_generation_before = tree_a.Generation();
  const std::uint64_t main_epoch_before = lume::GlobalSceneGeneration().Value();

  bool worker_ok = true;
  std::thread worker([&worker_ok, &tree_a] {
    auto root_b = std::make_shared<lume::Column>();
    root_b->SetWidth(200.0F);
    root_b->SetHeight(100.0F);
    auto card_b = MakeFocusableCard(100.0F, 50.0F);
    root_b->AddChild(card_b);

    lume::WidgetTree tree_b;
    tree_b.Mount(root_b);
    worker_ok = worker_ok && tree_b.IsOwnerThread() && !tree_a.IsOwnerThread();
    worker_ok = worker_ok && tree_b.Root() == root_b;

    // The worker's compatibility helpers see only the worker's tree.
    card_b->RequestFocus();
    worker_ok = worker_ok && tree_b.Focused() == card_b;
    worker_ok = worker_ok && lume::Widget::Focused() == card_b;
    worker_ok = worker_ok && lume::Widget::IsFocused(card_b.get());
    tree_b.SetClickTarget(card_b.get());
    worker_ok = worker_ok && lume::Widget::ClickTarget() == card_b.get();

    // Both the tree generation and the compatibility epoch are thread-local.
    const std::uint64_t worker_generation = tree_b.Generation();
    const std::uint64_t worker_epoch = lume::GlobalSceneGeneration().Value();
    card_b->SetBackground(lume::Color::FromRgba8(70, 80, 90));
    worker_ok = worker_ok && tree_b.Generation() > worker_generation;
    worker_ok = worker_ok && lume::GlobalSceneGeneration().Value() > worker_epoch;

    // Detached fallback slots are thread-local too.
    auto detached_b = std::make_shared<lume::Widget>();
    detached_b->SetFocusable(true);
    tree_b.ClearFocus();
    worker_ok = worker_ok && tree_b.Focused() == nullptr;
    detached_b->RequestFocus();
    worker_ok = worker_ok && lume::Widget::Focused() == detached_b;
    worker_ok = worker_ok && lume::Widget::IsFocused(detached_b.get());
    const std::uint64_t before_clear = lume::GlobalSceneGeneration().Value();
    lume::Widget::ClearFocus();
    worker_ok = worker_ok && lume::Widget::Focused() == nullptr;
    worker_ok = worker_ok && !lume::Widget::IsFocused(detached_b.get());
    worker_ok = worker_ok && lume::GlobalSceneGeneration().Value() > before_clear;

    tree_b.Unmount();
    worker_ok = worker_ok && lume::Widget::Focused() == nullptr;
    worker_ok = worker_ok && lume::Widget::ClickTarget() == nullptr;
    worker_ok = worker_ok && tree_b.Generation() > worker_generation;
  });
  worker.join();
  LUME_CHECK(worker_ok);

  // The worker's focus, click target, and generation changes never touched the
  // main thread's tree or its compatibility statics.
  LUME_CHECK(tree_a.Focused() == card_a);
  LUME_CHECK(lume::Widget::Focused() == card_a);
  LUME_CHECK(tree_a.ClickTarget() == card_a.get());
  LUME_CHECK(lume::Widget::ClickTarget() == card_a.get());
  LUME_CHECK_EQ(tree_a.Generation(), main_generation_before);
  LUME_CHECK_EQ(lume::GlobalSceneGeneration().Value(), main_epoch_before);
  LUME_CHECK_EQ(tree_a.ThreadViolations(), std::size_t{0});
  tree_a.Unmount();
}

LUME_TEST(wrong_thread_tree_calls_are_counted_and_rejected) {
  auto root = std::make_shared<Counter>();
  lume::WidgetTree tree;
  tree.Mount(root);
  LUME_CHECK_EQ(tree.Build(), std::size_t{0});
  root->Increment();
  LUME_CHECK_EQ(tree.PendingBuilds(), std::size_t{1});

  const std::uint64_t generation_before = tree.Generation();
  const std::uint64_t violations_before = tree.ThreadViolations();
  auto other_root = std::make_shared<lume::Column>();
  auto other_widget = std::make_shared<lume::Widget>();
  other_widget->SetFocusable(true);

  bool worker_ok = true;
  std::thread worker([&] {
    worker_ok = worker_ok && !tree.IsOwnerThread();
    worker_ok = worker_ok && tree.OwnerThread() != std::this_thread::get_id();
    // Every state-touching entry point is rejected off the owning thread.
    worker_ok = worker_ok && tree.Build() == std::size_t{0};
    worker_ok = worker_ok && tree.PendingBuilds() == std::size_t{0};
    worker_ok = worker_ok && tree.Focused() == nullptr;
    worker_ok = worker_ok && !tree.IsFocused(root.get());
    worker_ok = worker_ok && tree.ClickTarget() == nullptr;
    worker_ok = worker_ok && tree.PointerCapture() == nullptr;
    worker_ok = worker_ok && !tree.DispatchKey(MakeChar(U'x'));
    worker_ok = worker_ok && !tree.DispatchPointer(lume::PointerEvent{});
    worker_ok = worker_ok && tree.Generation() == 0;
    tree.ClearFocus();
    tree.SetClickTarget(other_widget.get());
    tree.RequestFocus(other_widget.get());
    tree.MarkNeedsBuild(root.get());
    tree.Unmount();
    tree.Mount(other_root);
    // Rejections must be counted atomically so the owner can observe them.
    worker_ok = worker_ok && tree.ThreadViolations() > violations_before;
  });
  worker.join();
  LUME_CHECK(worker_ok);
  LUME_CHECK(tree.ThreadViolations() > violations_before);
  LUME_CHECK(tree.IsOwnerThread());

  // The rejected calls left the tree and its pending build untouched.
  LUME_CHECK(tree.IsMounted());
  LUME_CHECK(tree.Root() == root);
  LUME_CHECK(root->Tree() == &tree);
  LUME_CHECK_EQ(tree.PendingBuilds(), std::size_t{1});
  LUME_CHECK_EQ(tree.Generation(), generation_before);
  LUME_CHECK(tree.Focused() == nullptr);
  LUME_CHECK(tree.ClickTarget() == nullptr);
  LUME_CHECK_EQ(root->CurrentValue(), 1);

  // The owner thread can still complete the queued build normally.
  LUME_CHECK_EQ(tree.Build(), std::size_t{1});
  auto text = lume::test::Cast<lume::Text>(root->BuiltChild());
  LUME_CHECK(text != nullptr);
  if (text != nullptr) {
    LUME_CHECK_EQ(text->Value(), std::string{"1"});
  }
  LUME_CHECK(tree.Generation() > generation_before);
  tree.Unmount();
}

LUME_TEST(tree_destroyed_on_foreign_thread_does_not_leave_dangling_state) {
  auto root = std::make_shared<lume::Column>();
  root->SetWidth(100.0F);
  root->SetHeight(100.0F);
  auto card = MakeFocusableCard(50.0F, 50.0F);
  root->AddChild(card);

  auto* tree = new lume::WidgetTree();
  tree->Mount(root);
  tree->Root()->Layout(100.0F, 100.0F);
  card->RequestFocus();
  tree->SetClickTarget(card.get());
  LUME_CHECK(lume::Widget::Focused() == card);
  LUME_CHECK(lume::Widget::ClickTarget() == card.get());

  // Cross-thread destruction is a contract violation, but it is counted and
  // must not leave the main thread's compatibility registry pointing at freed
  // memory: the liveness token expires and the helpers prune the entry.
  std::thread worker([tree] { delete tree; });
  worker.join();

  LUME_CHECK(lume::Widget::Focused() == nullptr);
  LUME_CHECK(lume::Widget::ClickTarget() == nullptr);
  LUME_CHECK(lume::Widget::IsFocused(card.get()) == false);
  // A fresh tree on the main thread still works and the dead entry is gone.
  lume::WidgetTree fresh;
  fresh.Mount(root);
  card->RequestFocus();
  LUME_CHECK(lume::Widget::Focused() == card);
  LUME_CHECK_EQ(fresh.ThreadViolations(), std::size_t{0});
  fresh.Unmount();
}

}  // namespace

auto main() -> int {
  return lume::test::RunAll();
}
