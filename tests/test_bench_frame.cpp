#include "bench_alloc.h"
#include "bench_budget.h"

import std;
import lume;

namespace {

constexpr std::size_t kFrames = 500;
constexpr int kWarmupFrames = 16;

}  // namespace

auto main() -> int {
  lume::Frame frame;
  frame.commands.reserve(lume::bench::kFrameCommands);

  // Encodes one full frame into the reused command buffer.
  const auto encode = [&frame] {
    frame.commands.clear();
    lume::PaintContext context(frame);
    for (std::size_t i = 0; i < lume::bench::kFrameCommands; ++i) {
      const auto offset = static_cast<float>(i % 100);
      context.DrawRect({offset, offset, offset + 10.0F, offset + 10.0F},
                       lume::Color::FromRgba8(20, 30, 40));
    }
  };

  // Walks the encoded commands the way the render thread does, without Tgfx.
  // This exercises the replay read path and gives the allocation check
  // something to observe besides encoding.
  const auto replay = [&frame] {
    double checksum = 0.0;
    for (const lume::RenderCommand& command : frame.commands) {
      checksum += static_cast<double>(command.rect.left) + static_cast<double>(command.rect.top);
    }
    return checksum;
  };

  for (int i = 0; i < kWarmupFrames; ++i) {
    encode();
  }
  if (frame.commands.size() != lume::bench::kFrameCommands) {
    return 1;
  }

  const bool counter_available = lume::bench::AllocationCounterAvailable();
  lume::bench::ResetAllocations();
  lume::bench::SetAllocationCounting(counter_available);

  const auto start = std::chrono::steady_clock::now();
  for (std::size_t i = 0; i < kFrames; ++i) {
    encode();
  }
  const auto encode_elapsed = std::chrono::steady_clock::now() - start;

  double replay_checksum = 0.0;
  for (std::size_t i = 0; i < kFrames; ++i) {
    replay_checksum += replay();
  }

  lume::bench::SetAllocationCounting(false);
  const std::size_t allocations = lume::bench::AllocationCount();

  const double encode_nanoseconds = static_cast<double>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(encode_elapsed).count());
  const double ns_per_frame = encode_nanoseconds / static_cast<double>(kFrames);

  bool passed = frame.commands.size() == lume::bench::kFrameCommands && replay_checksum > 0.0;
  passed = lume::bench::PrintBudget("test_bench_frame", "frame_encode_10k", "ns", ns_per_frame,
                                    lume::bench::kFrameEncodeBudgetNs) &&
           passed;
  passed = lume::bench::PrintAllocations("test_bench_frame", "frame_encode_replay_allocations",
                                         allocations, counter_available) &&
           passed;
  return passed ? 0 : 1;
}
