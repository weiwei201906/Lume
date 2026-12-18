#include "test_support.h"

import std;
import lume;

namespace {

struct Counters {
  int init = 0;
  int build = 0;
  int dispose = 0;
};

Counters* g_counters = nullptr;

class Counter;

class CounterState : public lume::State<Counter> {
 public:
  void Increment(int delta) {
    value += delta;
    SetState();
  }

  void SetValue(int next) {
    value = next;
    SetState();
  }

  int value = 0;

 protected:
  void InitState() override {
    ++g_counters->init;
  }

  auto Build() -> std::shared_ptr<lume::Widget> override {
    ++g_counters->build;
    return lume::Text::Build(lume::Widget::Options().WithText(std::to_string(value)));
  }

  void Dispose() override {
    ++g_counters->dispose;
  }
};

class Counter : public lume::StatefulWidget {
 public:
  void Increment(int delta = 1) {
    if (auto* state = dynamic_cast<CounterState*>(StateObject()); state != nullptr) {
      state->Increment(delta);
    }
  }

  void SetValue(int value) {
    if (auto* state = dynamic_cast<CounterState*>(StateObject()); state != nullptr) {
      state->SetValue(value);
    }
  }

  auto Value() -> int {
    if (auto* state = dynamic_cast<CounterState*>(StateObject()); state != nullptr) {
      return state->value;
    }
    return -1;
  }

 private:
  auto CreateState() -> std::unique_ptr<lume::StateBase> override {
    return std::make_unique<CounterState>();
  }
};

class SelfReturningState : public lume::State<Counter> {
 protected:
  auto Build() -> std::shared_ptr<lume::Widget> override {
    return Widget().shared_from_this();
  }
};

class SelfReturningCounter : public lume::StatefulWidget {
 private:
  auto CreateState() -> std::unique_ptr<lume::StateBase> override {
    return std::make_unique<SelfReturningState>();
  }
};

class DeferredState : public lume::State<Counter> {
 protected:
  void InitState() override {
    ++g_counters->init;
  }

  auto Build() -> std::shared_ptr<lume::Widget> override {
    ++g_counters->build;
    if (!requested_) {
      requested_ = true;
      SetState();
    }
    return lume::Text::Build(lume::Widget::Options().WithText("deferred"));
  }

  void Dispose() override {
    ++g_counters->dispose;
  }

