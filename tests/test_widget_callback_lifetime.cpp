// Callback lifetime across retained reconciliation (#75, D-01).
//
// A custom widget that installs a click callback in its constructor with
// `[this]` must keep that callback on the retained object when a parent
// rebuilds. The old UpdateFrom() copied the fresh shell's callback onto the
// retained instance and then destroyed the shell, so the next click called a
// closure whose `this` was a destroyed object. Declarative callbacks supplied
// through Widget::Options are refreshed by the new build; callbacks set
// directly on a widget survive rebuilds that do not declare one.
#include "test_support.h"

import std;
import lume;

namespace {

using Options = lume::Widget::Options;

auto MakePointer(lume::PointerAction action, float x, float y) -> lume::PointerEvent {
  lume::PointerEvent event;
  event.action = action;
  event.button = lume::PointerButton::kLeft;
  event.x = x;
  event.y = y;
  return event;
}

auto MakeChar(char32_t character) -> lume::KeyEvent {
  lume::KeyEvent event;
  event.action = lume::KeyAction::kChar;
  event.character = character;
  return event;
}

auto MakeKey(lume::KeyCode code) -> lume::KeyEvent {
  lume::KeyEvent event;
  event.action = lume::KeyAction::kDown;
  event.code = code;
  return event;
}

void Click(lume::WidgetTree& tree, float x, float y) {
  (void)tree.DispatchPointer(MakePointer(lume::PointerAction::kDown, x, y));
  (void)tree.DispatchPointer(MakePointer(lume::PointerAction::kUp, x, y));
}

auto ChildAt(const std::shared_ptr<lume::Widget>& parent, std::size_t index)
    -> std::shared_ptr<lume::Widget> {
  if (parent == nullptr || index >= parent->Children().size()) {
    return nullptr;
  }
  return parent->Children().at(index);
}

// Stateless parent driven by a builder. Every Rebuild() asks for a completely
// fresh subtree, so children survive only through reconciliation.
class Panel : public lume::StatelessWidget {
 public:
  explicit Panel(std::function<std::shared_ptr<lume::Widget>()> builder_fn)
      : builder_(std::move(builder_fn)) {}

  void Rebuild() {
    MarkNeedsBuild();
  }

  [[nodiscard]] auto TypeId() const noexcept -> const void* override {
    return TypeTag<Panel>();
  }

 protected:
  auto Build() -> std::shared_ptr<lume::Widget> override {
    return builder_();
  }

 private:
  std::function<std::shared_ptr<lume::Widget>()> builder_;
};

// Installs its click callback in the constructor, capturing the object's own
// `this` and mutating a member. The old reconciliation copied that closure
// from each fresh shell onto the retained instance and then destroyed the
// shell; after a rebuild, clicks either crashed or incremented the dead
// shell's member instead of this retained object's.
class ClickCounter : public lume::Widget {
 public:
  ClickCounter() {
    SetWidth(120.0F);
    SetHeight(40.0F);
    SetOnClick([this] { ++clicks_; });
  }

  [[nodiscard]] auto TypeId() const noexcept -> const void* override {
    return TypeTag<ClickCounter>();
  }

  [[nodiscard]] auto Clicks() const noexcept -> int {
    return clicks_;
  }

 private:
  int clicks_ = 0;
};

// Nested custom container: it adds a child in its constructor and also owns a
// `[this]` click callback of its own, so clicks can land on either object.
class ClickHost : public lume::Widget {
 public:
  ClickHost() {
    SetWidth(200.0F);
    SetHeight(120.0F);
    AddChild(std::make_shared<ClickCounter>());
    SetOnClick([this] { ++clicks_; });
  }

  [[nodiscard]] auto TypeId() const noexcept -> const void* override {
    return TypeTag<ClickHost>();
  }

  [[nodiscard]] auto Clicks() const noexcept -> int {
    return clicks_;
  }

 private:
  int clicks_ = 0;
};

// Wires its callback in OnUpdate() against the retained object's own `this`
// from configuration carried by the shell. This is the supported way for a
// custom widget to refresh a per-build callback without capturing the shell.
class OnUpdateClicker : public lume::Widget {
 public:
  explicit OnUpdateClicker(int step) : step_(step) {
    SetWidth(100.0F);
    SetHeight(30.0F);
  }

