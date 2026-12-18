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
  // Packed 8-bit sRGB. Widgets convert once when recording the command and the
  // embedder builds its backend color from these bytes directly.
  Rgba8 color;

  union {
    float radius;
    float font_size;
  };

  // Non-owning views into Frame::text_arena. The frame owns the bytes for the
  // entire render-thread replay.
  std::string_view text;
  // Empty means the embedder's default typeface; a non-empty value selects a
  // per-Text user font.
  std::string_view font_path;
};

struct Frame {
  Color clear_color = Color::FromRgba8(24, 26, 32);
  std::uint64_t number = 0;
  Size viewport;
  std::vector<RenderCommand> commands;

  // The command buffer and the text arena start at a small floor and grow to
  // the high-water mark the frame actually reaches, so an idle frame does not
  // reserve the full Config::command_budget or a fixed 64 KiB text arena.
  // Reusing one Frame after warm-up keeps steady-state painting allocation-free.
  static constexpr std::size_t kCommandFloor = 1024;
  static constexpr std::size_t kTextArenaFloor = 4 * 1024;
  // Old fixed arena size; the arena may grow up to this cap but starts small.
  static constexpr std::size_t kTextArenaCap = 64 * 1024;
  // Matches Config::command_budget; BeginPass replaces it with the configured
  // budget before painting.
  static constexpr std::size_t kCommandBudgetDefault = 16 * 1024;

  // Text is copied into a per-frame arena; no per-command heap allocation and
  // no dependency on widget string lifetime across threads. Render commands
  // point into this buffer, so it may only grow between paint passes.
  std::vector<char> text_arena = std::vector<char>(kTextArenaFloor);
  std::size_t text_used = 0;
  std::size_t text_high_water = 0;
  std::size_t command_budget = kCommandBudgetDefault;
  std::size_t dropped_commands = 0;
  std::size_t dropped_text_bytes = 0;

  // In-flight guard for the text views. Render commands hold string_views into
  // text_arena, so the arena and command buffer must stay untouched for the
  // whole time the render thread is replaying them. The producer calls
  // MarkInFlight() before handing the frame off and the consumer calls
  // MarkPresented() when replay finishes.
  //
  // A frame that is still in flight is never reused: BeginPass and PaintContext
  // fail closed (the previous pass's commands and text views stay intact) and
  // count a violation in reuse_violations. Debug builds can also assert the
  // state with AssertReusable() or IsInFlight().
  bool in_flight = false;
  std::size_t reuse_violations = 0;

  void MarkInFlight() noexcept {
    AssertReusable();
    in_flight = true;
  }

  void MarkPresented() noexcept {
    in_flight = false;
  }

  // Assertable invariant: the frame is not currently owned by the consumer.
  void AssertReusable() const noexcept {
    assert(!in_flight && "Frame reused while the previous pass is still in flight");
  }

  [[nodiscard]] auto IsInFlight() const noexcept -> bool {
    return in_flight;
  }

  [[nodiscard]] auto ReuseViolations() const noexcept -> std::size_t {
    return reuse_violations;
  }

  // Starts a paint pass. The caller must not invoke this while the frame is in
  // flight: resetting the commands or growing the arena would invalidate the
  // previous frame's text views. An in-flight reuse is refused and counted;
  // otherwise reserves the command floor within the budget and grows the arena
  // to the high-water mark recorded by the previous EndPass.
  void BeginPass(std::size_t budget) {
    if (in_flight) {
      ++reuse_violations;
      return;
    }
    command_budget = budget;
    commands.clear();
    text_used = 0;
    dropped_commands = 0;
    dropped_text_bytes = 0;
    const std::size_t command_target = std::min(command_budget, kCommandFloor);
    if (commands.capacity() < command_target) {
      commands.reserve(command_target);
    }
    PrepareArena();
  }

  // Records the high-water marks of the pass that just finished. Dropped text
  // is included so a frame that overflowed the arena sizes it for next time.
  void EndPass() noexcept {
    const std::size_t requested = text_used + dropped_text_bytes;
    if (requested > text_high_water) {
      text_high_water = requested;
    }
  }

  // Grows the arena to the last pass's high-water mark, capped by
  // kTextArenaCap. Called by BeginPass and by PaintContext construction so a
  // frame reused through the public painting API still adapts. Resizing while
  // the frame is in flight would invalidate the consumer's text views, so that
  // path fails closed and is asserted in debug builds.
  void PrepareArena() {
    if (in_flight) {
      ++reuse_violations;
      AssertReusable();
      return;
    }
    if (text_high_water <= text_arena.size()) {
      return;
    }
    text_arena.resize(std::min(text_high_water, kTextArenaCap));
  }
};

