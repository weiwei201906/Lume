import std;
import lume;

auto main() -> int {
  lume::RegisterDefaultWidgets();
  const auto& registry = lume::WidgetRegistry::Instance();

  if (!registry.Contains("Row") || !registry.Contains("Column") || !registry.Contains("Text") ||
      !registry.Contains("Widget")) {
    return 1;
  }

  auto row = registry.Create("Row");
  if (row == nullptr) {
    return 1;
  }
  if (registry.Create("Missing") != nullptr) {
    return 1;
  }

  std::println("test_widget_registry: ok");
  return 0;
}
