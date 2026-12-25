// Retained child reconciliation: ancestor SetState no longer unmounts and
// remounts matching children. Covers State, TextField text/focus, animations,
// keyed reorder, insertion/removal, multi-child Build, configuration refresh,
// and duplicate-key rejection.
#include "test_support.h"

import std;
import lume;

namespace {

using Options = lume::Widget::Options;

struct StateCounters {
  int init = 0;
  int dispose = 0;
};

StateCounters* g_counters = nullptr;

auto MakeChar(char32_t character) -> lume::KeyEvent {
  lume::KeyEvent event;
  event.action = lume::KeyAction::kChar;
  event.character = character;
  return event;
}

auto MakePointer(lume::PointerAction action, float x, float y) -> lume::PointerEvent {
  lume::PointerEvent event;
  event.action = action;
  event.button = lume::PointerButton::kLeft;
  event.x = x;
  event.y = y;
  return event;
}

auto BumpedBy(const std::function<void()>& action) -> bool {
  const std::uint64_t before = lume::GlobalSceneGeneration().Value();
  action();
  return lume::GlobalSceneGeneration().Value() != before;
}

// A stateful leaf whose State owns a counter and an AnimationController. It is
// rebuilt from fresh Probe instances by every ancestor build; only reuse keeps
// its State (and controller) alive.
class Probe;

class ProbeState : public lume::State<Probe> {
 public:
  [[nodiscard]] auto Controller() const noexcept -> lume::AnimationController* {
    return controller_.get();
  }

  int value = 0;
  int builds = 0;

 protected:
  void InitState() override {
    ++g_counters->init;
    controller_ =
        std::make_unique<lume::AnimationController>(0.0F, 1.0F, std::chrono::milliseconds{1000});
    controller_->Start();
    controller_->Advance(std::chrono::milliseconds{250});
  }

  auto Build() -> std::shared_ptr<lume::Widget> override {
    ++builds;
    return lume::Text::Build(Options().WithText("probe:" + std::to_string(value)));
  }

  void Dispose() override {
    ++g_counters->dispose;
  }

 private:
  std::unique_ptr<lume::AnimationController> controller_;
};

class Probe : public lume::StatefulWidget {
 public:
  Probe() {
    SetWidth(100.0F);
    SetHeight(20.0F);
  }

  // RTTI-free reconciliation identity; see Widget::TypeId().
  [[nodiscard]] auto TypeId() const noexcept -> const void* override {
    return TypeTag<Probe>();
  }

  void AddToValue(int delta) {
    if (auto* state = StatePtr(); state != nullptr) {
      state->value += delta;
      state->SetState();
    }
  }

  [[nodiscard]] auto CurrentValue() -> int {
    const auto* state = StatePtr();
    return state == nullptr ? -1 : state->value;
  }

  [[nodiscard]] auto StatePtr() -> ProbeState* {
    // The state created by CreateState() is always ProbeState; static_cast
    // keeps the test itself buildable with -fno-rtti.
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-static-cast-downcast)
    return static_cast<ProbeState*>(StateObject());
  }

  [[nodiscard]] auto Controller() -> lume::AnimationController* {
    const auto* state = StatePtr();
    return state == nullptr ? nullptr : state->Controller();
  }

 private:
  auto CreateState() -> std::unique_ptr<lume::StateBase> override {
    return std::make_unique<ProbeState>();
  }
};

// A parent whose State builds whatever the test's builder returns. Every build
// runs the builder from scratch, so retained children only survive through
// reconciliation.
class Panel;

class PanelState : public lume::State<Panel> {
 public:
  int builds = 0;

 protected:
  auto Build() -> std::shared_ptr<lume::Widget> override;
};

class Panel : public lume::StatefulWidget {
 public:
  explicit Panel(std::function<std::shared_ptr<lume::Widget>()> builder_fn)
      : builder(std::move(builder_fn)) {}

  [[nodiscard]] auto TypeId() const noexcept -> const void* override {
    return TypeTag<Panel>();
  }

  void Rebuild() {
    if (auto* state = StatePtr(); state != nullptr) {
      state->SetState();
    }
  }

  [[nodiscard]] auto StatePtr() -> PanelState* {
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-static-cast-downcast)
    return static_cast<PanelState*>(StateObject());
  }

  [[nodiscard]] auto Builds() -> int {
    const auto* state = StatePtr();
    return state == nullptr ? -1 : state->builds;
  }

  std::function<std::shared_ptr<lume::Widget>()> builder;

 private:
  auto CreateState() -> std::unique_ptr<lume::StateBase> override {
    return std::make_unique<PanelState>();
  }
};

auto PanelState::Build() -> std::shared_ptr<lume::Widget> {
  ++builds;
  return Widget().builder();
}

// A keyed list implemented with the multi-child State::BuildChildren() entry
// point: the StatefulWidget itself owns the list children (no wrapper Column).
class KeyedList;

class KeyedListState : public lume::State<KeyedList> {
 public:
  int builds = 0;

