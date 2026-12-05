// Lume configuration.
//
// Flags are parsed once before any thread starts. The resulting Config is
// immutable and shared by the application, engine, and embedder.
export module lume.config;

import std;

export namespace lume {

struct Config {
  std::string window_title{"Lume"};
  int window_width{1280};
  int window_height{720};
  int target_fps{60};
  int max_frames{0};
  bool headless{false};
  bool enable_validation{false};
  std::size_t frame_slot_count{3};
  std::size_t command_capacity{16384};
  std::size_t event_capacity{256};
  std::string font_path;
};

// Parses gflags from argv, validates the values, and publishes the immutable
// configuration. Call once, before creating an Application.
auto InitializeConfig(int* argc, char*** argv) -> bool;

// Returns the published configuration. Returns a default configuration if
// InitializeConfig has not run, so tests can use the module without flags.
auto GetConfig() -> std::shared_ptr<const Config>;

}  // namespace lume
