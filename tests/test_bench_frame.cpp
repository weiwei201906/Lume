import std;
import lume;

namespace {

constexpr std::size_t kCommandsPerFrame = 10'000;
constexpr std::size_t kFrames = 500;

}  // namespace

auto main() -> int {
  lume::Frame frame;
  frame.commands.reserve(kCommandsPerFrame);

  const auto start = std::chrono::steady_clock::now();
  for (std::size_t frame_index = 0; frame_index < kFrames; ++frame_index) {
    frame.commands.clear();
    lume::PaintContext context(frame);
    for (std::size_t i = 0; i < kCommandsPerFrame; ++i) {
      const auto offset = static_cast<float>(i % 100);
      context.DrawRect({offset, offset, offset + 10.0F, offset + 10.0F},
                       lume::Color::FromRgba8(20, 30, 40));
    }
  }
  const auto elapsed = std::chrono::steady_clock::now() - start;
  const auto nanoseconds = std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count();
  const std::size_t total = kCommandsPerFrame * kFrames;
  const double per_command = static_cast<double>(nanoseconds) / total;

  if (frame.commands.size() != kCommandsPerFrame) {
    return 1;
  }
  if (nanoseconds > 20'000'000'000LL) {
    return 1;
  }

  std::println("test_bench_frame: {} ns/command", per_command);
  return 0;
}
