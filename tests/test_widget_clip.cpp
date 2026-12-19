// Widget clipping: Save / ClipRect / Restore emission, nested clips, inherited
// clip propagation, and a reference replay that mirrors the render thread's
// command handling. Kept separate from test_render_frame.cpp so the arena and
// frame-budget tests and the widget clip tests can evolve independently.
#include "test_support.h"

import std;
import lume;

namespace {

constexpr lume::Rgba8 kTransparent{0, 0, 0, 0};

auto Intersect(const lume::Rect& left, const lume::Rect& right) -> lume::Rect {
  return lume::Rect::FromLtrb(std::max(left.left, right.left), std::max(left.top, right.top),
                              std::min(left.right, right.right),
                              std::min(left.bottom, right.bottom));
}

auto IsEmpty(const lume::Rect& rect) -> bool {
  return rect.right <= rect.left || rect.bottom <= rect.top;
}

struct ReplayResult {
  int width = 0;
  int height = 0;
  std::vector<lume::Rgba8> pixels;
  bool balanced = true;
  std::size_t max_clip_depth = 0;

  [[nodiscard]] auto At(int x, int y) const -> lume::Rgba8 {
    if (x < 0 || y < 0 || x >= width || y >= height) {
      return kTransparent;
    }
    const std::size_t index = (static_cast<std::size_t>(y) * static_cast<std::size_t>(width)) +
                              static_cast<std::size_t>(x);
    return pixels.at(index);
  }
};

// A tiny deterministic ink box for text commands. Real text is shaped by the
// backend; the replay only needs an extent that grows with the string length so
// it can check that clipping removes pixels outside the clip rectangle.
auto TextInk(const lume::RenderCommand& command) -> lume::Rect {
  const float size = command.font_size;
  const float width = static_cast<float>(command.text.size()) * size * 0.6F;
  return lume::Rect::FromLtrb(command.rect.left, command.rect.top - size, command.rect.left + width,
                              command.rect.top + (size * 0.25F));
}

void FillPixels(ReplayResult& out, const lume::Rect& area, const lume::Rect& clip,
                const lume::Rgba8& color) {
  const lume::Rect visible = Intersect(area, clip);
  if (IsEmpty(visible)) {
    return;
  }
  // Paint every 1x1 cell whose center lies inside the visible rectangle.
  const int x0 = std::max(0, static_cast<int>(std::ceil(visible.left - 0.5F)));
  const int x1 = std::min(out.width, static_cast<int>(std::floor(visible.right - 0.5F)) + 1);
  const int y0 = std::max(0, static_cast<int>(std::ceil(visible.top - 0.5F)));
  const int y1 = std::min(out.height, static_cast<int>(std::floor(visible.bottom - 0.5F)) + 1);
  for (int y = y0; y < y1; ++y) {
    for (int x = x0; x < x1; ++x) {
      const std::size_t index =
          (static_cast<std::size_t>(y) * static_cast<std::size_t>(out.width)) +
          static_cast<std::size_t>(x);
      out.pixels.at(index) = color;
    }
  }
}

// Mirrors the render thread's switch order. Save pushes the active clip,
// Restore pops it, ClipRect intersects it, and draw commands paint only inside
// the active clip. A Restore without a Save or an unclosed Save is reported as
// unbalanced so tests catch missing clip pairs.
auto ReplayFrame(const lume::Frame& frame) -> ReplayResult {
  ReplayResult out;
  out.width = std::max(0, static_cast<int>(frame.viewport.width));
  out.height = std::max(0, static_cast<int>(frame.viewport.height));
  out.pixels.assign(static_cast<std::size_t>(out.width) * static_cast<std::size_t>(out.height),
                    kTransparent);
  lume::Rect current{0.0F, 0.0F, frame.viewport.width, frame.viewport.height};
  std::vector<lume::Rect> stack;
  for (const lume::RenderCommand& command : frame.commands) {
    switch (command.type) {
      case lume::RenderCommandType::kSave:
        stack.push_back(current);
        out.max_clip_depth = std::max(out.max_clip_depth, stack.size());
        break;
      case lume::RenderCommandType::kRestore:
        if (stack.empty()) {
          out.balanced = false;
          break;
        }
        current = stack.back();
        stack.pop_back();
        break;
      case lume::RenderCommandType::kClipRect:
        current = Intersect(current, command.rect);
        break;
      case lume::RenderCommandType::kRect:
      case lume::RenderCommandType::kRRect:
        FillPixels(out, command.rect, current, command.color);
        break;
      case lume::RenderCommandType::kText:
        FillPixels(out, TextInk(command), current, command.color);
        break;
    }
  }
  if (!stack.empty()) {
    out.balanced = false;
  }
  return out;
}

auto TypesOf(const lume::Frame& frame) -> std::vector<lume::RenderCommandType> {
  std::vector<lume::RenderCommandType> types;
  types.reserve(frame.commands.size());
  for (const lume::RenderCommand& command : frame.commands) {
    types.push_back(command.type);
  }
  return types;
}

auto PaintTreeInto(lume::Frame& frame, const lume::Widget& root) -> void {
  frame.BeginPass(lume::Frame::kCommandBudgetDefault);
  lume::PaintContext context(frame);
  root.PaintTree(context);
}

}  // namespace

