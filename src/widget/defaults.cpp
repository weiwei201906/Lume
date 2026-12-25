module lume.widget.defaults;

import std;
import lume.widget;
import lume.widget.row;
import lume.widget.column;
import lume.widget.text;
import lume.widget.button;
import lume.widget.text_field;
import lume.widget.spacer;
import lume.widget.scroll_view;

namespace lume {

void RegisterDefaultWidgets() {
  auto& registry = WidgetRegistry::Instance();
  registry.RegisterIfAbsent("Widget", [] { return std::make_shared<Widget>(); });
  registry.RegisterIfAbsent("Row", [] { return std::make_shared<Row>(); });
  registry.RegisterIfAbsent("Column", [] { return std::make_shared<Column>(); });
  registry.RegisterIfAbsent("Text", [] { return std::make_shared<Text>("Text"); });
  registry.RegisterIfAbsent("Button", [] { return std::make_shared<Button>(); });
  registry.RegisterIfAbsent("TextField", [] { return std::make_shared<TextField>(); });
  registry.RegisterIfAbsent("Spacer", [] { return std::make_shared<Spacer>(); });
  registry.RegisterIfAbsent("ScrollView", [] { return std::make_shared<ScrollView>(); });
}

}  // namespace lume
