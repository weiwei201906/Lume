module;

#include <glog/logging.h>

module lume.config;

import std;
import mcpplibs.cmdline;

namespace lume {

namespace {

// gflags accepted decimal and 0x-prefixed hexadecimal unsigned integers, an
// optional leading '+', and leading spaces for decimal values. cmdline leaves
// value syntax to the program (its value_type<T>() is decimal-only and
// refuses a sign or whitespace), so this helper keeps the wider gflags input
// domain. `limit` is the flag's own width: uint32 for target_fps and
// max_frames, uint64 for the capacity flags that gflags defined as uint64.
// A negative value, trailing characters, an empty value, or overflow past
// `limit` is rejected.
auto ParseUnsignedFlag(std::string_view text, std::uint64_t limit) -> std::optional<std::uint64_t> {
  int base = 10;
  if (text.size() >= 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) {
    base = 16;
  }
  while (!text.empty() && text.front() == ' ') {
    text.remove_prefix(1);
  }
  if (text.empty() || text.front() == '-') {
    return std::nullopt;
  }
  if (base == 16) {
    // std::from_chars does not recognise the 0x prefix itself.
    text.remove_prefix(2);
  } else if (text.front() == '+') {
    text.remove_prefix(1);
  }
  if (text.empty() || text.front() == '-' || text.front() == '+') {
    return std::nullopt;
  }
  std::uint64_t value = 0;
  const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value, base);
  if (error != std::errc{} || end != text.data() + text.size() || value > limit) {
    return std::nullopt;
  }
  return value;
}

// Reads one optional unsigned flag into `out`. An absent flag keeps `out`
// unchanged. Reports failures in the same shape cmdline uses for its own
// usage errors and returns false so the action can end with status 2.
auto ReadUnsignedFlag(const mcpplibs::cmdline::ParsedArgs& args, std::string_view name,
                      std::uint64_t limit, std::uint64_t& out) -> bool {
  const std::optional<std::string> text = args.value(name);
  if (!text) {
    return true;
  }
  const std::optional<std::uint64_t> value = ParseUnsignedFlag(*text, limit);
  if (!value) {
    std::println(std::cerr, "lume: option --{} takes a non-negative integer, not `{}`", name,
                 *text);
    std::println(std::cerr, "lume: see 'lume --help'");
    return false;
  }
  out = *value;
  return true;
}

// Config stores capacities as std::size_t. The flags are uint64 like they were
// under gflags; if size_t is narrower on some platform, clamp to its maximum so
// ConfigError reports the value as unreasonably large instead of wrapping it.
auto NarrowCapacity(std::uint64_t value) -> std::size_t {
  if constexpr (sizeof(std::size_t) < sizeof(std::uint64_t)) {
    if (value > std::numeric_limits<std::size_t>::max()) {
      return std::numeric_limits<std::size_t>::max();
    }
  }
  return static_cast<std::size_t>(value);
}

}  // namespace

auto ConfigError(const Config& config) noexcept -> std::string_view {
  if (config.window_width == 0 || config.window_height == 0) {
    return "window dimensions must be positive";
  }
  if (config.target_fps == 0) {
    return "target fps must be positive";
  }
  if (config.target_fps > 1000) {
    return "target fps must be at most 1000";
  }
  if (config.command_capacity < 2) {
    return "render queue capacity must be at least 2";
  }
  if (config.command_capacity > (1U << 20U)) {
    return "render queue capacity is unreasonably large";
  }
  if (config.command_budget < 64) {
    return "command budget must be at least 64";
  }
  if (config.command_budget > (1U << 24U)) {
    return "command budget is unreasonably large";
  }
  if (config.event_capacity < 16) {
    return "event queue capacity must be at least 16";
  }
  if (config.event_capacity > (1U << 20U)) {
    return "event queue capacity is unreasonably large";
  }
  // 0 is a supported value: it disables the replay deadline.
  if (config.replay_timeout_ms > 600'000) {
    return "replay timeout must be at most 600000 ms";
  }
  return {};
}