class PaintContext {
 public:
  explicit PaintContext(Frame& frame) : frame_(&frame) {
    // A context on an in-flight frame fails closed: recording into the command
    // buffer or arena would race with the render thread's replay. The guard in
    // BeginPass already catches the normal reuse path; this covers callers that
    // construct a context directly.
    if (frame_->IsInFlight()) {
      ++frame_->reuse_violations;
      return;
    }
    active_ = true;
    // Grow between passes only; commands recorded by the caller for this pass
    // are never invalidated because the arena only changes here.
    frame_->PrepareArena();
  }

  ~PaintContext() {
    if (active_) {
      frame_->EndPass();
    }
  }

  PaintContext(const PaintContext&) = delete;
  PaintContext& operator=(const PaintContext&) = delete;
  PaintContext(PaintContext&&) = delete;
  PaintContext& operator=(PaintContext&&) = delete;

  // False when the context was refused because the frame was in flight.
  [[nodiscard]] auto IsActive() const noexcept -> bool {
    return active_;
  }

  [[nodiscard]] auto Visible(const Rect& rect) const noexcept -> bool {
    return rect.right > 0.0F && rect.bottom > 0.0F && rect.left < frame_->viewport.width &&
           rect.top < frame_->viewport.height;
  }

  void DrawRect(const Rect& rect, const Color& color) {
    Push(RenderCommand{RenderCommandType::kRect, rect, Rgba8::FromColor(color)});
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
    command.color = Rgba8::FromColor(color);
    command.radius = radius;
    Push(std::move(command));
  }

  void DrawText(std::string_view text, const Point& origin, float font_size, const Color& color,
                std::string_view font_path = {}) {
    if (!active_) {
      return;
    }
    const std::string_view stored_path = CopyToArena(font_path);
    if (!font_path.empty() && stored_path.empty()) {
      frame_->dropped_text_bytes += font_path.size();
      return;
    }
    const std::string_view stored_text = CopyToArena(text);
    if (!text.empty() && stored_text.empty()) {
      frame_->dropped_text_bytes += text.size();
      return;
    }
    RenderCommand command;
    command.type = RenderCommandType::kText;
    command.text = stored_text;
    command.font_path = stored_path;
    command.rect.left = origin.x;
    command.rect.top = origin.y;
    command.font_size = font_size;
    command.color = Rgba8::FromColor(color);
    Push(std::move(command));
  }

 private:
  // Copies a string into the frame arena and returns a view of the copy. An
  // empty result means the arena is full (an empty source also returns empty).
  auto CopyToArena(std::string_view source) -> std::string_view {
    if (!active_ || source.empty()) {
      return {};
    }
    if (frame_->text_used > frame_->text_arena.size() ||
        source.size() > frame_->text_arena.size() - frame_->text_used) {
      return {};
    }
    char* destination = frame_->text_arena.data() + frame_->text_used;
    std::ranges::copy(source, destination);
    frame_->text_used += source.size();
    return std::string_view{destination, source.size()};
  }

  // Appends one fully initialized command. The effective limit is
  // min(commands.capacity(), command_budget): a budget shrunk below a capacity
  // grown by an earlier pass cannot store commands past the new budget. The
  // buffer doubles toward the budget when the limit is the current capacity,
  // and commands past the budget are dropped to keep replay time bounded.
  void Push(RenderCommand&& command) {
    if (!active_) {
      return;
    }
    const std::size_t budget = frame_->command_budget;
    const std::size_t capacity = frame_->commands.capacity();
    const std::size_t limit = std::min(capacity, budget);
    if (frame_->commands.size() >= limit) {
      if (frame_->commands.size() >= budget) {
        ++frame_->dropped_commands;
        return;
      }
      // capacity < budget and the buffer is full: grow toward the budget
      // without overflowing the size arithmetic.
      std::size_t next = 0;
      if (capacity == 0) {
        next = std::min(Frame::kCommandFloor, budget);
      } else if (capacity > budget / 2) {
        next = budget;
      } else {
        next = std::min(capacity * 2, budget);
      }
      frame_->commands.reserve(next);
    }
    frame_->commands.push_back(std::move(command));
  }

  Frame* frame_;
  bool active_ = false;
};

}  // namespace lume
