import std;
import lume;

namespace {

constexpr lume::Color kWhite = lume::Color::FromRgba8(255, 255, 255);

void DrawRects(lume::PaintContext& context, std::size_t count) {
  for (std::size_t i = 0; i < count; ++i) {
    const auto offset = static_cast<float>(i % 100);
    context.DrawRect({offset, offset, offset + 4.0F, offset + 4.0F}, kWhite);
  }
}

// A large pass grows the command buffer once; replaying the same workload with
// the reused frame must not grow or allocate again.
auto TestCommandHighWater() -> bool {
  lume::Frame frame;
  frame.BeginPass(4096);
  const std::size_t initial_capacity = frame.commands.capacity();
  {
    lume::PaintContext context(frame);
    DrawRects(context, 3000);
  }
  const std::size_t grown_capacity = frame.commands.capacity();
  if (frame.commands.size() != 3000 || frame.dropped_commands != 0) {
    return false;
  }
  if (grown_capacity <= initial_capacity || grown_capacity > frame.command_budget) {
    return false;
  }

  frame.BeginPass(4096);
  {
    lume::PaintContext context(frame);
    DrawRects(context, 3000);
  }
  return frame.commands.capacity() == grown_capacity && frame.dropped_commands == 0;
}

// Growth stops at the configured command budget; commands past it are dropped
// rather than letting the frame reserve without bound.
auto TestCommandBudgetCap() -> bool {
  lume::Frame frame;
  frame.BeginPass(2048);
  {
    lume::PaintContext context(frame);
    DrawRects(context, 3000);
  }
  if (frame.commands.capacity() > frame.command_budget) {
    return false;
  }
  return frame.commands.size() + frame.dropped_commands == 3000 && frame.dropped_commands > 0;
}

// The text arena starts at the floor, grows once to the observed high-water
// mark after an overflowing pass, and is reused without further growth.
auto TestTextArenaHighWater() -> bool {
  lume::Frame frame;
  frame.BeginPass(1024);
  if (frame.text_arena.size() != lume::Frame::kTextArenaFloor) {
    return false;
  }

  const std::string text(std::size_t{8} * 1024, 'x');
  {
    lume::PaintContext context(frame);
    context.DrawText(text, {0.0F, 0.0F}, 12.0F, kWhite);
  }
  if (frame.dropped_text_bytes == 0) {
    return false;
  }

  frame.BeginPass(1024);
  if (frame.text_arena.size() < text.size() ||
      frame.text_arena.size() > lume::Frame::kTextArenaCap) {
    return false;
  }
  {
    lume::PaintContext context(frame);
    context.DrawText(text, {0.0F, 0.0F}, 12.0F, kWhite);
  }
  if (frame.dropped_text_bytes != 0 || frame.text_used != text.size()) {
    return false;
  }
  const std::size_t grown = frame.text_arena.size();

  frame.BeginPass(1024);
  {
    lume::PaintContext context(frame);
    context.DrawText(text, {0.0F, 0.0F}, 12.0F, kWhite);
  }
  return frame.text_arena.size() == grown && frame.dropped_text_bytes == 0;
}

}  // namespace

auto main() -> int {
  if (!TestCommandHighWater() || !TestCommandBudgetCap() || !TestTextArenaHighWater()) {
    return 1;
  }

  std::println("test_frame_high_water: ok");
  return 0;
}
