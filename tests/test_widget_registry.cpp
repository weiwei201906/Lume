#include "rtti_free_cast.h"

import std;
import lume;

namespace {

class RegisteredWidget : public lume::Widget {
 public:
  [[nodiscard]] auto TypeId() const noexcept -> const void* override {
    return TypeTag<RegisteredWidget>();
  }
};

}  // namespace

auto main() -> int {
  lume::RegisterDefaultWidgets();
  auto& registry = lume::WidgetRegistry::Instance();

  if (!registry.Contains("Row") || !registry.Contains("Column") || !registry.Contains("Text") ||
      !registry.Contains("Widget") || !registry.Contains("Button")) {
    return 1;
  }

  registry.Register<RegisteredWidget>("RegisteredWidget");
  if (!registry.Contains("RegisteredWidget")) {
    return 1;
  }

  auto row = registry.Create("Row");
  auto custom = registry.Create("RegisteredWidget");
  if (row == nullptr || custom == nullptr) {
    return 1;
  }
  if (registry.Create("Missing") != nullptr) {
    return 1;
  }

  registry.Register("Button", [] { return std::make_shared<RegisteredWidget>(); });
  lume::RegisterDefaultWidgets();
  auto overridden = registry.Create("Button");
  if (lume::test::Cast<RegisteredWidget>(overridden) == nullptr) {
    return 1;
  }

  std::println("test_widget_registry: ok");
  return 0;
}
