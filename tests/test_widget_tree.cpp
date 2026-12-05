import std;
import lume;

auto main() -> int {
  auto first = std::make_shared<lume::Column>();
  auto second = std::make_shared<lume::Column>();
  auto child = std::make_shared<lume::Widget>();

  first->AddChild(child);
  second->AddChild(child);

  if (!first->Children().empty() || second->Children().size() != 1) {
    return 1;
  }
  if (child->Parent() != second) {
    return 1;
  }

  second->AddChild(child);
  if (second->Children().size() != 1) {
    return 1;
  }

  second->RemoveChild(child);
  if (!second->Children().empty() || child->Parent() != nullptr) {
    return 1;
  }

  std::println("test_widget_tree: ok");
  return 0;
}
