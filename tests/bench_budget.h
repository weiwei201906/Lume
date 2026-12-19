// Shared performance-budget contract for the benchmark binaries.
//
// docs/architecture.md section 17 is the normative promise. Each constant
// below restates one row of that table; the matching benchmark measures the
// same quantity and fails when the measurement exceeds the budget multiplied
// by the allowed CI margin.
//
// The documented budgets are release-build numbers, so only optimized builds
// enforce them. scripts/bench.sh runs these binaries with the mcpp release
// profile; a plain `mcpp test` builds the unoptimized dev profile and reports
// the same values without failing (the line says status=unoptimized).
//
// A benchmark prints one stable "key=value" line per checked quantity so the
// numbers can be collected without parsing prose. Keep this file and
// docs/architecture.md in sync.
#pragma once

#include <cstddef>
#include <print>
#include <string_view>

namespace lume::bench {

// docs/architecture.md: "Frame encode (10k commands) | <= 0.6 ms".
inline constexpr std::size_t kFrameCommands = 10'000;
inline constexpr double kFrameEncodeBudgetNs = 0.6 * 1'000'000.0;

// docs/architecture.md: "Taitank layout (5k nodes) | <= 1.2 ms".
inline constexpr std::size_t kLayoutNodes = 5'000;
inline constexpr double kLayoutBudgetNs = 1.2 * 1'000'000.0;

// Widget-path rows (tracked in issue #34). The normative table in
// docs/architecture.md section 17 must gain the matching rows:
//
//   Widget leaf-dirty layout (10k nodes, 40 deep) | <= 5.0 ms
//   Widget idle layout                            | <= 100 ns per call
//   Widget PaintTree paint (10k nodes)            | <= 0.6 ms per frame
//
// The tree is a deep spine with a wide clean subtree; see
// tests/test_bench_widget.cpp for the exact shape and for the steady-state
// allocation rows (idle layout, PaintTree, and idle layout plus paint all
// enforce zero).
inline constexpr std::size_t kWidgetNodes = 10'000;
inline constexpr std::size_t kWidgetSpineDepth = 40;
inline constexpr double kWidgetLeafDirtyLayoutBudgetNs = 5.0 * 1'000'000.0;
inline constexpr double kWidgetIdleLayoutBudgetNs = 100.0;
inline constexpr double kWidgetPaintTreeBudgetNs = 0.6 * 1'000'000.0;

// Text measure row (tracked in issue #34). This was a prose-only timing in
// test_bench_text before the budget harness conversion; the matching
// architecture.md row is "Text measure (short ASCII line) | <= 500 ns".
inline constexpr double kTextMeasureBudgetNs = 500.0;

// docs/architecture.md: "Coroutine resume | <= 25 ns per resume".
inline constexpr double kCoroutineResumeBudgetNs = 25.0;

// docs/architecture.md: "Steady-state frame allocations | 0".
inline constexpr std::size_t kSteadyStateAllocations = 0;

// Architecture section 17 allows a 2-5x CI margin around each budget. The
// upper end of that window is used so a slower shared CI host does not flake
// on the coroutine budget, which is the tightest one.
inline constexpr double kCiMargin = 5.0;

#if defined(NDEBUG)
inline constexpr bool kOptimizedBuild = true;
#else
inline constexpr bool kOptimizedBuild = false;
#endif

// The upper bound an optimized benchmark enforces.
[[nodiscard]] inline constexpr auto GatedBudget(double budget) -> double {
  return budget * kCiMargin;
}

[[nodiscard]] inline constexpr auto WithinBudget(double measured, double budget) -> bool {
  return measured <= GatedBudget(budget);
}

// Prints the measured value, the documented budget, the gated budget, the
// pass/fail status, and whether the build profile enforces the budget.
// Returns true when the benchmark should continue (a dev build is never a
// budget failure because -O0 timings do not compare to release numbers).
inline auto PrintBudget(std::string_view benchmark, std::string_view metric, std::string_view unit,
                        double measured, double budget) -> bool {
  const bool within = WithinBudget(measured, budget);
  const bool enforced = kOptimizedBuild;
  const std::string_view status = !enforced ? "unoptimized" : (within ? "pass" : "fail");
  std::println(
      "{} name={} value={:.3f}{} budget={:.3f}{} gated_budget={:.3f}{} margin={:.1f}x "
      "enforced={} status={}",
      benchmark, metric, measured, unit, budget, unit, GatedBudget(budget), unit, kCiMargin,
      enforced ? "yes" : "no", status);
  return !enforced || within;
}

// Prints a steady-state allocation count and returns whether it meets the
// zero-allocation contract. Allocation counts are comparable in both profiles,
// so this check is always enforced. An unavailable counter is a failure, not a
// pass: without a working counter the zero-allocation contract was not
// observed, so the row must not report success.
inline auto PrintAllocations(std::string_view benchmark, std::string_view metric,
                             std::size_t allocations, bool counter_available) -> bool {
  const bool within_budget = allocations <= kSteadyStateAllocations;
  const bool passed = counter_available && within_budget;
  std::println("{} name={} value={} budget={} counter={} status={}", benchmark, metric, allocations,
               kSteadyStateAllocations, counter_available ? "active" : "unavailable",
               passed ? "pass" : "fail");
  return passed;
}

// Reports an allocation count for a path that is allowed to allocate, such as
// a dirty relayout that makes Taitank rebuild flex lines for its ancestors.
// This is an observation for tracking, not a budget: the steady-state contract
// is checked with PrintAllocations on the unchanged-tree frame path.
inline void PrintAllocationInfo(std::string_view benchmark, std::string_view metric,
                                std::size_t allocations, std::size_t operations,
                                bool counter_available) {
  const double per_operation =
      operations == 0 ? 0.0 : static_cast<double>(allocations) / static_cast<double>(operations);
  std::println("{} name={} value={} operations={} per_operation={:.1f} counter={} status=info",
               benchmark, metric, allocations, operations, per_operation,
               counter_available ? "active" : "unavailable");
}

}  // namespace lume::bench
