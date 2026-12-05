// Lume calendar example: a widget subclass, Taitank flex grid, text
// measurement, a text field, buttons, pointer gestures, and window resize.
import std;
import lume;

namespace {

constexpr std::array<const char*, 12> kMonthNames = {
    "January", "February", "March",     "April",   "May",      "June",
    "July",    "August",   "September", "October", "November", "December",
};

class CalendarView : public lume::Widget {
 public:
  CalendarView() {
    SetBackground(lume::Color::FromRgba8(16, 18, 24));
    SetPadding(28.0F);
    SetAlignItems(lume::AlignItems::kStretch);
    SetJustifyContent(lume::JustifyContent::kStart);
    BuildHeader();
    BuildWeekdays();
    BuildGrid();
    BuildFooter();
    SetMonth(2026, 12);
  }

 private:
  void BuildHeader() {
    auto header = std::make_shared<lume::Row>();
    header->SetHeight(64.0F);
    header->SetAlignItems(lume::AlignItems::kCenter);

    previous_ = std::make_shared<lume::Button>("<");
    previous_->SetWidth(48.0F);
    previous_->SetOnClick([this] { ShiftMonth(-1); });
    header->AddChild(previous_);

    title_ = std::make_shared<lume::Text>("", 32.0F, lume::Color::FromRgba8(245, 247, 250));
    title_->SetFlexGrow(1.0F);
    title_->SetAlignSelf(lume::AlignItems::kCenter);
    title_->SetMargin(18.0F);
    header->AddChild(title_);

    next_ = std::make_shared<lume::Button>(">");
    next_->SetWidth(48.0F);
    next_->SetOnClick([this] { ShiftMonth(1); });
    header->AddChild(next_);
    AddChild(header);
  }

  void BuildWeekdays() {
    auto row = std::make_shared<lume::Row>();
    row->SetHeight(28.0F);
    row->SetAlignItems(lume::AlignItems::kCenter);
    for (const char* name : {"Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"}) {
      auto label = std::make_shared<lume::Text>(name, 13.0F, lume::Color::FromRgba8(120, 128, 142));
      label->SetFlexGrow(1.0F);
      label->SetFlexBasis(0.0F);
      label->SetAlignSelf(lume::AlignItems::kCenter);
      row->AddChild(label);
    }
    AddChild(row);
  }

  void BuildGrid() {
    auto grid = std::make_shared<lume::Column>();
    grid->SetFlexGrow(1.0F);
    grid->SetAlignItems(lume::AlignItems::kStretch);
    for (const int week : std::views::iota(0, 6)) {
      auto row = std::make_shared<lume::Row>();
      row->SetFlexGrow(1.0F);
      row->SetFlexBasis(0.0F);
      for (const int day : std::views::iota(0, 7)) {
        const auto index = (static_cast<std::size_t>(week) * 7U) + static_cast<std::size_t>(day);
        auto cell = std::make_shared<lume::Widget>();
        cell->SetFlexGrow(1.0F);
        cell->SetFlexBasis(0.0F);
        cell->SetMargin(3.0F);
        cell->SetPadding(6.0F);
        cell->SetAlignItems(lume::AlignItems::kCenter);
        cell->SetJustifyContent(lume::JustifyContent::kCenter);
        cell->SetBackground(lume::Color::FromRgba8(24, 27, 35));

        auto label = std::make_shared<lume::Text>("", 18.0F, lume::Color::FromRgba8(220, 225, 235));
        label->SetAlignSelf(lume::AlignItems::kCenter);
        cell->AddChild(label);
        cell->SetOnClick([this, index] { SelectCell(index); });

        cells_.at(index) = cell;
        labels_.at(index) = label;
        row->AddChild(cell);
      }
      grid->AddChild(row);
    }
    AddChild(grid);
  }

  void BuildFooter() {
    auto footer = std::make_shared<lume::Row>();
    footer->SetHeight(48.0F);
    footer->SetAlignItems(lume::AlignItems::kCenter);
    footer->SetMargin(6.0F);

    auto label =
        std::make_shared<lume::Text>("Jump to year", 15.0F, lume::Color::FromRgba8(150, 158, 172));
    label->SetMargin(8.0F);
    footer->AddChild(label);

    year_field_ = std::make_shared<lume::TextField>("2026", 15.0F);
    year_field_->SetWidth(110.0F);
    year_field_->SetOnSubmit([this](std::string_view text) {
      int value = 0;
      const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
      if (result.ec == std::errc{} && value >= 1970 && value <= 2200) {
        SetMonth(value, static_cast<unsigned>(month_));
      }
    });
    footer->AddChild(year_field_);

    auto go = std::make_shared<lume::Button>("Go");
    go->SetWidth(72.0F);
    go->SetOnClick([this] { SetMonth(target_year_, static_cast<unsigned>(month_)); });
    footer->AddChild(go);
    AddChild(footer);
  }

