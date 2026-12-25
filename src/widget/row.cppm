// Row flex container. Taitank performs the actual layout.
export module lume.widget.row;

import std;
import lume.layout;
import lume.widget;

export namespace lume {

class Row : public Widget {
 public:
  // Widget is fully constructed before this body runs; the flex direction is
  // the only style Row adds.
  Row() {
    SetFlexDirection(FlexDirection::kRow);
  }

  // RTTI-free reconciliation identity for Row; see Widget::TypeId().
  [[nodiscard]] auto TypeId() const noexcept -> const void* override {
    return TypeTag<Row>();
  }

  [[nodiscard]] static auto Build(Widget::Options options = {}) -> std::shared_ptr<Row> {
    auto widget = std::make_shared<Row>();
    widget->Apply(options);
    for (const auto& child : options.children) {
      widget->AddChild(child);
    }
    return widget;
  }
};

}  // namespace lume
