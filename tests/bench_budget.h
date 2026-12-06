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
// so this check is always enforced. Returns true when the counter is
// unavailable so a platform that cannot replace global new does not fail.
inline auto PrintAllocations(std::string_view benchmark, std::string_view metric,
                             std::size_t allocations, bool counter_available) -> bool {
  const bool passed = allocations <= kSteadyStateAllocations;
  std::println("{} name={} value={} budget={} counter={} status={}", benchmark, metric, allocations,
               kSteadyStateAllocations, counter_available ? "active" : "unavailable",
               passed || !counter_available ? "pass" : "fail");
  return passed || !counter_available;
}

}  // namespace lume::bench
