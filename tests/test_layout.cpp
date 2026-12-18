#include "test_support.h"

import std;
import lume;

namespace {

LUME_TEST(basic_layout) {
  auto root = std::make_shared<lume::Column>();
  root->SetWidth(400.0F);
  root->SetHeight(300.0F);
  root->SetPadding(10.0F);
  root->SetAlignItems(lume::AlignItems::kStart);

  auto child = std::make_shared<lume::Widget>();
  child->SetWidth(100.0F);
  child->SetHeight(50.0F);
  root->AddChild(child);

  root->Layout(400.0F, 300.0F);

  const lume::Rect& bounds = child->Bounds();
  LUME_CHECK_EQ(bounds.left, 10.0F);
  LUME_CHECK_EQ(bounds.top, 10.0F);
  LUME_CHECK_EQ(bounds.Width(), 100.0F);
  LUME_CHECK_EQ(bounds.Height(), 50.0F);

  child->SetWidth(80.0F);
  root->Layout(400.0F, 300.0F);
  LUME_CHECK_EQ(child->Bounds().Width(), 80.0F);
}

LUME_TEST(nested_dirty_propagation) {
  auto root = std::make_shared<lume::Column>();
  root->SetWidth(400.0F);
  root->SetHeight(300.0F);
  root->SetAlignItems(lume::AlignItems::kStart);

  auto middle = std::make_shared<lume::Column>();
  auto leaf = std::make_shared<lume::Widget>();
  leaf->SetWidth(40.0F);
  leaf->SetHeight(20.0F);
  middle->AddChild(leaf);
  root->AddChild(middle);

  root->Layout(400.0F, 300.0F);
  LUME_CHECK_EQ(leaf->Bounds().Width(), 40.0F);

  // An idle layout after the first pass must still see changes made deep in
  // the tree: the dirty flag has to propagate through every ancestor.
  leaf->SetWidth(70.0F);
  root->Layout(400.0F, 300.0F);
  LUME_CHECK_EQ(leaf->Bounds().Width(), 70.0F);
}

}  // namespace

auto main() -> int {
  return lume::test::RunAll();
}