 protected:
  auto BuildChildren() -> std::vector<std::shared_ptr<lume::Widget>> override;
};

class KeyedList : public lume::StatefulWidget {
 public:
  KeyedList() {
    SetWidth(200.0F);
    SetHeight(300.0F);
  }

  [[nodiscard]] auto TypeId() const noexcept -> const void* override {
    return TypeTag<KeyedList>();
  }

  void Update(std::vector<int> next_order, bool next_with_label, std::string next_label) {
    order = std::move(next_order);
    with_label = next_with_label;
    label = std::move(next_label);
    // RTTI is disabled; CreateState() always returns KeyedListState.
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-static-cast-downcast)
    if (auto* state = static_cast<KeyedListState*>(StateObject()); state != nullptr) {
      state->SetState();
    }
  }

  [[nodiscard]] auto Builds() -> int {
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-static-cast-downcast)
    const auto* state = static_cast<KeyedListState*>(StateObject());
    return state == nullptr ? -1 : state->builds;
  }

  std::vector<int> order;
  bool with_label = false;
  std::string label;

 private:
  auto CreateState() -> std::unique_ptr<lume::StateBase> override {
    return std::make_unique<KeyedListState>();
  }
};

auto KeyedListState::BuildChildren() -> std::vector<std::shared_ptr<lume::Widget>> {
  ++builds;
  std::vector<std::shared_ptr<lume::Widget>> children;
  for (const int id : Widget().order) {
    auto probe = std::make_shared<Probe>();
    probe->SetKey(lume::Key::FromIndex(static_cast<std::size_t>(id)));
    children.push_back(std::move(probe));
  }
  if (Widget().with_label) {
    children.push_back(lume::Text::Build(Options().WithText(Widget().label).WithKey("label")));
  }
  return children;
}

// Multi-child StatelessWidget: MarkNeedsBuild triggers a fresh build whose
// children are reconciled exactly like a StatefulWidget's.
class PlainList : public lume::StatelessWidget {
 public:
  explicit PlainList(std::string label) : label_(std::move(label)) {}

  [[nodiscard]] auto TypeId() const noexcept -> const void* override {
    return TypeTag<PlainList>();
  }

  void SetLabel(std::string label) {
    label_ = std::move(label);
    MarkNeedsBuild();
  }

 protected:
  auto BuildChildren() -> std::vector<std::shared_ptr<lume::Widget>> override {
    return lume::Children(lume::Text::Build(Options().WithText(label_)),
                          lume::Button::Build(Options().WithLabel("action")));
  }

 private:
  std::string label_;
};

auto ChildAt(const std::shared_ptr<lume::Column>& column, std::size_t index)
    -> std::shared_ptr<lume::Widget> {
  if (column == nullptr || index >= column->Children().size()) {
    return nullptr;
  }
  return column->Children().at(index);
}

auto KeyedProbe(int id) -> std::shared_ptr<Probe> {
  auto probe = std::make_shared<Probe>();
  probe->SetKey(lume::Key::FromIndex(static_cast<std::size_t>(id)));
  return probe;
}

