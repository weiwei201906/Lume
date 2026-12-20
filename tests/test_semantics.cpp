// Accessibility semantics foundations (#71): SemanticRole labels, values,
// hints, bounds, focus/hover/disabled/selected state, supported actions, tree
// shape, hidden/excluded subtrees, Options/UpdateFrom configuration, and the
// documented fact that no OS screen-reader bridge is wired (the snapshot is the
// data such a bridge would consume).
#include "test_support.h"

import std;
import lume;

namespace {

auto MakePointer(lume::PointerAction action, float x, float y) -> lume::PointerEvent {
  lume::PointerEvent event;
  event.action = action;
  event.button = lume::PointerButton::kLeft;
  event.x = x;
  event.y = y;
  return event;
}

auto HasAction(const lume::SemanticsNode& node, lume::SemanticAction action) -> bool {
  return lume::HasSemanticAction(node.actions, action);
}

auto HasFlag(const lume::SemanticsNode& node, lume::SemanticFlag flag) -> bool {
  return lume::HasSemanticFlag(node.flags, flag);
}

LUME_TEST(snapshot_exposes_roles_labels_bounds_focus_and_actions) {
  auto root = std::make_shared<lume::Column>();
  root->SetWidth(400.0F);
  root->SetHeight(400.0F);
  root->SetAlignItems(lume::AlignItems::kStart);

  auto button = std::make_shared<lume::Button>("Save");
  button->SetWidth(120.0F);
  button->SetHeight(44.0F);
  int clicks = 0;
  button->SetOnClick([&clicks] { ++clicks; });

  // A callback-less Button is disabled.
  auto disabled = std::make_shared<lume::Button>("Disabled");
  disabled->SetWidth(120.0F);
  disabled->SetHeight(44.0F);

  auto text = std::make_shared<lume::Text>("Hello", 18.0F);
  auto field = std::make_shared<lume::TextField>("Name");
  field->SetWidth(160.0F);
  field->SetText("Ada");

  auto custom = std::make_shared<lume::Widget>();
  custom->SetWidth(100.0F);
  custom->SetHeight(30.0F);
  custom->SetFocusable(true);
  custom->SetOnClick([] {});
  custom->SetSemanticRole(lume::SemanticRole::kButton);
  custom->SetSemanticLabel("Custom action");

  root->AddChild(button);
  root->AddChild(disabled);
  root->AddChild(text);
  root->AddChild(field);
  root->AddChild(custom);

  lume::WidgetTree tree;
  tree.Mount(root);
  root->Layout(400.0F, 400.0F);

  lume::SemanticsSnapshot snapshot = tree.Semantics();
  // Pre-order: root, then the five children in insertion order.
  LUME_CHECK_EQ(snapshot.nodes.size(), std::size_t{6});
  LUME_CHECK(!snapshot.Empty());

  const lume::SemanticsNode* root_node = snapshot.Find(root.get());
  LUME_CHECK(root_node != nullptr);
  if (root_node != nullptr) {
    LUME_CHECK(root_node->role == lume::SemanticRole::kGeneric);
    LUME_CHECK(root_node->label.empty());
    LUME_CHECK(root_node->widget == root.get());
    LUME_CHECK(root_node->children == (std::vector<std::size_t>{1, 2, 3, 4, 5}));
    LUME_CHECK(root_node->bounds == root->Bounds());
    LUME_CHECK(!HasAction(*root_node, lume::SemanticAction::kTap));
    LUME_CHECK(!HasFlag(*root_node, lume::SemanticFlag::kFocusable));
  }

  const lume::SemanticsNode* save = snapshot.Find(button.get());
  LUME_CHECK(save != nullptr);
  if (save != nullptr) {
    LUME_CHECK(save->role == lume::SemanticRole::kButton);
    LUME_CHECK_EQ(save->label, "Save");
    LUME_CHECK_EQ(save->value, "");
    LUME_CHECK(save->bounds == button->Bounds());
    LUME_CHECK(save->bounds.Width() == 120.0F);
    LUME_CHECK_EQ(save->children.size(), std::size_t{0});
    LUME_CHECK(HasAction(*save, lume::SemanticAction::kTap));
    LUME_CHECK(!HasAction(*save, lume::SemanticAction::kFocus));
    LUME_CHECK(!HasFlag(*save, lume::SemanticFlag::kDisabled));
    LUME_CHECK(!HasFlag(*save, lume::SemanticFlag::kFocused));
    LUME_CHECK(!HasFlag(*save, lume::SemanticFlag::kHovered));
  }

  const lume::SemanticsNode* off = snapshot.Find(disabled.get());
  LUME_CHECK(off != nullptr);
  if (off != nullptr) {
    LUME_CHECK(off->role == lume::SemanticRole::kButton);
    LUME_CHECK_EQ(off->label, "Disabled");
    LUME_CHECK(HasFlag(*off, lume::SemanticFlag::kDisabled));
    LUME_CHECK(!HasAction(*off, lume::SemanticAction::kTap));
  }

  const lume::SemanticsNode* title = snapshot.Find(text.get());
  LUME_CHECK(title != nullptr);
  if (title != nullptr) {
    LUME_CHECK(title->role == lume::SemanticRole::kText);
    LUME_CHECK_EQ(title->label, "Hello");
    LUME_CHECK(title->actions == lume::SemanticAction::kNone);
    LUME_CHECK(title->bounds == text->Bounds());
  }

  const lume::SemanticsNode* input = snapshot.Find(field.get());
  LUME_CHECK(input != nullptr);
  if (input != nullptr) {
    LUME_CHECK(input->role == lume::SemanticRole::kTextField);
    LUME_CHECK_EQ(input->label, "Name");
    LUME_CHECK_EQ(input->hint, "Name");
    LUME_CHECK_EQ(input->value, "Ada");
    LUME_CHECK(HasFlag(*input, lume::SemanticFlag::kFocusable));
    LUME_CHECK(HasAction(*input, lume::SemanticAction::kTap));
    LUME_CHECK(HasAction(*input, lume::SemanticAction::kFocus));
    LUME_CHECK(HasAction(*input, lume::SemanticAction::kSetText));
    LUME_CHECK(!HasFlag(*input, lume::SemanticFlag::kDisabled));
  }

  const lume::SemanticsNode* explicit_node = snapshot.Find(custom.get());
  LUME_CHECK(explicit_node != nullptr);
  if (explicit_node != nullptr) {
    LUME_CHECK(explicit_node->role == lume::SemanticRole::kButton);
    LUME_CHECK_EQ(explicit_node->label, "Custom action");
    LUME_CHECK(HasFlag(*explicit_node, lume::SemanticFlag::kFocusable));
    LUME_CHECK(HasAction(*explicit_node, lume::SemanticAction::kFocus));
    LUME_CHECK(HasAction(*explicit_node, lume::SemanticAction::kTap));
  }

  // Focus is reflected on the focused node only. A Button is not focusable by
  // default; the focusable custom widget is.
  custom->RequestFocus();
  snapshot = tree.Semantics();
  const lume::SemanticsNode* focused = snapshot.Find(custom.get());
  LUME_CHECK(focused != nullptr && HasFlag(*focused, lume::SemanticFlag::kFocused));
  save = snapshot.Find(button.get());
  LUME_CHECK(save != nullptr && !HasFlag(*save, lume::SemanticFlag::kFocused));

  // Focus moves to the TextField (focusable) and updates both nodes.
  field->RequestFocus();
  snapshot = tree.Semantics();
  input = snapshot.Find(field.get());
  LUME_CHECK(input != nullptr && HasFlag(*input, lume::SemanticFlag::kFocused));
  focused = snapshot.Find(custom.get());
  LUME_CHECK(focused != nullptr && !HasFlag(*focused, lume::SemanticFlag::kFocused));

  // Hovering the Button reports kHovered on it and not on the other nodes.
  LUME_CHECK(tree.DispatchPointer(MakePointer(lume::PointerAction::kMove, 20.0F, 20.0F)));
  snapshot = tree.Semantics();
  save = snapshot.Find(button.get());
  LUME_CHECK(save != nullptr && HasFlag(*save, lume::SemanticFlag::kHovered));
  input = snapshot.Find(field.get());
  LUME_CHECK(input != nullptr && !HasFlag(*input, lume::SemanticFlag::kHovered));
  LUME_CHECK(tree.Hovered() == button);
  LUME_CHECK_EQ(clicks, 0);

  // Unmounting yields an empty snapshot.
  tree.Unmount();
  LUME_CHECK(tree.Semantics().Empty());
  const lume::WidgetTree empty_tree;
  LUME_CHECK(empty_tree.Semantics().Empty());
}

LUME_TEST(hidden_and_excluded_subtrees_are_omitted) {
  auto root = std::make_shared<lume::Column>();
  root->SetWidth(400.0F);
  root->SetHeight(300.0F);
  root->SetAlignItems(lume::AlignItems::kStart);

  auto visible = std::make_shared<lume::Text>("Visible", 16.0F);
  auto hidden = std::make_shared<lume::Text>("Hidden", 16.0F);
  hidden->SetVisible(false);
  auto hidden_parent = std::make_shared<lume::Widget>();
  hidden_parent->SetWidth(100.0F);
  hidden_parent->SetHeight(30.0F);
  hidden_parent->SetVisible(false);
  auto hidden_descendant = std::make_shared<lume::Text>("Under hidden parent", 16.0F);
  hidden_parent->AddChild(hidden_descendant);

  auto excluded = std::make_shared<lume::Widget>();
  excluded->SetWidth(100.0F);
  excluded->SetHeight(30.0F);
  excluded->SetSemanticRole(lume::SemanticRole::kNone);
  auto excluded_child = std::make_shared<lume::Text>("Under excluded parent", 16.0F);
  excluded->AddChild(excluded_child);

  root->AddChild(visible);
  root->AddChild(hidden);
  root->AddChild(hidden_parent);
  root->AddChild(excluded);

  lume::WidgetTree tree;
  tree.Mount(root);
  root->Layout(400.0F, 300.0F);

  lume::SemanticsSnapshot snapshot = tree.Semantics();
  // Only the root and the visible Text contribute; hidden and kNone subtrees
  // (including their descendants) are omitted and the root's child list is
  // re-indexed.
  LUME_CHECK_EQ(snapshot.nodes.size(), std::size_t{2});
  LUME_CHECK(snapshot.Find(root.get()) != nullptr);
  LUME_CHECK(snapshot.Find(visible.get()) != nullptr);
  LUME_CHECK(snapshot.Find(hidden.get()) == nullptr);
  LUME_CHECK(snapshot.Find(hidden_parent.get()) == nullptr);
  LUME_CHECK(snapshot.Find(hidden_descendant.get()) == nullptr);
  LUME_CHECK(snapshot.Find(excluded.get()) == nullptr);
  LUME_CHECK(snapshot.Find(excluded_child.get()) == nullptr);
  const lume::SemanticsNode* root_node = snapshot.Find(root.get());
  LUME_CHECK(root_node != nullptr && root_node->children == (std::vector<std::size_t>{1}));
  const lume::SemanticsNode* visible_node = snapshot.Find(visible.get());
  LUME_CHECK(visible_node != nullptr && visible_node->label == "Visible");

  // kNone on an ancestor hides the whole subtree; clearing it brings the
  // ancestor and its descendants back.
  excluded->SetSemanticRole(lume::SemanticRole::kGeneric);
  excluded->SetSemanticLabel("Group");
  snapshot = tree.Semantics();
  LUME_CHECK_EQ(snapshot.nodes.size(), std::size_t{4});
  LUME_CHECK(snapshot.Find(excluded.get()) != nullptr);
  LUME_CHECK(snapshot.Find(excluded_child.get()) != nullptr);
  const lume::SemanticsNode* group = snapshot.Find(excluded.get());
  LUME_CHECK(group != nullptr && group->children == (std::vector<std::size_t>{3}));
  const lume::SemanticsNode* child = snapshot.Find(excluded_child.get());
  LUME_CHECK(child != nullptr && child->label == "Under excluded parent");

  // Hiding the root hides the entire snapshot.
  root->SetVisible(false);
  LUME_CHECK(tree.Semantics().Empty());
  root->SetVisible(true);
  root->Layout(400.0F, 300.0F);
  LUME_CHECK_EQ(tree.Semantics().nodes.size(), std::size_t{4});
}

LUME_TEST(options_and_reconcile_carry_semantics) {
  auto root = std::make_shared<lume::Widget>();
  root->SetWidth(300.0F);
  root->SetHeight(200.0F);
  auto old_child = std::make_shared<lume::Widget>();
  old_child->SetWidth(100.0F);
  old_child->SetHeight(40.0F);
  root->AddChild(old_child);
  lume::WidgetTree tree;
  tree.Mount(root);
  root->Layout(300.0F, 200.0F);

  // Semantics setters never mark paint dirty.
  const std::uint64_t before = lume::GlobalSceneGeneration().Value();
  old_child->SetSemanticLabel("Setting");
  old_child->SetSemanticRole(lume::SemanticRole::kGroup);
  old_child->SetSemanticFlags(lume::SemanticFlag::kSelected | lume::SemanticFlag::kChecked);
  old_child->SetSemanticActions(lume::SemanticAction::kHover);
  LUME_CHECK_EQ(lume::GlobalSceneGeneration().Value(), before);

  old_child->SetFocusable(true);
  old_child->RequestFocus();
  LUME_CHECK(!tree.DispatchPointer(MakePointer(lume::PointerAction::kMove, 20.0F, 20.0F)));
  lume::SemanticsSnapshot snapshot = tree.Semantics();
  const lume::SemanticsNode* node = snapshot.Find(old_child.get());
  LUME_CHECK(node != nullptr);
  if (node != nullptr) {
    LUME_CHECK(node->role == lume::SemanticRole::kGroup);
    LUME_CHECK_EQ(node->label, "Setting");
    LUME_CHECK(node->actions == (lume::SemanticAction::kHover | lume::SemanticAction::kFocus));
    LUME_CHECK(HasFlag(*node, lume::SemanticFlag::kFocusable));
    LUME_CHECK(HasFlag(*node, lume::SemanticFlag::kFocused));
    LUME_CHECK(HasFlag(*node, lume::SemanticFlag::kHovered));
    LUME_CHECK(HasFlag(*node, lume::SemanticFlag::kSelected));
    LUME_CHECK(HasFlag(*node, lume::SemanticFlag::kChecked));
    LUME_CHECK(!HasFlag(*node, lume::SemanticFlag::kDisabled));
  }

  // Rebuilding with a fresh same-type widget reconciles onto the retained node;
  // UpdateFrom copies the semantic configuration, so the retaining node's
  // snapshot has the rebuilt label/role/flags/actions while focus and hover
  // state remain attached to the retained node.
  auto fresh = lume::Widget::Options()
                   .WithWidth(100.0F)
                   .WithHeight(40.0F)
                   .WithFocusable(true)
                   .WithSemanticLabel("Rebuilt")
                   .WithSemanticRole(lume::SemanticRole::kButton)
                   .WithSemanticFlags(lume::SemanticFlag::kChecked)
                   .WithSemanticActions(lume::SemanticAction::kTap | lume::SemanticAction::kDrag)
                   .Build();
  root->ReconcileChildren({fresh});
  LUME_CHECK(root->Children().size() == 1 && root->Children().front() == old_child);
  snapshot = tree.Semantics();
  node = snapshot.Find(old_child.get());
  LUME_CHECK(node != nullptr);
  if (node != nullptr) {
    LUME_CHECK(node->role == lume::SemanticRole::kButton);
    LUME_CHECK_EQ(node->label, "Rebuilt");
    LUME_CHECK(HasAction(*node, lume::SemanticAction::kTap));
    LUME_CHECK(HasAction(*node, lume::SemanticAction::kDrag));
    LUME_CHECK(HasAction(*node, lume::SemanticAction::kFocus));
    LUME_CHECK(!HasAction(*node, lume::SemanticAction::kHover));
    LUME_CHECK(HasFlag(*node, lume::SemanticFlag::kChecked));
    LUME_CHECK(!HasFlag(*node, lume::SemanticFlag::kSelected));
    LUME_CHECK(HasFlag(*node, lume::SemanticFlag::kFocused));
    LUME_CHECK(HasFlag(*node, lume::SemanticFlag::kHovered));
  }
  tree.Unmount();
}

LUME_TEST(gesture_detector_and_button_expose_derived_semantics) {
  auto root = std::make_shared<lume::Column>();
  root->SetWidth(300.0F);
  root->SetHeight(200.0F);
  auto detector = std::make_shared<lume::GestureDetector>();
  detector->SetWidth(120.0F);
  detector->SetHeight(60.0F);
  detector->SetOnTap([] {});
  detector->SetOnDragUpdate([](float, float) {});
  auto button = std::make_shared<lume::Button>("Go");
  button->SetOnClick([] {});
  button->SetOnHover([](bool) {});
  root->AddChild(detector);
  root->AddChild(button);
  lume::WidgetTree tree;
  tree.Mount(root);
  root->Layout(300.0F, 200.0F);

  const lume::SemanticsSnapshot snapshot = tree.Semantics();
  const lume::SemanticsNode* gesture = snapshot.Find(detector.get());
  LUME_CHECK(gesture != nullptr);
  if (gesture != nullptr) {
    LUME_CHECK(HasAction(*gesture, lume::SemanticAction::kTap));
    LUME_CHECK(HasAction(*gesture, lume::SemanticAction::kDrag));
    LUME_CHECK(!HasAction(*gesture, lume::SemanticAction::kFocus));
  }
  const lume::SemanticsNode* go = snapshot.Find(button.get());
  LUME_CHECK(go != nullptr);
  if (go != nullptr) {
    LUME_CHECK(go->role == lume::SemanticRole::kButton);
    LUME_CHECK_EQ(go->label, "Go");
    LUME_CHECK(HasAction(*go, lume::SemanticAction::kTap));
    LUME_CHECK(!HasFlag(*go, lume::SemanticFlag::kDisabled));
  }

  // A TextField's semantics value tracks the committed text, not preedit.
  auto field = std::make_shared<lume::TextField>("Search");
  field->SetText("query");
  root->AddChild(field);
  root->Layout(300.0F, 200.0F);
  auto with_field = tree.Semantics();
  const lume::SemanticsNode* input = with_field.Find(field.get());
  LUME_CHECK(input != nullptr && input->value == "query");
  field->SetPreedit("draft");
  with_field = tree.Semantics();
  input = with_field.Find(field.get());
  LUME_CHECK(input != nullptr && input->value == "query");
  LUME_CHECK(input != nullptr && input->hint == "Search");
}

LUME_TEST(semantics_from_a_foreign_thread_is_rejected) {
  auto root = std::make_shared<lume::Text>("Threaded", 16.0F);
  lume::WidgetTree tree;
  tree.Mount(root);
  root->Layout(100.0F, 40.0F);
  LUME_CHECK_EQ(tree.Semantics().nodes.size(), std::size_t{1});
  const std::size_t violations_before = tree.ThreadViolations();
  lume::SemanticsSnapshot foreign;
  std::thread worker([&tree, &foreign] { foreign = tree.Semantics(); });
  worker.join();
  LUME_CHECK(foreign.Empty());
  LUME_CHECK(tree.ThreadViolations() > violations_before);
}

}  // namespace

auto main() -> int {
  return lume::test::RunAll();
}
