// Incremental Taitank layout (#84): Taitank's cached LayoutImpl recomputes the
// dirty spine, and Lume's selective pixel conversion skips untouched clean
// subtrees instead of running Taitank's unconditional full-tree
// ConvertLayoutResult() pass. These tests check the resulting counters and
// compare incrementally updated trees against freshly built references after
// sibling reflow, insert/remove, visibility, measure changes, and root resize.
#include "test_support.h"

import std;
import lume;

namespace {

using lume::FlexDirection;
using lume::LayoutNode;
using lume::Overflow;

auto MakeNode(float width = std::numeric_limits<float>::quiet_NaN(),
              float height = std::numeric_limits<float>::quiet_NaN())
    -> std::shared_ptr<LayoutNode> {
  auto node = std::make_shared<LayoutNode>();
  node->SetWidth(width);
  node->SetHeight(height);
  return node;
}

auto MakeColumn(float width = std::numeric_limits<float>::quiet_NaN(),
                float height = std::numeric_limits<float>::quiet_NaN())
    -> std::shared_ptr<LayoutNode> {
  auto node = MakeNode(width, height);
  node->SetFlexDirection(FlexDirection::kColumn);
  return node;
}

struct Bounds {
  float left = 0.0F;
  float top = 0.0F;
  float width = 0.0F;
  float height = 0.0F;
};

auto Read(const std::shared_ptr<LayoutNode>& node) -> Bounds {
  return Bounds{node->Left(), node->Top(), node->Width(), node->Height()};
}

auto NearlyEqual(float lhs, float rhs) -> bool {
  return std::fabs(lhs - rhs) <= 1.0e-3F;
}

auto SameBounds(const Bounds& lhs, const Bounds& rhs) -> bool {
  return NearlyEqual(lhs.left, rhs.left) && NearlyEqual(lhs.top, rhs.top) &&
         NearlyEqual(lhs.width, rhs.width) && NearlyEqual(lhs.height, rhs.height);
}

auto Report(const char* label, std::size_t index, const Bounds& actual, const Bounds& expected)
    -> void {
  std::println(stderr,
               "{}: node {} incremental=({}, {}, {}, {}) fresh=({}, {}, {}, {})", label, index,
               actual.left, actual.top, actual.width, actual.height, expected.left, expected.top,
               expected.width, expected.height);
}

// Builds the same tree into `nodes` in pre-order so the two trees can be
// compared node by node after an incremental update and a fresh full pass.
struct Tree {
  std::shared_ptr<LayoutNode> root;
  std::vector<std::shared_ptr<LayoutNode>> nodes;
};

auto Add(Tree& tree, const std::shared_ptr<LayoutNode>& parent,
         const std::shared_ptr<LayoutNode>& child) -> void {
  (void)parent->InsertChild(child, static_cast<std::uint32_t>(parent->ChildCount()));
  tree.nodes.push_back(child);
}

// Root column: a fixed leaf, a nested column with two fixed children, a
// measured node, and a fixed tail. Stage 0 is the initial tree; each later
// stage applies one localized mutation.
//
// Node indices in the initial tree:
//   0 root, 1 first, 2 nested, 3 nested_a, 4 nested_b, 5 text, 6 tail.
auto BuildTree(const std::shared_ptr<float>& measured_width, int stage, bool fresh) -> Tree {
  Tree tree;
  tree.root = MakeColumn(400.0F, 600.0F);
  tree.root->SetAlignItems(lume::AlignItems::kStart);
  tree.nodes.push_back(tree.root);

  auto first = MakeNode(100.0F, 20.0F);
  Add(tree, tree.root, first);

  auto nested = MakeColumn(200.0F, std::numeric_limits<float>::quiet_NaN());
  Add(tree, tree.root, nested);
  auto nested_a = MakeNode(80.0F, 20.0F);
  auto nested_b = MakeNode(80.0F, 30.0F);
  Add(tree, nested, nested_a);
  Add(tree, nested, nested_b);

  auto text = MakeNode();
  auto* measured = measured_width.get();
  text->SetMeasureFunction([measured](float /*max_width*/, float /*max_height*/) -> lume::Size {
    return lume::Size{*measured, 18.0F};
  });
  Add(tree, tree.root, text);

  auto tail = MakeNode(90.0F, 25.0F);
  Add(tree, tree.root, tail);

  if (fresh) {
    if (stage >= 1) {
      first->SetHeight(44.0F);
    }
    if (stage >= 2) {
      nested_b->SetHeight(57.0F);
    }
    if (stage >= 3 && stage < 4) {
      nested->SetVisible(false);
    }
    if (stage >= 4) {
      *measured_width = 123.0F;
    }
    if (stage >= 5) {
      auto inserted = MakeNode(100.0F, 11.0F);
      (void)tree.root->InsertChild(inserted, 1);
      tree.nodes.insert(tree.nodes.begin() + 1, inserted);
    }
    if (stage >= 6) {
      tree.root->RemoveChild(nested);
      std::erase(tree.nodes, nested);
      std::erase(tree.nodes, nested_a);
      std::erase(tree.nodes, nested_b);
    }
    if (stage >= 7) {
      tail->SetPadding(3.0F);
      tail->SetMargin(4.0F);
    }
    if (stage >= 8) {
      tree.root->SetWidth(320.0F);
      tree.root->SetHeight(260.0F);
    }
  }
  return tree;
}

auto ApplyStage(Tree& tree, int stage) -> void {
  if (stage == 1) {
    tree.nodes.at(1)->SetHeight(44.0F);
  } else if (stage == 2) {
    tree.nodes.at(4)->SetHeight(57.0F);
  } else if (stage == 3) {
    tree.nodes.at(2)->SetVisible(false);
  } else if (stage == 4) {
    tree.nodes.at(2)->SetVisible(true);
    // The measured node sits after the nested column and its two children.
    tree.nodes.at(5)->MarkDirty();
  } else if (stage == 5) {
    auto inserted = MakeNode(100.0F, 11.0F);
    (void)tree.root->InsertChild(inserted, 1);
    tree.nodes.insert(tree.nodes.begin() + 1, inserted);
  } else if (stage == 6) {
    // After the stage-5 insertion the nested column moved from index 2 to 3.
    auto nested = tree.nodes.at(3);
    auto nested_a = tree.nodes.at(4);
    auto nested_b = tree.nodes.at(5);
    tree.root->RemoveChild(nested);
    std::erase(tree.nodes, nested);
    std::erase(tree.nodes, nested_a);
    std::erase(tree.nodes, nested_b);
  } else if (stage == 7) {
    auto tail = tree.nodes.back();
    tail->SetPadding(3.0F);
    tail->SetMargin(4.0F);
  }
}

auto VerifyStage(int stage) -> bool {
  auto measured = std::make_shared<float>(60.0F);
  Tree incremental = BuildTree(measured, 0, false);
  incremental.root->Layout(400.0F, 600.0F);

  for (int current = 1; current <= stage && current < 8; ++current) {
    if (current == 4) {
      *measured = 123.0F;
    }
    ApplyStage(incremental, current);
    incremental.root->Layout(400.0F, 600.0F);
  }
  if (stage >= 8) {
    incremental.root->SetWidth(320.0F);
    incremental.root->SetHeight(260.0F);
    incremental.root->Layout(320.0F, 260.0F);
  }

  auto fresh_measured = std::make_shared<float>(60.0F);
  Tree fresh = BuildTree(fresh_measured, stage, true);
  fresh.root->Layout(stage >= 8 ? 320.0F : 400.0F, stage >= 8 ? 260.0F : 600.0F);

  if (incremental.nodes.size() != fresh.nodes.size()) {
    std::println(stderr, "stage {}: node count {} != {}", stage, incremental.nodes.size(),
                 fresh.nodes.size());
    return false;
  }
  bool ok = true;
  for (std::size_t index = 0; index < incremental.nodes.size(); ++index) {
    const Bounds actual = Read(incremental.nodes.at(index));
    const Bounds expected = Read(fresh.nodes.at(index));
    if (!SameBounds(actual, expected)) {
      Report("incremental_matches_fresh", index, actual, expected);
      ok = false;
    }
  }
  return ok;
}

}  // namespace