LUME_TEST(ancestor_set_state_preserves_child_state_text_focus_and_animation) {
  StateCounters counters;
  g_counters = &counters;
  auto tree = lume::WidgetTree();
  auto panel = std::make_shared<Panel>([] {
    return lume::Column::Build(Options().WithChildren(lume::Children(
        std::make_shared<Probe>(), lume::TextField::Build(Options().WithPlaceholder("name")),
        std::make_shared<Probe>())));
  });
  tree.Mount(panel);
  LUME_CHECK_EQ(tree.Build(), std::size_t{0});
  auto column = lume::test::Cast<lume::Column>(panel->BuiltChild());
  LUME_CHECK(column != nullptr);
  if (column == nullptr) {
    g_counters = nullptr;
    return;
  }
  auto first = lume::test::Cast<Probe>(ChildAt(column, 0));
  auto field = lume::test::Cast<lume::TextField>(ChildAt(column, 1));
  auto last = lume::test::Cast<Probe>(ChildAt(column, 2));
  LUME_CHECK(first != nullptr && field != nullptr && last != nullptr);
  if (first == nullptr || field == nullptr || last == nullptr) {
    g_counters = nullptr;
    return;
  }
  LUME_CHECK_EQ(counters.init, 2);

  // Child State and its rebuilt content.
  first->AddToValue(41);
  last->AddToValue(7);
  LUME_CHECK_EQ(tree.Build(), std::size_t{2});
  LUME_CHECK_EQ(first->CurrentValue(), 41);
  auto first_text = lume::test::Cast<lume::Text>(first->BuiltChild());
  LUME_CHECK(first_text != nullptr);
  if (first_text != nullptr) {
    LUME_CHECK_EQ(first_text->Value(), std::string{"probe:41"});
  }
  // A StatefulWidget's own rebuild reuses its built child too.
  LUME_CHECK_EQ(first->StatePtr()->builds, 2);
  LUME_CHECK_EQ(counters.init, 2);
  LUME_CHECK_EQ(counters.dispose, 0);

  // Focus and typed text on a retained TextField.
  tree.Root()->Layout(300.0F, 300.0F);
  field->RequestFocus();
  LUME_CHECK(tree.IsFocused(field.get()));
  LUME_CHECK(tree.DispatchKey(MakeChar(U'a')));
  LUME_CHECK(tree.DispatchKey(MakeChar(U'b')));
  LUME_CHECK_EQ(field->Text(), std::string{"ab"});

  auto* first_controller = first->Controller();
  auto* last_controller = last->Controller();
  LUME_CHECK(first_controller != nullptr && last_controller != nullptr);
  if (first_controller == nullptr || last_controller == nullptr) {
    tree.Unmount();
    g_counters = nullptr;
    return;
  }
  const float animation_before = first_controller->Value();
  LUME_CHECK(first_controller->IsRunning());
  LUME_CHECK(animation_before > 0.0F);

  // Rebuild the ancestor: fresh Column/Probe/TextField objects are built, but
  // type+key matching retains the mounted nodes.
  const int builds_before = panel->Builds();
  panel->Rebuild();
  LUME_CHECK_EQ(panel->Builds(), builds_before);
  LUME_CHECK_EQ(tree.Build(), std::size_t{1});
  LUME_CHECK_EQ(panel->Builds(), builds_before + 1);
  LUME_CHECK(panel->BuiltChild() == column);
  LUME_CHECK_EQ(column->Children().size(), std::size_t{3});
  LUME_CHECK(ChildAt(column, 0) == first);
  LUME_CHECK(ChildAt(column, 1) == field);
  LUME_CHECK(ChildAt(column, 2) == last);
  LUME_CHECK_EQ(counters.init, 2);
  LUME_CHECK_EQ(counters.dispose, 0);

  LUME_CHECK_EQ(first->CurrentValue(), 41);
  LUME_CHECK_EQ(last->CurrentValue(), 7);
  LUME_CHECK(first->BuiltChild() == first_text);
  LUME_CHECK_EQ(first->StatePtr()->builds, 2);
  if (first_text != nullptr) {
    LUME_CHECK_EQ(first_text->Value(), std::string{"probe:41"});
  }
  LUME_CHECK_EQ(field->Text(), std::string{"ab"});
  LUME_CHECK(tree.IsFocused(field.get()));
  LUME_CHECK(tree.Focused() == field);
  LUME_CHECK(first->Controller() == first_controller);
  LUME_CHECK(last->Controller() == last_controller);
  LUME_CHECK(first_controller->IsRunning());
  // Advance returns true only when the animation finishes; 100 ms into a 1 s
  // run it keeps running and the retained controller's value moves forward.
  (void)first_controller->Advance(std::chrono::milliseconds{100});
  LUME_CHECK(first_controller->IsRunning());
  LUME_CHECK(first_controller->Value() > animation_before);

  tree.Unmount();
  LUME_CHECK_EQ(counters.dispose, 2);
  g_counters = nullptr;
}

