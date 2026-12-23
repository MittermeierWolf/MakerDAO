// Hermetic plot table/state and VM plot routine tests (no install required).

#include <array>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "dao/content/ncs.hpp"
#include "dao/content/plot_table.hpp"
#include "dao/content/script_vm.hpp"

namespace {

using Bytes = std::vector<std::byte>;
using dao::content::GameState;
using dao::content::Machine;
using dao::content::PlotDefinition;
using dao::content::PlotFlagDefinition;
using dao::content::PlotState;
using dao::content::PlotTable;
using dao::content::ValueKind;

#define CHECK(condition)                                                                        \
  do {                                                                                          \
    if (!(condition)) {                                                                         \
      throw std::runtime_error(std::string(__FILE__) + ":" + std::to_string(__LINE__) +         \
                               ": check failed: " #condition);                                   \
    }                                                                                           \
  } while (false)

Bytes from_hex(std::string_view text) {
  auto digit = [](char c) -> int {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    throw std::runtime_error("bad hex");
  };
  Bytes bytes;
  for (std::size_t i = 0; i + 1 < text.size(); i += 2) {
    bytes.push_back(static_cast<std::byte>((digit(text[i]) << 4) | digit(text[i + 1])));
  }
  return bytes;
}

std::shared_ptr<const PlotTable> make_table() {
  auto table = std::make_shared<PlotTable>();
  PlotDefinition plot;
  plot.guid = "TESTGUID0001";
  plot.resref = "test_plot";
  plot.name_strref = 4242;
  plot.priority = 1;
  plot.entry_type = 9;
  PlotFlagDefinition first;
  first.flag_id = 0;
  first.name = "FIRST_FLAG";
  first.reward_id = 17;
  PlotFlagDefinition high;
  high.flag_id = 129;
  high.name = "HIGH_FLAG";
  plot.flags = {first, high};
  table->entries["testguid0001"] = plot;
  table->by_resref["test_plot"] = "testguid0001";
  table->parsed_resources = 1;
  return table;
}

// GetPartyPlotFlag(object 0, "TESTGUID0001", 0)
constexpr std::string_view kGetPlotFlag =
    "4e43532056312e3042000000300403000000000405000c544553544755494430303031040600000000"
    "05000294032000";

// SetPartyPlotFlag(object 0, "TESTGUID0001", 0, 1)
constexpr std::string_view kSetPlotFlag =
    "4e43532056312e3042000000360403000000010403000000000405000c544553544755494430303031"
    "04060000000005000295042000";

// GetPlotResRef("TESTGUID0001")
constexpr std::string_view kPlotResRef =
    "4e43532056312e3042000000240405000c544553544755494430303031050002e6012000";

// GetPlotEntryName("TESTGUID0001")
constexpr std::string_view kPlotEntryName =
    "4e43532056312e3042000000240405000c54455354475549443030303105000299012000";

// GetPlotFlagName("TESTGUID0001", 0)
constexpr std::string_view kPlotFlagName =
    "4e43532056312e30420000002a0403000000000405000c544553544755494430303031050002e70220"
    "00";

// GetPlotRewardId("TESTGUID0001", 0)
constexpr std::string_view kPlotRewardId =
    "4e43532056312e30420000002a0403000000000405000c544553544755494430303031050000b50220"
    "00";

// GetPlotGUID("test_plot")
constexpr std::string_view kPlotGuid =
    "4e43532056312e30420000002104050009746573745f706c6f7405000355012000";

std::int64_t run_int(std::string_view hex, GameState state) {
  const Bytes bytes = from_hex(hex);
  const auto script = dao::content::read_ncs_bytes(bytes, "plot.ncs");
  Machine machine(script, {});
  machine.set_state(std::move(state));
  const auto result = machine.run(bytes);
  CHECK(result.halted == "retn");
  const auto top = machine.top();
  CHECK(top.kind == ValueKind::integer);
  return top.integer;
}

std::string run_text(std::string_view hex, GameState state) {
  const Bytes bytes = from_hex(hex);
  const auto script = dao::content::read_ncs_bytes(bytes, "plot.ncs");
  Machine machine(script, {});
  machine.set_state(std::move(state));
  const auto result = machine.run(bytes);
  CHECK(result.halted == "retn");
  const auto top = machine.top();
  CHECK(top.kind == ValueKind::text);
  return top.text;
}

void test_plot_state_words_and_declarations() {
  auto state = std::make_shared<PlotState>(make_table());
  CHECK(!state->get_flag("testguid0001", 0));
  CHECK(state->set_flag("testguid0001", 0, true));
  CHECK(state->get_flag("TESTGUID0001", 0));
  CHECK(state->words["testguid0001"] == (std::array<std::uint32_t, 4>{1, 0, 0, 0}));
  CHECK(!state->set_flag("testguid0001", 5, true));
  CHECK(!state->set_flag("missing", 0, true));

  CHECK(!state->get_flag("testguid0001", 129));
  CHECK(!state->set_flag("testguid0001", 129, true));
  state->set_computed("TESTGUID0001", 129, true);
  CHECK(state->get_flag("testguid0001", 129));
  CHECK(state->words["testguid0001"] == (std::array<std::uint32_t, 4>{1, 0, 0, 0}));
}

void test_vm_party_plot_flag_routines() {
  GameState game;
  game.plots = std::make_shared<PlotState>(make_table());
  CHECK(run_int(kGetPlotFlag, game) == 0);
  const Bytes set_bytes = from_hex(kSetPlotFlag);
  const auto set_script = dao::content::read_ncs_bytes(set_bytes, "set_plot.ncs");
  Machine set_machine(set_script, {});
  set_machine.set_state(game);
  const auto set_result = set_machine.run(set_bytes);
  CHECK(set_result.halted == "retn");
  CHECK(set_machine.stack_depth() == 0);  // declared void
  CHECK(game.plot_flag("TESTGUID0001", 0));
  CHECK(run_int(kGetPlotFlag, game) == 1);
}

void test_vm_plot_metadata() {
  GameState game;
  game.plots = std::make_shared<PlotState>(make_table());
  CHECK(run_int(kPlotEntryName, game) == 4242);
  CHECK(run_text(kPlotResRef, game) == "test_plot");
  CHECK(run_text(kPlotGuid, game) == "TESTGUID0001");
  CHECK(run_text(kPlotFlagName, game) == "FIRST_FLAG");
  CHECK(run_int(kPlotRewardId, game) == 17);
}

}  // namespace

int main() {
  try {
    test_plot_state_words_and_declarations();
    test_vm_party_plot_flag_routines();
    test_vm_plot_metadata();
  } catch (const std::exception& error) {
    std::cerr << "plot_table tests failed: " << error.what() << '\n';
    return 1;
  }
  std::cout << "plot_table tests passed\n";
  return 0;
}