auto CreateConfig(int* argc, char*** argv) -> std::shared_ptr<Config> {
  if (argc == nullptr || argv == nullptr || *argv == nullptr) {
    return nullptr;
  }
  // glog CHECKs when InitGoogleLogging runs twice, so a host that already
  // initialized it keeps its setup; repeated CreateConfig calls still refresh
  // the stderr logging level and the banner.
  if (!google::IsGoogleLoggingInitialized()) {
    google::InitGoogleLogging((*argv)[0]);
  }
  google::SetStderrLogging(google::GLOG_INFO);
  FLAGS_logtostderr = true;
  LOG(INFO) << "Lume " << kLumeVersion;

  Config parsed_config;
  bool parsed = false;

  mcpplibs::cmdline::App app("lume");
  app.version(kLumeVersion).description("Lume UI framework");
  app.option("command_budget")
      .takes_value()
      .value_name("N")
      .help("Render commands reserved per frame.");
  app.option("event_queue_capacity")
      .takes_value()
      .value_name("N")
      .help("Engine events that may be in flight.");
  app.option("font_path")
      .takes_value()
      .value_name("PATH")
      .help("Path to the default TTF/OTF font.");
  app.option("max_frames")
      .takes_value()
      .value_name("N")
      .help("Stop after this many frames (0 = until the window closes).");
  app.option("replay_timeout_ms")
      .takes_value()
      .value_name("MS")
      .help(
          "Replay deadline for a submitted frame in milliseconds (0 = unlimited); "
          "covers replay/submit, not display presentation.");
  app.option("render_queue_capacity")
      .takes_value()
      .value_name("N")
      .help("Frames that may be queued for the render thread.");
  app.option("target_fps").takes_value().value_name("N").help("Target frame rate.");

  app.action([&parsed_config, &parsed](const mcpplibs::cmdline::ParsedArgs& args) -> int {
    // Start from Config's own defaults so a default changed in one place cannot
    // drift from what an absent flag produces.
    const Config defaults;
    std::uint64_t target_fps = defaults.target_fps;
    std::uint64_t max_frames = defaults.max_frames;
    std::uint64_t render_queue_capacity = static_cast<std::uint64_t>(defaults.command_capacity);
    std::uint64_t command_budget = static_cast<std::uint64_t>(defaults.command_budget);
    std::uint64_t event_queue_capacity = static_cast<std::uint64_t>(defaults.event_capacity);
    std::uint64_t replay_timeout_ms = defaults.replay_timeout_ms;
    constexpr std::uint64_t kUint32Max = std::numeric_limits<std::uint32_t>::max();
    constexpr std::uint64_t kUint64Max = std::numeric_limits<std::uint64_t>::max();
    if (!ReadUnsignedFlag(args, "target_fps", kUint32Max, target_fps) ||
        !ReadUnsignedFlag(args, "max_frames", kUint32Max, max_frames) ||
        !ReadUnsignedFlag(args, "render_queue_capacity", kUint64Max, render_queue_capacity) ||
        !ReadUnsignedFlag(args, "command_budget", kUint64Max, command_budget) ||
        !ReadUnsignedFlag(args, "event_queue_capacity", kUint64Max, event_queue_capacity) ||
        !ReadUnsignedFlag(args, "replay_timeout_ms", kUint32Max, replay_timeout_ms)) {
      return 2;
    }
    parsed_config.target_fps = static_cast<std::uint32_t>(target_fps);
    parsed_config.max_frames = static_cast<std::uint32_t>(max_frames);
    parsed_config.command_capacity = NarrowCapacity(render_queue_capacity);
    parsed_config.command_budget = NarrowCapacity(command_budget);
    parsed_config.event_capacity = NarrowCapacity(event_queue_capacity);
    parsed_config.replay_timeout_ms = static_cast<std::uint32_t>(replay_timeout_ms);
    if (const std::optional<std::string> font_path = args.value("font_path")) {
      parsed_config.font_path = *font_path;
    }
    parsed = true;
    return 0;
  });

  const int status = app.run(*argc, *argv);
  if (!parsed) {
    // cmdline prints --help and --version to stdout and returns 0, and prints a
    // usage error to stderr and returns 2. gflags terminated the process for
    // both, so keep that contract here instead of returning nullptr, which a
    // caller would report as a configuration failure.
    std::exit(status);
  }

  const std::string_view error = ConfigError(parsed_config);
  if (!error.empty()) {
    LOG(ERROR) << error;
    return nullptr;
  }
  return std::make_shared<Config>(std::move(parsed_config));
}

}  // namespace lume