LUME_TEST(keyed_reorder_insert_remove_preserves_state_text_and_focus) {
  StateCounters counters;
  g_counters = &counters;
  auto tree = lume::WidgetTree();
  std::vector<int> order = {1, 2, 3};
  auto panel = std::make_shared<Panel>([&order] {
    std::vector<std::shared_ptr<lume::Widget>> children;
    children.push_back(
        lume::TextField::Build(Options().WithPlaceholder("search").WithKey("field")));
    for (const int id : order) {
      children.push_back(KeyedProbe(id));
    }
    return lume::Column::Build(Options().WithChildren(std::move(children)));
  });
  tree.Mount(panel);
  auto column = lume::test::Cast<lume::Column>(panel->BuiltChild());
  LUME_CHECK(column != nullptr);
  if (column == nullptr) {
    g_counters = nullptr;
    return;
  }
  auto field = lume::test::Cast<lume::TextField>(ChildAt(column, 0));
  auto first = lume::test::Cast<Probe>(ChildAt(column, 1));
  auto second = lume::test::Cast<Probe>(ChildAt(column, 2));
  auto third = lume::test::Cast<Probe>(ChildAt(column, 3));
  LUME_CHECK(field != nullptr && first != nullptr && second != nullptr && third != nullptr);
  if (field == nullptr || first == nullptr || second == nullptr || third == nullptr) {
    g_counters = nullptr;
    return;
  }
  LUME_CHECK_EQ(counters.init, 3);

  first->AddToValue(11);
  second->AddToValue(22);
  third->AddToValue(33);
  LUME_CHECK_EQ(tree.Build(), std::size_t{3});
  tree.Root()->Layout(200.0F, 300.0F);
  field->RequestFocus();
  LUME_CHECK(tree.DispatchKey(MakeChar(U'h')));
  LUME_CHECK(tree.DispatchKey(MakeChar(U'i')));
  LUME_CHECK_EQ(field->Text(), std::string{"hi"});

  // Reorder by key: every retained node stays mounted (no init/dispose), keeps
  // its State, and follows its key to the new position.
  order = {3, 1, 2};
  panel->Rebuild();
  LUME_CHECK_EQ(tree.Build(), std::size_t{1});
  LUME_CHECK_EQ(column->Children().size(), std::size_t{4});
  LUME_CHECK(ChildAt(column, 0) == field);
  LUME_CHECK(ChildAt(column, 1) == third);
  LUME_CHECK(ChildAt(column, 2) == first);
  LUME_CHECK(ChildAt(column, 3) == second);
  LUME_CHECK_EQ(counters.init, 3);
  LUME_CHECK_EQ(counters.dispose, 0);
  LUME_CHECK_EQ(first->CurrentValue(), 11);
  LUME_CHECK_EQ(second->CurrentValue(), 22);
  LUME_CHECK_EQ(third->CurrentValue(), 33);
  LUME_CHECK_EQ(field->Text(), std::string{"hi"});
  LUME_CHECK(tree.Focused() == field);
  // Layout order follows the reconciled child order.
  tree.Root()->Layout(200.0F, 300.0F);
  LUME_CHECK(third->Bounds().top < first->Bounds().top);
  LUME_CHECK(first->Bounds().top < second->Bounds().top);
  LUME_CHECK_EQ(field->Bounds().top, 0.0F);

  // Insert a new key at the front: only the new child's State is created.
  order = {4, 3, 1, 2};
  panel->Rebuild();
  LUME_CHECK_EQ(tree.Build(), std::size_t{1});
  auto fourth = lume::test::Cast<Probe>(ChildAt(column, 1));
  LUME_CHECK(fourth != nullptr);
  LUME_CHECK_EQ(counters.init, 4);
  LUME_CHECK_EQ(counters.dispose, 0);
  LUME_CHECK_EQ(column->Children().size(), std::size_t{5});
  LUME_CHECK(ChildAt(column, 2) == third);
  LUME_CHECK(ChildAt(column, 3) == first);
  LUME_CHECK(ChildAt(column, 4) == second);
  LUME_CHECK_EQ(fourth->CurrentValue(), 0);
  LUME_CHECK_EQ(first->CurrentValue(), 11);
  LUME_CHECK_EQ(second->CurrentValue(), 22);
  LUME_CHECK_EQ(third->CurrentValue(), 33);

  // Remove keys 1 and 2: their State is disposed and they are unmounted.
  order = {4, 3};
  panel->Rebuild();
  LUME_CHECK_EQ(tree.Build(), std::size_t{1});
  LUME_CHECK_EQ(column->Children().size(), std::size_t{3});
  LUME_CHECK(ChildAt(column, 0) == field);
  LUME_CHECK(ChildAt(column, 1) == fourth);
  LUME_CHECK(ChildAt(column, 2) == third);
  LUME_CHECK_EQ(counters.dispose, 2);
  LUME_CHECK_EQ(counters.init, 4);
  LUME_CHECK_EQ(third->CurrentValue(), 33);
  LUME_CHECK(tree.Focused() == field);
  tree.Root()->Layout(200.0F, 300.0F);
  LUME_CHECK(fourth->Bounds().top < third->Bounds().top);

  // Re-inserting a removed key mounts a fresh State at that key.
  order = {1, 4, 3};
  panel->Rebuild();
  LUME_CHECK_EQ(tree.Build(), std::size_t{1});
  auto reinserted = lume::test::Cast<Probe>(ChildAt(column, 1));
  LUME_CHECK(reinserted != nullptr);
  LUME_CHECK(reinserted != first);
  LUME_CHECK_EQ(counters.init, 5);
  LUME_CHECK_EQ(reinserted->CurrentValue(), 0);
  LUME_CHECK(ChildAt(column, 2) == fourth);
  LUME_CHECK(ChildAt(column, 3) == third);

  tree.Unmount();
  LUME_CHECK_EQ(counters.dispose, 5);
  g_counters = nullptr;
}

