// Style-setter idempotence: every setter must bump the scene generation when
// it changes the cached style and stay quiet when it is called again with the
// same value (including Taitank's NaN/auto sentinel). Text, Button, and
// TextField font sizes are covered as well.
import std;
import lume;

namespace {

auto BumpedBy(const std::function<void()>& action) -> bool {
  const std::uint64_t before = lume::GlobalSceneGeneration().Value();
  action();
  return lume::GlobalSceneGeneration().Value() != before;
}

template <typename Setter>
auto TestAutoFloat(Setter setter) -> bool {
  auto widget = std::make_shared<lume::Widget>();
  const float auto_value = std::numeric_limits<float>::quiet_NaN();
  // A fresh Taitank node uses auto (NaN); writing auto again is a no-op.
  if (BumpedBy([&] { (widget.get()->*setter)(auto_value); })) {
    return false;
  }
  if (!BumpedBy([&] { (widget.get()->*setter)(10.0F); })) {
    return false;
  }
  if (BumpedBy([&] { (widget.get()->*setter)(10.0F); })) {
    return false;
  }
  if (!BumpedBy([&] { (widget.get()->*setter)(auto_value); })) {
    return false;
  }
  return !BumpedBy([&] { (widget.get()->*setter)(auto_value); });
}

template <typename Setter>
auto TestZeroFloat(Setter setter) -> bool {
  auto widget = std::make_shared<lume::Widget>();
  if (BumpedBy([&] { (widget.get()->*setter)(0.0F); })) {
    return false;
  }
  if (!BumpedBy([&] { (widget.get()->*setter)(1.5F); })) {
    return false;
  }
  if (BumpedBy([&] { (widget.get()->*setter)(1.5F); })) {
    return false;
  }
  if (!BumpedBy([&] { (widget.get()->*setter)(0.0F); })) {
    return false;
  }
  return !BumpedBy([&] { (widget.get()->*setter)(0.0F); });
}

template <typename Enum, typename Setter>
auto TestEnum(Setter setter, Enum default_value, Enum other_value) -> bool {
  auto widget = std::make_shared<lume::Widget>();
  if (BumpedBy([&] { (widget.get()->*setter)(default_value); })) {
    return false;
  }
  if (!BumpedBy([&] { (widget.get()->*setter)(other_value); })) {
    return false;
  }
  if (BumpedBy([&] { (widget.get()->*setter)(other_value); })) {
    return false;
  }
  if (!BumpedBy([&] { (widget.get()->*setter)(default_value); })) {
    return false;
  }
  return !BumpedBy([&] { (widget.get()->*setter)(default_value); });
}

auto TestWidgetAutoStyleSetters() -> bool {
  return TestAutoFloat(&lume::Widget::SetWidth) && TestAutoFloat(&lume::Widget::SetHeight) &&
         TestAutoFloat(&lume::Widget::SetMinWidth) && TestAutoFloat(&lume::Widget::SetMaxWidth) &&
         TestAutoFloat(&lume::Widget::SetMinHeight) && TestAutoFloat(&lume::Widget::SetMaxHeight) &&
         TestAutoFloat(&lume::Widget::SetFlexBasis);
}

auto TestWidgetZeroStyleSetters() -> bool {
  return TestZeroFloat(&lume::Widget::SetFlexGrow) && TestZeroFloat(&lume::Widget::SetFlexShrink) &&
         TestZeroFloat(&lume::Widget::SetPadding) && TestZeroFloat(&lume::Widget::SetMargin);
}

auto TestWidgetEnumStyleSetters() -> bool {
  return TestEnum(&lume::Widget::SetFlexDirection, lume::FlexDirection::kColumn,
                  lume::FlexDirection::kRow) &&
         TestEnum(&lume::Widget::SetFlexWrap, lume::FlexWrap::kNoWrap, lume::FlexWrap::kWrap) &&
         TestEnum(&lume::Widget::SetJustifyContent, lume::JustifyContent::kStart,
                  lume::JustifyContent::kCenter) &&
         TestEnum(&lume::Widget::SetAlignItems, lume::AlignItems::kStretch,
                  lume::AlignItems::kStart);
}

auto TestWidgetAlignSelf() -> bool {
  auto widget = std::make_shared<lume::Widget>();
  // Taitank's default is FLEX_ALIGN_AUTO, so the first explicit value always
  // changes the layout style even when it is kStretch.
  if (!BumpedBy([&] { widget->SetAlignSelf(lume::AlignItems::kStretch); })) {
    return false;
  }
  if (BumpedBy([&] { widget->SetAlignSelf(lume::AlignItems::kStretch); })) {
    return false;
  }
  if (!BumpedBy([&] { widget->SetAlignSelf(lume::AlignItems::kStart); })) {
    return false;
  }
  return !BumpedBy([&] { widget->SetAlignSelf(lume::AlignItems::kStart); });
}

auto TestWidgetPaintSetters() -> bool {
  auto widget = std::make_shared<lume::Widget>();
  const lume::Color background = lume::Color::FromRgba8(30, 40, 50);

  if (BumpedBy([&] { widget->SetBackground(lume::Color::Transparent()); })) {
    return false;
  }
  if (!BumpedBy([&] { widget->SetBackground(background); })) {
    return false;
  }
  if (BumpedBy([&] { widget->SetBackground(background); })) {
    return false;
  }
  if (!BumpedBy([&] { widget->SetBackground(lume::Color::Transparent()); })) {
    return false;
  }
  if (BumpedBy([&] { widget->SetBackground(lume::Color::Transparent()); })) {
    return false;
  }

  if (BumpedBy([&] { widget->SetOpacity(1.0F); })) {
    return false;
  }
  if (!BumpedBy([&] { widget->SetOpacity(0.5F); })) {
    return false;
  }
  if (BumpedBy([&] { widget->SetOpacity(0.5F); })) {
    return false;
  }
  // Values clamp before caching, so a clamped repeat is still a no-op.
  if (!BumpedBy([&] { widget->SetOpacity(2.0F); })) {
    return false;
  }
  if (BumpedBy([&] { widget->SetOpacity(1.0F); })) {
    return false;
  }
  if (!BumpedBy([&] { widget->SetOpacity(-1.0F); })) {
    return false;
  }
  if (BumpedBy([&] { widget->SetOpacity(0.0F); })) {
    return false;
  }
  return !BumpedBy([&] { widget->SetOpacity(0.0F); });
}

auto TestWidgetVisibilityAndCallbacks() -> bool {
  auto widget = std::make_shared<lume::Widget>();
  if (BumpedBy([&] { widget->SetVisible(true); })) {
    return false;
  }
  if (!BumpedBy([&] { widget->SetVisible(false); })) {
    return false;
  }
  if (BumpedBy([&] { widget->SetVisible(false); })) {
    return false;
  }
  if (!BumpedBy([&] { widget->SetVisible(true); })) {
    return false;
  }
  if (BumpedBy([&] { widget->SetVisible(true); })) {
    return false;
  }

  // Focusability and click callbacks are not painted style, but they must be
  // safe to set repeatedly without requesting frames.
  if (BumpedBy([&] { widget->SetFocusable(true); })) {
    return false;
  }
  if (BumpedBy([&] { widget->SetFocusable(false); })) {
    return false;
  }
  if (BumpedBy([&] { widget->SetOnClick([] {}); })) {
    return false;
  }
  return !BumpedBy([&] { widget->SetOnClick(nullptr); });
}

auto TestTextSetters() -> bool {
  auto text = std::make_shared<lume::Text>("one");
  if (BumpedBy([&] { text->SetText("one"); })) {
    return false;
  }
  if (!BumpedBy([&] { text->SetText("two"); })) {
    return false;
  }
  if (BumpedBy([&] { text->SetText("two"); })) {
    return false;
  }

  const lume::Color default_color = lume::Color::FromRgba8(235, 238, 245);
  if (BumpedBy([&] { text->SetColor(default_color); })) {
    return false;
  }
  if (!BumpedBy([&] { text->SetColor(lume::Color::FromRgba8(10, 20, 30)); })) {
    return false;
  }
  if (BumpedBy([&] { text->SetColor(lume::Color::FromRgba8(10, 20, 30)); })) {
    return false;
  }

  if (BumpedBy([&] { text->SetFontPath(""); })) {
    return false;
  }
  if (!BumpedBy([&] { text->SetFontPath("assets/test.ttf"); })) {
    return false;
  }
  if (BumpedBy([&] { text->SetFontPath("assets/test.ttf"); })) {
    return false;
  }

  // Text's font size feeds its measure function.
  if (BumpedBy([&] { text->SetFontSize(18.0F); })) {
    return false;
  }
  if (!BumpedBy([&] { text->SetFontSize(24.0F); })) {
    return false;
  }
  if (BumpedBy([&] { text->SetFontSize(24.0F); })) {
    return false;
  }
  if (!BumpedBy([&] { text->SetFontSize(18.0F); })) {
    return false;
  }
  return !BumpedBy([&] { text->SetFontSize(18.0F); });
}

auto TestTextFontSizeRelayout() -> bool {
  auto root = std::make_shared<lume::Column>();
  root->SetWidth(400.0F);
  root->SetHeight(200.0F);
  root->SetAlignItems(lume::AlignItems::kStart);

  auto text = std::make_shared<lume::Text>("MMM", 12.0F);
  root->AddChild(text);
  root->Layout(400.0F, 200.0F);
  const float small_width = text->Bounds().Width();
  const float small_height = text->Bounds().Height();

  text->SetFontSize(36.0F);
  root->Layout(400.0F, 200.0F);
  return text->Bounds().Width() > small_width && text->Bounds().Height() > small_height;
}

auto TestButtonSetters() -> bool {
  auto button = std::make_shared<lume::Button>("Click");
  if (BumpedBy([&] { button->SetLabel("Click"); })) {
    return false;
  }
  if (!BumpedBy([&] { button->SetLabel("Go"); })) {
    return false;
  }
  if (BumpedBy([&] { button->SetLabel("Go"); })) {
    return false;
  }

  const lume::Color default_color = lume::Color::FromRgba8(240, 243, 248);
  if (BumpedBy([&] { button->SetTextColor(default_color); })) {
    return false;
  }
  if (!BumpedBy([&] { button->SetTextColor(lume::Color::FromRgba8(1, 2, 3)); })) {
    return false;
  }
  if (BumpedBy([&] { button->SetTextColor(lume::Color::FromRgba8(1, 2, 3)); })) {
    return false;
  }

  if (BumpedBy([&] { button->SetCornerRadius(8.0F); })) {
    return false;
  }
  if (!BumpedBy([&] { button->SetCornerRadius(12.0F); })) {
    return false;
  }
  if (BumpedBy([&] { button->SetCornerRadius(12.0F); })) {
    return false;
  }
  // Radii clamp at zero before caching.
  if (!BumpedBy([&] { button->SetCornerRadius(-4.0F); })) {
    return false;
  }
  if (BumpedBy([&] { button->SetCornerRadius(0.0F); })) {
    return false;
  }

  if (BumpedBy([&] { button->SetFontSize(16.0F); })) {
    return false;
  }
  if (!BumpedBy([&] { button->SetFontSize(22.0F); })) {
    return false;
  }
  if (BumpedBy([&] { button->SetFontSize(22.0F); })) {
    return false;
  }

  if (BumpedBy([&] { button->SetOnClick([] {}); })) {
    return false;
  }
  return !BumpedBy([&] { button->SetOnClick(nullptr); });
}

auto TestTextFieldSetters() -> bool {
  auto field = std::make_shared<lume::TextField>("Name");
  if (BumpedBy([&] { field->SetPlaceholder("Name"); })) {
    return false;
  }
  if (!BumpedBy([&] { field->SetPlaceholder("Email"); })) {
    return false;
  }
  if (BumpedBy([&] { field->SetPlaceholder("Email"); })) {
    return false;
  }

  if (BumpedBy([&] { field->SetFontSize(16.0F); })) {
    return false;
  }
  if (!BumpedBy([&] { field->SetFontSize(20.0F); })) {
    return false;
  }
  if (BumpedBy([&] { field->SetFontSize(20.0F); })) {
    return false;
  }

  // Programmatic SetText always notifies on_changed, even for the same text.
  int changed = 0;
  field->SetOnChanged([&changed](std::string_view) { ++changed; });
  if (!BumpedBy([&] { field->SetText("abc"); })) {
    return false;
  }
  if (changed != 1 || field->Text() != "abc") {
    return false;
  }
  // Same text with the cursor already at the end: callback still runs, but no
  // repaint is needed.
  if (BumpedBy([&] { field->SetText("abc"); }) || changed != 2) {
    return false;
  }

  // Moving the caret and then resetting the text moves it back to the end.
  lume::KeyEvent left;
  left.action = lume::KeyAction::kDown;
  left.code = lume::KeyCode::kLeft;
  (void)field->OnKeyEvent(left);
  if (!BumpedBy([&] { field->SetText("abc"); }) || changed != 3) {
    return false;
  }
  if (BumpedBy([&] { field->SetText("abc"); })) {
    return false;
  }

  if (BumpedBy([&] { field->SetOnChanged([](std::string_view) {}); })) {
    return false;
  }
  return !BumpedBy([&] { field->SetOnSubmit([](std::string_view) {}); });
}

auto TestGestureSetters() -> bool {
  auto detector = std::make_shared<lume::GestureDetector>();
  auto child = std::make_shared<lume::Widget>();
  if (BumpedBy([&] { detector->SetDragThreshold(6.0F); })) {
    return false;
  }
  if (BumpedBy([&] { detector->SetDragThreshold(10.0F); })) {
    return false;
  }
  if (BumpedBy([&] { detector->SetOnTap([] {}); })) {
    return false;
  }
  if (BumpedBy([&] { detector->SetOnDragStart([] {}); })) {
    return false;
  }
  if (BumpedBy([&] { detector->SetOnDragUpdate([](float, float) {}); })) {
    return false;
  }
  if (BumpedBy([&] { detector->SetOnDragEnd([] {}); })) {
    return false;
  }
  // SetChild goes through AddChild, which changes the tree and needs layout.
  if (!BumpedBy([&] { detector->SetChild(child); })) {
    return false;
  }
  return detector->Children().size() == 1 && child->Parent() == detector;
}

}  // namespace

auto main() -> int {
  const bool ok = TestWidgetAutoStyleSetters() && TestWidgetZeroStyleSetters() &&
                  TestWidgetEnumStyleSetters() && TestWidgetAlignSelf() &&
                  TestWidgetPaintSetters() && TestWidgetVisibilityAndCallbacks() &&
                  TestTextSetters() && TestTextFontSizeRelayout() && TestButtonSetters() &&
                  TestTextFieldSetters() && TestGestureSetters();
  if (!ok) {
    return 1;
  }

  std::println("test_widget_dirty: ok");
  return 0;
}
