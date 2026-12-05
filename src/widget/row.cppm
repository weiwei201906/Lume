// Row flex container. Taitank performs the actual layout.
export module lume.widget.row;

import lume.layout;
import lume.widget;

export namespace lume {

class Row : public Widget {
 public:
  Row() {
    SetFlexDirection(FlexDirection::kRow);
  }
};

}  // namespace lume
