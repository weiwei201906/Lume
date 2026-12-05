import std;
import lume;

namespace {

class RegisteredWidget : public lume::Widget {};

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
  if (std::dynamic_pointer_cast<RegisteredWidget>(overridden) == nullptr) {
    return 1;
  }

  std::println("test_widget_registry: ok");
  return 0;
}
