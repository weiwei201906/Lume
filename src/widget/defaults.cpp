module lume.widget.defaults;

import std;
import lume.widget;
import lume.widget.row;
import lume.widget.column;
import lume.widget.text;
import lume.widget.button;

namespace lume {

void RegisterDefaultWidgets() {
  auto& registry = WidgetRegistry::Instance();
  registry.Register("Widget", [] { return std::make_shared<Widget>(); });
  registry.Register("Row", [] { return std::make_shared<Row>(); });
  registry.Register("Column", [] { return std::make_shared<Column>(); });
  registry.Register("Text", [] { return std::make_shared<Text>("Text"); });
  registry.Register("Button", [] { return std::make_shared<Button>(); });
}

}  // namespace lume