LUME_TEST(leaf_dirty_layout_skips_clean_subtree_conversion) {
  auto root = MakeColumn(400.0F, 600.0F);
  auto clean = MakeColumn(400.0F, 300.0F * 20.0F);
  constexpr std::size_t kCleanLeaves = 300;
  // LayoutNode does not own its children; the test keeps them alive the way a
  // Widget does through its shared_ptr children_. Without this vector each
  // local leaf would be destroyed at the end of its loop iteration and detach
  // from `clean`, leaving a single child instead of 300.
  std::vector<std::shared_ptr<LayoutNode>> clean_leaves;
  clean_leaves.reserve(kCleanLeaves);
  auto last_clean_leaf = std::shared_ptr<LayoutNode>{};
  for (std::size_t index = 0; index < kCleanLeaves; ++index) {
    auto leaf = MakeNode(100.0F, 20.0F);
    last_clean_leaf = leaf;
    clean_leaves.push_back(leaf);
    (void)clean->InsertChild(leaf, static_cast<std::uint32_t>(clean->ChildCount()));
  }
  auto dirty = MakeNode(50.0F, 20.0F);
  (void)root->InsertChild(clean, 0);
  (void)root->InsertChild(dirty, 1);
  const std::size_t total_nodes = 2 + kCleanLeaves + 1;

  root->Layout(400.0F, 600.0F);
  const lume::LayoutNode::LayoutStats first = root->LastLayoutStats();
  LUME_CHECK_EQ(first.recomputed, total_nodes);
  LUME_CHECK_EQ(first.converted, total_nodes);
  LUME_CHECK_EQ(first.skipped_subtrees, std::size_t{0});
  LUME_CHECK_EQ(clean->Top(), 0.0F);
  LUME_CHECK_EQ(dirty->Top(), 300.0F * 20.0F);

  // A dirty leaf after the clean subtree: only the root and the dirty leaf are
  // recomputed; the conversion pass visits the clean subtree root, sees that
  // nothing changed, and skips its 300 leaves as one unit.
  dirty->SetHeight(30.0F);
  root->Layout(400.0F, 600.0F);
  const lume::LayoutNode::LayoutStats leaf_dirty = root->LastLayoutStats();
  LUME_CHECK_EQ(leaf_dirty.recomputed, std::size_t{2});
  LUME_CHECK_EQ(leaf_dirty.converted, std::size_t{3});
  LUME_CHECK_EQ(leaf_dirty.skipped_subtrees, std::size_t{1});
  LUME_CHECK_EQ(dirty->Height(), 30.0F);
  LUME_CHECK_EQ(clean->Top(), 0.0F);
  LUME_CHECK_EQ(clean->Height(), 300.0F * 20.0F);

  // Widening the dirty leaf keeps the same clean-subtree skip.
  dirty->SetWidth(70.0F);
  root->Layout(400.0F, 600.0F);
  const lume::LayoutNode::LayoutStats width_dirty = root->LastLayoutStats();
  LUME_CHECK_EQ(width_dirty.recomputed, std::size_t{2});
  LUME_CHECK_EQ(width_dirty.converted, std::size_t{3});
  LUME_CHECK_EQ(width_dirty.skipped_subtrees, std::size_t{1});
  LUME_CHECK_EQ(dirty->Width(), 70.0F);

  // A dirty leaf inside the clean column recomputes the root, the clean column
  // and that leaf. Taitank's alignment pass rewrites the raw position of every
  // direct child of the recomputed column, so conversion visits those 300
  // leaves, but every clean leaf whose geometry did not change is skipped and
  // none of their (empty) subtrees is entered. The unrelated root-level leaf is
  // skipped as one unit too.
  last_clean_leaf->SetHeight(35.0F);
  root->Layout(400.0F, 600.0F);
  const lume::LayoutNode::LayoutStats inner_dirty = root->LastLayoutStats();
  LUME_CHECK_EQ(inner_dirty.recomputed, std::size_t{3});
  LUME_CHECK_EQ(inner_dirty.converted, total_nodes);
  LUME_CHECK_EQ(inner_dirty.skipped_subtrees, kCleanLeaves);
  LUME_CHECK_EQ(last_clean_leaf->Height(), 35.0F);
  LUME_CHECK_EQ(dirty->Top(), 300.0F * 20.0F);
  LUME_CHECK_EQ(last_clean_leaf->Top(), (kCleanLeaves - 1) * 20.0F);

  // Repeating the same Layout with no dirty nodes does not recompute Taitank
  // layout and skips even the root's children.
  root->Layout(400.0F, 600.0F);
  const lume::LayoutNode::LayoutStats idle = root->LastLayoutStats();
  LUME_CHECK_EQ(idle.recomputed, std::size_t{0});
  LUME_CHECK_EQ(idle.converted, std::size_t{1});
  LUME_CHECK_EQ(idle.skipped_subtrees, std::size_t{1});
}