LUME_TEST(unkeyed_children_match_by_position_and_type) {
  StateCounters counters;
  g_counters = &counters;
  auto tree = lume::WidgetTree();
  int revision = 0;
  auto panel = std::make_shared<Panel>([&revision] {
    if (revision == 0) {
      return std::shared_ptr<lume::Widget>(
          lume::Column::Build(Options().WithChildren(lume::Children(std::make_shared<Probe>()))));
    }
    if (revision == 1) {
      // A sibling inserted before the unkeyed stateful child.
      return std::shared_ptr<lume::Widget>(
          lume::Column::Build(Options().WithChildren(lume::Children(
              lume::Text::Build(Options().WithText("lead")), std::make_shared<Probe>()))));
    }
    if (revision == 2) {
      // The stateful child is removed; only the Text sibling remains.
      return std::shared_ptr<lume::Widget>(lume::Column::Build(
          Options().WithChildren(lume::Children(lume::Text::Build(Options().WithText("lead"))))));
    }
    if (revision == 3) {
      // Same position, different runtime type: the Text is replaced by a Probe.
      return std::shared_ptr<lume::Widget>(
          lume::Column::Build(Options().WithChildren(lume::Children(std::make_shared<Probe>()))));
    }
    // The built child itself changes runtime type (Column -> Text).
    return std::shared_ptr<lume::Widget>(lume::Text::Build(Options().WithText("leaf")));
  });
  tree.Mount(panel);
  auto column = lume::test::Cast<lume::Column>(panel->BuiltChild());
  LUME_CHECK(column != nullptr);
  auto probe = lume::test::Cast<Probe>(ChildAt(column, 0));
  LUME_CHECK(probe != nullptr);
  if (column == nullptr || probe == nullptr) {
    g_counters = nullptr;
    return;
  }
  probe->AddToValue(9);
  LUME_CHECK_EQ(tree.Build(), std::size_t{1});
  LUME_CHECK_EQ(counters.init, 1);

  revision = 1;
  panel->Rebuild();
  LUME_CHECK_EQ(tree.Build(), std::size_t{1});
  LUME_CHECK_EQ(column->Children().size(), std::size_t{2});
  LUME_CHECK(ChildAt(column, 0) != probe);
  LUME_CHECK(ChildAt(column, 1) == probe);
  LUME_CHECK_EQ(counters.init, 1);
  LUME_CHECK_EQ(counters.dispose, 0);
  LUME_CHECK_EQ(probe->CurrentValue(), 9);

  revision = 2;
  panel->Rebuild();
  LUME_CHECK_EQ(tree.Build(), std::size_t{1});
  LUME_CHECK_EQ(column->Children().size(), std::size_t{1});
  LUME_CHECK_EQ(counters.init, 1);
  LUME_CHECK_EQ(counters.dispose, 1);

  revision = 3;
  panel->Rebuild();
  LUME_CHECK_EQ(tree.Build(), std::size_t{1});
  auto replacement = lume::test::Cast<Probe>(ChildAt(column, 0));
  LUME_CHECK(replacement != nullptr && replacement != probe);
  LUME_CHECK_EQ(counters.init, 2);
  LUME_CHECK_EQ(replacement->CurrentValue(), 0);

  // Replacing the built child's runtime type remounts the whole child subtree.
  revision = 4;
  panel->Rebuild();
  LUME_CHECK_EQ(tree.Build(), std::size_t{1});
  LUME_CHECK(panel->BuiltChild() != column);
  auto leaf = lume::test::Cast<lume::Text>(panel->BuiltChild());
  LUME_CHECK(leaf != nullptr);
  if (leaf != nullptr) {
    LUME_CHECK_EQ(leaf->Value(), std::string{"leaf"});
  }
  LUME_CHECK_EQ(counters.dispose, 2);

  tree.Unmount();
  g_counters = nullptr;
}

LUME_TEST(multi_child_build_reorders_and_rebuilds_children) {
  StateCounters counters;
  g_counters = &counters;
  auto tree = lume::WidgetTree();
  auto list = std::make_shared<KeyedList>();
  list->Update({1, 2}, false, "");
  tree.Mount(list);
  LUME_CHECK_EQ(list->Children().size(), std::size_t{2});
  LUME_CHECK(list->BuiltChild() == list->Children().front());
  LUME_CHECK_EQ(list->BuiltChildren().size(), std::size_t{2});
  LUME_CHECK_EQ(counters.init, 2);
  auto first = lume::test::Cast<Probe>(list->Children().at(0));
  auto second = lume::test::Cast<Probe>(list->Children().at(1));
  LUME_CHECK(first != nullptr && second != nullptr);
  if (first == nullptr || second == nullptr) {
    g_counters = nullptr;
    return;
  }
  first->AddToValue(101);
  second->AddToValue(202);
  LUME_CHECK_EQ(tree.Build(), std::size_t{2});

  list->Update({2, 1}, false, "");
  LUME_CHECK_EQ(tree.Build(), std::size_t{1});
  LUME_CHECK_EQ(list->Children().size(), std::size_t{2});
  LUME_CHECK(list->Children().at(0) == second);
  LUME_CHECK(list->Children().at(1) == first);
  LUME_CHECK(list->BuiltChild() == second);
  LUME_CHECK_EQ(counters.init, 2);
  LUME_CHECK_EQ(counters.dispose, 0);
  LUME_CHECK_EQ(first->CurrentValue(), 101);
  LUME_CHECK_EQ(second->CurrentValue(), 202);

  // Append a keyed Text sibling and then update its configuration in place.
  list->Update({2, 1}, true, "tail");
  LUME_CHECK_EQ(tree.Build(), std::size_t{1});
  LUME_CHECK_EQ(list->Children().size(), std::size_t{3});
  auto label = lume::test::Cast<lume::Text>(list->Children().at(2));
  LUME_CHECK(label != nullptr);
  if (label != nullptr) {
    LUME_CHECK_EQ(label->Value(), std::string{"tail"});
  }
  list->Update({2, 1}, true, "tail-updated");
  LUME_CHECK_EQ(tree.Build(), std::size_t{1});
  LUME_CHECK(list->Children().at(2) == label);
  if (label != nullptr) {
    LUME_CHECK_EQ(label->Value(), std::string{"tail-updated"});
  }

  // A multi-child list lays out in reconciled order.
  tree.Root()->Layout(200.0F, 300.0F);
  LUME_CHECK(second->Bounds().top < first->Bounds().top);
  LUME_CHECK(first->Bounds().top < label->Bounds().top);

  // Removing a keyed child and the label unmounts only those children.
  list->Update({1}, false, "");
  LUME_CHECK_EQ(tree.Build(), std::size_t{1});
  LUME_CHECK_EQ(list->Children().size(), std::size_t{1});
  LUME_CHECK(list->Children().at(0) == first);
  LUME_CHECK(list->BuiltChild() == first);
  LUME_CHECK_EQ(counters.init, 2);
  LUME_CHECK_EQ(counters.dispose, 1);
  LUME_CHECK_EQ(first->CurrentValue(), 101);

  tree.Unmount();
  LUME_CHECK_EQ(counters.dispose, 2);
  g_counters = nullptr;
}

