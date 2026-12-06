import std;
import lume;

namespace {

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

}  // namespace

auto main() -> int {
  static_assert(sizeof(lume::Rgba8) == 4);
  static_assert(sizeof(lume::RenderCommand) <= 64);
  if (!TestTextArenaOwnership() || !TestTransparentPaintSkipped() || !TestPackedCommandColor()) {
    return 1;
  }

  std::println("test_render_frame: ok");
  return 0;
}
