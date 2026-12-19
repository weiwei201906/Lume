// Contract of the shared performance-budget harness: an unavailable allocation
// counter is a failure, not a pass, because the zero-allocation rows were not
// observed.
#include "bench_budget.h"
#include "test_support.h"

namespace {

LUME_TEST(available_counter_enforces_the_zero_allocation_budget) {
  LUME_CHECK(lume::bench::PrintAllocations("test_budget_contract", "zero_active", 0, true));
  LUME_CHECK(!lume::bench::PrintAllocations("test_budget_contract", "nonzero_active", 1, true));
}

LUME_TEST(unavailable_counter_is_not_a_pass) {
  // Even a zero count is unmeasured when the counter is unavailable, so the
  // row must fail instead of reporting success.
  LUME_CHECK(!lume::bench::PrintAllocations("test_budget_contract", "zero_unavailable", 0, false));
  LUME_CHECK(
      !lume::bench::PrintAllocations("test_budget_contract", "nonzero_unavailable", 1, false));
}

}  // namespace

auto main() -> int {
  return lume::test::RunAll();
}