LUME_TEST(stateless_multi_child_build_reuses_children) {
  auto tree = lume::WidgetTree();
  auto list = std::make_shared<PlainList>("first");
  tree.Mount(list);
  LUME_CHECK_EQ(list->Children().size(), std::size_t{2});
  auto text = lume::test::Cast<lume::Text>(list->Children().at(0));
  auto button = lume::test::Cast<lume::Button>(list->Children().at(1));
  LUME_CHECK(text != nullptr && button != nullptr);
  if (text == nullptr || button == nullptr) {
    return;
  }
  LUME_CHECK_EQ(text->Value(), std::string{"first"});

  list->SetLabel("second");
  LUME_CHECK_EQ(tree.Build(), std::size_t{1});
  LUME_CHECK_EQ(list->Children().size(), std::size_t{2});
  LUME_CHECK(list->Children().at(0) == text);
  LUME_CHECK(list->Children().at(1) == button);
  LUME_CHECK_EQ(text->Value(), std::string{"second"});
  tree.Unmount();
}

LUME_TEST(duplicate_keys_are_rejected_without_mutating_the_tree) {
  StateCounters counters;
  g_counters = &counters;
  auto tree = lume::WidgetTree();
  std::vector<int> order = {1, 2};
  auto panel = std::make_shared<Panel>([&order] {
    std::vector<std::shared_ptr<lume::Widget>> children;
    children.reserve(order.size());
    for (const int id : order) {
      children.push_back(KeyedProbe(id));
    }
    return lume::Column::Build(Options().WithChildren(std::move(children)));
  });
  tree.Mount(panel);
  auto column = lume::test::Cast<lume::Column>(panel->BuiltChild());
  LUME_CHECK(column != nullptr);
  if (column == nullptr) {
    g_counters = nullptr;
    return;
  }
  auto first = lume::test::Cast<Probe>(ChildAt(column, 0));
  auto second = lume::test::Cast<Probe>(ChildAt(column, 1));
  LUME_CHECK(first != nullptr && second != nullptr);
  if (first == nullptr || second == nullptr) {
    g_counters = nullptr;
    return;
  }
  first->AddToValue(5);
  second->AddToValue(6);
  LUME_CHECK_EQ(tree.Build(), std::size_t{2});
  order = {2, 1};
  panel->Rebuild();
  LUME_CHECK_EQ(tree.Build(), std::size_t{1});
  LUME_CHECK(ChildAt(column, 0) == second);
  LUME_CHECK(ChildAt(column, 1) == first);

  // Duplicate sibling keys abort the build deterministically. Nothing was
  // unmounted or reordered, and the failed widget stays queued for a retry.
  // Debug builds rethrow std::invalid_argument; release builds fail closed at
  // the WidgetTree boundary and latch the diagnostic for Application.
  order = {2, 2};
  panel->Rebuild();
  bool threw = false;
  try {
    (void)tree.Build();
  } catch (const std::invalid_argument& error) {
    threw = std::string_view{error.what()}.contains("Duplicate key");
  }
  LUME_CHECK_EQ(threw, lume::WidgetTree::BuildErrorsPropagate());
  if (lume::WidgetTree::BuildErrorsPropagate()) {
    LUME_CHECK(!tree.BuildFailed());
    LUME_CHECK_EQ(tree.BuildErrors(), std::size_t{0});
  } else {
    LUME_CHECK(tree.BuildFailed());
    LUME_CHECK_EQ(tree.BuildErrors(), std::size_t{1});
    LUME_CHECK(tree.BuildError().contains("Duplicate key"));
  }
  LUME_CHECK_EQ(column->Children().size(), std::size_t{2});
  LUME_CHECK(ChildAt(column, 0) == second);
  LUME_CHECK(ChildAt(column, 1) == first);
  LUME_CHECK_EQ(counters.init, 2);
  LUME_CHECK_EQ(counters.dispose, 0);
  LUME_CHECK_EQ(first->CurrentValue(), 5);
  LUME_CHECK_EQ(second->CurrentValue(), 6);
  LUME_CHECK_EQ(tree.PendingBuilds(), std::size_t{1});

  // Fixing the list lets the queued build complete normally.
  order = {2, 1, 3};
  LUME_CHECK_EQ(tree.Build(), std::size_t{1});
  // A later pass that builds everything queued clears the release latch;
  // BuildErrors() stays cumulative for the tree.
  LUME_CHECK(!tree.BuildFailed());
  LUME_CHECK_EQ(tree.BuildErrors(),
                lume::WidgetTree::BuildErrorsPropagate() ? std::size_t{0} : std::size_t{1});
  LUME_CHECK_EQ(column->Children().size(), std::size_t{3});
  LUME_CHECK(ChildAt(column, 0) == second);
  LUME_CHECK(ChildAt(column, 1) == first);
  auto third = lume::test::Cast<Probe>(ChildAt(column, 2));
  LUME_CHECK(third != nullptr);
  LUME_CHECK_EQ(counters.init, 3);
  LUME_CHECK_EQ(counters.dispose, 0);

  tree.Unmount();
  LUME_CHECK_EQ(counters.dispose, 3);
  g_counters = nullptr;
}

