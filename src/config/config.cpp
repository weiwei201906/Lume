module;

#include <cstdio>
#include <gflags/gflags.h>

module lume.config;

import std;

DEFINE_string(lume_title, "Lume", "Window title.");
DEFINE_int32(lume_width, 1280, "Window width in logical pixels.");
DEFINE_int32(lume_height, 720, "Window height in logical pixels.");
DEFINE_int32(lume_target_fps, 60, "Target frame rate.");
DEFINE_int32(lume_max_frames, 0, "Stop after this many frames (0 = until the window closes).");
DEFINE_bool(lume_headless, false, "Run without a native window.");
DEFINE_bool(lume_validation, false, "Enable expensive debug validation.");
DEFINE_int32(lume_frame_slots, 3, "Number of frame slots (2 or 3).");
DEFINE_int32(lume_command_capacity, 16384, "Render commands per frame.");
DEFINE_int32(lume_event_capacity, 256, "Engine events in flight.");
DEFINE_string(lume_font_path, "", "Path to the default TTF/OTF font.");

namespace lume {
namespace {

auto ConfigSlot() -> std::shared_ptr<const Config>& {
  static std::shared_ptr<const Config> config;
  return config;
}

auto MakeDefaultConfig() -> std::shared_ptr<const Config> {
  return std::make_shared<const Config>();
}

auto Validate(const Config& config) -> bool {
  if (config.window_width <= 0 || config.window_height <= 0) {
    std::fprintf(stderr, "lume: window dimensions must be positive\n");
    return false;
  }
  if (config.target_fps <= 0) {
    std::fprintf(stderr, "lume: target fps must be positive\n");
    return false;
  }
  if (config.frame_slot_count < 2 || config.frame_slot_count > 4) {
    std::fprintf(stderr, "lume: frame slots must be between 2 and 4\n");
    return false;
  }
  if (config.command_capacity < 64) {
    std::fprintf(stderr, "lume: command capacity must be at least 64\n");
    return false;
  }
  if (config.event_capacity < 16) {
    std::fprintf(stderr, "lume: event capacity must be at least 16\n");
    return false;
  }
  return true;
}

}  // namespace

auto InitializeConfig(int* argc, char*** argv) -> bool {
  gflags::SetUsageMessage("Lume UI framework");
  gflags::SetVersionString("0.1.0");
  gflags::ParseCommandLineFlags(argc, argv, true);

  Config config;
  config.window_title = FLAGS_lume_title;
  config.window_width = FLAGS_lume_width;
  config.window_height = FLAGS_lume_height;
  config.target_fps = FLAGS_lume_target_fps;
  config.max_frames = FLAGS_lume_max_frames;
  config.headless = FLAGS_lume_headless;
  config.enable_validation = FLAGS_lume_validation;
  config.frame_slot_count = static_cast<std::size_t>(FLAGS_lume_frame_slots);
  config.command_capacity = static_cast<std::size_t>(FLAGS_lume_command_capacity);
  config.event_capacity = static_cast<std::size_t>(FLAGS_lume_event_capacity);
  config.font_path = FLAGS_lume_font_path;

  if (!Validate(config)) {
    return false;
  }

  ConfigSlot() = std::make_shared<const Config>(std::move(config));
  return true;
}

auto GetConfig() -> std::shared_ptr<const Config> {
  auto& config = ConfigSlot();
  if (config == nullptr) {
    config = MakeDefaultConfig();
  }
  return config;
}

}  // namespace lume
