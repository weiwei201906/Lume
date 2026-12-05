// Column flex container. Taitank performs the actual layout.
export module lume.widget.column;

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
};

}  // namespace lume
