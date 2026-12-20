// The coordinate-unit contract at the widget boundary: widget, layout, pointer,
// and font-size values are logical DIPs (96 DPI units; docs/architecture.md
// section 11). There is no implicit DPI scale inside the widget or layout
// layer, so a logical viewport lays out and hit-tests with exactly those
// numbers. The embedder maps logical DIPs to the physical surface, converts
// physical platform pointers to logical DIPs, and scales paint; the 100%,
// 150%, and 200% mapping is covered by tests/test_dpi_scaling.cpp.
import std;
import lume;

namespace {

auto TestLayoutConsumesLogicalDips() -> bool {
  auto root = std::make_shared<lume::Column>();
  root->SetWidth(1'280.0F);
  root->SetHeight(720.0F);
  root->SetAlignItems(lume::AlignItems::kStart);

  auto child = std::make_shared<lume::Widget>();
  // 320 logical DIPs. A hidden widget-level 2x scale would turn this into 640;
  // DPI scaling belongs to the embedder, not to layout.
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

auto TestHitTestingUsesLogicalDips() -> bool {
  auto root = std::make_shared<lume::Column>();
  root->SetWidth(1'280.0F);
  root->SetHeight(720.0F);
  root->SetAlignItems(lume::AlignItems::kStart);

  auto child = std::make_shared<lume::Widget>();
  child->SetWidth(320.0F);
  child->SetHeight(200.0F);
  root->AddChild(child);
  root->Layout(1'280.0F, 720.0F);

  // Pointer coordinates reach hit testing in the same logical space as layout:
  // the embedder applies the DPI conversion before dispatch, and no scale
  // factor is applied again here.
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
  if (!TestLayoutConsumesLogicalDips() || !TestHitTestingUsesLogicalDips()) {
    return 1;
  }
  std::println("test_coordinate_units: ok");
  return 0;
}