  [[nodiscard]] auto TypeId() const noexcept -> const void* override {
    return TypeTag<OnUpdateClicker>();
  }

  [[nodiscard]] auto Step() const noexcept -> int {
    return step_;
  }

  [[nodiscard]] auto Clicks() const noexcept -> int {
    return clicks_;
  }

 protected:
  void OnMount() override {
    Widget::OnMount();
    // Initial wiring for the first mount; OnUpdate() refreshes it on reuse.
    SetOnClick([this] { clicks_ += step_; });
  }

  void UpdateFrom(const lume::Widget& next) override {
    Widget::UpdateFrom(next);
    // RTTI-free build: reconciliation matched the same Widget::TypeId().
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-static-cast-downcast)
    step_ = static_cast<const OnUpdateClicker&>(next).step_;
  }

  void OnUpdate(const lume::Widget& next) override {
    Widget::OnUpdate(next);
    // RTTI-free build: OnUpdate runs on a retained widget of the same type.
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-static-cast-downcast)
    step_ = static_cast<const OnUpdateClicker&>(next).step_;
    // `this` is the retained object, never the fresh shell.
    SetOnClick([this] { clicks_ += step_; });
  }

 private:
  int step_ = 1;
  int clicks_ = 0;
};

LUME_TEST(constructor_this_callbacks_stay_on_the_retained_object_across_rebuilds) {
  auto tree = lume::WidgetTree();
  auto panel = std::make_shared<Panel>([] {
    auto host = std::make_shared<ClickHost>();
    return lume::Column::Build(
        Options().WithWidth(200.0F).WithHeight(200.0F).WithChildren(lume::Children(host)));
  });
  tree.Mount(panel);
  auto column = lume::test::Cast<lume::Column>(panel->BuiltChild());
  LUME_CHECK(column != nullptr);
  if (column == nullptr) {
    return;
  }
  auto host = lume::test::Cast<ClickHost>(ChildAt(column, 0));
  LUME_CHECK(host != nullptr);
  if (host == nullptr) {
    return;
  }
  auto counter = lume::test::Cast<ClickCounter>(ChildAt(host, 0));
  LUME_CHECK(counter != nullptr);
  if (counter == nullptr) {
    return;
  }
  tree.Root()->Layout(200.0F, 200.0F);

  // Baseline clicks: the child callback on its own area, the host callback on
  // the part of the host outside the child.
  Click(tree, 10.0F, 10.0F);
  LUME_CHECK_EQ(counter->Clicks(), 1);
  LUME_CHECK_EQ(host->Clicks(), 0);
  Click(tree, 10.0F, 80.0F);
  LUME_CHECK_EQ(counter->Clicks(), 1);
  LUME_CHECK_EQ(host->Clicks(), 1);

  // Rebuild the parent several times. Each build constructs a fresh host and
  // child whose constructors install new `[this]` callbacks; reconciliation
  // must keep the retained objects and their own callbacks.
  for (int rebuild = 0; rebuild < 3; ++rebuild) {
    panel->Rebuild();
    LUME_CHECK_EQ(tree.Build(), std::size_t{1});
    tree.Root()->Layout(200.0F, 200.0F);
    LUME_CHECK(ChildAt(column, 0) == host);
    LUME_CHECK(ChildAt(host, 0) == counter);
    for (int click = 0; click < 3; ++click) {
      Click(tree, 10.0F, 10.0F);
    }
    Click(tree, 10.0F, 80.0F);
    LUME_CHECK_EQ(counter->Clicks(), 1 + ((rebuild + 1) * 3));
    LUME_CHECK_EQ(host->Clicks(), 1 + (rebuild + 1));
  }
  tree.Unmount();
}

