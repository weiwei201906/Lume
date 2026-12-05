// Column flex container. Taitank performs the actual layout.
export module lume.widget.column;

import lume.layout;
import lume.widget;

export namespace lume {

class Column : public Widget {
 public:
  Column() {
    SetFlexDirection(FlexDirection::kColumn);
  }
};

}  // namespace lume
