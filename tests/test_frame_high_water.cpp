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

// The text arena starts at the floor and grows on demand during the first
// overflowing pass; that pass keeps every byte, and later passes reuse the
// grown arena without allocating again.
auto TestTextArenaHighWater() -> bool {
  lume::Frame frame;
  frame.BeginPass(1024);
  if (frame.text_arena.size() != lume::Frame::kTextArenaFloor ||
      frame.text_arena_limit != lume::Frame::kTextArenaCap) {
    return false;
  }

  const std::string text(std::size_t{8} * 1024, 'x');
  {
    lume::PaintContext context(frame);
    context.DrawText(text, {0.0F, 0.0F}, 12.0F, kWhite);
  }
  if (frame.dropped_text_bytes != 0 || frame.commands.size() != 1 ||
      frame.commands.back().text != text || frame.text_used != text.size()) {
    return false;
  }
  if (frame.text_arena.size() < text.size() ||
      frame.text_arena.size() > lume::Frame::kTextArenaCap) {
    return false;
  }
  const std::size_t grown = frame.text_arena.size();

  frame.BeginPass(1024);
  {
    lume::PaintContext context(frame);
    context.DrawText(text, {0.0F, 0.0F}, 12.0F, kWhite);
  }
  return frame.text_arena.size() == grown && frame.dropped_text_bytes == 0 &&
         frame.text_used == text.size() && frame.commands.size() == 1 &&
         frame.commands.back().text == text;
}

// A budget shrunk below the capacity grown by an earlier pass must limit the
// next pass to min(capacity, budget). The larger capacity is retained for
// reuse; only the number of stored commands is capped.
auto TestShrunkCommandBudget() -> bool {
  lume::Frame frame;
  frame.BeginPass(4096);
  {
    lume::PaintContext context(frame);
    DrawRects(context, 3000);
  }
  if (frame.commands.size() != 3000 || frame.dropped_commands != 0) {
    return false;
  }
  const std::size_t grown_capacity = frame.commands.capacity();
  if (grown_capacity < 3000 || grown_capacity > 4096) {
    return false;
  }

  frame.BeginPass(64);
  {
    lume::PaintContext context(frame);
    DrawRects(context, 200);
  }
  if (frame.command_budget != 64 || frame.commands.size() != 64 || frame.dropped_commands != 136) {
    return false;
  }
  // A smaller budget must not shrink or reallocate the grown buffer.
  if (frame.commands.capacity() != grown_capacity) {
    return false;
  }

  // The shrunken budget does not poison a later pass with a larger budget.
  frame.BeginPass(4096);
  {
    lume::PaintContext context(frame);
    DrawRects(context, 3000);
  }
  return frame.commands.size() == 3000 && frame.dropped_commands == 0 &&
         frame.commands.capacity() == grown_capacity;
}

// Reusing a frame while the consumer still owns it must fail closed: the
// previous pass's commands and text views stay intact and the misuse is
// counted. In debug builds the same state is assertable via IsInFlight().
auto TestInFlightReuseGuard() -> bool {
  lume::Frame frame;
  frame.BeginPass(4096);
  {
    lume::PaintContext context(frame);
    DrawRects(context, 300);
    context.DrawText("in-flight text", {0.0F, 0.0F}, 12.0F, kWhite);
  }
  if (frame.commands.size() != 301 || frame.IsInFlight()) {
    return false;
  }
  const std::size_t saved_commands = frame.commands.size();
  const std::size_t saved_arena = frame.text_arena.size();
  const std::size_t saved_text_used = frame.text_used;
  const std::string_view saved_text = frame.commands.back().text;

  frame.MarkInFlight();
  if (!frame.IsInFlight() || frame.ReuseViolations() != 0) {
    return false;
  }

  // BeginPass on an in-flight frame is refused and counted.
  frame.BeginPass(64);
  if (frame.command_budget != 4096 || frame.commands.size() != saved_commands ||
      frame.text_used != saved_text_used || frame.ReuseViolations() != 1) {
    return false;
  }
  if (frame.commands.back().text != "in-flight text" ||
      frame.commands.back().text.data() != saved_text.data()) {
    return false;
  }

  // A PaintContext constructed on an in-flight frame is inactive and records
  // nothing into the command buffer or arena.
  {
    lume::PaintContext context(frame);
    if (context.IsActive()) {
      return false;
    }
    DrawRects(context, 10);
    context.DrawText("dropped", {0.0F, 0.0F}, 12.0F, kWhite);
  }
  if (frame.ReuseViolations() != 2 || frame.commands.size() != saved_commands ||
      frame.text_used != saved_text_used || frame.text_arena.size() != saved_arena ||
      frame.commands.back().text != "in-flight text") {
    return false;
  }

  // Once presented, the frame may be reused normally.
  frame.MarkPresented();
  if (frame.IsInFlight()) {
    return false;
  }
  frame.BeginPass(64);
  {
    lume::PaintContext context(frame);
    if (!context.IsActive()) {
      return false;
    }
    context.DrawRect({0.0F, 0.0F, 4.0F, 4.0F}, kWhite);
  }
  return frame.commands.size() == 1 && frame.text_used == 0 && frame.ReuseViolations() == 2;
}

}  // namespace

auto main() -> int {
  if (!TestCommandHighWater() || !TestCommandBudgetCap() || !TestTextArenaHighWater() ||
      !TestShrunkCommandBudget() || !TestInFlightReuseGuard()) {
    return 1;
  }

  std::println("test_frame_high_water: ok");
  return 0;
}
