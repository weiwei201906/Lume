// Column flex container. Taitank performs the actual layout.
export module lume.widget.column;

import std;
import lume.layout;
import lume.widget;

export namespace lume {

class Column : public Widget {
 public:
  // Widget is fully constructed before this body runs; the flex direction is
  // the only style Column adds.
  Column() {
    SetFlexDirection(FlexDirection::kColumn);
  }

  // RTTI-free reconciliation identity for Column; see Widget::TypeId().
  [[nodiscard]] auto TypeId() const noexcept -> const void* override {
    return TypeTag<Column>();
  }

  [[nodiscard]] static auto Build(Widget::Options options = {}) -> std::shared_ptr<Column> {
    auto widget = std::make_shared<Column>();
    widget->Apply(options);
    for (const auto& child : options.children) {
      widget->AddChild(child);
    }
    return widget;
  }
};

}  // namespace lume
