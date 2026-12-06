// Global-new allocation counter for the benchmark binaries.
//
// The steady-state contract in docs/architecture.md says the frame and
// coroutine warm paths must not allocate. This header replaces the ordinary
// global allocation functions with a malloc-backed pair and counts them.
//
// Scope: ordinary and array forms of global new are counted. Over-aligned
// allocations (alignof > __STDCPP_DEFAULT_NEW_ALIGNMENT__) keep the standard
// library implementation and are not counted; the benchmarked paths do not use
// over-aligned types.
//
// The replacement definitions are only legal because exactly one translation
// unit per benchmark executable includes this header.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdlib>
#include <new>

namespace lume::bench {

namespace {

// Constant-initialized so allocations during static initialization are safe.
std::atomic<bool> g_counting{false};
std::atomic<std::size_t> g_allocations{0};

auto CountAllocation() noexcept -> bool {
  if (!g_counting.load(std::memory_order_relaxed)) {
    return false;
  }
  g_allocations.fetch_add(1, std::memory_order_relaxed);
  return true;
}

}  // namespace

// Starts or stops counting allocations.
void SetAllocationCounting(bool enabled) noexcept {
  g_counting.store(enabled, std::memory_order_relaxed);
}

// Resets the counter. Counting state is independent.
void ResetAllocations() noexcept {
  g_allocations.store(0, std::memory_order_relaxed);
}

[[nodiscard]] auto AllocationCount() noexcept -> std::size_t {
  return g_allocations.load(std::memory_order_relaxed);
}

// Probes the replacement: allocates and frees one block with counting on and
// returns whether the counter observed it. A platform whose link order keeps
// the standard-library operators cannot count, and callers report that instead
// of silently claiming a clean run.
[[nodiscard]] auto AllocationCounterAvailable() noexcept -> bool {
  SetAllocationCounting(true);
  ResetAllocations();
  void* probe = ::operator new(16);
  ::operator delete(probe);
  SetAllocationCounting(false);
  const bool available = AllocationCount() == 1;
  ResetAllocations();
  return available;
}

}  // namespace lume::bench

// The standard replaceable allocation functions. The suppression region below
// is required because malloc/free are the only way to implement these after
// replacing the operators themselves.
// NOLINTBEGIN(cppcoreguidelines-no-malloc, cert-err33-c)
void* operator new(std::size_t size) {
  (void)::lume::bench::CountAllocation();
  void* memory = std::malloc(size == 0 ? 1 : size);
  if (memory == nullptr) {
    throw std::bad_alloc();
  }
  return memory;
}

void* operator new[](std::size_t size) {
  return ::operator new(size);
}

void* operator new(std::size_t size, const std::nothrow_t& /*tag*/) noexcept {
  try {
    return ::operator new(size);
  } catch (...) {
    return nullptr;
  }
}

void* operator new[](std::size_t size, const std::nothrow_t& tag) noexcept {
  return ::operator new(size, tag);
}

void operator delete(void* memory) noexcept {
  std::free(memory);
}

void operator delete[](void* memory) noexcept {
  std::free(memory);
}

void operator delete(void* memory, std::size_t /*size*/) noexcept {
  std::free(memory);
}

void operator delete[](void* memory, std::size_t /*size*/) noexcept {
  std::free(memory);
}

void operator delete(void* memory, const std::nothrow_t& /*tag*/) noexcept {
  std::free(memory);
}

void operator delete[](void* memory, const std::nothrow_t& /*tag*/) noexcept {
  std::free(memory);
}

// NOLINTEND(cppcoreguidelines-no-malloc, cert-err33-c)