LUME_TEST(unclipped_tree_emits_no_clip_commands) {
  lume::Frame frame;
  frame.viewport = {200.0F, 100.0F};

  const auto root = std::make_shared<lume::Widget>();
  root->SetWidth(100.0F);
  root->SetHeight(100.0F);
  const auto child = std::make_shared<lume::Widget>();
  child->SetWidth(140.0F);
  child->SetHeight(20.0F);
  child->SetBackground(lume::Color::FromRgba8(10, 20, 30));
  root->AddChild(child);
  root->Layout(100.0F, 100.0F);
  LUME_CHECK(child->Bounds().right > root->Bounds().right);

  PaintTreeInto(frame, *root);
  const std::vector<lume::RenderCommandType> expected{
      lume::RenderCommandType::kRect,
  };
  LUME_CHECK(TypesOf(frame) == expected);
  const ReplayResult replay = ReplayFrame(frame);
  LUME_CHECK(replay.balanced);
  LUME_CHECK_EQ(replay.max_clip_depth, std::size_t{0});
  // Opting out preserves the previous behavior: the overflowing child bleeds.
  LUME_CHECK(replay.At(120, 10) == (lume::Rgba8{10, 20, 30, 255}));
}

LUME_TEST(clip_commands_wrap_widget_paint_and_children) {
  lume::Frame frame;
  frame.viewport = {300.0F, 200.0F};

  auto root = std::make_shared<lume::Widget>();
  root->SetWidth(200.0F);
  root->SetHeight(100.0F);
  root->SetBackground(lume::Color::FromRgba8(10, 20, 30));
  root->SetClipToBounds(true);
  auto child = std::make_shared<lume::Widget>();
  child->SetWidth(20.0F);
  child->SetHeight(20.0F);
  child->SetBackground(lume::Color::FromRgba8(40, 50, 60));
  root->AddChild(child);
  root->Layout(200.0F, 100.0F);

  PaintTreeInto(frame, *root);
  const std::vector<lume::RenderCommandType> expected{
      lume::RenderCommandType::kSave,    lume::RenderCommandType::kClipRect,
      lume::RenderCommandType::kRect,    lume::RenderCommandType::kRect,
      lume::RenderCommandType::kRestore,
  };
  LUME_CHECK(TypesOf(frame) == expected);
  if (frame.commands.size() == 5) {
    LUME_CHECK(frame.commands.at(1).rect == root->Bounds());
    LUME_CHECK(frame.commands.at(2).rect == root->Bounds());
    LUME_CHECK(frame.commands.at(3).rect == child->Bounds());
  }

  // Turning clipping back off removes the save/clip/restore wrapper.
  root->SetClipToBounds(false);
  frame.commands.clear();
  PaintTreeInto(frame, *root);
  const std::vector<lume::RenderCommandType> unclipped{
      lume::RenderCommandType::kRect,
      lume::RenderCommandType::kRect,
  };
  LUME_CHECK(TypesOf(frame) == unclipped);
}