LUME_TEST(root_resize_recomputes_every_node) {
  auto root = MakeColumn(300.0F, 400.0F);
  auto column = MakeColumn(std::numeric_limits<float>::quiet_NaN(), 200.0F);
  auto stretched_a = MakeNode(std::numeric_limits<float>::quiet_NaN(), 20.0F);
  auto stretched_b = MakeNode(std::numeric_limits<float>::quiet_NaN(), 20.0F);
  (void)column->InsertChild(stretched_a, 0);
  (void)column->InsertChild(stretched_b, 1);
  (void)root->InsertChild(column, 0);
  const std::size_t total_nodes = 4;

  root->Layout(300.0F, 400.0F);
  LUME_CHECK_EQ(stretched_a->Width(), 300.0F);
  LUME_CHECK_EQ(stretched_b->Width(), 300.0F);

  root->SetWidth(160.0F);
  root->Layout(160.0F, 400.0F);
  const lume::LayoutNode::LayoutStats resized = root->LastLayoutStats();
  LUME_CHECK_EQ(resized.recomputed, total_nodes);
  LUME_CHECK_EQ(resized.converted, total_nodes);
  LUME_CHECK_EQ(resized.skipped_subtrees, std::size_t{0});
  LUME_CHECK_EQ(stretched_a->Width(), 160.0F);
  LUME_CHECK_EQ(stretched_b->Width(), 160.0F);
  LUME_CHECK_EQ(column->Width(), 160.0F);

  // After a resize, a localized height change still reflows this small column:
  // Taitank's alignment pass rewrites the moved second leaf's cached position
  // as well as the changed first leaf, so every node reports new layout here.
  // The clean-subtree skip is exercised by the large test above.
  stretched_a->SetHeight(25.0F);
  root->Layout(160.0F, 400.0F);
  const lume::LayoutNode::LayoutStats after = root->LastLayoutStats();
  LUME_CHECK_EQ(after.recomputed, total_nodes);
  LUME_CHECK(after.converted <= total_nodes);
  LUME_CHECK(after.skipped_subtrees < total_nodes);
  LUME_CHECK_EQ(stretched_b->Top(), 25.0F);
}

