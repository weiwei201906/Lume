// The v0.1 coordinate-unit contract: widget and layout coordinates are
// physical device pixels (docs/architecture.md section 11). There is no
// logical-DIP layer and no implicit scale factor at the widget or layout
// boundary, so a device-pixel viewport must lay out and hit-test with exactly
// those numbers.
import std;
import lume;

namespace {

auto TestLayoutConsumesDevicePixels() -> bool {
  auto root = std::make_shared<lume::Column>();
  root->SetWidth(1'280.0F);
  root->SetHeight(720.0F);
  root->SetAlignItems(lume::AlignItems::kStart);

  auto child = std::make_shared<lume::Widget>();
  // 320 device pixels. A hidden 2x DIP scale would turn this into 640.
  child->SetWidth(320.0F);
  child->SetHeight(200.0F);
  root->AddChild(child);

  root->Layout(1'280.0F, 720.0F);

  const lume::Rect& root_bounds = root->Bounds();
  if (root_bounds.Width() != 1'280.0F || root_bounds.Height() != 720.0F) {
    return false;
  }
  const lume::Rect& child_bounds = child->Bounds();
  return child_bounds.left == 0.0F && child_bounds.top == 0.0F && child_bounds.Width() == 320.0F &&
         child_bounds.Height() == 200.0F;
}

auto TestHitTestingUsesDevicePixels() -> bool {
  auto root = std::make_shared<lume::Column>();
  root->SetWidth(1'280.0F);
  root->SetHeight(720.0F);
  root->SetAlignItems(lume::AlignItems::kStart);

  auto child = std::make_shared<lume::Widget>();
  child->SetWidth(320.0F);
  child->SetHeight(200.0F);
  root->AddChild(child);
  root->Layout(1'280.0F, 720.0F);

  // Pointer coordinates are consumed in the same device-pixel space as layout:
  // no scale factor is applied before the hit test.
  if (root->HitTest({100.0F, 50.0F}) != child) {
    return false;
  }
  if (root->HitTest({400.0F, 300.0F}) != root) {
    return false;
  }
  return root->HitTest({2'000.0F, 900.0F}) == nullptr;
}

}  // namespace

auto main() -> int {
  if (!TestLayoutConsumesDevicePixels() || !TestHitTestingUsesDevicePixels()) {
    return 1;
  }
  std::println("test_coordinate_units: ok");
  return 0;
}
