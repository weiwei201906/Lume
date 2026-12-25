import std;
import lume;

namespace {

auto IsValid(const lume::Config& config) -> bool {
  return lume::ValidateConfig(config) && lume::ConfigError(config).empty();
}

auto IsInvalid(const lume::Config& config) -> bool {
  return !lume::ValidateConfig(config) && !lume::ConfigError(config).empty();
}

}  // namespace

auto main() -> int {
  // A directly constructed Config is valid with its defaults.
  if (!IsValid(lume::Config{})) {
    return 1;
  }

  // Lower boundaries are accepted.
  {
    lume::Config config;
    config.window_width = 1;
    config.window_height = 1;
    config.target_fps = 1;
    config.command_capacity = 2;
    config.command_budget = 64;
    config.event_capacity = 16;
    config.replay_timeout_ms = 0;
    if (!IsValid(config)) {
      return 1;
    }
  }

  // Upper boundaries are accepted.
  {
    lume::Config config;
    config.target_fps = 1000;
    config.command_capacity = 1U << 20U;
    config.command_budget = 1U << 24U;
    config.event_capacity = 1U << 20U;
    config.max_frames = 0xFFFFFFFFU;
    config.replay_timeout_ms = 600000;
    if (!IsValid(config)) {
      return 1;
    }
  }

  // Window dimensions must be positive.
  {
    lume::Config config;
    config.window_width = 0;
    if (!IsInvalid(config)) {
      return 1;
    }
  }
  {
    lume::Config config;
    config.window_height = 0;
    if (!IsInvalid(config)) {
      return 1;
    }
  }

  // FPS is bounded on both sides.
  {
    lume::Config config;
    config.target_fps = 0;
    if (!IsInvalid(config)) {
      return 1;
    }
  }
  {
    lume::Config config;
    config.target_fps = 1001;
    if (!IsInvalid(config)) {
      return 1;
    }
  }

  // Render queue capacity.
  {
    lume::Config config;
    config.command_capacity = 1;
    if (!IsInvalid(config)) {
      return 1;
    }
  }
  {
    lume::Config config;
    config.command_capacity = (1U << 20U) + 1U;
    if (!IsInvalid(config)) {
      return 1;
    }
  }

  // Command budget.
  {
    lume::Config config;
    config.command_budget = 63;
    if (!IsInvalid(config)) {
      return 1;
    }
  }
  {
    lume::Config config;
    config.command_budget = (1U << 24U) + 1U;
    if (!IsInvalid(config)) {
      return 1;
    }
  }

  // Event queue capacity.
  {
    lume::Config config;
    config.event_capacity = 15;
    if (!IsInvalid(config)) {
      return 1;
    }
  }
  {
    lume::Config config;
    config.event_capacity = (1U << 20U) + 1U;
    if (!IsInvalid(config)) {
      return 1;
    }
  }

  // Replay timeout: 0 (unlimited) through 600000 ms is accepted; one past the
  // limit is rejected with the replay-timeout wording.
  {
    lume::Config config;
    config.replay_timeout_ms = 600001;
    if (!IsInvalid(config) ||
        lume::ConfigError(config) != "replay timeout must be at most 600000 ms") {
      return 1;
    }
  }

  // A directly mutated field is caught even though the struct was never passed
  // through CreateConfig.
  lume::Config direct;
  direct.command_budget = 1;
  if (lume::ValidateConfig(direct) ||
      lume::ConfigError(direct) != "command budget must be at least 64") {
    return 1;
  }

  std::println("test_config_validation: ok");
  return 0;
}