LUME_TEST(nested_clips_emit_balanced_save_clip_restore) {
  lume::Frame frame;
  frame.viewport = {300.0F, 200.0F};

  auto root = std::make_shared<lume::Widget>();
  root->SetWidth(100.0F);
  root->SetHeight(80.0F);
  root->SetClipToBounds(true);
  auto inner = std::make_shared<lume::Widget>();
  inner->SetWidth(40.0F);
  inner->SetHeight(30.0F);
  inner->SetClipToBounds(true);
  auto leaf = std::make_shared<lume::Widget>();
  leaf->SetWidth(120.0F);
  leaf->SetHeight(10.0F);
  leaf->SetBackground(lume::Color::FromRgba8(200, 40, 40));
  inner->AddChild(leaf);
  root->AddChild(inner);
  root->Layout(100.0F, 80.0F);

  PaintTreeInto(frame, *root);
  const std::vector<lume::RenderCommandType> expected{
      lume::RenderCommandType::kSave,    lume::RenderCommandType::kClipRect,
      lume::RenderCommandType::kSave,    lume::RenderCommandType::kClipRect,
      lume::RenderCommandType::kRect,    lume::RenderCommandType::kRestore,
      lume::RenderCommandType::kRestore,
  };
  LUME_CHECK(TypesOf(frame) == expected);
  if (frame.commands.size() == 7) {
    LUME_CHECK(frame.commands.at(1).rect == root->Bounds());
    LUME_CHECK(frame.commands.at(3).rect == inner->Bounds());
    LUME_CHECK(frame.commands.at(4).rect == leaf->Bounds());
  }
  const ReplayResult replay = ReplayFrame(frame);
  LUME_CHECK(replay.balanced);
  LUME_CHECK_EQ(replay.max_clip_depth, std::size_t{2});
  // The leaf overflows the inner clip (and the outer clip); only the overlap
  // with the nested intersection is painted.
  LUME_CHECK(replay.At(10, 5) == (lume::Rgba8{200, 40, 40, 255}));
  LUME_CHECK(replay.At(50, 5) == kTransparent);
  LUME_CHECK(replay.At(10, 40) == kTransparent);
}

LUME_TEST(replay_clips_overflowing_children_and_restores_siblings) {
  lume::Frame frame;
  frame.viewport = {300.0F, 200.0F};

  const lume::Rgba8 blue{20, 40, 200, 255};
  const lume::Rgba8 red{220, 20, 20, 255};
  const lume::Rgba8 green{20, 180, 40, 255};
  const lume::Rgba8 yellow{230, 210, 20, 255};
  const lume::Rgba8 magenta{200, 20, 200, 255};

  auto root = std::make_shared<lume::Column>();
  root->SetWidth(300.0F);
  root->SetHeight(200.0F);
  root->SetPadding(10.0F);
  root->SetAlignItems(lume::AlignItems::kStart);

  auto clipped = std::make_shared<lume::Widget>();
  clipped->SetWidth(100.0F);
  clipped->SetHeight(60.0F);
  clipped->SetClipToBounds(true);
  clipped->SetBackground(blue.ToColor());
  root->AddChild(clipped);

  auto overflow = std::make_shared<lume::Widget>();
  overflow->SetWidth(180.0F);
  overflow->SetHeight(20.0F);
  overflow->SetBackground(red.ToColor());
  clipped->AddChild(overflow);

  auto nested = std::make_shared<lume::Widget>();
  nested->SetWidth(50.0F);
  nested->SetHeight(20.0F);
  nested->SetClipToBounds(true);
  nested->SetBackground(green.ToColor());
  clipped->AddChild(nested);

  auto deep = std::make_shared<lume::Widget>();
  deep->SetWidth(120.0F);
  deep->SetHeight(10.0F);
  deep->SetBackground(yellow.ToColor());
  nested->AddChild(deep);

  auto outside = std::make_shared<lume::Widget>();
  outside->SetWidth(40.0F);
  outside->SetHeight(20.0F);
  outside->SetBackground(magenta.ToColor());
  root->AddChild(outside);

  root->Layout(300.0F, 200.0F);

  // Geometry used by the pixel checks below. Taitank does not shrink
  // zero-shrink fixed children, so both overflow rects extend past their
  // clipping parents.
  LUME_CHECK_EQ(clipped->Bounds().left, 10.0F);
  LUME_CHECK_EQ(clipped->Bounds().top, 10.0F);
  LUME_CHECK_EQ(clipped->Bounds().right, 110.0F);
  LUME_CHECK_EQ(overflow->Bounds().right, 190.0F);
  LUME_CHECK(overflow->Bounds().right > clipped->Bounds().right);
  LUME_CHECK_EQ(nested->Bounds().top, 30.0F);
  LUME_CHECK_EQ(nested->Bounds().right, 60.0F);
  LUME_CHECK_EQ(deep->Bounds().right, 130.0F);
  LUME_CHECK(deep->Bounds().right > nested->Bounds().right);
  LUME_CHECK_EQ(outside->Bounds().top, 70.0F);

  PaintTreeInto(frame, *root);
  const std::vector<lume::RenderCommandType> expected{
      lume::RenderCommandType::kSave,    lume::RenderCommandType::kClipRect,
      lume::RenderCommandType::kRect,    lume::RenderCommandType::kRect,
      lume::RenderCommandType::kSave,    lume::RenderCommandType::kClipRect,
      lume::RenderCommandType::kRect,    lume::RenderCommandType::kRect,
      lume::RenderCommandType::kRestore, lume::RenderCommandType::kRestore,
      lume::RenderCommandType::kRect,
  };
  LUME_CHECK(TypesOf(frame) == expected);

  const ReplayResult replay = ReplayFrame(frame);
  LUME_CHECK(replay.balanced);
  LUME_CHECK_EQ(replay.max_clip_depth, std::size_t{2});

  // Overflowing child is clipped at its parent's right edge.
  LUME_CHECK(replay.At(15, 15) == red);
  LUME_CHECK(replay.At(100, 15) == red);
  LUME_CHECK(replay.At(150, 15) == kTransparent);
  // Nested child is clipped to the inner clip, leaving the parent's background
  // visible where the leaf used to overflow.
  LUME_CHECK(replay.At(20, 35) == yellow);
  LUME_CHECK(replay.At(80, 35) == blue);
  // A deep leaf that overflows the outer clip is not painted anywhere outside.
  LUME_CHECK(replay.At(120, 35) == kTransparent);
  // The inner background is visible below the leaf.
  LUME_CHECK(replay.At(20, 45) == green);
  // Parent background remains visible below the nested child.
  LUME_CHECK(replay.At(80, 55) == blue);
  // The sibling after the clipped parent paints outside the parent's bounds,
  // proving the matching Restore popped the clip.
  LUME_CHECK(replay.At(20, 75) == magenta);
  LUME_CHECK(replay.At(250, 150) == kTransparent);
}

