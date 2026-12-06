#include "bench_alloc.h"
#include "bench_budget.h"

import std;
import lume;

namespace {

// Warm-path resumes: a pool of long-lived coroutines that await the next frame,
// resumed once per frame. The coroutine frames, scheduler nodes, and wait lists
// are built during the warm-up and must not allocate again.
constexpr std::size_t kCoroutines = 2'000;
constexpr std::size_t kFrames = 100;
constexpr int kWarmupFrames = 8;

// Bulk correctness: scheduling and running many detached one-shot tasks still
// works after the warm-path measurement.
constexpr std::size_t kBulkTasks = 100'000;

auto FrameLoop() -> lume::Task<void> {
  while (true) {
    co_await lume::NextFrame();
  }
}

auto OneShot() -> lume::Task<void> {
  co_return;
}

}  // namespace

auto main() -> int {
  // Budgeted measurement: per-frame resume of the parked coroutine pool.
  lume::CoroutineScheduler scheduler;
  for (std::size_t i = 0; i < kCoroutines; ++i) {
    scheduler.Schedule(FrameLoop());
  }
  std::int64_t timestamp = 0;
  scheduler.BeginFrame(std::chrono::nanoseconds{timestamp++});
  const std::size_t started = scheduler.RunReady(kCoroutines);
  for (int i = 0; i < kWarmupFrames; ++i) {
    scheduler.BeginFrame(std::chrono::nanoseconds{timestamp++});
    (void)scheduler.RunReady(kCoroutines);
  }

  const bool counter_available = lume::bench::AllocationCounterAvailable();
  lume::bench::ResetAllocations();
  lume::bench::SetAllocationCounting(counter_available);

  const auto start = std::chrono::steady_clock::now();
  std::size_t resumes = 0;
  for (std::size_t i = 0; i < kFrames; ++i) {
    scheduler.BeginFrame(std::chrono::nanoseconds{timestamp++});
    resumes += scheduler.RunReady(kCoroutines);
  }
  const auto elapsed = std::chrono::steady_clock::now() - start;

  lume::bench::SetAllocationCounting(false);
  const std::size_t allocations = lume::bench::AllocationCount();

  const std::size_t expected_resumes = kCoroutines * kFrames;
  const auto nanoseconds = std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count();
  const double ns_per_resume =
      static_cast<double>(nanoseconds) / static_cast<double>(expected_resumes);

  bool passed = started == kCoroutines && resumes == expected_resumes;
  passed = lume::bench::PrintBudget("test_bench_coroutine", "coroutine_resume_warm", "ns",
                                    ns_per_resume, lume::bench::kCoroutineResumeBudgetNs) &&
           passed;
  passed = lume::bench::PrintAllocations("test_bench_coroutine", "coroutine_warm_allocations",
                                         allocations, counter_available) &&
           passed;

  // Correctness check, not a performance budget: a frame-waiting coroutine is
  // resumed exactly once per BeginFrame/RunReady pair without allocating.
  std::println("test_bench_coroutine name=frame_wait_resumes value={} expected={} status={}",
               resumes, expected_resumes, resumes == expected_resumes ? "pass" : "fail");

  // Correctness check, not a performance budget: scheduling and resuming a
  // large batch still works.
  lume::CoroutineScheduler bulk_scheduler;
  for (std::size_t i = 0; i < kBulkTasks; ++i) {
    bulk_scheduler.Schedule(OneShot());
  }
  bulk_scheduler.BeginFrame(std::chrono::nanoseconds{0});
  const std::size_t bulk_resumed = bulk_scheduler.RunReady(kBulkTasks);
  const bool bulk = bulk_resumed == kBulkTasks;
  passed = bulk && passed;
  std::println("test_bench_coroutine name=bulk_schedule_resume value={} expected={} status={}",
               bulk_resumed, kBulkTasks, bulk ? "pass" : "fail");
  return passed ? 0 : 1;
}
