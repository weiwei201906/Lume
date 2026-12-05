// Render command stream and the frame object handed to the render thread.
module;

#include <cassert>

export module lume.render;

import std;
import lume.core;

export namespace lume {

enum class RenderCommandType : std::uint8_t {
  kRect,
  kRRect,
  kText,
};

struct RenderCommand {
  RenderCommandType type = RenderCommandType::kRect;
  Rect rect;
  Color color;
  float radius = 0.0F;
  float font_size = 16.0F;
  Point text_origin;
  // Non-owning: the owning widget keeps the text alive until the UI thread
  // reuses the frame, which happens only after the render thread presented it.
  std::string_view text;
};

struct Frame {
  Color clear_color = Color::FromRgba8(24, 26, 32);
  std::uint64_t number = 0;
  std::vector<RenderCommand> commands;
};

class PaintContext {
 public:
  explicit PaintContext(Frame& frame) noexcept : frame_(&frame) {}

  void DrawRect(const Rect& rect, const Color& color) {
    assert(frame_->commands.size() < frame_->commands.capacity());
    frame_->commands.push_back(RenderCommand{RenderCommandType::kRect, rect, color});
  }

  void DrawRRect(const Rect& rect, const Color& color, float radius) {
    assert(frame_->commands.size() < frame_->commands.capacity());
    RenderCommand command;
    command.type = RenderCommandType::kRRect;
    command.rect = rect;
    command.color = color;
    command.radius = radius;
    frame_->commands.emplace_back(std::move(command));
  }

  void DrawText(std::string_view text, const Point& origin, float font_size, const Color& color) {
    assert(frame_->commands.size() < frame_->commands.capacity());
    RenderCommand command;
    command.type = RenderCommandType::kText;
    command.text = text;
    command.text_origin = origin;
    command.font_size = font_size;
    command.color = color;
    frame_->commands.emplace_back(std::move(command));
  }

 private:
  Frame* frame_;
};

}  // namespace lume
