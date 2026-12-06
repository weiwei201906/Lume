// Lume configuration.
//
// Window identity and size are user-code decisions: set them on the Config
// returned by CreateConfig. gflags only carries runtime knobs that are useful
// to change without a rebuild.
export module lume.config;

import std;

export namespace lume {

inline constexpr std::string_view kLumeVersion = "0.1.4";

struct Config {
  std::string window_title{"Lume"};
  std::uint32_t window_width{1280};
  std::uint32_t window_height{720};
  std::uint32_t target_fps{60};
  std::uint32_t max_frames{0};
  std::size_t command_capacity{64};
  std::size_t command_budget{16384};
  std::size_t event_capacity{256};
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

// Parses gflags, validates the runtime knobs, and initializes glog. The caller
// owns the returned mutable configuration and may set window fields before
// constructing an Application.
auto CreateConfig(int* argc, char*** argv) -> std::shared_ptr<Config>;

}  // namespace lume

