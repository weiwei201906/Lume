// Incremental bounds refresh: a leaf-dirty Layout only walks the dirty path and
// reflowed siblings, clean unchanged subtrees are skipped, and root resizes /
// first layouts still refresh every bound.
#include "test_support.h"

import std;
import lume;

namespace {

using Options = lume::Widget::Options;

auto MakeFixed(float width, float height) -> std::shared_ptr<lume::Widget> {
  auto widget = std::make_shared<lume::Widget>();
  widget->SetWidth(width);
  widget->SetHeight(height);
  return widget;
}

auto CountTree(const std::shared_ptr<lume::Widget>& widget) -> std::size_t {
  std::size_t count = 1;
  for (const auto& child : widget->Children()) {
    count += CountTree(child);
  }
  return count;
}

LUME_TEST(first_layout_visits_every_node_and_leaf_dirty_skips_clean_subtree) {
  auto root = std::make_shared<lume::Column>();
  root->SetWidth(400.0F);
  root->SetHeight(600.0F);
  auto clean = std::make_shared<lume::Column>();
  constexpr std::size_t kCleanLeaves = 200;
  for (std::size_t index = 0; index < kCleanLeaves; ++index) {
    clean->AddChild(MakeFixed(100.0F, 20.0F));
  }
  auto dirty = MakeFixed(50.0F, 20.0F);
  root->AddChild(dirty);
  root->AddChild(clean);

  const std::size_t total = CountTree(root);
  root->Layout(400.0F, 600.0F);
  const lume::Widget::LayoutStats first = root->LastLayoutStats();
  LUME_CHECK_EQ(first.visited, total);
  LUME_CHECK_EQ(first.skipped_subtrees, std::size_t{0});
  LUME_CHECK_EQ(clean->Children().size(), kCleanLeaves);
  const lume::Rect clean_leaf_before = clean->Children().at(kCleanLeaves - 1)->Bounds();
  LUME_CHECK_EQ(dirty->Bounds().Width(), 50.0F);

  // Leaf-dirty width change: only the root and the dirty leaf are visited; the
  // 201-node clean subtree is skipped as one unit.
  dirty->SetWidth(60.0F);
  root->Layout(400.0F, 600.0F);
  const lume::Widget::LayoutStats leaf_dirty = root->LastLayoutStats();
  LUME_CHECK_EQ(leaf_dirty.visited, std::size_t{2});
  LUME_CHECK_EQ(leaf_dirty.skipped_subtrees, std::size_t{1});
  LUME_CHECK_EQ(dirty->Bounds().Width(), 60.0F);
  LUME_CHECK(clean->Children().at(kCleanLeaves - 1)->Bounds() == clean_leaf_before);

  // A dirty leaf inside the clean subtree walks down to it and reflows the
  // following siblings, but still skips unrelated clean siblings.
  auto dirty_inner = clean->Children().at(0);
  dirty_inner->SetHeight(30.0F);
  root->Layout(400.0F, 600.0F);
  const lume::Widget::LayoutStats inner_dirty = root->LastLayoutStats();
  LUME_CHECK_EQ(inner_dirty.visited, 2 + kCleanLeaves);
  LUME_CHECK_EQ(inner_dirty.skipped_subtrees, std::size_t{1});
  LUME_CHECK_EQ(dirty_inner->Bounds().Height(), 30.0F);
  LUME_CHECK_EQ(clean->Children().at(1)->Bounds().top, 20.0F + 30.0F);
  LUME_CHECK_EQ(clean->Children().at(kCleanLeaves - 1)->Bounds().top,
                20.0F + 30.0F + (static_cast<float>(kCleanLeaves - 2) * 20.0F));
  LUME_CHECK_EQ(dirty->Bounds().Width(), 60.0F);

  // An unchanged Layout takes the idle fast path and reports no work.
  root->Layout(400.0F, 600.0F);
  LUME_CHECK_EQ(root->LastLayoutStats().visited, std::size_t{0});
  LUME_CHECK_EQ(root->LastLayoutStats().skipped_subtrees, std::size_t{0});
}

LUME_TEST(sibling_reflow_and_insert_remove_refresh_bounds) {
  auto root = std::make_shared<lume::Column>();
  root->SetWidth(300.0F);
  root->SetHeight(500.0F);
  auto first = MakeFixed(300.0F, 30.0F);
  auto second = MakeFixed(300.0F, 40.0F);
  auto third = MakeFixed(300.0F, 50.0F);
  root->AddChild(first);
  root->AddChild(second);
  root->AddChild(third);
  root->Layout(300.0F, 500.0F);
  LUME_CHECK_EQ(first->Bounds().top, 0.0F);
  LUME_CHECK_EQ(second->Bounds().top, 30.0F);
  LUME_CHECK_EQ(third->Bounds().top, 70.0F);

  // Removing the middle child moves only the following sibling; the clean
  // first sibling is skipped.
  root->RemoveChild(second);
  root->Layout(300.0F, 500.0F);
  LUME_CHECK_EQ(root->LastLayoutStats().visited, std::size_t{2});
  LUME_CHECK_EQ(root->LastLayoutStats().skipped_subtrees, std::size_t{1});
  LUME_CHECK_EQ(first->Bounds().top, 0.0F);
  LUME_CHECK_EQ(third->Bounds().top, 30.0F);

  // Inserting a new first child moves both existing siblings and visits them.
  auto inserted = MakeFixed(300.0F, 20.0F);
  root->AddChild(inserted);
  root->ReconcileChildren(lume::Children(inserted, first, third));
  root->Layout(300.0F, 500.0F);
  LUME_CHECK_EQ(root->LastLayoutStats().visited, std::size_t{4});
  LUME_CHECK_EQ(root->LastLayoutStats().skipped_subtrees, std::size_t{0});
  LUME_CHECK_EQ(inserted->Bounds().top, 0.0F);
  LUME_CHECK_EQ(first->Bounds().top, 20.0F);
  LUME_CHECK_EQ(third->Bounds().top, 50.0F);

  // Reordering existing children (no remount) updates every moved bound.
  root->ReconcileChildren(lume::Children(third, inserted, first));
  root->Layout(300.0F, 500.0F);
  LUME_CHECK_EQ(root->LastLayoutStats().visited, std::size_t{4});
  LUME_CHECK_EQ(third->Bounds().top, 0.0F);
  LUME_CHECK_EQ(inserted->Bounds().top, 50.0F);
  LUME_CHECK_EQ(first->Bounds().top, 70.0F);
  LUME_CHECK(third->Parent() == root);

  // Removing the leading child moves the two remaining siblings; the removed
  // widget is detached and no longer contributes bounds.
  root->ReconcileChildren(lume::Children(inserted, first));
  root->Layout(300.0F, 500.0F);
  LUME_CHECK_EQ(root->LastLayoutStats().visited, std::size_t{3});
  LUME_CHECK_EQ(root->LastLayoutStats().skipped_subtrees, std::size_t{0});
  LUME_CHECK_EQ(inserted->Bounds().top, 0.0F);
  LUME_CHECK_EQ(first->Bounds().top, 20.0F);
  LUME_CHECK(third->Parent() == nullptr);
  LUME_CHECK(third->Tree() == nullptr);
}

LUME_TEST(deep_origin_change_updates_all_descendants) {
  auto root = std::make_shared<lume::Column>();
  root->SetWidth(400.0F);
  root->SetHeight(400.0F);
  auto spacer = MakeFixed(100.0F, 10.0F);
  auto moving = std::make_shared<lume::Column>();
  auto child_a = MakeFixed(100.0F, 20.0F);
  auto child_b = MakeFixed(100.0F, 20.0F);
  auto child_c = MakeFixed(100.0F, 20.0F);
  moving->AddChild(child_a);
  moving->AddChild(child_b);
  moving->AddChild(child_c);
  auto tail = MakeFixed(100.0F, 10.0F);
  root->AddChild(spacer);
  root->AddChild(moving);
  root->AddChild(tail);
  root->Layout(400.0F, 400.0F);
  LUME_CHECK_EQ(child_a->Bounds().top, 10.0F);
  LUME_CHECK_EQ(child_b->Bounds().top, 30.0F);
  LUME_CHECK_EQ(child_c->Bounds().top, 50.0F);
  LUME_CHECK_EQ(tail->Bounds().top, 70.0F);

  // Moving a container shifts its whole subtree: every descendant's absolute
  // origin changed, so all of them are visited even though only the spacer was
  // dirtied.
  spacer->SetHeight(30.0F);
  root->Layout(400.0F, 400.0F);
  const lume::Widget::LayoutStats moved = root->LastLayoutStats();
  LUME_CHECK_EQ(moved.visited, std::size_t{7});
  LUME_CHECK_EQ(moved.skipped_subtrees, std::size_t{0});
  LUME_CHECK_EQ(child_a->Bounds().top, 30.0F);
  LUME_CHECK_EQ(child_b->Bounds().top, 50.0F);
  LUME_CHECK_EQ(child_c->Bounds().top, 70.0F);
  LUME_CHECK_EQ(tail->Bounds().top, 90.0F);

  // Changing only the last grandchild leaves the earlier clean siblings and
  // the leading spacer untouched and skipped.
  child_c->SetHeight(40.0F);
  root->Layout(400.0F, 400.0F);
  const lume::Widget::LayoutStats deep = root->LastLayoutStats();
  LUME_CHECK_EQ(deep.visited, std::size_t{4});
  LUME_CHECK_EQ(deep.skipped_subtrees, std::size_t{3});
  LUME_CHECK_EQ(child_a->Bounds().top, 30.0F);
  LUME_CHECK_EQ(child_b->Bounds().top, 50.0F);
  LUME_CHECK_EQ(child_c->Bounds().Height(), 40.0F);
  LUME_CHECK_EQ(tail->Bounds().top, 110.0F);
}

LUME_TEST(root_resize_refreshes_every_bound) {
  auto root = std::make_shared<lume::Column>();
  root->SetWidth(200.0F);
  root->SetHeight(200.0F);
  auto column = std::make_shared<lume::Column>();
  auto stretched_a = std::make_shared<lume::Widget>();
  stretched_a->SetHeight(20.0F);
  auto stretched_b = std::make_shared<lume::Widget>();
  stretched_b->SetHeight(20.0F);
  column->AddChild(stretched_a);
  column->AddChild(stretched_b);
  auto direct = std::make_shared<lume::Widget>();
  direct->SetHeight(30.0F);
  root->AddChild(direct);
  root->AddChild(column);
  root->Layout(200.0F, 200.0F);
  LUME_CHECK_EQ(stretched_a->Bounds().Width(), 200.0F);
  LUME_CHECK_EQ(stretched_b->Bounds().Width(), 200.0F);
  LUME_CHECK_EQ(direct->Bounds().Width(), 200.0F);
  LUME_CHECK_EQ(direct->Bounds().top, 0.0F);
  LUME_CHECK_EQ(column->Bounds().top, 30.0F);

  // A root resize (the application updates the root's explicit size and the
  // layout constraints together) forces a full refresh of the subtree,
  // including stretched descendants whose widget-level dirty flags were not set.
  root->SetWidth(320.0F);
  root->SetHeight(260.0F);
  root->Layout(320.0F, 260.0F);
  const lume::Widget::LayoutStats resized = root->LastLayoutStats();
  LUME_CHECK_EQ(resized.visited, CountTree(root));
  LUME_CHECK_EQ(resized.skipped_subtrees, std::size_t{0});
  LUME_CHECK_EQ(root->Bounds().Width(), 320.0F);
  LUME_CHECK_EQ(column->Bounds().Width(), 320.0F);
  LUME_CHECK_EQ(stretched_a->Bounds().Width(), 320.0F);
  LUME_CHECK_EQ(stretched_b->Bounds().Width(), 320.0F);
  LUME_CHECK_EQ(direct->Bounds().Width(), 320.0F);
  LUME_CHECK_EQ(direct->Bounds().top, 0.0F);

  // Shrinking back is likewise a full refresh.
  root->SetWidth(160.0F);
  root->SetHeight(120.0F);
  root->Layout(160.0F, 120.0F);
  LUME_CHECK_EQ(root->LastLayoutStats().visited, CountTree(root));
  LUME_CHECK_EQ(root->LastLayoutStats().skipped_subtrees, std::size_t{0});
  LUME_CHECK_EQ(stretched_a->Bounds().Width(), 160.0F);
  LUME_CHECK_EQ(direct->Bounds().Width(), 160.0F);
  LUME_CHECK_EQ(root->Bounds().Width(), 160.0F);

  // After the resize, an unrelated leaf change is incremental again.
  stretched_a->SetHeight(25.0F);
  root->Layout(160.0F, 120.0F);
  const lume::Widget::LayoutStats after = root->LastLayoutStats();
  LUME_CHECK_EQ(after.visited, std::size_t{4});
  LUME_CHECK_EQ(after.skipped_subtrees, std::size_t{1});
  LUME_CHECK_EQ(stretched_a->Bounds().Height(), 25.0F);
  LUME_CHECK_EQ(stretched_b->Bounds().top, 30.0F + 25.0F);
}

LUME_TEST(text_measure_change_reflows_following_siblings) {
  auto root = std::make_shared<lume::Column>();
  root->SetWidth(400.0F);
  root->SetHeight(200.0F);
  root->SetAlignItems(lume::AlignItems::kStart);
  auto text = lume::Text::Build(Options().WithText("A"));
  auto tail = MakeFixed(100.0F, 10.0F);
  root->AddChild(text);
  root->AddChild(tail);
  root->Layout(400.0F, 200.0F);
  const float small_width = text->Bounds().Width();
  const float small_tail_top = tail->Bounds().top;
  LUME_CHECK(small_tail_top > 0.0F);

  text->SetText("a much longer measured line");
  root->Layout(400.0F, 200.0F);
  const lume::Widget::LayoutStats stats = root->LastLayoutStats();
  // The text's measured width changes while the single-line height (and thus
  // the sibling's position) stays the same; the clean sibling is skipped.
  LUME_CHECK_EQ(stats.visited, std::size_t{2});
  LUME_CHECK_EQ(stats.skipped_subtrees, std::size_t{1});
  LUME_CHECK(text->Bounds().Width() > small_width);
  LUME_CHECK_EQ(tail->Bounds().top, small_tail_top);
}

LUME_TEST(hidden_child_reflows_siblings) {
  auto root = std::make_shared<lume::Column>();
  root->SetWidth(100.0F);
  root->SetHeight(200.0F);
  auto first = MakeFixed(100.0F, 30.0F);
  auto toggled = MakeFixed(100.0F, 40.0F);
  auto tail = MakeFixed(100.0F, 30.0F);
  root->AddChild(first);
  root->AddChild(toggled);
  root->AddChild(tail);
  root->Layout(100.0F, 200.0F);
  LUME_CHECK_EQ(tail->Bounds().top, 70.0F);

  toggled->SetVisible(false);
  root->Layout(100.0F, 200.0F);
  LUME_CHECK_EQ(tail->Bounds().top, 30.0F);
  LUME_CHECK_EQ(first->Bounds().top, 0.0F);
  LUME_CHECK(root->LastLayoutStats().visited < std::size_t{4});

  toggled->SetVisible(true);
  root->Layout(100.0F, 200.0F);
  LUME_CHECK_EQ(tail->Bounds().top, 70.0F);
  LUME_CHECK_EQ(toggled->Bounds().Height(), 40.0F);
}

}  // namespace

auto main() -> int {
  return lume::test::RunAll();
}
