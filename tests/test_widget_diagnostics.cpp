// Rejected-child diagnostics (#78, D-04), retained BuildableWidget shell
// children (#86, D-12), and RTTI-free reconciliation identity (#85, D-11).
#include "test_support.h"

import std;
import lume;

namespace {

using Options = lume::Widget::Options;

auto ChildAt(const std::shared_ptr<lume::Widget>& parent, std::size_t index)
    -> std::shared_ptr<lume::Widget> {
  if (parent == nullptr || index >= parent->Children().size()) {
    return nullptr;
  }
  return parent->Children().at(index);
}

// Stateless parent driven by a builder. Every Rebuild() produces a fresh
// subtree, so only reconciliation can retain children.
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

// Small custom leaf used to build foreign-parent, duplicate, and type-matching
// cases.
class TypedBox : public lume::Widget {
 public:
  explicit TypedBox(std::string name) : name_(std::move(name)) {
    SetWidth(40.0F);
    SetHeight(20.0F);
  }

  [[nodiscard]] auto TypeId() const noexcept -> const void* override {
    return TypeTag<TypedBox>();
  }

  [[nodiscard]] auto Name() const noexcept -> const std::string& {
    return name_;
  }

 private:
  std::string name_;
};

// A different custom type with its own tag; same-key same-position entries of
// this type must not reuse a retained TypedBox.
class OtherBox : public lume::Widget {
 public:
  OtherBox() {
    SetWidth(40.0F);
    SetHeight(20.0F);
  }

  [[nodiscard]] auto TypeId() const noexcept -> const void* override {
    return TypeTag<OtherBox>();
  }
};

class DecoratedStateful;

class DecoratedState : public lume::State<DecoratedStateful> {
 protected:
  auto Build() -> std::shared_ptr<lume::Widget> override {
    return lume::Text::Build(Options().WithText("built").WithKey("built"));
  }
};

// A StatefulWidget whose constructor attaches a child. BuildableWidget owns
// its children through Build(), so a fresh shell's attached child cannot be
// adopted when the shell is reused. It used to be discarded silently with the
// shell; reconciliation now diagnoses it like any other invalid child entry.
class DecoratedStateful : public lume::StatefulWidget {
 public:
  DecoratedStateful() {
    SetWidth(80.0F);
    SetHeight(30.0F);
    AddChild(std::make_shared<TypedBox>("attached"));
  }

  [[nodiscard]] auto TypeId() const noexcept -> const void* override {
    return TypeTag<DecoratedStateful>();
  }

 private:
  auto CreateState() -> std::unique_ptr<lume::StateBase> override {
    return std::make_unique<DecoratedState>();
  }
};

// A plain (non-buildable) custom container that attaches a child in its
// constructor; reconciliation adopts and retains such children as before.
class PlainHost : public lume::Widget {
 public:
  PlainHost() {
    SetWidth(80.0F);
    SetHeight(30.0F);
    AddChild(std::make_shared<TypedBox>("plain"));
  }

