import std;
import lume;

auto main() -> int {
  const lume::Rect rect = lume::Rect::FromOriginSize({4.0F, 6.0F}, {20.0F, 10.0F});
  if (rect.Width() != 20.0F || rect.Height() != 10.0F) {
    return 1;
  }
  if (lume::Color::FromRgba8(255, 0, 0).alpha != 1.0F) {
    return 1;
  }
  std::println("test_smoke: ok");
  return 0;
}
