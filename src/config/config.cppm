// Lume configuration.
//
// Window identity and size are user-code decisions: set them on the Config
// returned by CreateConfig. mcpplibs.cmdline only carries runtime knobs that
// are useful to change without a rebuild.
export module lume.config;

import std;

export namespace lume {

inline constexpr std::string_view kLumeVersion = "0.2.1";

struct Config {
  // Default per-frame render command budget. This is the single source of
  // truth: Config::command_budget, CreateConfig's flag defaults, and
  // Frame::kCommandBudgetDefault all derive from it.
  static constexpr std::size_t kDefaultCommandBudget = 16 * 1024;
  // Default deadline for one submitted frame to finish replay on the render
  // thread. It is deliberately generous: a software GL or CI renderer can be
  // slower than a desktop GPU, and the wait covers replay submission, not a
  // display vsync. 0 disables the deadline (wait until the frame completes or
  // the render thread stops).
  static constexpr std::uint32_t kDefaultPresentTimeoutMs = 5000;

  std::string window_title{"Lume"};
  // Window client size in logical DIPs (96 DPI units), not physical pixels.
  // The native window is sized and the render target is scaled by the display's
  // DPI factor, so the same logical layout stays visually identical at 100%,
  // 150%, and 200%. At 150% a 1280x720 request opens a 1920x1080 physical
  // client area while widgets still lay out in 1280x720 logical units.
  std::uint32_t window_width{1280};
  std::uint32_t window_height{720};
  std::uint32_t target_fps{60};
  std::uint32_t max_frames{0};
  std::size_t command_capacity{64};
  std::size_t command_budget{kDefaultCommandBudget};
  std::size_t event_capacity{256};
  // Milliseconds Application::Run waits for a submitted frame to finish
  // replay before failing closed. 0 means no deadline. The runtime flag is
  // `present_timeout_ms`; values above 600000 ms are rejected by ConfigError.
  std::uint32_t present_timeout_ms{kDefaultPresentTimeoutMs};
  std::string font_path;
};

// Platform font locations tried when the user does not configure font_path.
// Framework and embedder both consume this single list.
inline constexpr std::array<std::string_view, 6> kDefaultFontCandidates = {
    "C:/Windows/Fonts/segoeui.ttf",
    "C:/Windows/Fonts/arial.ttf",
    "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
    "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
    "/System/Library/Fonts/Helvetica.ttc",
    "/System/Library/Fonts/SFNS.ttf",
};

// Returns the first validation failure for `config`, or an empty view when
// every field is within its supported range. The returned message is a string
// literal, so the view stays valid for the lifetime of the program.
[[nodiscard]] auto ConfigError(const Config& config) noexcept -> std::string_view;

// True when `config` would be accepted by CreateConfig. Callers that construct
// a Config directly (instead of through CreateConfig) must validate it before
// handing it to an Application; CreateConfig itself logs ConfigError() and
// returns nullptr.
[[nodiscard]] inline auto ValidateConfig(const Config& config) noexcept -> bool {
  return ConfigError(config).empty();
}

// Parses the runtime flags with mcpplibs.cmdline, validates the runtime knobs,
// and initializes glog. `--help` and `--version` print and terminate the
// process with status 0; a usage error (unknown option, missing value, or a
// value that is not an unsigned integer) prints to stderr and terminates with
// status 2. A semantic validation failure is logged and returns nullptr. The
// caller owns the returned mutable configuration and may set window fields
// before constructing an Application.
auto CreateConfig(int* argc, char*** argv) -> std::shared_ptr<Config>;

}  // namespace lume
