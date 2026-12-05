module;

#include <gflags/gflags.h>
#include <glog/logging.h>

module lume.config;

import std;

DEFINE_int32(target_fps, 60, "Target frame rate.");
DEFINE_int32(max_frames, 0, "Stop after this many frames (0 = until the window closes).");
DEFINE_uint64(render_queue_capacity, 64, "Frames that may be queued for the render thread.");
DEFINE_uint64(command_budget, 16384, "Render commands reserved per frame.");
DEFINE_uint64(event_queue_capacity, 256, "Engine events that may be in flight.");
DEFINE_string(font_path, "", "Path to the default TTF/OTF font.");

namespace lume {
namespace {

auto Validate(const Config& config) -> bool {
  if (config.window_width == 0 || config.window_height == 0) {
    LOG(ERROR) << "window dimensions must be positive";
    return false;
  }
  if (config.target_fps == 0) {
    LOG(ERROR) << "target fps must be positive";
    return false;
  }
  if (config.command_capacity < 2) {
    LOG(ERROR) << "render queue capacity must be at least 2";
    return false;
  }
  if (config.command_capacity > (1U << 20U)) {
    LOG(ERROR) << "render queue capacity is unreasonably large";
    return false;
  }
  if (config.command_budget < 64) {
    LOG(ERROR) << "command budget must be at least 64";
    return false;
  }
  if (config.command_budget > (1U << 24U)) {
    LOG(ERROR) << "command budget is unreasonably large";
    return false;
  }
  if (config.event_capacity < 16) {
    LOG(ERROR) << "event queue capacity must be at least 16";
    return false;
  }
  if (config.event_capacity > (1U << 20U)) {
    LOG(ERROR) << "event queue capacity is unreasonably large";
    return false;
  }
  if (config.target_fps > 1000) {
    LOG(ERROR) << "target fps must be at most 1000";
    return false;
  }
  return true;
}

}  // namespace

auto CreateConfig(int* argc, char*** argv) -> std::shared_ptr<Config> {
  if (argc == nullptr || argv == nullptr || *argv == nullptr) {
    return nullptr;
  }
  google::InitGoogleLogging((*argv)[0]);
  google::SetStderrLogging(google::GLOG_INFO);
  FLAGS_logtostderr = true;
  LOG(INFO) << "Lume " << kLumeVersion;

  gflags::SetUsageMessage("Lume UI framework");
  gflags::SetVersionString(std::string{kLumeVersion});
  gflags::ParseCommandLineFlags(argc, argv, true);

  auto config = std::make_shared<Config>();
  if (FLAGS_target_fps < 0 || FLAGS_max_frames < 0) {
    LOG(ERROR) << "fps and frame limits must not be negative";
    return nullptr;
  }
  config->target_fps = static_cast<std::uint32_t>(FLAGS_target_fps);
  config->max_frames = static_cast<std::uint32_t>(FLAGS_max_frames);
  config->command_capacity = FLAGS_render_queue_capacity;
  config->command_budget = FLAGS_command_budget;
  config->event_capacity = FLAGS_event_queue_capacity;
  config->font_path = FLAGS_font_path;

  if (!Validate(*config)) {
    return nullptr;
  }
  return config;
}

}  // namespace lume
