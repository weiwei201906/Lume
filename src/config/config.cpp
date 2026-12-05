module;

#include <gflags/gflags.h>
#include <glog/logging.h>

module lume.config;

import std;

DEFINE_int32(target_fps, 60, "Target frame rate.");
DEFINE_int32(max_frames, 0, "Stop after this many frames (0 = until the window closes).");
DEFINE_int32(render_queue_capacity, 64, "Frames that may be queued for the render thread.");
DEFINE_int32(command_budget, 16384, "Render commands reserved per frame.");
DEFINE_int32(event_queue_capacity, 256, "Engine events that may be in flight.");
DEFINE_string(font_path, "", "Path to the default TTF/OTF font.");

namespace lume {
namespace {

auto Validate(const Config& config) -> bool {
  if (config.window_width <= 0 || config.window_height <= 0) {
    LOG(ERROR) << "window dimensions must be positive";
    return false;
  }
  if (config.target_fps <= 0) {
    LOG(ERROR) << "target fps must be positive";
    return false;
  }
  if (config.command_capacity < 2) {
    LOG(ERROR) << "render queue capacity must be at least 2";
    return false;
  }
  if (config.command_budget < 64) {
    LOG(ERROR) << "command budget must be at least 64";
    return false;
  }
  if (config.event_capacity < 16) {
    LOG(ERROR) << "event queue capacity must be at least 16";
    return false;
  }
  return true;
}

}  // namespace

auto CreateConfig(int* argc, char*** argv) -> std::shared_ptr<Config> {
  google::InitGoogleLogging((*argv)[0]);
  google::SetStderrLogging(google::GLOG_INFO);
  FLAGS_logtostderr = 1;

  gflags::SetUsageMessage("Lume UI framework");
  gflags::SetVersionString("0.1.0");
  gflags::ParseCommandLineFlags(argc, argv, true);

  auto config = std::make_shared<Config>();
  config->target_fps = FLAGS_target_fps;
  config->max_frames = FLAGS_max_frames;
  config->command_capacity = static_cast<std::size_t>(FLAGS_render_queue_capacity);
  config->command_budget = static_cast<std::size_t>(FLAGS_command_budget);
  config->event_capacity = static_cast<std::size_t>(FLAGS_event_queue_capacity);
  config->font_path = FLAGS_font_path;

  if (!Validate(*config)) {
    return nullptr;
  }
  return config;
}

}  // namespace lume