LUME_TEST(clip_culls_subtree_outside_parent_bounds) {
  lume::Frame frame;
  frame.viewport = {300.0F, 200.0F};

  const lume::Rgba8 green{20, 180, 40, 255};
  const lume::Rgba8 red{220, 20, 20, 255};

  auto root = std::make_shared<lume::Column>();
  root->SetWidth(300.0F);
  root->SetHeight(200.0F);
  root->SetPadding(10.0F);
  root->SetAlignItems(lume::AlignItems::kStart);

  auto clipper = std::make_shared<lume::Row>();
  clipper->SetWidth(100.0F);
  clipper->SetHeight(50.0F);
  clipper->SetClipToBounds(true);
  root->AddChild(clipper);

  // A zero-shrink fixed child pushes the second child completely past the
  // clipping parent's right edge.
  auto leading = std::make_shared<lume::Widget>();
  leading->SetWidth(150.0F);
  leading->SetHeight(10.0F);
  leading->SetBackground(green.ToColor());
  clipper->AddChild(leading);

  auto far = std::make_shared<lume::Widget>();
  far->SetWidth(20.0F);
  far->SetHeight(10.0F);
  far->SetBackground(red.ToColor());
  clipper->AddChild(far);

  root->Layout(300.0F, 200.0F);
  LUME_CHECK_EQ(leading->Bounds().left, 10.0F);
  LUME_CHECK_EQ(leading->Bounds().right, 160.0F);
  LUME_CHECK_EQ(far->Bounds().left, 160.0F);
  LUME_CHECK_EQ(far->Bounds().right, 180.0F);
  LUME_CHECK(leading->Bounds().right > clipper->Bounds().right);
  LUME_CHECK(far->Bounds().left >= clipper->Bounds().right);

  PaintTreeInto(frame, *root);
  const std::vector<lume::RenderCommandType> expected{
      lume::RenderCommandType::kSave,
      lume::RenderCommandType::kClipRect,
      lume::RenderCommandType::kRect,
      lume::RenderCommandType::kRestore,
  };
  LUME_CHECK(TypesOf(frame) == expected);
  for (const lume::RenderCommand& command : frame.commands) {
    // The far child is entirely outside the inherited clip, so no command for
    // its rectangle is recorded at all.
    LUME_CHECK(command.type != lume::RenderCommandType::kRect || command.rect != far->Bounds());
  }

  const ReplayResult replay = ReplayFrame(frame);
  LUME_CHECK(replay.balanced);
  LUME_CHECK(replay.At(20, 12) == green);
  LUME_CHECK(replay.At(100, 12) == green);
  LUME_CHECK(replay.At(115, 12) == kTransparent);
  LUME_CHECK(replay.At(170, 12) == kTransparent);
}

