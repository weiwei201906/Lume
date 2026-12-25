// RTTI-free shared_ptr downcast for tests.
//
// The library no longer depends on RTTI, and the test binaries must also build
// with -fno-rtti to prove it. test_support.h includes this header before
// `import std;`; the template only names dependent Widget members, so it does
// not require the Lume module to be imported yet. Replace
// std::dynamic_pointer_cast<T>(p) with lume::test::Cast<T>(p): the cast checks
// Widget::TypeId()/TypeTag<T>() and then static_pointer_cast, so a mismatched
// type returns nullptr exactly like dynamic_pointer_cast.
#pragma once

#include <memory>

namespace lume::test {

template <typename T, typename U>
[[nodiscard]] auto Cast(const std::shared_ptr<U>& source) noexcept -> std::shared_ptr<T> {
  if (source == nullptr || source->TypeId() != T::template TypeTag<T>()) {
    return nullptr;
  }
  return std::static_pointer_cast<T>(source);
}

}  // namespace lume::test
