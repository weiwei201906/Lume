import std;
import lume;

auto main() -> int {
  static_assert(sizeof(lume::RenderCommand) <= 64);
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
    return 1;
  }
  if (frame.commands.at(1).text != "hello") {
    return 1;
  }

  const std::size_t capacity = frame.commands.capacity();
  frame.commands.clear();
  frame.text_used = 0;
  {
    lume::PaintContext context(frame);
    context.DrawRect({0.0F, 0.0F, 4.0F, 4.0F}, lume::Color::FromRgba8(0, 255, 0));
  }
  if (frame.commands.size() != 1 || frame.commands.capacity() != capacity) {
    return 1;
  }

  std::println("test_render_frame: ok");
  return 0;
}