  void ShiftMonth(int delta) {
    int month = static_cast<int>(static_cast<unsigned>(month_)) + delta;
    int year = static_cast<int>(year_);
    if (month < 1) {
      month = 12;
      --year;
    } else if (month > 12) {
      month = 1;
      ++year;
    }
    SetMonth(year, static_cast<unsigned>(month));
  }

  void SelectCell(std::size_t index) {
    if (days_.at(index) == 0) {
      return;
    }
    selected_ = static_cast<int>(days_.at(index));
    UpdateCells();
  }

  void SetMonth(int year, unsigned month) {
    year_ = std::chrono::year{year};
    month_ = std::chrono::month{month};
    target_year_ = year;
    selected_ = 0;

    const auto first = std::chrono::year_month_day{year_ / month_ / std::chrono::day{1}};
    const int offset = static_cast<int>((std::chrono::weekday{first}.c_encoding() + 6) % 7);
    const auto last = std::chrono::year_month_day_last{year_ / month_ / std::chrono::last};
    const unsigned day_count = static_cast<unsigned>(last.day());

    for (const std::size_t index : std::views::iota(std::size_t{0}, days_.size())) {
      const auto day = static_cast<int>(index) - offset + 1;
      // NOLINTNEXTLINE(modernize-use-integer-sign-comparison)
      days_.at(index) = (day >= 1 && static_cast<unsigned>(day) <= day_count) ? day : 0;
    }

    title_->SetText(std::string(kMonthNames.at(static_cast<unsigned>(month_) - 1)) + " " +
                    std::to_string(static_cast<int>(year_)));
    year_field_->SetText(std::to_string(static_cast<int>(year_)));
    UpdateCells();
  }

  void UpdateCells() {
    const auto today = std::chrono::floor<std::chrono::days>(std::chrono::system_clock::now());
    const std::chrono::year_month_day today_date{today};

    for (const std::size_t index : std::views::iota(std::size_t{0}, days_.size())) {
      const int day = days_.at(index);
      if (day == 0) {
        labels_.at(index)->SetText("");
        cells_.at(index)->SetBackground(lume::Color::Transparent());
        continue;
      }

      labels_.at(index)->SetText(std::to_string(day));
      const int today_year = static_cast<int>(today_date.year());
      const int today_month = static_cast<int>(static_cast<unsigned>(today_date.month()));
      const int today_day = static_cast<int>(static_cast<unsigned>(today_date.day()));
      const bool is_today =
          today_year == static_cast<int>(year_) &&
          today_month == static_cast<int>(static_cast<unsigned>(month_)) &&  // NOLINT
          today_day == day;
      const bool is_selected = selected_ == day;
      if (is_selected) {
        cells_.at(index)->SetBackground(lume::Color::FromRgba8(58, 94, 160));
      } else if (is_today) {
        cells_.at(index)->SetBackground(lume::Color::FromRgba8(38, 52, 74));
      } else {
        cells_.at(index)->SetBackground(lume::Color::FromRgba8(24, 27, 35));
      }
      labels_.at(index)->SetColor(is_selected ? lume::Color::FromRgba8(255, 255, 255)
                                              : lume::Color::FromRgba8(220, 225, 235));
    }
  }

  std::shared_ptr<lume::Button> previous_;
  std::shared_ptr<lume::Button> next_;
  std::shared_ptr<lume::Text> title_;
  std::shared_ptr<lume::TextField> year_field_;
  std::array<std::shared_ptr<lume::Widget>, 42> cells_{};
  std::array<std::shared_ptr<lume::Text>, 42> labels_{};
  std::array<int, 42> days_{};
  std::chrono::year year_{2026};
  std::chrono::month month_{12};
  int selected_ = 0;
  int target_year_ = 2026;
};

}  // namespace

auto main(int argc, char** argv) -> int {
  auto config = lume::CreateConfig(&argc, &argv);
  if (config == nullptr) {
    return 1;
  }
  config->window_title = "Lume Calendar";
  config->window_width = 1100;
  config->window_height = 760;

  lume::RegisterDefaultWidgets();
  auto calendar = std::make_shared<CalendarView>();
  lume::Application app(config);
  return app.Run(std::move(calendar));
}
