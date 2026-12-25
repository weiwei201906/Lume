// Minimal assertion and test-case harness for Lume test binaries.
//
// New tests should use this header instead of hand-written boolean returns:
// a failed check prints the source location, the checked expression, and the
// values; every registered case runs even after a failure; and main() exits
// nonzero when any check failed. Existing tests are intentionally not migrated
// in this pass so unrelated work can land first.
//
// Usage in a new test binary:
//
//   #include "test_support.h"
//
//   import std;
//   import lume;
//
//   LUME_TEST(layout_places_children) {
//     auto root = std::make_shared<lume::Column>();
//     // ...
//     LUME_CHECK(root != nullptr);
//     LUME_CHECK_EQ(root->Children().size(), std::size_t{2});
//   }
//
//   auto main() -> int {
//     return lume::test::RunAll();
//   }
//
// A binary that does not register cases (a benchmark, for example) can still
// use the checks and finish with:
//
//   LUME_CHECK(allocations == 0);
//   return lume::test::ExitCode();
//
// A failed check prints:
//
//   tests/example.cpp:17: CHECK(value == 3) failed
//     actual:   `value` = 2
//     expected: `expected` = 3
//
// LUME_CHECK_EQ is a two-argument macro, so an expression containing a comma
// must be wrapped in parentheses.
#pragma once

#include <cstddef>
#include <cstdio>
#include <exception>
#include <format>
#include <print>
#include <source_location>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "rtti_free_cast.h"

namespace lume::test {

// Counters are process-wide because a test binary is one process. They are
// inline so every translation unit that includes this header shares them.
inline std::size_t g_checks = 0;
inline std::size_t g_failures = 0;

struct TestCase {
  std::string_view name;
  void (*run)();
};

inline auto Cases() -> std::vector<TestCase>& {
  static std::vector<TestCase> cases;
  return cases;
}

// Registers one case at static-initialization time. Tests are listed in the
// order their translation units initialize; one binary per test keeps that
// order deterministic.
struct Registrar {
  Registrar(std::string_view name, void (*run)()) {
    Cases().push_back(TestCase{name, run});
  }
};

// Formats a value for failure output. Enums print as their underlying integer
// because std::format has no built-in enum formatter. Types that are not
// formattable at all print a placeholder instead of failing to compile.
template <typename Value>
auto Describe(const Value& value) -> std::string {
  using Type = std::remove_cvref_t<Value>;
  if constexpr (std::formattable<Type, char>) {
    return std::format("{}", value);
  } else if constexpr (std::is_enum_v<Type>) {
    return std::format("{}", static_cast<std::underlying_type_t<Type>>(value));
  } else {
    return "<unprintable>";
  }
}

// Prints the canonical "file:line: CHECK(expr) failed" line plus an optional
// detail block and bumps the failure counter.
inline void ReportFailure(std::string_view expression, std::string_view detail,
                          const std::source_location& location) {
  ++g_failures;
  std::println(stderr, "{}:{}: CHECK({}) failed", location.file_name(), location.line(),
               expression);
  if (!detail.empty()) {
    std::println(stderr, "{}", detail);
  }
}

// Records one boolean check. Returns the condition so callers can keep using
// the same expression, though most call sites ignore the result.
inline auto Check(bool condition, std::string_view expression,
                  std::source_location location = std::source_location::current()) -> bool {
  ++g_checks;
  if (!condition) {
    ReportFailure(expression, "", location);
  }
  return condition;
}

// Records an equality check. Both operands are evaluated once, in argument
// order, and printed only when the check fails. The canonical failure line
// spells the comparison as "CHECK(actual == expected) failed" and the detail
// block names the two expressions and their values.
template <typename Actual, typename Expected>
auto CheckEq(const Actual& actual, const Expected& expected, std::string_view actual_expression,
             std::string_view expected_expression,
             std::source_location location = std::source_location::current()) -> bool {
  ++g_checks;
  if (actual == expected) {
    return true;
  }
  std::string expression;
  expression.reserve(actual_expression.size() + expected_expression.size() + 4);
  expression.append(actual_expression);
  expression.append(" == ");
  expression.append(expected_expression);
  const std::string detail =
      std::format("  actual:   `{}` = {}\n  expected: `{}` = {}", actual_expression,
                  Describe(actual), expected_expression, Describe(expected));
  ReportFailure(expression, detail, location);
  return false;
}

// Resets the counters. RunAll() calls this first; a benchmark that checks a
// few invariants before returning ExitCode() does not need it.
inline void ResetCounters() {
  g_checks = 0;
  g_failures = 0;
}

// Runs every registered case, reports each one, and returns 0 only when no
// check failed. A case that throws is reported as a failure and the remaining
// cases still run.
inline auto RunAll() -> int {
  ResetCounters();
  std::size_t failed_cases = 0;
  std::println("test_support: running {} case(s)", Cases().size());
  for (const TestCase& test_case : Cases()) {
    const std::size_t failures_before = g_failures;
    std::println("[ RUN      ] {}", test_case.name);
    try {
      test_case.run();
    } catch (const std::exception& error) {
      ++g_failures;
      std::println(stderr, "test_support: case '{}' threw an exception: {}", test_case.name,
                   error.what());
    } catch (...) {
      ++g_failures;
      std::println(stderr, "test_support: case '{}' threw a non-standard exception",
                   test_case.name);
    }
    if (g_failures == failures_before) {
      std::println("[       OK ] {}", test_case.name);
    } else {
      ++failed_cases;
      std::println("[  FAILED  ] {}", test_case.name);
    }
  }
  std::println("test_support: {} case(s), {} check(s), {} failure(s)", Cases().size(), g_checks,
               g_failures);
  return g_failures == 0 ? 0 : 1;
}

// Exit status for a binary that uses the checks without the case runner.
[[nodiscard]] inline auto ExitCode() -> int {
  return g_failures == 0 ? 0 : 1;
}

}  // namespace lume::test

// Defines one registered test case. The generated identifiers come from the
// macro so a case name only has to be a valid C++ identifier; the string in
// the output is that identifier verbatim.
#define LUME_TEST(name)                                                           \
  static void LumeTest_##name();                                                  \
  [[maybe_unused]] static const ::lume::test::Registrar LumeTestRegistrar_##name{ \
      #name, &LumeTest_##name};                                                   \
  static void LumeTest_##name()

// Checks a boolean expression, printing the expression and source location on
// failure.
#define LUME_CHECK(expr) \
  (void)::lume::test::Check(static_cast<bool>(expr), #expr, ::std::source_location::current())

// Checks that actual == expected, printing both expressions and values on
// failure. Wrap comma-containing operands in parentheses.
#define LUME_CHECK_EQ(actual, expected)                                 \
  (void)::lume::test::CheckEq((actual), (expected), #actual, #expected, \
                              ::std::source_location::current())