LUME_TEST(incremental_layout_matches_fresh_layout) {
  bool ok = true;
  for (int stage = 1; stage <= 8; ++stage) {
    if (!VerifyStage(stage)) {
      std::println(stderr, "incremental_matches_fresh_layout failed at stage {}", stage);
      ok = false;
    }
  }
  LUME_CHECK(ok);
}

LUME_TEST(overflow_scroll_measures_content_with_unbounded_height) {
  // A scroll-container node keeps its definite viewport height while its
  // flexible-height content is measured at its natural height. This is the
  // layout foundation ScrollView builds on.
  auto viewport = MakeColumn(300.0F, 200.0F);
  viewport->SetOverflow(Overflow::kScroll);
  auto content = MakeColumn(std::numeric_limits<float>::quiet_NaN(),
                            std::numeric_limits<float>::quiet_NaN());
  auto row_a = MakeNode(std::numeric_limits<float>::quiet_NaN(), 30.0F);
  auto row_b = MakeNode(std::numeric_limits<float>::quiet_NaN(), 30.0F);
  auto row_c = MakeNode(std::numeric_limits<float>::quiet_NaN(), 30.0F);
  (void)content->InsertChild(row_a, 0);
  (void)content->InsertChild(row_b, 1);
  (void)content->InsertChild(row_c, 2);
  (void)viewport->InsertChild(content, 0);

  viewport->Layout(300.0F, 200.0F);
  LUME_CHECK_EQ(viewport->Height(), 200.0F);
  LUME_CHECK_EQ(content->Height(), 90.0F);
  LUME_CHECK_EQ(content->Width(), 300.0F);
  LUME_CHECK_EQ(row_c->Top(), 60.0F);

  // Growing the content past the viewport does not shrink it back to the
  // viewport height: the content keeps its unbounded natural height.
  row_c->SetHeight(120.0F);
  viewport->Layout(300.0F, 200.0F);
  LUME_CHECK_EQ(content->Height(), 180.0F);
  LUME_CHECK_EQ(viewport->Height(), 200.0F);

  // Toggling back to visible overflow restores bounded content measurement.
  viewport->SetOverflow(Overflow::kVisible);
  viewport->Layout(300.0F, 200.0F);
  LUME_CHECK(content->Height() <= 200.0F);
}

auto main() -> int {
  return lume::test::RunAll();
}
