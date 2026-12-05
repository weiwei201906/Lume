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

  auto root = std::make_shared<lume::Widget>();
  root->SetWidth(100.0F);
  root->SetHeight(100.0F);
  auto child = std::make_shared<lume::Widget>();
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

}  // namespace

auto main() -> int {
  static_assert(sizeof(lume::RenderCommand) <= 64);
  if (!TestTextArenaOwnership() || !TestTransparentPaintSkipped()) {
    return 1;
  }

  std::println("test_render_frame: ok");
  return 0;
}
