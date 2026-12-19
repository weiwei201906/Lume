// Render command stream and the frame object handed to the render thread.
module;

#include <cassert>

export module lume.render;

import std;
import lume.config;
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
  // Default upper bound for the grow-on-demand text arena. The old fixed
  // 64 KiB cap permanently dropped text above it; a frame now grows the arena
  // as it paints, up to this bound. A caller that needs a tighter memory limit
  // can lower Frame::text_arena_limit before the pass.
  static constexpr std::size_t kTextArenaCap = 16 * 1024 * 1024;
  // Single source of truth: Config::kDefaultCommandBudget. BeginPass replaces
  // the frame's budget with the configured value before painting.
  static constexpr std::size_t kCommandBudgetDefault = Config::kDefaultCommandBudget;

  // Text and font paths are copied into a per-frame arena; no per-command heap
  // allocation and no dependency on widget string lifetime across threads.
  // Render commands point into this buffer. The arena may grow during a pass:
  // GrowArena() re-points every already-recorded command at the new buffer so
  // views stay valid. It may never change while the frame is in flight.
  std::vector<char> text_arena = std::vector<char>(kTextArenaFloor);
  std::size_t text_used = 0;
  std::size_t text_high_water = 0;
  // Hard limit for the current pass. text_arena starts at the floor and grows
  // on demand up to this many bytes; a text run that would cross it is dropped
  // whole and its bytes are counted in dropped_text_bytes. Defaults to
  // kTextArenaCap; tests can lower it to exercise the failure path without
  // allocating megabytes.
  std::size_t text_arena_limit = kTextArenaCap;
  std::size_t command_budget = kCommandBudgetDefault;
  std::size_t dropped_commands = 0;
  // Bytes of text and font_path payloads that could not be recorded in the
  // pass that just finished (arena limit reached or command budget exhausted).
  // BeginPass clears it; EndPass records the high-water mark of text_used.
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

  // Records the high-water mark of the pass that just finished. Text admitted
  // during the pass already grew the arena (see GrowArena), so the next pass
  // starts at the same size and reuses the buffer without allocating.
  void EndPass() noexcept {
    if (text_used > text_high_water) {
      text_high_water = text_used;
    }
  }

  // Grows the arena to the last pass's high-water mark, capped by the current
  // limit. Called by BeginPass and by PaintContext construction so a frame
  // reused through the public painting API still adapts. Resizing while the
  // frame is in flight would invalidate the consumer's text views, so that
  // path fails closed and is asserted in debug builds.
  void PrepareArena() {
    if (in_flight) {
      ++reuse_violations;
      AssertReusable();
      return;
    }
    const std::size_t target = std::min(text_high_water, text_arena_limit);
    if (target <= text_arena.size()) {
      return;
    }
    text_arena.resize(target);
  }

  // Makes room for `additional` more arena bytes during the current pass,
  // growing geometrically (toward the limit) when the buffer is too small.
  // Returns false when the request would cross text_arena_limit; the caller
  // must then drop the whole run without consuming any bytes. Growing
  // reallocates text_arena, so GrowArena re-points the text views of commands
  // already recorded in this pass.
  [[nodiscard]] auto EnsureArenaCapacity(std::size_t additional) -> bool {
    if (in_flight || text_used > text_arena.size() || text_used > text_arena_limit ||
        additional > text_arena_limit - text_used) {
      return false;
    }
    const std::size_t required = text_used + additional;
    if (required <= text_arena.size()) {
      return true;
    }
    // Double the buffer toward the limit without overflowing size arithmetic;
    // always make room for the request itself even if it exceeds the doubled
    // size (a single large text run).
    std::size_t doubled = text_arena_limit;
    if (text_arena.size() <= text_arena_limit / 2) {
      doubled = text_arena.size() * 2;
    }
    const std::size_t target = std::min(text_arena_limit, std::max(required, doubled));
    GrowArena(target);
    return true;
  }

  // Reallocates text_arena to `target` bytes, copies the used prefix, and
  // repairs every text command's views so they point into the new buffer.
  // Copying font paths and text to the arena after this call cannot invalidate
  // earlier commands. The caller must not hold views into the old arena.
  void GrowArena(std::size_t target) {
    if (in_flight || target <= text_arena.size()) {
      return;
    }
    char* const old_data = text_arena.data();
    std::vector<char> grown(target);
    std::ranges::copy(std::span{old_data, text_used}, grown.data());
    text_arena.swap(grown);
    for (RenderCommand& command : commands) {
      if (command.type != RenderCommandType::kText) {
        continue;
      }
      if (!command.text.empty()) {
        const auto offset = static_cast<std::size_t>(command.text.data() - old_data);
        command.text = std::string_view{text_arena.data() + offset, command.text.size()};
      }
      if (!command.font_path.empty()) {
        const auto offset = static_cast<std::size_t>(command.font_path.data() - old_data);
        command.font_path = std::string_view{text_arena.data() + offset, command.font_path.size()};
      }
    }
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
    const std::size_t path_size = font_path.size();
    const std::size_t text_size = text.size();
    const std::size_t limit = frame_->text_arena_limit;
    const std::size_t used = frame_->text_used;
    // Admit font_path and text as one unit. The limit check is written so the
    // additions cannot overflow, and it runs before either string is copied:
    // a run that does not fit leaves no stranded font_path bytes behind.
    const bool fits_limit =
        used <= limit && path_size <= limit - used && text_size <= limit - used - path_size;
    if (!fits_limit || !ReserveCommandSlot()) {
      // A full command budget also means the text payload was not recorded.
      if (fits_limit) {
        ++frame_->dropped_commands;
      }
      frame_->dropped_text_bytes += path_size + text_size;
      return;
    }
    if (!frame_->EnsureArenaCapacity(path_size + text_size)) {
      // Defensive: fits_limit already checked the same bound. Drop the whole
      // run and count every byte instead of leaving a partial copy behind.
      frame_->dropped_text_bytes += path_size + text_size;
      return;
    }
    char* const destination = frame_->text_arena.data() + frame_->text_used;
    std::ranges::copy(font_path, destination);
    std::ranges::copy(text, destination + path_size);
    // Empty sources keep the null/empty view spelling the old CopyToArena used.
    const std::string_view stored_path =
        font_path.empty() ? std::string_view{} : std::string_view{destination, path_size};
    const std::string_view stored_text =
        text.empty() ? std::string_view{} : std::string_view{destination + path_size, text_size};
    frame_->text_used += path_size + text_size;
    RenderCommand command;
    command.type = RenderCommandType::kText;
    command.text = stored_text;
    command.font_path = stored_path;
    command.rect.left = origin.x;
    command.rect.top = origin.y;
    command.font_size = font_size;
    command.color = Rgba8::FromColor(color);
    // ReserveCommandSlot() already made room, so this push cannot drop.
    frame_->commands.push_back(std::move(command));
  }

 private:
  // Makes room for one more command under the budget, growing the buffer
  // toward command_budget when needed. Returns false when the budget is full;
  // the caller counts the dropped command. The effective limit is
  // min(commands.capacity(), command_budget): a budget shrunk below a capacity
  // grown by an earlier pass cannot store commands past the new budget.
  [[nodiscard]] auto ReserveCommandSlot() -> bool {
    const std::size_t budget = frame_->command_budget;
    const std::size_t capacity = frame_->commands.capacity();
    const std::size_t limit = std::min(capacity, budget);
    if (frame_->commands.size() >= limit) {
      if (frame_->commands.size() >= budget) {
        return false;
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
    return true;
  }

  // Appends one fully initialized command. Commands past the budget are
  // dropped and counted to keep replay time bounded.
  void Push(RenderCommand&& command) {
    if (!active_) {
      return;
    }
    if (!ReserveCommandSlot()) {
      ++frame_->dropped_commands;
      return;
    }
    frame_->commands.push_back(std::move(command));
  }

  Frame* frame_;
  bool active_ = false;
};

}  // namespace lume
