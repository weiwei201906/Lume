#include "test_support.h"

import std;
import lume;

namespace {

using Options = lume::Widget::Options;

auto MakePointer(lume::PointerAction action, float x, float y) -> lume::PointerEvent {
  lume::PointerEvent event;
  event.action = action;
  event.button = lume::PointerButton::kLeft;
  event.x = x;
  event.y = y;
  return event;
}

auto MakeChar(char32_t character) -> lume::KeyEvent {
  lume::KeyEvent event;
  event.action = lume::KeyAction::kChar;
  event.character = character;
  return event;
}

auto MakeKey(lume::KeyCode code) -> lume::KeyEvent {
  lume::KeyEvent event;
  event.action = lume::KeyAction::kDown;
  event.code = code;
  return event;
}

LUME_TEST(typed_build_factories_and_children) {
  static_assert(std::is_same_v<decltype(lume::Button::Build()), std::shared_ptr<lume::Button>>);
  static_assert(std::is_same_v<decltype(lume::Text::Build()), std::shared_ptr<lume::Text>>);
  static_assert(std::is_same_v<decltype(lume::Column::Build()), std::shared_ptr<lume::Column>>);

  auto root = lume::Column::Build(Options().WithPadding(8.0F).WithChildren(
      lume::Children(lume::Text::Build(Options().WithText("title").WithFontSize(20.0F)),
                     lume::Button::Build(Options().WithLabel("OK")),
                     lume::Row::Build(Options().WithChildren(lume::Children(
                         lume::Spacer::Build(), lume::Text::Build(Options().WithText("x"))))),
                     lume::TextField::Build(Options().WithText("field").WithPlaceholder("h")))));
  root->Layout(300.0F, 200.0F);

  LUME_CHECK_EQ(root->Children().size(), std::size_t{4});
  for (const auto& child : root->Children()) {
    LUME_CHECK(child->Parent() == root);
  }
  auto title = std::dynamic_pointer_cast<lume::Text>(root->Children().at(0));
  auto button = std::dynamic_pointer_cast<lume::Button>(root->Children().at(1));
  auto field = std::dynamic_pointer_cast<lume::TextField>(root->Children().at(3));
  LUME_CHECK(title != nullptr);
  LUME_CHECK(button != nullptr);
  LUME_CHECK(field != nullptr);
  if (title != nullptr) {
    LUME_CHECK_EQ(title->Value(), std::string{"title"});
  }
  if (button != nullptr) {
    LUME_CHECK(button->Bounds().Height() == 44.0F);
  }
  if (field != nullptr) {
    LUME_CHECK_EQ(field->Text(), std::string{"field"});
  }
}

LUME_TEST(options_keep_constructor_defaults) {
  auto button = lume::Button::Build();
  button->Layout(200.0F, 200.0F);
  LUME_CHECK(button->Bounds().Height() == 44.0F);

  auto field = lume::TextField::Build();
  auto tree = lume::WidgetTree();
  tree.Mount(field);
  field->RequestFocus();
  LUME_CHECK(tree.IsFocused(field.get()));
  tree.Unmount();
}

LUME_TEST(style_value_is_reusable_and_not_mutated) {
  int clicks = 0;
  auto style = Options().WithPadding(8.0F).WithBackground(lume::Color::FromRgba8(30, 30, 30));
  auto column_options =
      style.WithChildren(lume::Children(lume::Text::Build(Options().WithText("a"))));
  auto column = lume::Column::Build(column_options);
  auto button = lume::Button::Build(style.WithLabel("b").WithOnClick([&clicks] { ++clicks; }));
  column->Layout(100.0F, 100.0F);
  button->Layout(100.0F, 100.0F);

  LUME_CHECK_EQ(column->Children().size(), std::size_t{1});
  LUME_CHECK(column->Children().at(0)->Bounds().left == 8.0F);
  LUME_CHECK(style.padding.has_value() && *style.padding == 8.0F);
  LUME_CHECK(style.children.empty());
  LUME_CHECK(!style.label.has_value());
  LUME_CHECK(button->Bounds().Height() == 44.0F);
}

LUME_TEST(fluent_button_click_callback) {
  int clicks = 0;
  auto button = lume::Button::Build(
      Options().WithWidth(100.0F).WithHeight(40.0F).WithOnClick([&clicks] { ++clicks; }));
  auto tree = lume::WidgetTree();
  tree.Mount(button);
  button->Layout(100.0F, 40.0F);

  (void)tree.DispatchPointer(MakePointer(lume::PointerAction::kDown, 10.0F, 10.0F));
  (void)tree.DispatchPointer(MakePointer(lume::PointerAction::kUp, 10.0F, 10.0F));
  LUME_CHECK_EQ(clicks, 1);
  tree.Unmount();
}

LUME_TEST(fluent_text_field_callbacks_and_focus) {
  std::string changed;
  std::string submitted;
  auto field = lume::TextField::Build(
      Options()
          .WithText("hi")
          .WithOnChanged([&changed](std::string_view value) { changed = std::string{value}; })
          .WithOnSubmit([&submitted](std::string_view value) { submitted = std::string{value}; }));
  auto tree = lume::WidgetTree();
  tree.Mount(field);
  field->RequestFocus();
  LUME_CHECK(tree.IsFocused(field.get()));

  LUME_CHECK(tree.DispatchKey(MakeChar(U'!')));
  LUME_CHECK_EQ(field->Text(), std::string{"hi!"});
  LUME_CHECK_EQ(changed, std::string{"hi!"});
  LUME_CHECK(tree.DispatchKey(MakeKey(lume::KeyCode::kEnter)));
  LUME_CHECK_EQ(submitted, std::string{"hi!"});
  tree.Unmount();
}

LUME_TEST(children_helper_and_plain_options_build) {
  auto first = lume::Text::Build(Options().WithText("a"));
  auto second = lume::Button::Build(Options().WithLabel("b"));
  auto root = Options().WithChildren(lume::Children(first, second)).Build();
  LUME_CHECK_EQ(root->Children().size(), std::size_t{2});
  LUME_CHECK(root->Children().at(0) == first);
  LUME_CHECK(root->Children().at(1) == second);
  LUME_CHECK(first->Parent() == root);
  LUME_CHECK(second->Parent() == root);
}

LUME_TEST(text_font_size_changes_measure) {
  auto make_text = [](float size) {
    auto root = lume::Column::Build(Options().WithChildren(
        lume::Children(lume::Text::Build(Options().WithText("Hello").WithFontSize(size)))));
    root->Layout(200.0F, 200.0F);
    return std::dynamic_pointer_cast<lume::Text>(root->Children().at(0));
  };
  auto small = make_text(12.0F);
  auto large = make_text(32.0F);
  LUME_CHECK(small != nullptr && large != nullptr);
  if (small != nullptr && large != nullptr) {
    LUME_CHECK(large->Bounds().Height() > small->Bounds().Height());
  }
}

}  // namespace

auto main() -> int {
  return lume::test::RunAll();
}
