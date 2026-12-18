// Embedder typeface cache: positive and negative path caching, default
// selection, explicit-path fallback, resolved blob keys, and allocation-free
// cache hits. The cache is tgfx-free, so a fake typeface exercises it without a
// GPU or a real font file.
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdio>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "bench_alloc.h"
#include "embedder/typeface_cache.h"

namespace {

struct FakeTypeface {
  std::string id;
};

struct LoaderState {
  std::vector<std::string> available;
  std::size_t calls = 0;

  [[nodiscard]] auto Has(std::string_view path) const -> bool {
    return std::ranges::find(available, path) != available.end();
  }
};

auto MakeCache(LoaderState& state) -> lume::TypefaceCache<FakeTypeface> {
  return lume::TypefaceCache<FakeTypeface>(
      [&state](const std::string& path) -> std::shared_ptr<FakeTypeface> {
        ++state.calls;
        if (!state.Has(path)) {
          return nullptr;
        }
        return std::make_shared<FakeTypeface>(FakeTypeface{path});
      });
}

// An invalid default path falls through to the fallback list; a later invalid
// path with no fallback keeps the good default.
auto TestDefaultAndFallback() -> bool {
  LoaderState state;
  state.available = {"fallback"};
  auto cache = MakeCache(state);

  const std::array<std::string_view, 2> fallbacks = {"missing-default", "fallback"};
  if (!cache.SetDefault("missing-default", fallbacks)) {
    return false;
  }
  if (cache.LoadAttempts() != 2 || cache.LoadCount() != 1) {
    return false;
  }
  const auto default_resolved = cache.Resolve("");
  if (default_resolved.typeface == nullptr || default_resolved.key != "fallback" ||
      default_resolved.typeface->id != "fallback") {
    return false;
  }

  // Resolving the default path explicitly hits the default without reloading.
  const std::size_t attempts = cache.LoadAttempts();
  const auto explicit_default = cache.Resolve("fallback");
  if (explicit_default.typeface != default_resolved.typeface ||
      explicit_default.key != "fallback" || cache.LoadAttempts() != attempts) {
    return false;
  }

  // A failed default path with no fallback must not clear the loaded default.
  if (cache.SetDefault("bad-default", std::span<const std::string_view>{})) {
    return false;
  }
  if (!cache.SetDefault("fallback", std::span<const std::string_view>{})) {
    return false;
  }
  const auto still_default = cache.Resolve("");
  if (still_default.typeface != default_resolved.typeface || still_default.key != "fallback") {
    return false;
  }
  return cache.SetDefault("bad-default", std::span<const std::string_view>{}) == false;
}

// An explicit custom path is loaded once and cached. An invalid custom path
// falls back to the default and is negative-cached, so repeated commands do not
// reopen the file.
auto TestExplicitPathsAndNegativeCache() -> bool {
  LoaderState state;
  state.available = {"fallback", "custom"};
  auto cache = MakeCache(state);
  const std::array<std::string_view, 1> fallbacks = {"fallback"};
  if (!cache.SetDefault("fallback", fallbacks)) {
    return false;
  }
  const auto default_resolved = cache.Resolve("");
  const std::size_t attempts = cache.LoadAttempts();

  const auto custom = cache.Resolve("custom");
  if (custom.typeface == nullptr || custom.key != "custom" || custom.typeface->id != "custom") {
    return false;
  }
  if (cache.LoadAttempts() != attempts + 1 || cache.LoadCount() != 2) {
    return false;
  }
  // The default is unchanged by an explicit resolution.
  if (cache.Resolve("").key != default_resolved.key) {
    return false;
  }

  const std::size_t attempts_after_custom = cache.LoadAttempts();
  const auto custom_again = cache.Resolve("custom");
  if (custom_again.typeface != custom.typeface || custom_again.key != "custom" ||
      cache.LoadAttempts() != attempts_after_custom) {
    return false;
  }

  const auto fallback = cache.Resolve("missing-custom");
  if (fallback.typeface != default_resolved.typeface || fallback.key != "fallback") {
    return false;
  }
  const std::size_t attempts_after_missing = cache.LoadAttempts();
  const auto fallback_again = cache.Resolve("missing-custom");
  if (fallback_again.typeface != fallback.typeface || fallback_again.key != "fallback" ||
      cache.LoadAttempts() != attempts_after_missing) {
    return false;
  }
  return true;
}

// A valid custom path must resolve even when the window has no default face.
auto TestCustomPathWhenDefaultMissing() -> bool {
  LoaderState state;
  state.available = {"custom"};
  auto cache = MakeCache(state);
  if (cache.SetDefault("missing", std::span<const std::string_view>{})) {
    return false;
  }
  if (cache.Resolve("").typeface != nullptr) {
    return false;
  }
  const auto custom = cache.Resolve("custom");
  if (custom.typeface == nullptr || custom.key != "custom" || custom.typeface->id != "custom") {
    return false;
  }
  // Resolving a custom path never installs it as the default.
  if (cache.Resolve("").typeface != nullptr) {
    return false;
  }
  return cache.Resolve("another-missing").typeface == nullptr;
}

auto TestClear() -> bool {
  LoaderState state;
  state.available = {"first", "second"};
  auto cache = MakeCache(state);
  if (!cache.SetDefault("first", std::span<const std::string_view>{})) {
    return false;
  }
  const auto first = cache.Resolve("");
  if (cache.Resolve("second").typeface == nullptr) {
    return false;
  }
  const std::size_t attempts = cache.LoadAttempts();
  const std::size_t loads = cache.LoadCount();

  cache.Clear();
  if (cache.Resolve("").typeface != nullptr) {
    return false;
  }
  // Counters are diagnostics and survive Clear().
  if (cache.LoadAttempts() != attempts || cache.LoadCount() != loads) {
    return false;
  }
  const auto second = cache.Resolve("second");
  if (second.typeface == nullptr || second.key != "second" || cache.LoadCount() != loads + 1) {
    return false;
  }
  // The first path was dropped, so resolving it loads it again.
  const auto first_again = cache.Resolve("first");
  return first_again.typeface != nullptr && first_again.key == "first" &&
         first_again.typeface != first.typeface && cache.LoadCount() == loads + 2;
}

// Cache hits (default, positive custom, and negative custom) must not allocate:
// this is the per-text-command steady-state path in the embedder.
auto TestHitsDoNotAllocate() -> bool {
  if (!lume::bench::AllocationCounterAvailable()) {
    return true;
  }
  LoaderState state;
  state.available = {"fallback", "custom"};
  auto cache = MakeCache(state);
  const std::array<std::string_view, 1> fallbacks = {"fallback"};
  if (!cache.SetDefault("fallback", fallbacks)) {
    return false;
  }
  if (cache.Resolve("custom").typeface == nullptr) {
    return false;
  }
  if (cache.Resolve("missing").typeface == nullptr) {
    return false;
  }
  // Warm the map and the shared_ptr control blocks before counting.
  (void)cache.Resolve("");
  (void)cache.Resolve("custom");
  (void)cache.Resolve("fallback");
  (void)cache.Resolve("missing");

  bool ok = true;
  lume::bench::SetAllocationCounting(true);
  lume::bench::ResetAllocations();
  for (int i = 0; i < 1000; ++i) {
    const auto default_hit = cache.Resolve("");
    const auto custom_hit = cache.Resolve("custom");
    const auto default_path_hit = cache.Resolve("fallback");
    const auto negative_hit = cache.Resolve("missing");
    ok = ok && default_hit.typeface != nullptr && custom_hit.typeface != nullptr &&
         default_path_hit.typeface != nullptr && negative_hit.typeface != nullptr &&
         custom_hit.key == "custom" && negative_hit.key == "fallback";
  }
  lume::bench::SetAllocationCounting(false);
  return ok && lume::bench::AllocationCount() == 0;
}

}  // namespace

auto main() -> int {
  const bool ok = TestDefaultAndFallback() && TestExplicitPathsAndNegativeCache() &&
                  TestCustomPathWhenDefaultMissing() && TestClear() && TestHitsDoNotAllocate();
  if (!ok) {
    return 1;
  }
  std::puts("test_embedder_typeface_cache: ok");
  return 0;
}
