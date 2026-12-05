// Flexible empty space. Taitank expands it through flex-grow.
export module lume.widget.spacer;

import lume.widget;

export namespace lume {

class Spacer : public Widget {
 public:
  // Widget is fully constructed before this body runs.
  Spacer() {
    SetFlexGrow(1.0F);
  }
};

}  // namespace lume
