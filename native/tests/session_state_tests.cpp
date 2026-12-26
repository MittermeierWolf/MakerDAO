#include <filesystem>
#include <map>
#include <memory>
#include <string>

#include "dao/content/plot_table.hpp"
#include "viewer/area_events.hpp"
#include "viewer/session_state.hpp"
#include "test_support.hpp"

using dao::content::PlotState;
using dao::content::PlotTable;
using dao::content::VariableValue;
using dao::viewer::read_session_state;
using dao::viewer::write_session_state;

namespace {

void test_save_load_skips_area_load_events() {
  using dao::viewer::should_run_area_load_events;
  CHECK(should_run_area_load_events(false, false, true));
  CHECK(!should_run_area_load_events(true, false, true));
  CHECK(!should_run_area_load_events(false, true, true));
  CHECK(!should_run_area_load_events(false, false, false));
}

void test_session_state_round_trip() {
  const auto path = std::filesystem::path("session_state_test.dat");
  std::filesystem::remove(path);
  auto table = std::make_shared<PlotTable>();
  PlotState plots(table);
  plots.words["d5301cc1dcc14d9d9e555ad56c05c7a3"] = {8192, 0, 0, 0};
  plots.words["0123456789abcdef0123456789abcdef"] = {1, 2, 3, 4};
  plots.words["empty0000000000000000000000000000"] = {0, 0, 0, 0};
  std::map<std::string, VariableValue> locals;
  locals["CUTSCENE_SET_PLOT"] = VariableValue::from_text("");
  locals["PROBE"] = VariableValue::from_text("hello");
  locals["COUNT"] = VariableValue::from_int(-7);

  CHECK(write_session_state(path, plots, locals));
  const auto loaded = read_session_state(path);
  CHECK(loaded.found);
  CHECK(loaded.plot_words.size() == 2);
  CHECK(loaded.plot_words.at("d5301cc1dcc14d9d9e555ad56c05c7a3") ==
        (std::array<std::uint32_t, 4>{8192, 0, 0, 0}));
  CHECK(loaded.plot_words.at("0123456789abcdef0123456789abcdef") ==
        (std::array<std::uint32_t, 4>{1, 2, 3, 4}));
  CHECK(loaded.module_variables.size() == 3);
  CHECK(loaded.module_variables.at("CUTSCENE_SET_PLOT").is_text);
  CHECK(loaded.module_variables.at("CUTSCENE_SET_PLOT").text.empty());
  CHECK(loaded.module_variables.at("PROBE").is_text);
  CHECK(loaded.module_variables.at("PROBE").text == "hello");
  CHECK(!loaded.module_variables.at("COUNT").is_text);
  CHECK(loaded.module_variables.at("COUNT").integer == -7);

  std::filesystem::remove(path);
  const auto missing = read_session_state(path);
  CHECK(!missing.found);
  CHECK(missing.plot_words.empty());
}

}  // namespace

int main() {
  return dao::test::run("session_state", [] {
    test_save_load_skips_area_load_events();
    test_session_state_round_trip();
  });
}
