// Run one placed trigger's script the way the game would: join the ARE row to its
// .utt template, take the trigger's local variables, and execute the compiled script
// with the VM. This is the runtime-side answer to "what does walking here do?".

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "dao/content/ncs.hpp"
#include "dao/content/plot_table.hpp"
#include "dao/content/resource_manager.hpp"
#include "dao/content/script_vm.hpp"
#include "dao/world/area_objects.hpp"
#include "dao/world/trigger_state.hpp"

namespace {

[[nodiscard]] std::string quote(const std::string& text) {
  std::string quoted = "\"";
  for (const char character : text) {
    if (character == '"' || character == '\\') {
      quoted.push_back('\\');
    }
    quoted.push_back(character);
  }
  quoted.push_back('"');
  return quoted;
}

[[nodiscard]] std::string render(const dao::content::Value& value) {
  switch (value.kind) {
    case dao::content::ValueKind::integer:
      return std::to_string(value.integer);
    case dao::content::ValueKind::floating: {
      std::ostringstream text;
      text << value.floating;
      return text.str();
    }
    case dao::content::ValueKind::text:
      return quote(value.text);
    case dao::content::ValueKind::object:
      return quote(value.object.tag);
    case dao::content::ValueKind::event:
      return quote(value.event.kind);
  }
  return "?";
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 4) {
    std::cerr << "usage: dao-trigger-run <root> <area> <trigger-tag> "
                 "[--event-type N] [--hero TAG] [--module NAME]\n";
    return 2;
  }
  try {
    const std::filesystem::path root = argv[1];
    const std::string area = argv[2];
    const std::string trigger_tag = argv[3];
    std::int32_t event_type = 8;  // EVENT_TYPE_ENTER, from script.ldf
    dao::content::GameState state;
    state.module = area;
    std::string plot_guid;
    std::int32_t plot_flag = -1;

    for (int index = 4; index < argc; ++index) {
      const std::string option = argv[index];
      auto next = [&argc, &argv, &index]() -> std::string {
        if (index + 1 >= argc) {
          throw std::runtime_error("missing value for " + std::string(argv[index]));
        }
        return argv[++index];
      };
      if (option == "--event-type") {
        event_type = static_cast<std::int32_t>(std::stol(next()));
      } else if (option == "--hero") {
        state.hero_tag = next();
      } else if (option == "--module") {
        state.module = next();
      } else if (option == "--plot") {
        plot_guid = next();
        plot_flag = std::stoi(next());
      } else {
        throw std::runtime_error("unknown option " + option);
      }
    }

    dao::content::ResourceManager manager(root);
    if (!plot_guid.empty()) {
      auto plots = std::make_shared<dao::content::PlotTable>(
          dao::content::PlotTable::load(manager));
      state.plots = std::make_shared<dao::content::PlotState>(plots);
      state.plots->set_flag(plot_guid, plot_flag, true);
    }
    const auto resolution = manager.resolve(area + ".are");
    if (resolution.missing() || !resolution.winner.has_value()) {
      std::cerr << "error: area " << area << " not found\n";
      return 1;
    }
    const auto container = root / resolution.winner->container;
    const auto objects =
        dao::world::read_area_objects_from_rim(container, resolution.winner->name);
    const auto* trigger = dao::world::find_trigger(objects, trigger_tag);
    if (trigger == nullptr) {
      std::cerr << "error: trigger " << trigger_tag << " not placed in " << area << "\n";
      return 1;
    }

    const auto template_bytes = manager.read(*trigger->template_resref + ".utt");
    const auto trigger_state = dao::world::build_trigger_state(*trigger, template_bytes);
    if (trigger_state.event_script.empty()) {
      std::cerr << "error: trigger " << trigger_tag << " names no event script\n";
      return 1;
    }

    const auto script_bytes = manager.read(trigger_state.event_script + ".ncs");
    const auto script = dao::content::read_ncs_bytes(script_bytes, trigger_state.event_script);

    dao::content::Machine machine(script, trigger_state.variables);
    dao::content::GameEvent event;
    event.kind = "trigger_enter";
    event.creator = dao::content::ObjectRef{trigger_tag, "trigger"};
    event.type_id = event_type;
    machine.set_event(event);
    dao::content::ObjectState trigger_object;
    trigger_object.tag = trigger_tag;
    trigger_object.kind = "trigger";
    trigger_object.active = trigger->active.value_or(true);
    machine.set_objects({{trigger_tag, trigger_object}});
    machine.set_state(state);

    dao::content::ExecutionResult result;
    std::string failure;
    std::optional<std::uint16_t> routine;
    try {
      result = machine.run(script_bytes);
    } catch (const dao::content::UnimplementedRoutine& error) {
      result = machine.result();
      result.halted = "unimplemented";
      failure = error.what();
      routine = error.routine();
    } catch (const dao::content::ScriptVmError& error) {
      result = machine.result();
      result.halted = "error";
      failure = error.what();
    }

    std::cout << "{\"area\":" << quote(area) << ",\"trigger\":" << quote(trigger_tag)
              << ",\"template\":" << quote(trigger_state.template_resref)
              << ",\"script\":" << quote(trigger_state.event_script)
              << ",\"variables\":" << trigger_state.variables.size()
              << ",\"event_type\":" << event_type << ",\"instructions\":"
              << result.instructions << ",\"halted\":" << quote(result.halted)
              << ",\"error\":" << quote(failure) << ",\"routine\":";
    if (routine.has_value()) {
      std::cout << *routine;
    } else {
      std::cout << "null";
    }
    std::cout << ",\"decisions\":[";
    for (std::size_t index = 0; index < result.decisions.size(); ++index) {
      const auto& decision = result.decisions[index];
      if (index != 0) {
        std::cout << ",";
      }
      std::cout << "{\"offset\":" << decision.offset << ",\"left\":" << quote(render(decision.left))
                << ",\"op\":" << quote(decision.op) << ",\"right\":"
                << quote(render(decision.right)) << ",\"taken\":"
                << (decision.taken ? "true" : "false") << "}";
    }
    std::cout << "],\"writes\":[";
    for (std::size_t index = 0; index < result.writes.size(); ++index) {
      if (index != 0) {
        std::cout << ",";
      }
      std::cout << "[" << quote(result.writes[index].first) << ","
                << quote(result.writes[index].second) << "]";
    }
    std::cout << "],\"transitions\":[";
    for (std::size_t index = 0; index < result.transitions.size(); ++index) {
      const auto& transition = result.transitions[index];
      if (index != 0) {
        std::cout << ",";
      }
      std::cout << "{\"area\":" << quote(transition.area)
                << ",\"waypoint\":" << quote(transition.waypoint) << "}";
    }
    std::cout << "]}\n";
    return 0;
  } catch (const std::exception& error) {
    std::cerr << "error: " << error.what() << "\n";
    return 1;
  }
}
