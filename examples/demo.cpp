// Lume demo: a flexbox layout rendered by Tgfx through a native window.
import std;
import lume;

namespace {

class DemoCard : public lume::Widget {
 public:
  DemoCard() {
    SetBackground(lume::Color::FromRgba8(28, 31, 40));
    SetWidth(300.0F);
    SetHeight(190.0F);
    SetPadding(24.0F);
    SetMargin(8.0F);
    AddChild(std::make_shared<lume::Text>("Subclassed widget", 24.0F,
                                          lume::Color::FromRgba8(240, 243, 248)));
    AddChild(std::make_shared<lume::Text>("Registered by type, not by a lambda factory.", 16.0F,
                                          lume::Color::FromRgba8(150, 158, 172)));
  }
};

}  // namespace

auto main(int argc, char** argv) -> int {
  auto config = lume::CreateConfig(&argc, &argv);
  if (config == nullptr) {
    return 1;
  }
  config->window_title = "Lume";
  config->window_width = 1280;
  config->window_height = 720;

  lume::RegisterDefaultWidgets();
  auto& registry = lume::WidgetRegistry::Instance();
  registry.Register<DemoCard>("DemoCard");
  registry.Register("Card", [] {
    auto card = std::make_shared<lume::Widget>();
    card->SetBackground(lume::Color::FromRgba8(28, 31, 40));
    card->SetWidth(300.0F);
    card->SetHeight(190.0F);
    card->SetPadding(24.0F);
    card->SetMargin(8.0F);
    return card;
  });

  auto root = std::make_shared<lume::Column>();
  root->SetBackground(lume::Color::FromRgba8(16, 18, 24));
  root->SetPadding(36.0F);
  root->SetJustifyContent(lume::JustifyContent::kStart);
  root->SetAlignItems(lume::AlignItems::kStretch);

  auto title = std::make_shared<lume::Text>("Lume", 52.0F, lume::Color::FromRgba8(245, 247, 250));
  title->SetOpacity(0.0F);
  root->AddChild(title);

  auto title_fade = std::make_shared<lume::AnimationController>(
      0.0F, 1.0F, std::chrono::milliseconds(650), lume::Curve::kEaseOut);
  title_fade->SetOnUpdate([weak = std::weak_ptr<lume::Widget>(title)](float value) {
    if (auto widget = weak.lock()) {
      widget->SetOpacity(value);
    }
  });

  auto subtitle =
      std::make_shared<lume::Text>("A modular C++23 UI framework built on Taitank and Tgfx.", 20.0F,
                                   lume::Color::FromRgba8(150, 158, 172));
  subtitle->SetMargin(10.0F);
  root->AddChild(subtitle);

  auto row = std::make_shared<lume::Row>();
  row->SetFlexGrow(1.0F);
  row->SetAlignItems(lume::AlignItems::kCenter);
  row->SetJustifyContent(lume::JustifyContent::kSpaceBetween);

  auto make_card = [](const std::string& heading, const std::string& body,
                      const lume::Color& accent) {
    auto card = lume::WidgetRegistry::Instance().Create("Card");
    if (card == nullptr) {
      card = std::make_shared<lume::Widget>();
    }

    auto stripe = std::make_shared<lume::Widget>();
    stripe->SetBackground(accent);
    stripe->SetHeight(6.0F);
    stripe->SetMargin(0.0F);
    card->AddChild(stripe);

    auto heading_text =
        std::make_shared<lume::Text>(heading, 24.0F, lume::Color::FromRgba8(240, 243, 248));
    heading_text->SetMargin(16.0F);
    card->AddChild(heading_text);

    auto body_text =
        std::make_shared<lume::Text>(body, 16.0F, lume::Color::FromRgba8(150, 158, 172));
    card->AddChild(body_text);

    const lume::Color base = lume::Color::FromRgba8(28, 31, 40);
    const lume::Color selected = lume::Color::FromRgba8(52, 58, 74);
    auto highlighted = std::make_shared<bool>(false);
    card->SetOnClick([weak = std::weak_ptr<lume::Widget>(card), highlighted, base, selected] {
      *highlighted = !*highlighted;
      if (auto widget = weak.lock()) {
        widget->SetBackground(*highlighted ? selected : base);
      }
    });
    return card;
  };

  row->AddChild(make_card("Flex layout", "Widgets are arranged by Taitank.",
                          lume::Color::FromRgba8(88, 166, 255)));
  row->AddChild(make_card("Tgfx render", "Drawing is a native Tgfx surface.",
                          lume::Color::FromRgba8(120, 220, 170)));
  if (auto custom = registry.Create("DemoCard")) {
    row->AddChild(custom);
  }
  root->AddChild(row);

  auto button = std::static_pointer_cast<lume::Button>(registry.Create("Button"));
  if (button != nullptr) {
    button->SetLabel("Registered Button");
    button->SetOnClick([weak = std::weak_ptr<lume::Widget>(root)] {
      if (auto widget = weak.lock()) {
        widget->SetBackground(lume::Color::FromRgba8(22, 26, 36));
      }
    });
    root->AddChild(button);
  }

  lume::Application app(config);
  app.AddAnimation(title_fade);
  return app.Run(std::move(root));
}
