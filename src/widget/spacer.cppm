// Flexible empty space. Taitank expands it through flex-grow.
export module lume.widget.spacer;

import lume.widget;

export namespace lume {

class Spacer : public Widget {
 public:
  Spacer() {
    SetFlexGrow(1.0F);
  }
};

}  // namespace lume
