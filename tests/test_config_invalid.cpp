import std;
import lume;

auto main() -> int {
  char arg0[] = "test_config_invalid";
  char arg1[] = "--command_budget=63";
  char* argv[] = {arg0, arg1};  // NOLINT(misc-const-correctness): gflags API
  int argc = 2;                 // NOLINT(misc-const-correctness): gflags API
  char** argv_pointer = argv;   // NOLINT(misc-const-correctness): gflags API

  // CreateConfig must reject a gflags value that fails the shared validation.
  if (lume::CreateConfig(&argc, &argv_pointer) != nullptr) {
    return 1;
  }

  // Null arguments are rejected before gflags or logging are touched.
  char** null_argv = nullptr;  // NOLINT(misc-const-correctness): char*** parameter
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
