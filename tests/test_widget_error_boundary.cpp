// Widget build error boundary (#76, D-02).
//
// A duplicate/misspelled sibling key throws out of BuildableWidget::BuildNow.
// Debug builds keep that throw so developers see the mistake immediately;
// release builds catch it at the WidgetTree boundary, latch the diagnostic,
// stop the pass, and let Application paint an error bar and exit nonzero.
// The tests branch on WidgetTree::BuildErrorsPropagate() so one binary covers
// the semantics of its own profile.
#include "test_support.h"

import std;
import lume;

namespace {

using Options = lume::Widget::Options;

// Stateless parent driven by a builder. Every Rebuild() produces a fresh
// subtree, so builds can be made valid or duplicate-keyed on demand.
class Panel : public lume::StatelessWidget {
 public:
  explicit Panel(std::function<std::shared_ptr<lume::Widget>()> builder_fn)
      : builder_(std::move(builder_fn)) {}

  void Rebuild() {
    MarkNeedsBuild();
  }

  [[nodiscard]] auto TypeId() const noexcept -> const void* override {
    return TypeTag<Panel>();
  }

 protected:
  auto Build() -> std::shared_ptr<lume::Widget> override {
    return builder_();
  }

 private:
  std::function<std::shared_ptr<lume::Widget>()> builder_;
};

// Builds a Column of keyed leaves. Repeating a key makes AddChild throw
// std::invalid_argument while the new shell is being built.
auto KeyedColumn(const std::vector<int>& keys) -> std::shared_ptr<lume::Widget> {
  std::vector<std::shared_ptr<lume::Widget>> children;
  children.reserve(keys.size());
  for (const int key : keys) {
    children.push_back(Options()
                           .WithKey(static_cast<std::int64_t>(key))
                           .WithWidth(20.0F)
                           .WithHeight(10.0F)
                           .Build());
  }
  return lume::Column::Build(
      Options().WithWidth(100.0F).WithHeight(100.0F).WithChildren(std::move(children)));
}

LUME_TEST(build_error_latches_in_release_and_rethrows_in_debug) {
  auto tree = lume::WidgetTree();
  std::vector<int> keys = {1};
  auto panel = std::make_shared<Panel>([&keys] { return KeyedColumn(keys); });
  tree.Mount(panel);
  auto column = lume::test::Cast<lume::Column>(panel->BuiltChild());
  LUME_CHECK(column != nullptr);
  if (column == nullptr) {
    return;
  }
  LUME_CHECK(!tree.BuildFailed());
  LUME_CHECK_EQ(tree.BuildErrors(), std::size_t{0});
  LUME_CHECK(tree.BuildError().empty());

  // A duplicate key triggers the fail-closed build boundary.
  keys = {1, 1};
  panel->Rebuild();
  bool threw = false;
  bool diagnostic = false;
  try {
    (void)tree.Build();
  } catch (const std::invalid_argument& error) {
    threw = true;
    diagnostic = std::string_view{error.what()}.contains("Duplicate key");
  }
  LUME_CHECK_EQ(threw, lume::WidgetTree::BuildErrorsPropagate());
  if (threw) {
    LUME_CHECK(diagnostic);
    // Debug keeps the old contract: the throw propagates, nothing is latched.
    LUME_CHECK(!tree.BuildFailed());
    LUME_CHECK_EQ(tree.BuildErrors(), std::size_t{0});
  } else {
    // Release: the diagnostic is latched, the process is not terminated, the
    // tree is untouched, and the failed widget stays queued for a retry.
    LUME_CHECK(tree.BuildFailed());
    LUME_CHECK_EQ(tree.BuildErrors(), std::size_t{1});
    LUME_CHECK(tree.BuildError().contains("Duplicate key"));
  }
  LUME_CHECK_EQ(column->Children().size(), std::size_t{1});
  LUME_CHECK_EQ(tree.PendingBuilds(), std::size_t{1});

  // A second failed pass increments the count and keeps the first diagnostic.
  panel->Rebuild();
  bool threw_again = false;
  try {
    (void)tree.Build();
  } catch (const std::invalid_argument&) {
    threw_again = true;
  }
  LUME_CHECK_EQ(threw_again, lume::WidgetTree::BuildErrorsPropagate());
  if (lume::WidgetTree::BuildErrorsPropagate()) {
    LUME_CHECK_EQ(tree.BuildErrors(), std::size_t{0});
  } else {
    LUME_CHECK_EQ(tree.BuildErrors(), std::size_t{2});
    LUME_CHECK(tree.BuildError().contains("Duplicate key"));
    LUME_CHECK_EQ(tree.PendingBuilds(), std::size_t{1});
  }

  // Fixing the list lets the queued build complete. Release clears the latch
  // while keeping BuildErrors() cumulative for the tree.
  keys = {1, 2};
  LUME_CHECK_EQ(tree.Build(), std::size_t{1});
  LUME_CHECK(!tree.BuildFailed());
  LUME_CHECK(tree.BuildError().empty());
  LUME_CHECK_EQ(tree.BuildErrors(),
                lume::WidgetTree::BuildErrorsPropagate() ? std::size_t{0} : std::size_t{2});
  LUME_CHECK_EQ(column->Children().size(), std::size_t{2});
  tree.Unmount();
  // Unmount clears the latch for the next run as well.
  LUME_CHECK(!tree.BuildFailed());
}

LUME_TEST(mount_time_build_error_is_contained_in_release) {
  auto tree = lume::WidgetTree();
  std::vector<int> keys = {3, 3};
  auto panel = std::make_shared<Panel>([&keys] { return KeyedColumn(keys); });
  bool threw = false;
  bool diagnostic = false;
  try {
    tree.Mount(panel);
  } catch (const std::invalid_argument& error) {
    threw = true;
    diagnostic = std::string_view{error.what()}.contains("Duplicate key");
  }
  LUME_CHECK_EQ(threw, lume::WidgetTree::BuildErrorsPropagate());
  if (threw) {
    LUME_CHECK(diagnostic);
    LUME_CHECK(!tree.BuildFailed());
    LUME_CHECK_EQ(tree.BuildErrors(), std::size_t{0});
  } else {
    // Release: Mount catches the mount-time build failure instead of letting
    // it escape and terminate; the root stays mounted and its build retries.
    LUME_CHECK(tree.BuildFailed());
    LUME_CHECK_EQ(tree.BuildErrors(), std::size_t{1});
    LUME_CHECK(tree.BuildError().contains("Duplicate key"));
  }
  LUME_CHECK(tree.IsMounted());
  LUME_CHECK(panel->BuiltChild() == nullptr);
  LUME_CHECK_EQ(tree.PendingBuilds(), std::size_t{1});

  keys = {3};
  LUME_CHECK_EQ(tree.Build(), std::size_t{1});
  LUME_CHECK(!tree.BuildFailed());
  auto column = lume::test::Cast<lume::Column>(panel->BuiltChild());
  LUME_CHECK(column != nullptr);
  if (column != nullptr) {
    LUME_CHECK_EQ(column->Children().size(), std::size_t{1});
  }
  tree.Unmount();
}

LUME_TEST(error_bar_paints_the_latched_diagnostic) {
  auto tree = lume::WidgetTree();
  auto frame = std::make_shared<lume::Frame>();
  frame->viewport = {320.0F, 200.0F};

  // No error: the error bar is a no-op and records no commands.
  frame->BeginPass(lume::Frame::kCommandBudgetDefault);
  {
    lume::PaintContext context(*frame);
    tree.PaintErrorBar(context, 320.0F, 200.0F);
  }
  LUME_CHECK(frame->commands.empty());

  if (lume::WidgetTree::BuildErrorsPropagate()) {
    // Debug: a build error propagates instead of latching, so there is no
    // error state for Application to paint.
    LUME_CHECK(!tree.BuildFailed());
    return;
  }

  std::vector<int> keys = {5, 5};
  auto panel = std::make_shared<Panel>([&keys] { return KeyedColumn(keys); });
  tree.Mount(panel);
  LUME_CHECK(tree.BuildFailed());
  frame->BeginPass(lume::Frame::kCommandBudgetDefault);
  {
    lume::PaintContext context(*frame);
    tree.PaintErrorBar(context, 320.0F, 200.0F);
  }
  // One full-width strip at the bottom followed by the diagnostic text.
  LUME_CHECK_EQ(frame->commands.size(), std::size_t{2});
  if (frame->commands.size() == 2) {
    LUME_CHECK(frame->commands[0].type == lume::RenderCommandType::kRect);
    LUME_CHECK(frame->commands[1].type == lume::RenderCommandType::kText);
    LUME_CHECK_EQ(frame->commands[0].rect.left, 0.0F);
    LUME_CHECK_EQ(frame->commands[0].rect.top, 152.0F);
    LUME_CHECK_EQ(frame->commands[0].rect.right, 320.0F);
    LUME_CHECK_EQ(frame->commands[0].rect.bottom, 200.0F);
    const std::string_view text = frame->commands[1].text;
    LUME_CHECK(text.contains("Widget build error:"));
    LUME_CHECK(text.contains("Duplicate key"));
  }

  // Without a diagnostic, or with an empty viewport, the bar paints nothing.
  tree.Unmount();
  LUME_CHECK(!tree.BuildFailed());
  frame->BeginPass(lume::Frame::kCommandBudgetDefault);
  {
    lume::PaintContext context(*frame);
    tree.PaintErrorBar(context, 320.0F, 200.0F);
  }
  LUME_CHECK(frame->commands.empty());
}

}  // namespace

auto main() -> int {
  return lume::test::RunAll();
}