 private:
  bool requested_ = false;
};

class DeferredCounter : public lume::StatefulWidget {
 private:
  auto CreateState() -> std::unique_ptr<lume::StateBase> override {
    return std::make_unique<DeferredState>();
  }
};

LUME_TEST(mount_builds_once_and_unmount_disposes) {
  Counters counters;
  g_counters = &counters;
  auto tree = lume::WidgetTree();
  auto root = std::make_shared<Counter>();

  LUME_CHECK(root->BuiltChild() == nullptr);
  tree.Mount(root);
  LUME_CHECK_EQ(counters.init, 1);
  LUME_CHECK_EQ(counters.build, 1);
  LUME_CHECK(root->BuiltChild() != nullptr);
  LUME_CHECK_EQ(tree.Build(), std::size_t{0});
  LUME_CHECK_EQ(counters.build, 1);

  tree.Unmount();
  LUME_CHECK_EQ(counters.dispose, 1);
  LUME_CHECK(root->BuiltChild() == nullptr);

  // Reattaching creates a fresh State, as documented for this thin layer.
  tree.Mount(root);
  LUME_CHECK_EQ(counters.init, 2);
  LUME_CHECK_EQ(counters.build, 2);
  LUME_CHECK_EQ(root->Value(), 0);
  tree.Unmount();
  LUME_CHECK_EQ(counters.dispose, 2);
  g_counters = nullptr;
}

LUME_TEST(set_state_coalesces_and_rebuilds) {
  Counters counters;
  g_counters = &counters;
  auto tree = lume::WidgetTree();
  auto root = std::make_shared<Counter>();
  tree.Mount(root);
  const auto first_child = root->BuiltChild();
  LUME_CHECK(first_child != nullptr);

  root->Increment(1);
  root->Increment(2);
  root->Increment(3);
  LUME_CHECK_EQ(tree.PendingBuilds(), std::size_t{1});
  LUME_CHECK_EQ(tree.Build(), std::size_t{1});
  LUME_CHECK_EQ(counters.build, 2);
  LUME_CHECK_EQ(root->Value(), 6);
  LUME_CHECK(root->BuiltChild() != first_child);
  LUME_CHECK_EQ(tree.PendingBuilds(), std::size_t{0});
  auto text = std::dynamic_pointer_cast<lume::Text>(root->BuiltChild());
  LUME_CHECK(text != nullptr);
  if (text != nullptr) {
    LUME_CHECK_EQ(text->Value(), std::string{"6"});
  }
  tree.Unmount();
  g_counters = nullptr;
}

LUME_TEST(set_state_before_mount_and_after_unmount_is_ignored) {
  Counters counters;
  g_counters = &counters;
  auto tree = lume::WidgetTree();
  auto root = std::make_shared<Counter>();
  root->Increment(5);  // no State yet
  LUME_CHECK_EQ(root->Value(), -1);

  tree.Mount(root);
  LUME_CHECK_EQ(root->Value(), 0);
  tree.Unmount();
  root->Increment(5);  // no State now
  LUME_CHECK_EQ(root->Value(), -1);
  LUME_CHECK_EQ(counters.init, 1);
  LUME_CHECK_EQ(counters.dispose, 1);
  g_counters = nullptr;
}

LUME_TEST(set_state_during_build_is_deferred) {
  Counters counters;
  g_counters = &counters;
  auto tree = lume::WidgetTree();
  auto root = std::make_shared<DeferredCounter>();
  tree.Mount(root);
  LUME_CHECK_EQ(counters.build, 1);
  LUME_CHECK_EQ(tree.PendingBuilds(), std::size_t{1});

  LUME_CHECK_EQ(tree.Build(), std::size_t{1});
  LUME_CHECK_EQ(counters.build, 2);
  LUME_CHECK_EQ(tree.PendingBuilds(), std::size_t{0});
  tree.Unmount();
  g_counters = nullptr;
}

LUME_TEST(build_marks_paint_dirty_and_forces_a_frame) {
  Counters counters;
  g_counters = &counters;
  auto tree = lume::WidgetTree();
  auto root = std::make_shared<Counter>();
  tree.Mount(root);

  lume::FrameGovernor governor;
  const auto before = lume::GlobalSceneGeneration().Value();
  governor.RecordPainted(before);
  LUME_CHECK(tree.Build() == 0);
  LUME_CHECK(!governor.ShouldPaint(lume::GlobalSceneGeneration().Value(), false, 0));

  root->Increment(1);
  const auto after_set_state = lume::GlobalSceneGeneration().Value();
  LUME_CHECK(after_set_state > before);
  LUME_CHECK(tree.Build() == 1);
  LUME_CHECK(governor.ShouldPaint(lume::GlobalSceneGeneration().Value(), false, 0));
  tree.Unmount();
  g_counters = nullptr;
}

LUME_TEST(invalid_build_outputs_are_rejected) {
  auto tree = lume::WidgetTree();
  auto root = std::make_shared<SelfReturningCounter>();
  tree.Mount(root);
  LUME_CHECK(root->BuiltChild() == nullptr);
  LUME_CHECK_EQ(tree.Build(), std::size_t{0});
  LUME_CHECK(root->BuiltChild() == nullptr);
  tree.Unmount();
}

LUME_TEST(parent_retains_cached_child_state) {
  Counters counters;
  g_counters = &counters;

  class Panel;

  class PanelState : public lume::State<Panel> {
   public:
    void Rebuild() {
      SetState();
    }

    std::shared_ptr<Counter> BuildChild() {
      return child_;
    }

   protected:
    auto Build() -> std::shared_ptr<lume::Widget> override {
      if (child_ == nullptr) {
        child_ = std::make_shared<Counter>();
      }
      return child_;
    }

   private:
    std::shared_ptr<Counter> child_;
  };

  class Panel : public lume::StatefulWidget {
   public:
    void Rebuild() {
      if (auto* state = dynamic_cast<PanelState*>(StateObject()); state != nullptr) {
        state->Rebuild();
      }
    }

    auto Child() -> std::shared_ptr<Counter> {
      if (auto* state = dynamic_cast<PanelState*>(StateObject()); state != nullptr) {
        return state->BuildChild();
      }
      return nullptr;
    }

   private:
    auto CreateState() -> std::unique_ptr<lume::StateBase> override {
      return std::make_unique<PanelState>();
    }
  };

  auto tree = lume::WidgetTree();
  auto root = std::make_shared<Panel>();
  tree.Mount(root);
  const auto child = root->Child();
  LUME_CHECK(child != nullptr);
  LUME_CHECK_EQ(counters.init, 1);
  const int builds_before = counters.build;
  root->Rebuild();
  LUME_CHECK_EQ(tree.Build(), std::size_t{1});
  LUME_CHECK_EQ(counters.init, 1);
  LUME_CHECK_EQ(counters.build, builds_before);
  LUME_CHECK(root->Child() == child);
  tree.Unmount();
  g_counters = nullptr;
}

}  // namespace

auto main() -> int {
  return lume::test::RunAll();
}
