// Text measurement benchmark: FontMetrics::Measure on a short ASCII line.
//
// Converted from a prose-only timing to the shared budget harness. The matching
// budget row lives in tests/bench_budget.h; docs/architecture.md section 17
// must carry the same row (tracked in issue #34).
#include "bench_budget.h"

import std;
import lume;

namespace {

constexpr std::string_view kSample = "The quick brown fox jumps over the lazy dog 0123456789";
constexpr std::size_t kMeasures = 200'000;
constexpr std::size_t kWarmupMeasures = 1'000;
constexpr float kFontSize = 18.0F;

}  // namespace

auto main() -> int {
  auto& metrics = lume::FontMetrics::Instance();
  (void)metrics.Load("");

  // Warm up FreeType's cache before timing; the first call populates it.
  for (std::size_t i = 0; i < kWarmupMeasures; ++i) {
    (void)metrics.Measure(kSample, kFontSize);
  }

  const auto start = std::chrono::steady_clock::now();
  float total_width = 0.0F;
  for (std::size_t i = 0; i < kMeasures; ++i) {
    total_width += metrics.Measure(kSample, kFontSize).width;
  }
  const auto elapsed = std::chrono::steady_clock::now() - start;
  const auto nanoseconds = std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count();
  const double ns_per_measure = static_cast<double>(nanoseconds) / static_cast<double>(kMeasures);

  bool passed = total_width > 0.0F;
  passed = lume::bench::PrintBudget("test_bench_text", "text_measure", "ns", ns_per_measure,
                                    lume::bench::kTextMeasureBudgetNs) &&
           passed;
  return passed ? 0 : 1;
}