LUME_TEST(duplicate_keys_on_first_mount_fail_then_recover) {
  StateCounters counters;
  g_counters = &counters;
  auto tree = lume::WidgetTree();
  std::vector<int> order = {7, 7};
  auto panel = std::make_shared<Panel>([&order] {
    std::vector<std::shared_ptr<lume::Widget>> children;
    children.reserve(order.size());
    for (const int id : order) {
      children.push_back(KeyedProbe(id));
    }
    return lume::Column::Build(Options().WithChildren(std::move(children)));
  });
  bool threw = false;
  try {
    tree.Mount(panel);
  } catch (const std::invalid_argument&) {
    threw = true;
  }
  LUME_CHECK_EQ(threw, lume::WidgetTree::BuildErrorsPropagate());
  LUME_CHECK(tree.IsMounted());
  LUME_CHECK(panel->BuiltChild() == nullptr);
  LUME_CHECK_EQ(counters.init, 0);
  LUME_CHECK_EQ(tree.PendingBuilds(), std::size_t{1});
  if (lume::WidgetTree::BuildErrorsPropagate()) {
    LUME_CHECK(!tree.BuildFailed());
    LUME_CHECK_EQ(tree.BuildErrors(), std::size_t{0});
  } else {
    LUME_CHECK(tree.BuildFailed());
    LUME_CHECK_EQ(tree.BuildErrors(), std::size_t{1});
    LUME_CHECK(tree.BuildError().contains("Duplicate key"));
  }

  order = {7};
  LUME_CHECK_EQ(tree.Build(), std::size_t{1});
  LUME_CHECK(!tree.BuildFailed());
  auto column = lume::test::Cast<lume::Column>(panel->BuiltChild());
  LUME_CHECK(column != nullptr);
  if (column != nullptr) {
    LUME_CHECK_EQ(column->Children().size(), std::size_t{1});
  }
  LUME_CHECK_EQ(counters.init, 1);

  tree.Unmount();
  LUME_CHECK_EQ(counters.dispose, 1);
  g_counters = nullptr;
}

LUME_TEST(reused_children_refresh_configuration) {
  auto tree = lume::WidgetTree();
  int revision = 0;
  int first_clicks = 0;
  int second_clicks = 0;
  auto panel = std::make_shared<Panel>([&] {
    auto button = lume::Button::Build(
        Options()
            .WithLabel(revision == 0 ? "old" : "new")
            .WithOnClick(revision == 0
                             ? std::function<void()>([&first_clicks] { ++first_clicks; })
                             : std::function<void()>([&second_clicks] { ++second_clicks; })));
    auto text = lume::Text::Build(Options()
                                      .WithText(revision == 0 ? "first" : "second")
                                      .WithFontSize(revision == 0 ? 12.0F : 20.0F));
    return lume::Column::Build(
        Options().WithWidth(200.0F).WithHeight(200.0F).WithChildren(lume::Children(text, button)));
  });
  tree.Mount(panel);
  auto column = lume::test::Cast<lume::Column>(panel->BuiltChild());
  LUME_CHECK(column != nullptr);
  if (column == nullptr) {
    return;
  }
  auto text = lume::test::Cast<lume::Text>(ChildAt(column, 0));
  auto button = lume::test::Cast<lume::Button>(ChildAt(column, 1));
  LUME_CHECK(text != nullptr && button != nullptr);
  if (text == nullptr || button == nullptr) {
    return;
  }
  tree.Root()->Layout(200.0F, 200.0F);
  (void)tree.DispatchPointer(MakePointer(lume::PointerAction::kDown, 10.0F, 40.0F));
  (void)tree.DispatchPointer(MakePointer(lume::PointerAction::kUp, 10.0F, 40.0F));
  LUME_CHECK_EQ(first_clicks, 1);
  LUME_CHECK_EQ(second_clicks, 0);

  revision = 1;
  panel->Rebuild();
  LUME_CHECK_EQ(tree.Build(), std::size_t{1});
  LUME_CHECK(panel->BuiltChild() == column);
  LUME_CHECK(ChildAt(column, 0) == text);
  LUME_CHECK(ChildAt(column, 1) == button);
  LUME_CHECK_EQ(text->Value(), std::string{"second"});
  const float old_height = text->Bounds().Height();
  tree.Root()->Layout(200.0F, 200.0F);
  LUME_CHECK(text->Bounds().Height() > old_height);

  // The rebuilt Button installed its new callback: clicks now reach the new one.
  (void)tree.DispatchPointer(MakePointer(lume::PointerAction::kDown, 10.0F, 40.0F));
  (void)tree.DispatchPointer(MakePointer(lume::PointerAction::kUp, 10.0F, 40.0F));
  LUME_CHECK_EQ(first_clicks, 1);
  LUME_CHECK_EQ(second_clicks, 1);
  tree.Unmount();
}

