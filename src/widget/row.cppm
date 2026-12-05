// Row flex container. Taitank performs the actual layout.
export module lume.widget.row;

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
};

}  // namespace lume
