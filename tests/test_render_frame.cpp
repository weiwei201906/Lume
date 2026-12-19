import std;
import lume;

namespace {

constexpr lume::Color kWhite = lume::Color::FromRgba8(255, 255, 255);

auto ViewsInsideArena(const lume::Frame& frame) -> bool {
  const char* const begin = frame.text_arena.data();
  const char* const end = begin + frame.text_arena.size();
  const auto inside = [begin, end](std::string_view view) {
    return view.empty() || (view.data() >= begin && view.data() + view.size() <= end);
  };
  return std::ranges::all_of(frame.commands, [&inside](const lume::RenderCommand& command) {
    return command.type != lume::RenderCommandType::kText ||
           (inside(command.text) && inside(command.font_path));
  });
}

auto TestTextArenaOwnership() -> bool {
  lume::Frame frame;
  frame.commands.reserve(4);

  {
    lume::PaintContext context(frame);
    context.DrawRect({0.0F, 0.0F, 10.0F, 10.0F}, lume::Color::FromRgba8(255, 0, 0));
    std::string temporary = "hello";
    context.DrawText(temporary, {1.0F, 2.0F}, 12.0F, lume::Color::FromRgba8(255, 255, 255));
    temporary.assign("changed");
  }

  if (frame.commands.size() != 2) {
    return false;
  }
  if (frame.commands.at(1).text != "hello") {
    return false;
  }

  const std::size_t capacity = frame.commands.capacity();
  frame.commands.clear();
  frame.text_used = 0;
  {
    lume::PaintContext context(frame);
    context.DrawRect({0.0F, 0.0F, 4.0F, 4.0F}, lume::Color::FromRgba8(0, 255, 0));
  }
  return frame.commands.size() == 1 && frame.commands.capacity() == capacity;
}

auto TestTransparentPaintSkipped() -> bool {
  lume::Frame frame;
  frame.commands.reserve(8);
  frame.viewport = {100.0F, 100.0F};

  const auto root = std::make_shared<lume::Widget>();
  root->SetWidth(100.0F);
  root->SetHeight(100.0F);
  const auto child = std::make_shared<lume::Widget>();
  child->SetWidth(20.0F);
  child->SetHeight(20.0F);
  child->SetBackground(lume::Color::FromRgba8(10, 20, 30));
  root->AddChild(child);
  root->Layout(100.0F, 100.0F);

  lume::PaintContext context(frame);
  root->PaintTree(context);
  // The root has no background, so only the child contributes a command.
  if (frame.commands.size() != 1 || frame.commands.front().type != lume::RenderCommandType::kRect) {
    return false;
  }

  frame.commands.clear();
  child->SetBackground(lume::Color::FromRgba8(10, 20, 30));
  child->SetOpacity(0.0F);
  lume::PaintContext transparent_context(frame);
  root->PaintTree(transparent_context);
  // Fully transparent output drops the command instead of storing a no-op.
  return frame.commands.empty();
}

auto TestPackedCommandColor() -> bool {
  lume::Frame frame;
  frame.commands.reserve(4);
  {
    lume::PaintContext context(frame);
    context.DrawRect({0.0F, 0.0F, 10.0F, 10.0F}, lume::Color::FromRgba8(10, 20, 30, 128));
    context.DrawRRect({0.0F, 0.0F, 10.0F, 10.0F}, lume::Color::FromRgba8(1, 2, 3), 2.0F);
    context.DrawText("packed", {0.0F, 0.0F}, 10.0F, lume::Color::FromRgba8(4, 5, 6),
                     "/fonts/test.ttf");
  }
  if (frame.commands.size() != 3) {
    return false;
  }
  if (frame.commands.at(2).font_path != "/fonts/test.ttf") {
    return false;
  }
  const lume::Rgba8 packed{10, 20, 30, 128};
  if (frame.commands.at(0).color != packed) {
    return false;
  }
  if (frame.commands.at(1).color != lume::Rgba8{1, 2, 3, 255}) {
    return false;
  }
  if (frame.commands.at(2).color != lume::Rgba8{4, 5, 6, 255}) {
    return false;
  }
  // Round-tripping through Color is exact for values that came from RGBA8.
  if (frame.commands.at(0).color.ToColor() != lume::Color::FromRgba8(10, 20, 30, 128)) {
    return false;
  }
  // Real-valued colors are rounded once when the command is recorded.
  const lume::Rgba8 quantized = lume::Rgba8::FromColor(lume::Color{0.5F, 0.25F, 1.5F, -1.0F});
  return quantized == lume::Rgba8{128, 64, 255, 0};
}

// A pass whose text exceeds the old 64 KiB arena keeps every byte: the arena
// grows during the pass and repairs the views of commands recorded before each
// growth. Replaying the same content reuses the grown buffer without growing or
// dropping again.
auto TestLargeTextArenaGrowsDuringPass() -> bool {
  lume::Frame frame;
  frame.BeginPass(1024);
  if (frame.text_arena.size() != lume::Frame::kTextArenaFloor ||
      frame.text_arena_limit != lume::Frame::kTextArenaCap) {
    return false;
  }

  const std::string first(std::size_t{20} * 1024, 'a');
  const std::string second(std::size_t{40} * 1024, 'b');
  const std::string third(std::size_t{64} * 1024, 'c');
  const std::string first_path = "/fonts/a.ttf";
  const std::string third_path = "/fonts/very-long-name.ttf";
  const std::size_t expected =
      first.size() + second.size() + third.size() + first_path.size() + third_path.size();
  const auto draw_all = [&](lume::PaintContext& context) {
    context.DrawText(first, {0.0F, 0.0F}, 12.0F, kWhite, first_path);
    context.DrawText(second, {0.0F, 0.0F}, 12.0F, kWhite);
    context.DrawText(third, {0.0F, 0.0F}, 12.0F, kWhite, third_path);
  };

  {
    lume::PaintContext context(frame);
    draw_all(context);
  }
  if (frame.dropped_text_bytes != 0 || frame.dropped_commands != 0 || frame.commands.size() != 3 ||
      frame.text_used != expected) {
    return false;
  }
  if (frame.text_arena.size() <= std::size_t{64} * 1024 ||
      frame.text_arena.size() > lume::Frame::kTextArenaCap) {
    return false;
  }
  if (frame.commands.at(0).text != first || frame.commands.at(0).font_path != first_path ||
      frame.commands.at(1).text != second || !frame.commands.at(1).font_path.empty() ||
      frame.commands.at(2).text != third || frame.commands.at(2).font_path != third_path) {
    return false;
  }
  // Growth re-pointed the earlier commands' views into the current buffer.
  if (!ViewsInsideArena(frame) || frame.text_high_water != expected) {
    return false;
  }

  const std::size_t grown = frame.text_arena.size();
  frame.BeginPass(1024);
  {
    lume::PaintContext context(frame);
    draw_all(context);
  }
  return frame.text_arena.size() == grown && frame.dropped_text_bytes == 0 &&
         frame.dropped_commands == 0 && frame.text_used == expected && frame.commands.size() == 3 &&
         frame.commands.at(0).text == first && frame.commands.at(0).font_path == first_path &&
         frame.commands.at(2).text == third && frame.commands.at(2).font_path == third_path &&
         ViewsInsideArena(frame);
}

// A run that would cross text_arena_limit is dropped as one unit: the font
// path is not copied before the text is refused, so every byte of the run is
// counted in dropped_text_bytes and nothing is stranded in text_used.
auto TestTextArenaDropsWholeRun() -> bool {
  lume::Frame frame;
  frame.text_arena_limit = 32;
  frame.BeginPass(1024);
  const std::string path = "/fonts/a.ttf";  // 12 bytes
  const std::string over_text(21, 'x');     // 12 + 21 = 33 > 32
  {
    lume::PaintContext context(frame);
    context.DrawText(over_text, {0.0F, 0.0F}, 12.0F, kWhite, path);
  }
  if (!frame.commands.empty() || frame.text_used != 0 || frame.text_high_water != 0 ||
      frame.dropped_text_bytes != 33 || frame.dropped_commands != 0) {
    return false;
  }

  // A run that exactly fits is accepted; the next run is dropped whole and
  // leaves the stored views and bytes untouched.
  const std::string fit_text(20, 'y');  // 12 + 20 = 32
  {
    lume::PaintContext context(frame);
    context.DrawText(fit_text, {0.0F, 0.0F}, 12.0F, kWhite, path);
    context.DrawText("z", {0.0F, 0.0F}, 12.0F, kWhite);
  }
  if (frame.commands.size() != 1 || frame.text_used != 32 || frame.dropped_text_bytes != 34 ||
      frame.dropped_commands != 0 || frame.commands.at(0).text != fit_text ||
      frame.commands.at(0).font_path != path || !ViewsInsideArena(frame)) {
    return false;
  }

  // BeginPass clears the per-frame counters. The next pass may use the arena
  // again without inheriting a stranded prefix from the failed run.
  frame.text_arena_limit = 1024;
  frame.BeginPass(1024);
  {
    lume::PaintContext context(frame);
    context.DrawText("ok", {0.0F, 0.0F}, 12.0F, kWhite, path);
  }
  return frame.commands.size() == 1 && frame.text_used == 14 && frame.dropped_text_bytes == 0 &&
         frame.commands.at(0).text == "ok" && frame.commands.at(0).font_path == path &&
         ViewsInsideArena(frame);
}

// Both a single oversized text and an oversized font path are accounted in
// full, and admitting one run does not shrink the room for the next.
auto TestTextArenaOversizedRunAccounting() -> bool {
  {
    lume::Frame frame;
    frame.text_arena_limit = 16;
    frame.BeginPass(1024);
    {
      lume::PaintContext context(frame);
      context.DrawText("0123456789", {0.0F, 0.0F}, 12.0F, kWhite);  // 10 bytes: fits
      context.DrawText("0123456789abcdef", {0.0F, 0.0F}, 12.0F,
                       kWhite);  // 16 bytes: only 6 remain
    }
    if (frame.commands.size() != 1 || frame.text_used != 10 || frame.dropped_text_bytes != 16) {
      return false;
    }
  }
  {
    lume::Frame frame;
    frame.text_arena_limit = 16;
    frame.BeginPass(1024);
    {
      lume::PaintContext context(frame);
      context.DrawText("0123456789abcdef", {0.0F, 0.0F}, 12.0F, kWhite, "/fonts/a.ttf");
    }
    if (!frame.commands.empty() || frame.text_used != 0 || frame.dropped_text_bytes != 28) {
      return false;
    }
  }
  {
    lume::Frame frame;
    frame.text_arena_limit = 8;
    frame.BeginPass(1024);
    {
      lume::PaintContext context(frame);
      context.DrawText("hi", {0.0F, 0.0F}, 12.0F, kWhite, "/fonts/a.ttf");
    }
    return frame.commands.empty() && frame.text_used == 0 && frame.dropped_text_bytes == 14;
  }
}

// A text command rejected by the command budget counts both the dropped
// command and the text + font_path bytes it would have stored, and consumes no
// arena bytes.
auto TestTextCommandBudgetDropAccountsPayload() -> bool {
  lume::Frame frame;
  frame.BeginPass(64);
  {
    lume::PaintContext context(frame);
    for (std::size_t i = 0; i < 64; ++i) {
      context.DrawRect({0.0F, 0.0F, 1.0F, 1.0F}, kWhite);
    }
    context.DrawText("hello", {0.0F, 0.0F}, 12.0F, kWhite, "/fonts/a.ttf");
  }
  return frame.commands.size() == 64 && frame.dropped_commands == 1 &&
         frame.dropped_text_bytes == (5 + 12) && frame.text_used == 0 && frame.text_high_water == 0;
}

}  // namespace

auto main() -> int {
  static_assert(sizeof(lume::Rgba8) == 4);
  static_assert(sizeof(lume::RenderCommand) <= 64);
  static_assert(lume::Frame::kCommandBudgetDefault == lume::Config::kDefaultCommandBudget);
  if (!TestTextArenaOwnership() || !TestTransparentPaintSkipped() || !TestPackedCommandColor() ||
      !TestLargeTextArenaGrowsDuringPass() || !TestTextArenaDropsWholeRun() ||
      !TestTextArenaOversizedRunAccounting() || !TestTextCommandBudgetDropAccountsPayload()) {
    return 1;
  }

  std::println("test_render_frame: ok");
  return 0;
}