  [[nodiscard]] auto TypeId() const noexcept -> const void* override {
    return TypeTag<PlainHost>();
  }
};

LUME_TEST(invalid_child_entries_are_rejected_and_counted) {
  auto tree = lume::WidgetTree();
  auto root = std::make_shared<lume::Column>();
  root->SetWidth(200.0F);
  root->SetHeight(200.0F);
  auto parent = std::make_shared<lume::Column>();
  auto existing = std::make_shared<TypedBox>("existing");
  parent->AddChild(existing);
  root->AddChild(parent);
  auto other_owner = std::make_shared<lume::Column>();
  auto foreign = std::make_shared<TypedBox>("foreign");
  other_owner->AddChild(foreign);
  tree.Mount(root);

  LUME_CHECK_EQ(parent->InvalidChildAttempts(), std::size_t{0});
  LUME_CHECK_EQ(parent->InvalidChildWarnings(), std::size_t{0});
  LUME_CHECK_EQ(tree.InvalidChildAttempts(), std::size_t{0});
  LUME_CHECK_EQ(tree.InvalidChildWarnings(), std::size_t{0});

  const auto check_rejected = [&](std::vector<std::shared_ptr<lume::Widget>> desired,
                                  std::size_t expected_count, std::string_view reason) {
    const std::size_t attempts_before = parent->InvalidChildAttempts();
    bool threw = false;
    try {
      parent->ReconcileChildren(std::move(desired));
    } catch (const std::invalid_argument& error) {
      threw = std::string_view{error.what()}.contains(reason);
    }
    // Debug builds surface the programming error; release builds count and
    // log it instead.
    LUME_CHECK_EQ(threw, lume::WidgetTree::BuildErrorsPropagate());
    LUME_CHECK_EQ(parent->InvalidChildAttempts(), attempts_before + expected_count);
  };

  // Null entry.
  check_rejected({nullptr}, 1, "null=1");
  // This widget itself.
  check_rejected({parent}, 1, "self=1");
  // An ancestor (the mounted root).
  check_rejected({root}, 1, "ancestor=1");
  // A widget already owned by another parent: never stolen here (AddChild is
  // the reparenting API).
  check_rejected({foreign}, 1, "foreign_parent=1");
  LUME_CHECK(foreign->ParentRaw() == other_owner.get());
  // A duplicate pointer. Returning the existing child once is valid reorder
  // input; listing it twice is rejected, and the child stays attached once.
  check_rejected({existing, existing}, 1, "duplicate=1");
  LUME_CHECK_EQ(parent->Children().size(), std::size_t{1});
  LUME_CHECK(parent->Children().front() == existing);

  // One call mixing every kind produces one diagnostic naming every reason.
  check_rejected({nullptr, parent, root, foreign, existing, existing}, 5,
                 "null=1, self=1, ancestor=1, foreign_parent=1, duplicate=1");

  // Several rejected entries still produce only the first rate-limited
  // warning for this widget; the counters keep every entry.
  LUME_CHECK_EQ(parent->InvalidChildWarnings(), std::size_t{1});
  LUME_CHECK_EQ(tree.InvalidChildWarnings(), std::size_t{1});
  LUME_CHECK_EQ(tree.InvalidChildAttempts(), parent->InvalidChildAttempts());
  LUME_CHECK_EQ(tree.InvalidChildAttempts(), std::size_t{10});
  LUME_CHECK_EQ(parent->Children().size(), std::size_t{1});
  LUME_CHECK(parent->Children().front() == existing);

  // A valid call that only returns the existing child for reordering is not a
  // rejection and keeps the tree unchanged.
  const std::size_t attempts_before = parent->InvalidChildAttempts();
  parent->ReconcileChildren({existing});
  LUME_CHECK_EQ(parent->InvalidChildAttempts(), attempts_before);
  LUME_CHECK(parent->Children().front() == existing);
  LUME_CHECK(root->Children().front() == parent);

  // AddChild keeps its reparenting contract: the foreign child moves over
  // without a diagnostic.
  parent->AddChild(foreign);
  LUME_CHECK_EQ(parent->Children().size(), std::size_t{2});
  LUME_CHECK(foreign->ParentRaw() == parent.get());
  LUME_CHECK(other_owner->Children().empty());
  LUME_CHECK_EQ(parent->InvalidChildAttempts(), attempts_before);
  tree.Unmount();
}

LUME_TEST(invalid_child_warning_is_rate_limited_but_every_entry_is_counted) {
  auto tree = lume::WidgetTree();
  auto root = std::make_shared<lume::Column>();
  root->SetWidth(100.0F);
  root->SetHeight(100.0F);
  auto parent = std::make_shared<lume::Column>();
  root->AddChild(parent);
  tree.Mount(root);

  const auto reject_once = [&] {
    try {
      parent->ReconcileChildren({nullptr});
    } catch (const std::invalid_argument&) {  // NOLINT(bugprone-empty-catch)
      // Expected in debug builds; the counters are updated before the throw.
    }
  };

  // First rejected entry warns; entries 2..64 are counted silently.
  for (int attempt = 0; attempt < 64; ++attempt) {
    reject_once();
  }
  LUME_CHECK_EQ(parent->InvalidChildAttempts(), std::size_t{64});
  LUME_CHECK_EQ(parent->InvalidChildWarnings(), std::size_t{1});
  LUME_CHECK_EQ(tree.InvalidChildAttempts(), std::size_t{64});
  LUME_CHECK_EQ(tree.InvalidChildWarnings(), std::size_t{1});

  // The next warning is emitted at entry 65: at most one per interval, never
  // one per rebuild/frame.
  reject_once();
  LUME_CHECK_EQ(parent->InvalidChildAttempts(), std::size_t{65});
  LUME_CHECK_EQ(parent->InvalidChildWarnings(), std::size_t{2});
  LUME_CHECK_EQ(tree.InvalidChildWarnings(), std::size_t{2});
  LUME_CHECK_EQ(lume::Widget::kInvalidChildWarningInterval, std::size_t{64});
  tree.Unmount();
}

LUME_TEST(buildable_shell_attached_children_are_diagnosed_not_silently_dropped) {
  auto tree = lume::WidgetTree();
  auto panel = std::make_shared<Panel>([] {
    return lume::Column::Build(Options().WithWidth(200.0F).WithHeight(200.0F).WithChildren(
        lume::Children(std::make_shared<DecoratedStateful>())));
  });
  tree.Mount(panel);
  auto column = lume::test::Cast<lume::Column>(panel->BuiltChild());
  LUME_CHECK(column != nullptr);
  if (column == nullptr) {
    return;
  }
  auto retained = lume::test::Cast<DecoratedStateful>(ChildAt(column, 0));
  LUME_CHECK(retained != nullptr);
  if (retained == nullptr) {
    return;
  }
  // First mount: the StatefulWidget's own build replaces its constructor
  // children with the built subtree (normal BuildableWidget ownership).
  LUME_CHECK_EQ(retained->Children().size(), std::size_t{1});
  auto built = retained->BuiltChild();
  LUME_CHECK(built != nullptr);
  LUME_CHECK_EQ(column->InvalidChildAttempts(), std::size_t{0});

  // Rebuild the parent: the matched fresh DecoratedStateful shell carries a
  // constructor-attached child. It cannot be adopted into the retained
  // StatefulWidget, so it is reported instead of silently dropped.
  panel->Rebuild();
  bool threw = false;
  try {
    (void)tree.Build();
  } catch (const std::invalid_argument& error) {
    threw = std::string_view{error.what()}.contains("attached_children_on_buildable_shell=1");
  }
  LUME_CHECK_EQ(threw, lume::WidgetTree::BuildErrorsPropagate());
  LUME_CHECK(ChildAt(column, 0) == retained);
  LUME_CHECK_EQ(retained->Children().size(), std::size_t{1});
  LUME_CHECK(retained->BuiltChild() == built);
  LUME_CHECK_EQ(column->InvalidChildAttempts(), std::size_t{1});
  LUME_CHECK_EQ(column->InvalidChildWarnings(), std::size_t{1});
  LUME_CHECK_EQ(tree.InvalidChildAttempts(), std::size_t{1});
  LUME_CHECK_EQ(tree.InvalidChildWarnings(), std::size_t{1});
  if (lume::WidgetTree::BuildErrorsPropagate()) {
    LUME_CHECK(!tree.BuildFailed());
  } else {
    // Release: the attached shell child is counted, warned about and dropped;
    // this is a diagnosed invalid-child entry, not a latched build error.
    LUME_CHECK(!tree.BuildFailed());
    LUME_CHECK(tree.BuildError().empty());
  }
  tree.Unmount();
}

LUME_TEST(plain_container_shell_children_are_still_preserved) {
  auto tree = lume::WidgetTree();
  auto panel = std::make_shared<Panel>([] {
    return lume::Column::Build(Options().WithWidth(200.0F).WithHeight(100.0F).WithChildren(
        lume::Children(std::make_shared<PlainHost>())));
  });
  tree.Mount(panel);
  auto column = lume::test::Cast<lume::Column>(panel->BuiltChild());
  LUME_CHECK(column != nullptr);
  if (column == nullptr) {
    return;
  }
  auto host = lume::test::Cast<PlainHost>(ChildAt(column, 0));
  LUME_CHECK(host != nullptr);
  if (host == nullptr) {
    return;
  }
  auto child = ChildAt(host, 0);
  LUME_CHECK(child != nullptr);
  LUME_CHECK_EQ(host->Children().size(), std::size_t{1});

  // A plain container adopts and reconciles the shell's constructor children,
  // so the retained host and its child both survive rebuilds.
  for (int rebuild = 0; rebuild < 2; ++rebuild) {
    panel->Rebuild();
    LUME_CHECK_EQ(tree.Build(), std::size_t{1});
    LUME_CHECK(ChildAt(column, 0) == host);
    LUME_CHECK(ChildAt(host, 0) == child);
    LUME_CHECK_EQ(host->Children().size(), std::size_t{1});
  }
  LUME_CHECK_EQ(column->InvalidChildAttempts(), std::size_t{0});
  LUME_CHECK_EQ(tree.InvalidChildAttempts(), std::size_t{0});
  tree.Unmount();
}

LUME_TEST(type_ids_are_per_type_and_reconciliation_matches_on_them) {
  auto box_a = std::make_shared<TypedBox>("a");
  auto box_b = std::make_shared<TypedBox>("b");
  auto widget = std::make_shared<lume::Widget>();
  auto column = std::make_shared<lume::Column>();
  auto row = std::make_shared<lume::Row>();
  auto spacer = std::make_shared<lume::Spacer>();
  auto text = std::make_shared<lume::Text>("t");
  auto button = std::make_shared<lume::Button>("b");
  auto field = std::make_shared<lume::TextField>();
  auto stateful = std::make_shared<DecoratedStateful>();
  auto panel = std::make_shared<Panel>([] { return std::shared_ptr<lume::Widget>{}; });

  // The address of the per-type static tag is stable for a type.
  LUME_CHECK(box_a->TypeId() == lume::Widget::TypeTag<TypedBox>());
  LUME_CHECK(box_a->TypeId() == box_b->TypeId());
  LUME_CHECK(widget->TypeId() == lume::Widget::TypeTag<lume::Widget>());
  LUME_CHECK(column->TypeId() == lume::Widget::TypeTag<lume::Column>());
  LUME_CHECK(row->TypeId() == lume::Widget::TypeTag<lume::Row>());
  LUME_CHECK(spacer->TypeId() == lume::Widget::TypeTag<lume::Spacer>());
  LUME_CHECK(text->TypeId() == lume::Widget::TypeTag<lume::Text>());
  LUME_CHECK(button->TypeId() == lume::Widget::TypeTag<lume::Button>());
  LUME_CHECK(field->TypeId() == lume::Widget::TypeTag<lume::TextField>());
  LUME_CHECK(stateful->TypeId() == lume::Widget::TypeTag<DecoratedStateful>());
  LUME_CHECK(panel->TypeId() == lume::Widget::TypeTag<Panel>());

  // Distinct types never share a tag, including Row vs Column and custom vs
  // plain Widget.
  LUME_CHECK(column->TypeId() != row->TypeId());
  LUME_CHECK(column->TypeId() != widget->TypeId());
  LUME_CHECK(box_a->TypeId() != widget->TypeId());
  LUME_CHECK(box_a->TypeId() != column->TypeId());
  LUME_CHECK(box_a->TypeId() != lume::Widget::TypeTag<OtherBox>());
  LUME_CHECK(button->TypeId() != lume::Widget::TypeTag<lume::Text>());

  // IsBuildable() replaces dynamic_cast for the children contract.
  LUME_CHECK(!widget->IsBuildable());
  LUME_CHECK(!column->IsBuildable());
  LUME_CHECK(!text->IsBuildable());
  LUME_CHECK(stateful->IsBuildable());
  LUME_CHECK(panel->IsBuildable());

  // Matching reuses only the same TypeId, even with the same key and position:
  // Column -> Row at the same key remounts (a plain Widget-based type check
  // would treat both as the same type), and only Column -> Column reuses.
  auto tree = lume::WidgetTree();
  int revision = 0;
  auto parent = std::make_shared<Panel>([&revision] {
    std::shared_ptr<lume::Widget> child;
    if (revision == 1) {
      child = lume::Row::Build(Options().WithKey("slot").WithWidth(40.0F).WithHeight(20.0F));
    } else {
      child = lume::Column::Build(Options().WithKey("slot").WithWidth(40.0F).WithHeight(20.0F));
    }
    return lume::Column::Build(
        Options().WithWidth(100.0F).WithHeight(100.0F).WithChildren(lume::Children(child)));
  });
  tree.Mount(parent);
  auto container = lume::test::Cast<lume::Column>(parent->BuiltChild());
  LUME_CHECK(container != nullptr);
  if (container == nullptr) {
    return;
  }
  auto first = ChildAt(container, 0);
  LUME_CHECK(lume::test::Cast<lume::Column>(first) != nullptr);

  // Same type + key: reused.
  revision = 0;
  parent->Rebuild();
  LUME_CHECK_EQ(tree.Build(), std::size_t{1});
  LUME_CHECK(ChildAt(container, 0) == first);

  // Different type + same key: remounted as a Row.
  revision = 1;
  parent->Rebuild();
  LUME_CHECK_EQ(tree.Build(), std::size_t{1});
  auto second = ChildAt(container, 0);
  LUME_CHECK(second != first);
  LUME_CHECK(lume::test::Cast<lume::Row>(second) != nullptr);
  LUME_CHECK(lume::test::Cast<lume::Column>(second) == nullptr);

  // Back to Column: it must not reuse the retained Row either.
  revision = 2;
  parent->Rebuild();
  LUME_CHECK_EQ(tree.Build(), std::size_t{1});
  auto third = ChildAt(container, 0);
  LUME_CHECK(third != second);
  LUME_CHECK(third != first);
  LUME_CHECK(lume::test::Cast<lume::Column>(third) != nullptr);
  tree.Unmount();
}

}  // namespace

auto main() -> int {
  return lume::test::RunAll();
}
