import std;
import lume;

namespace {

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

}  // namespace

auto main() -> int {
  // CreateConfig must reject a parsed value that fails the shared validation,
  // for every bounded runtime knob and on both sides of its range.
  if (CreateConfigFrom({"test_config_invalid", "--target_fps=0"}) != nullptr) {
    return 1;
  }
  if (CreateConfigFrom({"test_config_invalid", "--target_fps=1001"}) != nullptr) {
    return 1;
  }
  if (CreateConfigFrom({"test_config_invalid", "--render_queue_capacity=1"}) != nullptr) {
    return 1;
  }
  if (CreateConfigFrom({"test_config_invalid", "--render_queue_capacity=1048577"}) != nullptr) {
    return 1;
  }
  if (CreateConfigFrom({"test_config_invalid", "--command_budget=63"}) != nullptr) {
    return 1;
  }
  if (CreateConfigFrom({"test_config_invalid", "--command_budget=16777217"}) != nullptr) {
    return 1;
  }
  if (CreateConfigFrom({"test_config_invalid", "--event_queue_capacity=15"}) != nullptr) {
    return 1;
  }
  if (CreateConfigFrom({"test_config_invalid", "--event_queue_capacity=1048577"}) != nullptr) {
    return 1;
  }
  if (CreateConfigFrom({"test_config_invalid", "--replay_timeout_ms=600001"}) != nullptr) {
    return 1;
  }

  // Null arguments are rejected before cmdline or logging are touched.
  char arg0[] = "test_config_invalid";
  char arg1[] = "--command_budget=63";
  char* argv[] = {arg0, arg1};  // NOLINT(misc-const-correctness): CreateConfig takes char***
  int argc = 2;
  char** argv_pointer = argv;  // NOLINT(misc-const-correctness): CreateConfig takes char***
  char** null_argv = nullptr;  // NOLINT(misc-const-correctness): CreateConfig takes char***
  if (lume::CreateConfig(nullptr, &argv_pointer) != nullptr) {
    return 1;
  }
  if (lume::CreateConfig(&argc, nullptr) != nullptr) {
    return 1;
  }
  if (lume::CreateConfig(&argc, &null_argv) != nullptr) {
    return 1;
  }

  std::println("test_config_invalid: ok");
  return 0;
}