LUME_TEST(replay_clips_long_button_text_by_default) {
  lume::Frame frame;
  frame.viewport = {300.0F, 200.0F};

  auto root = std::make_shared<lume::Column>();
  root->SetWidth(300.0F);
  root->SetHeight(200.0F);
  root->SetPadding(10.0F);
  root->SetAlignItems(lume::AlignItems::kStart);
  auto button = std::make_shared<lume::Button>(
      "This button label is far too long to fit inside its own bounds");
  button->SetWidth(60.0F);
  button->SetHeight(44.0F);
  root->AddChild(button);
  root->Layout(300.0F, 200.0F);

  LUME_CHECK(button->ClipToBounds());
  LUME_CHECK_EQ(button->Bounds().left, 10.0F);
  LUME_CHECK_EQ(button->Bounds().right, 70.0F);

  PaintTreeInto(frame, *root);
  const std::vector<lume::RenderCommandType> expected{
      lume::RenderCommandType::kSave,    lume::RenderCommandType::kClipRect,
      lume::RenderCommandType::kRRect,   lume::RenderCommandType::kText,
      lume::RenderCommandType::kRestore,
  };
  LUME_CHECK(TypesOf(frame) == expected);
  if (frame.commands.size() == 5) {
    LUME_CHECK(frame.commands.at(1).rect == button->Bounds());
    LUME_CHECK(frame.commands.at(2).rect == button->Bounds());
  }

  const int mid_y = 32;
  const ReplayResult clipped = ReplayFrame(frame);
  LUME_CHECK(clipped.balanced);
  // The centered label starts left of the button and extends far past its right
  // edge. With the default clip, the button background and text only paint
  // inside the button's bounds.
  LUME_CHECK(clipped.At(40, mid_y) == (lume::Rgba8{240, 243, 248, 255}));
  LUME_CHECK(clipped.At(72, mid_y) == kTransparent);

  // Opting out leaves the same label unclipped: the reference replay now paints
  // it beyond the button's right edge.
  button->SetClipToBounds(false);
  frame.commands.clear();
  PaintTreeInto(frame, *root);
  const std::vector<lume::RenderCommandType> unclipped{
      lume::RenderCommandType::kRRect,
      lume::RenderCommandType::kText,
  };
  LUME_CHECK(TypesOf(frame) == unclipped);
  const ReplayResult bleeding = ReplayFrame(frame);
  LUME_CHECK(bleeding.balanced);
  LUME_CHECK(bleeding.At(72, mid_y) == (lume::Rgba8{240, 243, 248, 255}));
}

LUME_TEST(widget_clip_option_clips_overflowing_child) {
  lume::Frame frame;
  frame.viewport = {200.0F, 120.0F};

  const lume::Rgba8 blue{20, 40, 200, 255};
  const lume::Rgba8 red{220, 20, 20, 255};

  auto child = std::make_shared<lume::Widget>();
  child->SetWidth(180.0F);
  child->SetHeight(20.0F);
  child->SetBackground(red.ToColor());

  auto root = lume::Widget::Options()
                  .WithWidth(100.0F)
                  .WithHeight(80.0F)
                  .WithClipToBounds(true)
                  .WithBackground(blue.ToColor())
                  .WithChildren(lume::Children(child))
                  .Build();
  LUME_CHECK(root->ClipToBounds());
  root->Layout(100.0F, 80.0F);
  LUME_CHECK(child->Bounds().right > root->Bounds().right);

  PaintTreeInto(frame, *root);
  const std::vector<lume::RenderCommandType> expected{
      lume::RenderCommandType::kSave,    lume::RenderCommandType::kClipRect,
      lume::RenderCommandType::kRect,    lume::RenderCommandType::kRect,
      lume::RenderCommandType::kRestore,
  };
  LUME_CHECK(TypesOf(frame) == expected);

  const ReplayResult replay = ReplayFrame(frame);
  LUME_CHECK(replay.balanced);
  LUME_CHECK(replay.At(10, 10) == red);
  LUME_CHECK(replay.At(90, 10) == red);
  LUME_CHECK(replay.At(130, 10) == kTransparent);
  LUME_CHECK(replay.At(10, 50) == blue);
}

auto main() -> int {
  return lume::test::RunAll();
}
