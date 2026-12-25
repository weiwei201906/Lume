// ScrollView (#77): vertical content is measured at its natural height inside
// a definite-height clipped viewport, the scroll offset clamps to
// [0, content - viewport], and paint, hit testing, and drag input all use the
// same shifted child bounds.
#include "test_support.h"

import std;
import lume;

namespace {

using Options = lume::Widget::Options;

struct Fixture {
  std::shared_ptr<std::array<int, 3>> clicks;
  std::shared_ptr<lume::Column> content;
  std::shared_ptr<lume::ScrollView> scroll;
  std::vector<std::shared_ptr<lume::Widget>> rows;
};

auto MakeFixture() -> Fixture {
  Fixture fixture;
  fixture.clicks = std::make_shared<std::array<int, 3>>();
  fixture.clicks->fill(0);
  for (int index = 0; index < 3; ++index) {
    auto row = Options()
                   .WithWidth(200.0F)
                   .WithHeight(60.0F)
                   .WithBackground(lume::Color::FromRgba8(
                       static_cast<std::uint8_t>(30 + index * 60), 40, 50))
                   .WithOnClick([clicks = fixture.clicks, index] { ++(*clicks)[index]; })
                   .Build();
    fixture.rows.push_back(row);
  }
  fixture.content = lume::Column::Build(
      Options().WithWidth(200.0F).WithChildren(lume::Children(fixture.rows[0], fixture.rows[1],
                                                               fixture.rows[2])));
  fixture.scroll = lume::ScrollView::Build(
      Options().WithWidth(200.0F).WithHeight(100.0F).WithChildren(lume::Children(fixture.content)));
  return fixture;
}

auto Pointer(lume::PointerAction action, float x, float y) -> lume::PointerEvent {
  lume::PointerEvent event;
  event.action = action;
  event.x = x;
  event.y = y;
  return event;
}

void Click(lume::WidgetTree& tree, float x, float y) {
  (void)tree.DispatchPointer(Pointer(lume::PointerAction::kDown, x, y));
  (void)tree.DispatchPointer(Pointer(lume::PointerAction::kUp, x, y));
}

auto CountRectsAtTop(const lume::Frame& frame, float top) -> std::size_t {
  std::size_t count = 0;
  for (const lume::RenderCommand& command : frame.commands) {
    if (command.type == lume::RenderCommandType::kRect && command.rect.top == top) {
      ++count;
    }
  }
  return count;
}

LUME_TEST(layout_measures_natural_height_and_offset_shifts_bounds) {
  Fixture fixture = MakeFixture();
  fixture.scroll->Layout(200.0F, 100.0F);

  // The viewport keeps its definite height while the content is measured at
  // its natural 3 x 60 height.
  LUME_CHECK_EQ(fixture.scroll->Bounds().Height(), 100.0F);
  LUME_CHECK_EQ(fixture.content->Bounds().Height(), 180.0F);
  LUME_CHECK_EQ(fixture.content->Bounds().Width(), 200.0F);
  LUME_CHECK_EQ(fixture.content->Bounds().top, 0.0F);
  LUME_CHECK_EQ(fixture.rows[0]->Bounds().top, 0.0F);
  LUME_CHECK_EQ(fixture.rows[1]->Bounds().top, 60.0F);
  LUME_CHECK_EQ(fixture.rows[2]->Bounds().top, 120.0F);
  LUME_CHECK_EQ(fixture.scroll->ContentHeight(), 180.0F);
  LUME_CHECK_EQ(fixture.scroll->MaxScrollOffset(), 80.0F);
  LUME_CHECK_EQ(fixture.scroll->ScrollOffset(), 0.0F);

  // Negative and beyond-end offsets clamp.
  fixture.scroll->SetScrollOffset(-10.0F);
  LUME_CHECK_EQ(fixture.scroll->ScrollOffset(), 0.0F);
  fixture.scroll->SetScrollOffset(1000.0F);
  LUME_CHECK_EQ(fixture.scroll->ScrollOffset(), 80.0F);
  fixture.scroll->ScrollBy(-30.0F);
  LUME_CHECK_EQ(fixture.scroll->ScrollOffset(), 50.0F);

  // The scroll offset shifts the content and its descendants' absolute
  // bounds; Taitank's relative layout stays the same.
  fixture.scroll->Layout(200.0F, 100.0F);
  LUME_CHECK_EQ(fixture.scroll->Bounds().top, 0.0F);
  LUME_CHECK_EQ(fixture.content->Bounds().top, -50.0F);
  LUME_CHECK_EQ(fixture.rows[0]->Bounds().top, -50.0F);
  LUME_CHECK_EQ(fixture.rows[1]->Bounds().top, 10.0F);
  LUME_CHECK_EQ(fixture.rows[2]->Bounds().top, 70.0F);

  // Paint emits the viewport clip and paints each row at its shifted top.
  lume::Frame frame;
  frame.viewport = {200.0F, 100.0F};
  frame.BeginPass(lume::Frame::kCommandBudgetDefault);
  {
    lume::PaintContext context(frame);
    fixture.scroll->PaintTree(context);
  }
  bool saw_clip = false;
  for (const lume::RenderCommand& command : frame.commands) {
    if (command.type == lume::RenderCommandType::kClipRect) {
      saw_clip = true;
      LUME_CHECK_EQ(command.rect.left, 0.0F);
      LUME_CHECK_EQ(command.rect.top, 0.0F);
      LUME_CHECK_EQ(command.rect.right, 200.0F);
      LUME_CHECK_EQ(command.rect.bottom, 100.0F);
    }
  }
  LUME_CHECK(saw_clip);
  LUME_CHECK(CountRectsAtTop(frame, -50.0F) > 0);
  LUME_CHECK(CountRectsAtTop(frame, 10.0F) > 0);
  LUME_CHECK(CountRectsAtTop(frame, 70.0F) > 0);

  // The first frame type and last type bracket the subtree with Save/Restore.
  LUME_CHECK(!frame.commands.empty());
  if (!frame.commands.empty()) {
    LUME_CHECK(frame.commands.front().type == lume::RenderCommandType::kSave);
    LUME_CHECK(frame.commands.back().type == lume::RenderCommandType::kRestore);
  }
}

LUME_TEST(hit_testing_follows_the_scroll_offset) {
  Fixture fixture = MakeFixture();
  lume::WidgetTree tree;
  tree.Mount(fixture.scroll);
  fixture.scroll->Layout(200.0F, 100.0F);

  Click(tree, 10.0F, 10.0F);
  LUME_CHECK_EQ((*fixture.clicks)[0], 1);
  LUME_CHECK_EQ((*fixture.clicks)[1], 0);

  fixture.scroll->SetScrollOffset(60.0F);
  fixture.scroll->Layout(200.0F, 100.0F);
  LUME_CHECK_EQ(fixture.rows[0]->Bounds().top, -60.0F);
  LUME_CHECK_EQ(fixture.rows[1]->Bounds().top, 0.0F);
  LUME_CHECK_EQ(fixture.rows[2]->Bounds().top, 60.0F);

  // The point that hit row 0 before the scroll now hits row 1.
  Click(tree, 10.0F, 10.0F);
  LUME_CHECK_EQ((*fixture.clicks)[0], 1);
  LUME_CHECK_EQ((*fixture.clicks)[1], 1);
  // Row 2 is now inside the viewport at 60..120 and can be hit.
  Click(tree, 10.0F, 80.0F);
  LUME_CHECK_EQ((*fixture.clicks)[2], 1);
  // Points outside the clipped viewport hit nothing, even when the shifted
  // content bounds still extend below it.
  LUME_CHECK(fixture.scroll->HitTest({10.0F, 130.0F}) == nullptr);
  tree.Unmount();
}

LUME_TEST(drag_scrolls_and_cancels_the_pending_click) {
  Fixture fixture = MakeFixture();
  lume::WidgetTree tree;
  tree.Mount(fixture.scroll);
  fixture.scroll->Layout(200.0F, 100.0F);

  // Press on row 1 at y=80, move two pixels (below the 6 DIP threshold), then
  // move 50 pixels up: the drag scrolls by 50 and row 1 is not clicked.
  (void)tree.DispatchPointer(Pointer(lume::PointerAction::kDown, 50.0F, 80.0F));
  (void)tree.DispatchPointer(Pointer(lume::PointerAction::kMove, 50.0F, 78.0F));
  LUME_CHECK_EQ(fixture.scroll->ScrollOffset(), 0.0F);
  (void)tree.DispatchPointer(Pointer(lume::PointerAction::kMove, 50.0F, 30.0F));
  LUME_CHECK_EQ(fixture.scroll->ScrollOffset(), 50.0F);
  (void)tree.DispatchPointer(Pointer(lume::PointerAction::kUp, 50.0F, 30.0F));
  LUME_CHECK_EQ((*fixture.clicks)[0], 0);
  LUME_CHECK_EQ((*fixture.clicks)[1], 0);
  LUME_CHECK_EQ((*fixture.clicks)[2], 0);

  fixture.scroll->Layout(200.0F, 100.0F);
  LUME_CHECK_EQ(fixture.rows[1]->Bounds().top, 10.0F);
  LUME_CHECK_EQ(fixture.rows[2]->Bounds().top, 70.0F);

  // After the drag ends, a normal tap still works at the shifted location.
  Click(tree, 10.0F, 10.0F);
  LUME_CHECK_EQ((*fixture.clicks)[1], 1);
  LUME_CHECK_EQ((*fixture.clicks)[0], 0);
  tree.Unmount();
}

LUME_TEST(shrunken_content_reclamps_the_offset_after_layout) {
  Fixture fixture = MakeFixture();
  fixture.scroll->Layout(200.0F, 100.0F);
  fixture.scroll->SetScrollOffset(80.0F);
  LUME_CHECK_EQ(fixture.scroll->ScrollOffset(), 80.0F);
  fixture.scroll->Layout(200.0F, 100.0F);
  LUME_CHECK_EQ(fixture.content->Bounds().top, -80.0F);

  // Hide the last 60-DIP row: content is now 120 tall, so the maximum offset
  // is 20 and the next layout clamps the old 80-DIP offset.
  fixture.rows[2]->SetVisible(false);
  fixture.scroll->Layout(200.0F, 100.0F);
  LUME_CHECK_EQ(fixture.scroll->ContentHeight(), 120.0F);
  LUME_CHECK_EQ(fixture.scroll->MaxScrollOffset(), 20.0F);
  LUME_CHECK_EQ(fixture.scroll->ScrollOffset(), 20.0F);
  LUME_CHECK_EQ(fixture.content->Bounds().top, -20.0F);
  LUME_CHECK_EQ(fixture.rows[0]->Bounds().top, -20.0F);
  LUME_CHECK_EQ(fixture.rows[1]->Bounds().top, 40.0F);
  fixture.scroll->ScrollBy(100.0F);
  LUME_CHECK_EQ(fixture.scroll->ScrollOffset(), 20.0F);
}

LUME_TEST(set_child_replaces_content_and_registry_exposes_scroll_view) {
  Fixture fixture = MakeFixture();
  auto replacement = Options().WithHeight(30.0F).WithWidth(200.0F).Build();
  fixture.scroll->SetChild(replacement);
  LUME_CHECK(fixture.scroll->Child() == replacement);
  LUME_CHECK_EQ(fixture.scroll->Children().size(), std::size_t{1});
  fixture.scroll->Layout(200.0F, 100.0F);
  LUME_CHECK_EQ(fixture.scroll->ContentHeight(), 30.0F);
  LUME_CHECK_EQ(fixture.scroll->MaxScrollOffset(), 0.0F);
  fixture.scroll->SetScrollOffset(50.0F);
  LUME_CHECK_EQ(fixture.scroll->ScrollOffset(), 0.0F);

  lume::RegisterDefaultWidgets();
  LUME_CHECK(lume::WidgetRegistry::Instance().Contains("ScrollView"));
  LUME_CHECK(lume::WidgetRegistry::Instance().Create("ScrollView") != nullptr);
}

}  // namespace

auto main() -> int {
  return lume::test::RunAll();
}
