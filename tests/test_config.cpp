import std;
import lume;

auto main() -> int {
  char arg0[] = "test_config";
  char arg1[] = "--target_fps=30";
  char arg2[] = "--render_queue_capacity=32";
  char arg3[] = "--max_frames=7";
  char arg4[] = "--command_budget=128";
  char* argv[] = {arg0, arg1, arg2, arg3, arg4};  // NOLINT(misc-const-correctness): gflags API
  int argc = 5;                                   // NOLINT(misc-const-correctness): gflags API
  char** argv_pointer = argv;                     // NOLINT(misc-const-correctness): gflags API

  const std::shared_ptr<lume::Config> config = lume::CreateConfig(&argc, &argv_pointer);
  if (config == nullptr) {
    return 1;
  }
  if (config->target_fps != 30 || config->command_capacity != 32 || config->max_frames != 7 ||
      config->command_budget != 128) {
    return 1;
  }
  if (config->window_width != 1280 || config->window_height != 720) {
    return 1;
  }

  std::println("test_config: ok");
  return 0;
}
