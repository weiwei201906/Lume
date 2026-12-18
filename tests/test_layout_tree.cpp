// LayoutNode tree invariants: index validation, cycle rejection, parent
// bookkeeping, reparenting, and measured (leaf-only) nodes.
import std;
import lume;

namespace {

auto MakeNode() -> std::shared_ptr<lume::LayoutNode> {
  return std::make_shared<lume::LayoutNode>();
}

auto TestInsertValidatesIndex() -> bool {
  auto parent = MakeNode();
  auto first = MakeNode();
  auto second = MakeNode();
  auto third = MakeNode();

  // Insertion positions are in [0, ChildCount()].
  if (parent->InsertChild(first, 1)) {
    return false;
  }
  if (first->Parent() != nullptr || parent->ChildCount() != 0) {
    return false;
  }

  if (!parent->InsertChild(first, 0)) {
    return false;
  }
  if (parent->ChildCount() != 1 || first->Parent() != parent.get()) {
    return false;
  }

  if (parent->InsertChild(second, 5)) {
    return false;
  }
  if (second->Parent() != nullptr || parent->ChildCount() != 1) {
    return false;
  }

  if (!parent->InsertChild(second, 1)) {
    return false;
  }
  // Appending at exactly ChildCount() is valid.
  if (!parent->InsertChild(third, 2)) {
    return false;
  }
  if (parent->ChildCount() != 3 || second->Parent() != parent.get() ||
      third->Parent() != parent.get()) {
    return false;
  }

  // Duplicate and self insertion are refused without changing the tree.
  if (parent->InsertChild(first, 0) || parent->InsertChild(parent, 0)) {
    return false;
  }
  return parent->ChildCount() == 3 && first->Parent() == parent.get();
}

auto TestReparentsAndRemoves() -> bool {
  auto first = MakeNode();
  auto second = MakeNode();
  auto child = MakeNode();

  if (!first->InsertChild(child, 0)) {
    return false;
  }
  if (!second->InsertChild(child, 0)) {
    return false;
  }
  if (first->ChildCount() != 0 || second->ChildCount() != 1 || child->Parent() != second.get()) {
    return false;
  }

  // Removing a foreign child must not detach it from its current parent.
  first->RemoveChild(child);
  if (second->ChildCount() != 1 || child->Parent() != second.get()) {
    return false;
  }

  second->RemoveChild(child);
  if (second->ChildCount() != 0 || child->Parent() != nullptr) {
    return false;
  }
  return first->InsertChild(child, 0) && first->ChildCount() == 1;
}

auto TestRejectsAncestorCycles() -> bool {
  auto first = MakeNode();
  auto second = MakeNode();
  auto third = MakeNode();
  if (!first->InsertChild(second, 0) || !second->InsertChild(third, 0)) {
    return false;
  }

  // third is a descendant of first; inserting first under third closes a cycle.
  if (third->InsertChild(first, 0) || second->InsertChild(first, 0)) {
    return false;
  }
  if (third->ChildCount() != 0 || second->ChildCount() != 1 || first->Parent() != nullptr) {
    return false;
  }

  // Releasing the rejected pair: destroying first clears second's parent even
  // though second and third are still alive.
  first.reset();
  if (second->Parent() != nullptr || third->Parent() != second.get()) {
    return false;
  }

  auto next = MakeNode();
  if (!next->InsertChild(second, 0)) {
    return false;
  }
  return second->Parent() == next.get() && third->Parent() == second.get();
}

auto TestParentClearedOnParentDestruction() -> bool {
  auto child = MakeNode();
  {
    auto parent = MakeNode();
    if (!parent->InsertChild(child, 0) || child->Parent() != parent.get()) {
      return false;
    }
  }
  // The parent is gone; the surviving child must not point at freed memory.
  if (child->Parent() != nullptr) {
    return false;
  }

  auto next = MakeNode();
  if (!next->InsertChild(child, 0)) {
    return false;
  }
  return next->ChildCount() == 1 && child->Parent() == next.get();
}

auto TestChildDestructionDetachesFromParent() -> bool {
  auto parent = MakeNode();
  {
    auto child = MakeNode();
    if (!parent->InsertChild(child, 0) || parent->ChildCount() != 1) {
      return false;
    }
  }
  if (parent->ChildCount() != 0) {
    return false;
  }

  auto replacement = MakeNode();
  if (!parent->InsertChild(replacement, 0)) {
    return false;
  }
  return parent->ChildCount() == 1 && replacement->Parent() == parent.get();
}

auto TestMeasureNodeRejectsChildren() -> bool {
  auto text = MakeNode();
  text->SetMeasureFunction([](float, float) { return lume::Size{10.0F, 10.0F}; });
  auto child = MakeNode();
  if (text->InsertChild(child, 0)) {
    return false;
  }
  if (text->ChildCount() != 0 || child->Parent() != nullptr) {
    return false;
  }

  // Taitank refuses a measure function on a node that already has children;
  // the wrapper must not mark it as a measure node in that case.
  auto parent = MakeNode();
  auto existing = MakeNode();
  auto appended = MakeNode();
  if (!parent->InsertChild(existing, 0)) {
    return false;
  }
  parent->SetMeasureFunction([](float, float) { return lume::Size{10.0F, 10.0F}; });
  if (!parent->InsertChild(appended, 1)) {
    return false;
  }
  return parent->ChildCount() == 2 && appended->Parent() == parent.get();
}

}  // namespace

auto main() -> int {
  const bool ok = TestInsertValidatesIndex() && TestReparentsAndRemoves() &&
                  TestRejectsAncestorCycles() && TestParentClearedOnParentDestruction() &&
                  TestChildDestructionDetachesFromParent() && TestMeasureNodeRejectsChildren();
  if (!ok) {
    return 1;
  }

  std::println("test_layout_tree: ok");
  return 0;
}
