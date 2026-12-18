#include "test_support.h"

import std;
import lume;

namespace {

LUME_TEST(invalid_config_is_rejected_before_window_creation) {
  lume::Config invalid;
  invalid.window_width = 0;
  auto config = std::make_shared<const lume::Config>(invalid);
  lume::Application app(config);
  auto root = std::make_shared<lume::Widget>();
  LUME_CHECK_EQ(app.Run(root), 1);
}

LUME_TEST(null_root_is_rejected) {
  auto config = std::make_shared<const lume::Config>();
  lume::Application app(config);
  LUME_CHECK_EQ(app.Run(nullptr), 1);
}

LUME_TEST(valid_config_passes_validation) {
  lume::Config config;
  LUME_CHECK(lume::ValidateConfig(config));
  config.window_width = 0;
  LUME_CHECK(!lume::ValidateConfig(config));
}

}  // namespace

auto main() -> int {
  return lume::test::RunAll();
}
