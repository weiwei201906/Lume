// Lume configuration.
//
// Window identity and size are user-code decisions: set them on the Config
// returned by CreateConfig. gflags only carries runtime knobs that are useful
// to change without a rebuild.
export module lume.config;

import std;

export namespace lume {

struct Config {
  std::string window_title{"Lume"};
  int window_width{1280};
  int window_height{720};
  int target_fps{60};
  int max_frames{0};
  std::size_t command_capacity{64};
  std::size_t command_budget{16384};
  std::size_t event_capacity{256};
  std::string font_path;
};

// Parses gflags, validates the runtime knobs, and initializes glog. The caller
// owns the returned mutable configuration and may set window fields before
// constructing an Application.
auto CreateConfig(int* argc, char*** argv) -> std::shared_ptr<Config>;

}  // namespace lume