LUME_TEST(rebuilt_child_resets_align_self_when_unset) {
  auto tree = lume::WidgetTree();
  int revision = 0;
  auto panel = std::make_shared<Panel>([&revision] {
    auto child = lume::Text::Build(Options().WithText("x").WithWidth(20.0F).WithHeight(10.0F));
    if (revision == 0) {
      child->SetAlignSelf(lume::AlignItems::kEnd);
    } else if (revision == 1) {
      child->SetAlignSelf(lume::AlignItems::kCenter);
    }
    return lume::Column::Build(Options()
                                   .WithWidth(100.0F)
                                   .WithHeight(50.0F)
                                   .WithAlignItems(lume::AlignItems::kStart)
                                   .WithChildren(lume::Children(child)));
  });
  tree.Mount(panel);
  auto column = lume::test::Cast<lume::Column>(panel->BuiltChild());
  LUME_CHECK(column != nullptr);
  if (column == nullptr) {
    return;
  }
  auto text = lume::test::Cast<lume::Text>(ChildAt(column, 0));
  LUME_CHECK(text != nullptr);
  if (text == nullptr) {
    return;
  }
  tree.Root()->Layout(100.0F, 50.0F);
  LUME_CHECK_EQ(text->Bounds().left, 80.0F);

  revision = 1;
  panel->Rebuild();
  LUME_CHECK_EQ(tree.Build(), std::size_t{1});
  LUME_CHECK(ChildAt(column, 0) == text);
  tree.Root()->Layout(100.0F, 50.0F);
  LUME_CHECK_EQ(text->Bounds().left, 40.0F);

  // Unset align-self in the rebuilt configuration: it must fall back to the
  // parent's AlignItems (kStart) rather than stick at the previous value.
  revision = 2;
  panel->Rebuild();
  LUME_CHECK_EQ(tree.Build(), std::size_t{1});
  LUME_CHECK(ChildAt(column, 0) == text);
  tree.Root()->Layout(100.0F, 50.0F);
  LUME_CHECK_EQ(text->Bounds().left, 0.0F);
  tree.Unmount();
}

LUME_TEST(key_values_are_value_typed_and_do_not_dirty_paint) {
  lume::Key unset;
  lume::Key text_key{"row-1"};
  const lume::Key other_text_key{std::string{"row-1"}};
  const lume::Key index_key = lume::Key::FromIndex(1);
  LUME_CHECK(!unset.IsSet());
  LUME_CHECK(text_key.IsSet());
  LUME_CHECK(text_key == other_text_key);
  LUME_CHECK(text_key != index_key);
  LUME_CHECK(lume::Key{std::int64_t{1}} == index_key);
  LUME_CHECK(lume::Key{std::int64_t{1}} != lume::Key{"1"});
  LUME_CHECK(!BumpedBy([&unset, &text_key] { unset = text_key; }));

  auto tree = lume::WidgetTree();
  auto root = lume::Column::Build(Options().WithKey("root"));
  auto child = lume::Text::Build(Options().WithText("a").WithKey(lume::Key::FromIndex(0)));
  root->AddChild(child);
  tree.Mount(root);
  LUME_CHECK(root->GetKey() == lume::Key{"root"});
  LUME_CHECK(child->GetKey() == lume::Key::FromIndex(0));
  const std::uint64_t tree_before = tree.Generation();
  const std::uint64_t epoch_before = lume::GlobalSceneGeneration().Value();
  child->SetKey("renamed");
  LUME_CHECK(child->GetKey() == lume::Key{"renamed"});
  LUME_CHECK_EQ(tree.Generation(), tree_before);
  LUME_CHECK_EQ(lume::GlobalSceneGeneration().Value(), epoch_before);
  tree.Unmount();
}

}  // namespace

auto main() -> int {
  return lume::test::RunAll();
}
