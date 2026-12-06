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
  kSave,
  kRestore,
  kClipRect,
};

struct RenderCommand {
  RenderCommandType type = RenderCommandType::kRect;
  Rect rect;
  Color color;

  union {
    float radius;
    float font_size;
  };

  // Non-owning view into Frame::text_arena. The frame owns the bytes for the
  // entire render-thread replay.
  std::string_view text;
};

struct Frame {
  Color clear_color = Color::FromRgba8(24, 26, 32);
  std::uint64_t number = 0;
  Size viewport;
  std::vector<RenderCommand> commands;

  // Text is copied into a per-frame arena; no per-command heap allocation and
  // no dependency on widget string lifetime across threads.
  static constexpr std::size_t kTextArenaSize = 64 * 1024;
  std::array<char, kTextArenaSize> text_arena{};
  std::size_t text_used = 0;
  std::size_t dropped_commands = 0;
  std::size_t dropped_text_bytes = 0;
};

class PaintContext {
 public:
  explicit PaintContext(Frame& frame) noexcept : frame_(&frame) {}

  [[nodiscard]] auto Visible(const Rect& rect) const noexcept -> bool {
    return rect.right > 0.0F && rect.bottom > 0.0F && rect.left < frame_->viewport.width &&
           rect.top < frame_->viewport.height;
  }

  void DrawRect(const Rect& rect, const Color& color) {
    // Rects dominate the command stream, so this append stays on the direct
    // push_back path instead of going through the Push helper below.
    if (frame_->commands.size() >= frame_->commands.capacity()) {
      ++frame_->dropped_commands;
      return;
    }
    frame_->commands.push_back(RenderCommand{RenderCommandType::kRect, rect, color});
  }

  void Save() {
    Push(RenderCommand{RenderCommandType::kSave});
  }

  void Restore() {
    Push(RenderCommand{RenderCommandType::kRestore});
  }

  void ClipRect(const Rect& rect) {
    RenderCommand command;
    command.type = RenderCommandType::kClipRect;
    command.rect = rect;
    Push(std::move(command));
  }

  void DrawRRect(const Rect& rect, const Color& color, float radius) {
    RenderCommand command;
    command.type = RenderCommandType::kRRect;
    command.rect = rect;
    command.color = color;
    command.radius = radius;
    Push(std::move(command));
  }

  void DrawText(std::string_view text, const Point& origin, float font_size, const Color& color) {
    if (frame_->text_used + text.size() > Frame::kTextArenaSize) {
      frame_->dropped_text_bytes += text.size();
      return;
    }
    char* destination = frame_->text_arena.data() + frame_->text_used;
    std::ranges::copy(text, destination);
    RenderCommand command;
    command.type = RenderCommandType::kText;
    command.text = std::string_view{destination, text.size()};
    command.rect.left = origin.x;
    command.rect.top = origin.y;
    command.font_size = font_size;
    command.color = color;
    frame_->text_used += text.size();
    Push(std::move(command));
  }

 private:
  // Appends one fully initialized command. The command vector must keep its
  // reserved capacity for the whole frame, which the caller guarantees.
  void Push(RenderCommand&& command) {
    if (frame_->commands.size() >= frame_->commands.capacity()) {
      ++frame_->dropped_commands;
      return;
    }
    frame_->commands.push_back(std::move(command));
  }

  Frame* frame_;
};

}  // namespace lume
