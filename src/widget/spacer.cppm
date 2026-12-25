// Flexible empty space. Taitank expands it through flex-grow.
export module lume.widget.spacer;

import std;
import lume.widget;

export namespace lume {

class Spacer : public Widget {
 public:
  // Widget is fully constructed before this body runs.
  Spacer() {
    SetFlexGrow(1.0F);
  }

  // RTTI-free reconciliation identity for Spacer; see Widget::TypeId().
  [[nodiscard]] auto TypeId() const noexcept -> const void* override {
    return TypeTag<Spacer>();
  }

  [[nodiscard]] static auto Build(Widget::Options options = {}) -> std::shared_ptr<Spacer> {
    auto widget = std::make_shared<Spacer>();
    widget->Apply(options);
    for (const auto& child : options.children) {
      widget->AddChild(child);
    }
    return widget;
  }
};

}  // namespace lume
