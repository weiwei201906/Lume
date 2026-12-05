import std;
import lume;

auto main() -> int {
  char arg0[] = "test_config";
  char arg1[] = "--lume_width=640";
  char arg2[] = "--lume_height=480";
  char arg3[] = "--lume_headless";
  char* argv[] = {arg0, arg1, arg2, arg3};  // NOLINT(misc-const-correctness)
  int argc = 4;
  char** argv_pointer = argv;

  if (!lume::InitializeConfig(&argc, &argv_pointer)) {
    return 1;
  }

  const std::shared_ptr<const lume::Config> config = lume::GetConfig();
  if (config == nullptr) {
    return 1;
  }
  if (config->window_width != 640 || config->window_height != 480) {
    return 1;
  }
  if (!config->headless) {
    return 1;
  }
  if (config->target_fps != 60) {
    return 1;
  }

  std::println("test_config: ok");
  return 0;
}
