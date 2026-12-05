import std;
import lume;

namespace {

constexpr std::size_t kWidgets = 2'000;
constexpr std::size_t kLayouts = 200;

}  // namespace

auto main() -> int {
  auto root = std::make_shared<lume::Column>();
  root->SetWidth(1'000.0F);
  root->SetAlignItems(lume::AlignItems::kStretch);
  for (std::size_t i = 0; i < kWidgets; ++i) {
    auto child = std::make_shared<lume::Widget>();
    child->SetWidth(100.0F);
    child->SetHeight(4.0F);
    root->AddChild(child);
  }

  const auto start = std::chrono::steady_clock::now();
  for (std::size_t i = 0; i < kLayouts; ++i) {
    root->Layout(1'000.0F, 8'000.0F);
  }
  const auto elapsed = std::chrono::steady_clock::now() - start;
  const auto milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count();

  if (root->Children().size() != kWidgets) {
    return 1;
  }
  if (milliseconds > 10'000) {
    return 1;
  }

  std::println("test_bench_layout: {} ms/layout", static_cast<double>(milliseconds) / kLayouts);
  return 0;
}
