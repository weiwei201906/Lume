// Command-line contract of CreateConfig: help, version, usage errors, and the
// process exit status of each. --help/--version and usage errors terminate the
// process from inside CreateConfig (as gflags did), so these checks spawn this
// same test binary as a child with `lume` standing in for the program name.
#include <cstdio>
#include <fcntl.h>
#ifdef _WIN32
#include <io.h>
#include <process.h>
#include <sys/stat.h>
#else
#include <sys/wait.h>
#include <unistd.h>
#endif

import std;
import lume;

namespace {

// The child returns this when CreateConfig reports a semantic validation
// failure as a null configuration instead of terminating.
constexpr int kChildConfigNull = 77;

auto TrimTrailingNewlines(std::string text) -> std::string {
  while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) {
    text.pop_back();
  }
  return text;
}

auto ReadTextFile(const std::filesystem::path& path) -> std::string {
  std::ifstream input(path, std::ios::binary);
  if (!input) {
    return {};
  }
  return std::string{std::istreambuf_iterator<char>{input}, std::istreambuf_iterator<char>{}};
}

struct RunResult {
  int exit_code = -1;
  std::string out;
  std::string err;
};

auto RunChild(const std::filesystem::path& self, const std::vector<std::string>& arguments,
              const std::filesystem::path& out_path, const std::filesystem::path& err_path)
    -> RunResult {
  // argv seen by the child: "lume" (program name), "lume" (child-mode marker),
  // then the runtime flags.
  std::vector<std::string> storage;
  storage.reserve(arguments.size() + 2);
  storage.emplace_back("lume");
  storage.emplace_back("lume");
  storage.insert(storage.end(), arguments.begin(), arguments.end());
  std::vector<char*> argv;
  argv.reserve(storage.size() + 1);
  for (std::string& argument : storage) {
    argv.push_back(argument.data());
  }
  argv.push_back(nullptr);

  // Spawn directly instead of through a shell, so arguments with spaces stay
  // one word on every platform and no quoting rules get in the way.
  (void)std::fflush(nullptr);
  RunResult result;
#ifdef _WIN32
  const int out_fd = _open(out_path.string().c_str(), _O_WRONLY | _O_CREAT | _O_TRUNC | _O_TEXT,
                           _S_IREAD | _S_IWRITE);
  const int err_fd = _open(err_path.string().c_str(), _O_WRONLY | _O_CREAT | _O_TRUNC | _O_TEXT,
                           _S_IREAD | _S_IWRITE);
  if (out_fd < 0 || err_fd < 0) {
    if (out_fd >= 0) {
      _close(out_fd);
    }
    if (err_fd >= 0) {
      _close(err_fd);
    }
    return result;
  }
  const int saved_out = _dup(_fileno(stdout));
  const int saved_err = _dup(_fileno(stderr));
  _dup2(out_fd, _fileno(stdout));
  _dup2(err_fd, _fileno(stderr));
  const intptr_t status = _spawnv(_P_WAIT, self.string().c_str(), argv.data());
  _dup2(saved_out, _fileno(stdout));
  _dup2(saved_err, _fileno(stderr));
  _close(saved_out);
  _close(saved_err);
  _close(out_fd);
  _close(err_fd);
  result.exit_code = status < 0 ? -1 : static_cast<int>(status);
#else
  const pid_t pid = fork();
  if (pid == 0) {
    const int out_fd = open(out_path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    const int err_fd = open(err_path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (out_fd >= 0) {
      dup2(out_fd, STDOUT_FILENO);
      close(out_fd);
    }
    if (err_fd >= 0) {
      dup2(err_fd, STDERR_FILENO);
      close(err_fd);
    }
    execv(self.c_str(), argv.data());
    _exit(127);
  }
  if (pid > 0) {
    int status = 0;
    if (waitpid(pid, &status, 0) == pid && WIFEXITED(status)) {
      result.exit_code = WEXITSTATUS(status);
    }
  }
#endif
  result.out = ReadTextFile(out_path);
  result.err = ReadTextFile(err_path);
  std::error_code ignored;
  std::filesystem::remove(out_path, ignored);
  std::filesystem::remove(err_path, ignored);
  return result;
}

// Child mode: the real arguments are argv[1] onwards, with "lume" as argv[0].
auto ChildMain(int argc, char** argv) -> int {
  int child_argc = argc - 1;
  char** child_argv = argv + 1;  // NOLINT(misc-const-correctness): CreateConfig takes char***
  const std::shared_ptr<lume::Config> config = lume::CreateConfig(&child_argc, &child_argv);
  if (config == nullptr) {
    return kChildConfigNull;
  }
  std::println(
      "target_fps={} max_frames={} render_queue_capacity={} command_budget={} "
      "event_queue_capacity={} replay_timeout_ms={} font_path=[{}]",
      config->target_fps, config->max_frames, config->command_capacity, config->command_budget,
      config->event_capacity, config->replay_timeout_ms, config->font_path);
  return 0;
}

}  // namespace

auto main(int argc, char** argv) -> int {
  if (argc >= 2 && std::string_view{argv[1]} == "lume") {
    return ChildMain(argc, argv);
  }

  const std::filesystem::path self = std::filesystem::absolute(argv[0]);
  // Capture files live next to the test binary, inside the build tree: that is
  // writable wherever the tests were built, even when the system temp
  // directory is locked down. They are removed after each run.
  const std::filesystem::path temp = self.parent_path();
  const std::string stem = std::format("lume-cmdline-test-{}",
                                       std::chrono::steady_clock::now().time_since_epoch().count());
  const std::filesystem::path out_path = temp / (stem + ".out");
  const std::filesystem::path err_path = temp / (stem + ".err");

  int failures = 0;
  const auto check = [&failures](bool ok, std::string_view what) {
    if (!ok) {
      ++failures;
      std::println(std::cerr, "test_config_cli: FAIL: {}", what);
    }
  };

  // --help prints the usage and all seven flags, and exits 0.
  {
    const RunResult result = RunChild(self, {"--help"}, out_path, err_path);
    check(result.exit_code == 0, "--help exits 0");
    check(result.out.contains(std::format("lume {}", lume::kLumeVersion)),
          "--help names lume <version>");
    check(result.out.contains("Lume UI framework"), "--help prints the usage message");
    check(result.out.contains("USAGE:"), "--help prints a usage section");
    for (const std::string_view flag : {
             "--target_fps",
             "--max_frames",
             "--render_queue_capacity",
             "--command_budget",
             "--event_queue_capacity",
             "--replay_timeout_ms",
             "--font_path",
         }) {
      check(result.out.contains(flag), std::format("--help lists {}", flag));
    }
    // The old presentation-flavoured name is gone: this is a breaking rename
    // of a replay/submit deadline, not a display fence.
    check(!result.out.contains("--present_timeout_ms"),
          "--help does not mention the removed --present_timeout_ms");
    check(result.out.contains("Replay deadline"), "--help describes the replay/submit deadline");
  }

  // --version prints exactly the single version string, and exits 0.
  {
    const RunResult result = RunChild(self, {"--version"}, out_path, err_path);
    check(result.exit_code == 0, "--version exits 0");
    check(TrimTrailingNewlines(result.out) == std::string{lume::kLumeVersion},
          "--version prints exactly the version string");
  }

  // An unknown long option is a usage error: stderr explains it, stdout stays
  // empty, and the process exits 2.
  {
    const RunResult result = RunChild(self, {"--bogus"}, out_path, err_path);
    check(result.exit_code == 2, "--bogus exits 2");
    check(result.out.empty(), "--bogus prints nothing to stdout");
    check(result.err.contains("unknown option: --bogus"), "--bogus reports an unknown option");
    check(result.err.contains("lume --help"), "--bogus points at --help");
  }
  {
    const RunResult result = RunChild(self, {"-x"}, out_path, err_path);
    check(result.exit_code == 2, "-x exits 2");
    check(result.err.contains("unknown option: -x"), "-x reports an unknown option");
  }

  // A value-taking option with no value is a usage error.
  {
    const RunResult result = RunChild(self, {"--target_fps"}, out_path, err_path);
    check(result.exit_code == 2, "--target_fps without a value exits 2");
    check(result.out.empty(), "--target_fps without a value prints nothing to stdout");
    check(result.err.contains("option --target_fps requires a value"),
          "--target_fps without a value names the option");
  }

  // Numeric flags reject non-numbers, negatives, and overflow at their gflags
  // widths (uint32 for target_fps/max_frames, uint64 for the rest).
  for (const std::string_view arguments : {
           "--target_fps=abc",
           "--target_fps=-1",
           "--max_frames=4294967296",
           "--render_queue_capacity=18446744073709551616",
           "--replay_timeout_ms=abc",
       }) {
    const RunResult result = RunChild(self, {std::string{arguments}}, out_path, err_path);
    check(result.exit_code == 2, std::format("{} exits 2", arguments));
    check(result.out.empty(), std::format("{} prints nothing to stdout", arguments));
    check(result.err.contains("takes a non-negative integer"),
          std::format("{} reports an invalid unsigned value", arguments));
  }
  {
    const RunResult result = RunChild(self, {"--target_fps=abc"}, out_path, err_path);
    check(result.err.contains("not `abc`"), "--target_fps=abc echoes the rejected value");
  }

  // The replay timeout flag parses like the other uint32 flags: 0 disables the
  // deadline, a positive value sets it, and the old presentation name is now an
  // unknown option (breaking rename in the next minor).
  {
    const RunResult result = RunChild(self, {"--replay_timeout_ms=1250"}, out_path, err_path);
    check(result.exit_code == 0, "--replay_timeout_ms=1250 exits 0");
    check(result.out.contains("replay_timeout_ms=1250"),
          "--replay_timeout_ms sets the replay deadline");
  }
  {
    const RunResult result = RunChild(self, {"--replay_timeout_ms=0"}, out_path, err_path);
    check(result.exit_code == 0, "--replay_timeout_ms=0 exits 0");
    check(result.out.contains("replay_timeout_ms=0"),
          "--replay_timeout_ms=0 disables the deadline");
  }
  {
    const RunResult result = RunChild(self, {"--present_timeout_ms=1250"}, out_path, err_path);
    check(result.exit_code == 2, "--present_timeout_ms is rejected after the rename");
    check(result.err.contains("unknown option: --present_timeout_ms"),
          "--present_timeout_ms is reported as an unknown option");
  }

  // cmdline is POSIX-style: a long option needs two dashes. gflags also took
  // the single-dash spelling, which now fails as an unknown short option.
  {
    const RunResult result = RunChild(self, {"-target_fps=31"}, out_path, err_path);
    check(result.exit_code == 2, "single-dash long option exits 2");
    check(result.err.contains("unknown option: -t"), "single-dash long option is rejected");
  }

  // No flags: the child prints the documented defaults.
  {
    const RunResult result = RunChild(self, {}, out_path, err_path);
    check(result.exit_code == 0, "no flags exits 0");
    check(result.out.contains("target_fps=60 max_frames=0 render_queue_capacity=64 "
                              "command_budget=16384 event_queue_capacity=256 "
                              "replay_timeout_ms=5000 font_path=[]"),
          "no flags keeps the documented defaults");
  }

  // --flag value form.
  {
    const RunResult result = RunChild(
        self, {"--target_fps", "30", "--font_path", "C:/Fonts/font.ttf"}, out_path, err_path);
    check(result.exit_code == 0, "space-separated flags exit 0");
    check(result.out.contains("target_fps=30 "), "--target_fps takes the next word");
    check(result.out.contains("font_path=[C:/Fonts/font.ttf]"), "--font_path takes the next word");
  }

  // gflags-compatible unsigned syntax: 0x hexadecimal, a leading '+', and
  // leading spaces before a decimal value.
  {
    const RunResult result =
        RunChild(self, {"--target_fps=0x1E", "--max_frames=+7", "--render_queue_capacity", " 32"},
                 out_path, err_path);
    check(result.exit_code == 0, "gflags-compatible unsigned values exit 0");
    check(result.out.contains("target_fps=30 max_frames=7 render_queue_capacity=32 "),
          "hex, plus, and leading-space values parse like gflags");
  }

  // Positional words are left alone, flags after them still parse, and "--"
  // ends option parsing.
  {
    const RunResult result = RunChild(self,
                                      {
                                          "--target_fps=31",
                                          "positional",
                                          "--max_frames=7",
                                          "--",
                                          "--font_path=ignored.ttf",
                                      },
                                      out_path, err_path);
    check(result.exit_code == 0, "positional words exit 0");
    check(result.out.contains("target_fps=31 max_frames=7 "),
          "flags after a positional still parse");
    check(result.out.contains("font_path=[]"), "-- ends flag parsing");
  }

  // A semantic validation failure does not exit: CreateConfig logs ConfigError
  // and returns nullptr, which the child reports with its own status.
  {
    const RunResult result = RunChild(self, {"--command_budget=63"}, out_path, err_path);
    check(result.exit_code == kChildConfigNull,
          "semantic validation returns nullptr from CreateConfig");
    check(result.out.empty(), "semantic validation prints no configuration");
    check(result.err.contains("command budget must be at least 64"),
          "semantic validation logs ConfigError");
  }
  {
    const RunResult result = RunChild(self, {"--replay_timeout_ms=600001"}, out_path, err_path);
    check(result.exit_code == kChildConfigNull,
          "replay timeout above the limit returns nullptr from CreateConfig");
    check(result.err.contains("replay timeout must be at most 600000 ms"),
          "replay timeout validation logs the replay timeout bound");
  }

  if (failures != 0) {
    std::println(std::cerr, "test_config_cli: {} failure(s)", failures);
    return 1;
  }
  std::println("test_config_cli: ok");
  return 0;
}
