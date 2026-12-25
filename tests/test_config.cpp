import std;
import lume;

// #67: the command-budget default lives in one place and both consumers use it.
static_assert(lume::Config::kDefaultCommandBudget == std::size_t{16} * 1024);
static_assert(lume::Frame::kCommandBudgetDefault == lume::Config::kDefaultCommandBudget);
static_assert(lume::Config{}.command_budget == lume::Frame::kCommandBudgetDefault);
static_assert(lume::Config::kDefaultReplayTimeoutMs == 5000);
static_assert(lume::Config{}.replay_timeout_ms == lume::Config::kDefaultReplayTimeoutMs);

namespace {

// Builds the mutable argc/argv shape CreateConfig takes from string literals.
// CreateConfig copies what it needs, so the storage only has to outlive the
// call.
auto CreateConfigFrom(std::initializer_list<std::string_view> arguments)
    -> std::shared_ptr<lume::Config> {
  std::vector<std::string> storage;
  storage.reserve(arguments.size());
  for (const std::string_view argument : arguments) {
    storage.emplace_back(argument);
  }
  std::vector<char*> argv;
  argv.reserve(storage.size());
  for (std::string& argument : storage) {
    argv.push_back(argument.data());
  }
  int argc = static_cast<int>(argv.size());
  char** argv_pointer = argv.data();  // NOLINT(misc-const-correctness): CreateConfig takes char***
  return lume::CreateConfig(&argc, &argv_pointer);
}

auto IsDefault(const lume::Config& config) -> bool {
  return config.target_fps == 60 && config.max_frames == 0 && config.command_capacity == 64 &&
         config.command_budget == lume::Config::kDefaultCommandBudget &&
         config.event_capacity == 256 &&
         config.replay_timeout_ms == lume::Config::kDefaultReplayTimeoutMs &&
         config.font_path.empty() && config.window_title == "Lume" && config.window_width == 1280 &&
         config.window_height == 720;
}

}  // namespace

auto main() -> int {
  // With no flags every runtime knob keeps its documented default and the
  // window fields stay open for application code to set.
  {
    const std::shared_ptr<lume::Config> config = CreateConfigFrom({"test_config"});
    if (config == nullptr || !IsDefault(*config)) {
      return 1;
    }
    if (config->command_budget != lume::Frame::kCommandBudgetDefault ||
        config->replay_timeout_ms != 5000) {
      return 1;
    }
  }

  // The replay deadline is configurable; 0 means no deadline. The
  // default is generous so a slow software/CI renderer does not trip it.
  {
    const std::shared_ptr<lume::Config> config =
        CreateConfigFrom({"test_config", "--replay_timeout_ms=1250"});
    if (config == nullptr || config->replay_timeout_ms != 1250) {
      return 1;
    }
  }
  {
    const std::shared_ptr<lume::Config> config =
        CreateConfigFrom({"test_config", "--replay_timeout_ms=0"});
    if (config == nullptr || config->replay_timeout_ms != 0) {
      return 1;
    }
  }

  // Directly constructed Config values get the same bounds: 0 and the upper
  // limit are accepted, one past the limit is rejected.
  {
    lume::Config config;
    config.replay_timeout_ms = 0;
    if (!lume::ValidateConfig(config)) {
      return 1;
    }
    config.replay_timeout_ms = 600000;
    if (!lume::ValidateConfig(config)) {
      return 1;
    }
    config.replay_timeout_ms = 600001;
    if (lume::ValidateConfig(config) ||
        lume::ConfigError(config) != "replay timeout must be at most 600000 ms") {
      return 1;
    }
  }

  // Every flag is parsed, mixing --flag=value and --flag value. A font path
  // with a space must arrive as one string, not be split into a positional.
  {
    const std::shared_ptr<lume::Config> config = CreateConfigFrom({
        "test_config",
        "--target_fps=30",
        "--render_queue_capacity",
        "32",
        "--max_frames=7",
        "--command_budget",
        "128",
        "--event_queue_capacity=512",
        "--replay_timeout_ms=1250",
        "--font_path",
        "C:/Fonts/My Font.ttf",
    });
    if (config == nullptr) {
      return 1;
    }
    if (config->target_fps != 30 || config->max_frames != 7 || config->command_capacity != 32 ||
        config->command_budget != 128 || config->event_capacity != 512 ||
        config->replay_timeout_ms != 1250 || config->font_path != "C:/Fonts/My Font.ttf") {
      return 1;
    }
    if (config->window_title != "Lume" || config->window_width != 1280 ||
        config->window_height != 720) {
      return 1;
    }
  }

  // The unsigned value domain stays gflags-compatible: hexadecimal with 0x,
  // an optional leading '+', and leading spaces before a decimal value.
  {
    const std::shared_ptr<lume::Config> config = CreateConfigFrom({
        "test_config",
        "--target_fps=0x1E",
        "--max_frames=+7",
        "--render_queue_capacity= 32",
        "--command_budget=0x80",
        "--event_queue_capacity=0x200",
    });
    if (config == nullptr) {
      return 1;
    }
    if (config->target_fps != 30 || config->max_frames != 7 || config->command_capacity != 32 ||
        config->command_budget != 128 || config->event_capacity != 512) {
      return 1;
    }
  }

  // Upper bounds accepted by ConfigError still parse: target_fps is uint32,
  // and max_frames is a uint32 that accepts its full range.
  {
    const std::shared_ptr<lume::Config> config = CreateConfigFrom({
        "test_config",
        "--target_fps=1000",
        "--max_frames=4294967295",
        "--render_queue_capacity=1048576",
        "--command_budget=16777216",
        "--event_queue_capacity=1048576",
    });
    if (config == nullptr) {
      return 1;
    }
    if (config->target_fps != 1000 || config->max_frames != 4294967295U ||
        config->command_capacity != 1048576 || config->command_budget != 16777216 ||
        config->event_capacity != 1048576) {
      return 1;
    }
  }

  // A repeated flag keeps the last value, as gflags did.
  {
    const std::shared_ptr<lume::Config> config =
        CreateConfigFrom({"test_config", "--target_fps=30", "--target_fps", "45"});
    if (config == nullptr || config->target_fps != 45) {
      return 1;
    }
  }

  // Positional arguments are left alone, flags after them are still parsed,
  // and everything after "--" is a positional argument.
  {
    const std::shared_ptr<lume::Config> config = CreateConfigFrom({
        "test_config",
        "positional",
        "--target_fps=31",
        "--",
        "--max_frames=7",
        "--font_path=ignored.ttf",
    });
    if (config == nullptr) {
      return 1;
    }
    if (config->target_fps != 31 || config->max_frames != 0 || !config->font_path.empty()) {
      return 1;
    }
  }

  std::println("test_config: ok");
  return 0;
}
