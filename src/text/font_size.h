// Font size bounds shared by the CPU metrics and the embedder's text blob
// cache. Sizes are logical DIPs (96 DPI units); the embedder applies the
// window's DPI scale to the canvas when painting (see docs/architecture.md).
#pragma once

#include <cmath>

namespace lume {

// Accepted font sizes. Anything non-finite or outside this range is rejected
// before a float-to-integer conversion and measured with a deterministic
// fallback instead of being cached.
inline constexpr float kMinFontSize = 1.0F;
inline constexpr float kMaxFontSize = 4096.0F;

// Fallback size for non-finite requests. Finite out-of-range sizes are clamped
// to [0, kMaxFontSize] for fallback metrics.
inline constexpr float kFallbackFontSize = 16.0F;

[[nodiscard]] inline auto IsValidFontSize(float size) noexcept -> bool {
  return std::isfinite(size) && size >= kMinFontSize && size <= kMaxFontSize;
}

// Returns a finite, non-negative size for deterministic fallback metrics.
// NaN maps to the default fallback size, +infinity and oversized values clamp
// to kMaxFontSize, and non-positive values clamp to zero.
[[nodiscard]] inline auto FallbackFontSize(float size) noexcept -> float {
  if (std::isnan(size)) {
    return kFallbackFontSize;
  }
  if (size <= 0.0F) {
    return 0.0F;
  }
  if (size > kMaxFontSize) {
    return kMaxFontSize;
  }
  return size;
}

}  // namespace lume
