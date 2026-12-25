// Default widget set. Kept separate from the base so lume.widget does not
// depend on its concrete subclasses.
export module lume.widget.defaults;

export import lume.widget;
export import lume.widget.row;
export import lume.widget.column;
export import lume.widget.text;
export import lume.widget.button;
export import lume.widget.text_field;
export import lume.widget.spacer;
export import lume.widget.scroll_view;

export namespace lume {

void RegisterDefaultWidgets();

}  // namespace lume