LUME_TEST(on_update_wires_callbacks_against_the_retained_object) {
  auto tree = lume::WidgetTree();
  int revision = 0;
  auto panel = std::make_shared<Panel>([&revision] {
    return lume::Column::Build(Options().WithWidth(120.0F).WithHeight(80.0F).WithChildren(
        lume::Children(std::make_shared<OnUpdateClicker>(revision == 0 ? 1 : 5))));
  });
  tree.Mount(panel);
  auto column = lume::test::Cast<lume::Column>(panel->BuiltChild());
  LUME_CHECK(column != nullptr);
  if (column == nullptr) {
    return;
  }
  auto clicker = lume::test::Cast<OnUpdateClicker>(ChildAt(column, 0));
  LUME_CHECK(clicker != nullptr);
  if (clicker == nullptr) {
    return;
  }
  tree.Root()->Layout(120.0F, 80.0F);
  Click(tree, 10.0F, 10.0F);
  LUME_CHECK_EQ(clicker->Clicks(), 1);

  revision = 1;
  panel->Rebuild();
  LUME_CHECK_EQ(tree.Build(), std::size_t{1});
  LUME_CHECK(ChildAt(column, 0) == clicker);
  LUME_CHECK_EQ(clicker->Step(), 5);
  tree.Root()->Layout(120.0F, 80.0F);
  Click(tree, 10.0F, 10.0F);
  LUME_CHECK_EQ(clicker->Clicks(), 6);
  tree.Unmount();
}

LUME_TEST(text_field_build_callbacks_refresh_while_imperative_callbacks_survive) {
  auto tree = lume::WidgetTree();
  int revision = 0;
  int first_changes = 0;
  int second_changes = 0;
  int submits = 0;
  auto panel = std::make_shared<Panel>([&] {
    auto options = Options().WithKey("field").WithPlaceholder("name");
    if (revision == 0) {
      options = options.WithOnChanged([&first_changes](std::string_view) { ++first_changes; });
    } else if (revision == 1 || revision == 3) {
      options = options.WithOnChanged([&second_changes](std::string_view) { ++second_changes; })
                    .WithOnSubmit([&submits](std::string_view) { ++submits; });
    }
    return lume::Column::Build(Options().WithWidth(200.0F).WithHeight(44.0F).WithChildren(
        lume::Children(lume::TextField::Build(options))));
  });
  tree.Mount(panel);
  auto column = lume::test::Cast<lume::Column>(panel->BuiltChild());
  LUME_CHECK(column != nullptr);
  if (column == nullptr) {
    return;
  }
  auto field = lume::test::Cast<lume::TextField>(ChildAt(column, 0));
  LUME_CHECK(field != nullptr);
  if (field == nullptr) {
    return;
  }
  tree.Root()->Layout(200.0F, 44.0F);
  field->RequestFocus();

  LUME_CHECK(tree.DispatchKey(MakeChar(U'a')));
  LUME_CHECK_EQ(first_changes, 1);
  LUME_CHECK_EQ(second_changes, 0);

  // Build-declared callbacks are refreshed by the rebuilt TextField.
  revision = 1;
  panel->Rebuild();
  LUME_CHECK_EQ(tree.Build(), std::size_t{1});
  LUME_CHECK(ChildAt(column, 0) == field);
  LUME_CHECK(tree.DispatchKey(MakeChar(U'b')));
  LUME_CHECK_EQ(first_changes, 1);
  LUME_CHECK_EQ(second_changes, 1);
  LUME_CHECK(tree.DispatchKey(MakeKey(lume::KeyCode::kEnter)));
  LUME_CHECK_EQ(submits, 1);

  // An imperative callback installed on the retained field survives a rebuild
  // whose fresh configuration declares no callback for that slot.
  int imperative_changes = 0;
  field->SetOnChanged([&imperative_changes](std::string_view) { ++imperative_changes; });
  revision = 2;
  panel->Rebuild();
  LUME_CHECK_EQ(tree.Build(), std::size_t{1});
  LUME_CHECK(ChildAt(column, 0) == field);
  LUME_CHECK(tree.DispatchKey(MakeChar(U'c')));
  LUME_CHECK_EQ(imperative_changes, 1);
  LUME_CHECK_EQ(first_changes, 1);
  LUME_CHECK_EQ(second_changes, 1);

  // A later build that declares on_changed again replaces the retained
  // callback with the declarative one.
  revision = 3;
  panel->Rebuild();
  LUME_CHECK_EQ(tree.Build(), std::size_t{1});
  LUME_CHECK(ChildAt(column, 0) == field);
  LUME_CHECK(tree.DispatchKey(MakeChar(U'd')));
  LUME_CHECK_EQ(imperative_changes, 1);
  LUME_CHECK_EQ(second_changes, 2);
  tree.Unmount();
}

}  // namespace

auto main() -> int {
  return lume::test::RunAll();
}
