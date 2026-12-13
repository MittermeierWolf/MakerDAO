// Run a compiled script in the runtime's VM and print the same summary the Python
// oracle produces, so the two implementations can be compared on behaviour.

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "dao/content/ncs.hpp"
#include "dao/content/script_vm.hpp"

namespace {

[[nodiscard]] std::vector<std::byte> read_file(const std::filesystem::path& path) {
  std::ifstream stream(path, std::ios::binary);
  if (!stream) {
    throw std::runtime_error("cannot open " + path.string());
  }
  stream.seekg(0, std::ios::end);
  const auto size = stream.tellg();
  stream.seekg(0, std::ios::beg);
  std::vector<std::byte> bytes(static_cast<std::size_t>(size));
  stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size));
  return bytes;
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
      return "\"" + value.text + "\"";
    case dao::content::ValueKind::object:
      return "object(" + value.object.tag + ")";
    case dao::content::ValueKind::event:
      return "event(" + value.event.kind + ")";
  }
  return "?";
}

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

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::cerr << "usage: dao-script-run <script.ncs> [--var NAME=VALUE]... "
                 "[--event-type N] [--event-kind K] [--event-creator TAG] "
                 "[--hero TAG] [--module NAME] [--max-steps N]\n";
    return 2;
  }
  try {
    const std::filesystem::path path = argv[1];
    std::map<std::string, dao::content::VariableValue> variables;
    dao::content::GameEvent event;
    bool have_event = false;
    dao::content::GameState state;
    std::size_t max_steps = 200'000;

    for (int index = 2; index < argc; ++index) {
      const std::string option = argv[index];
      auto next = [&argc, &argv, &index]() -> std::string {
        if (index + 1 >= argc) {
          throw std::runtime_error("missing value for " + std::string(argv[index]));
        }
        return argv[++index];
      };
      if (option == "--var") {
        const std::string pair = next();
        const auto split = pair.find('=');
        if (split == std::string::npos) {
          throw std::runtime_error("--var expects NAME=VALUE");
        }
        variables[pair.substr(0, split)] =
            dao::content::VariableValue::from_text(pair.substr(split + 1));
      } else if (option == "--event-type") {
        event.type_id = static_cast<std::int32_t>(std::stol(next()));
        have_event = true;
      } else if (option == "--event-kind") {
        event.kind = next();
        have_event = true;
      } else if (option == "--event-creator") {
        event.creator = dao::content::ObjectRef{next(), "trigger"};
        have_event = true;
      } else if (option == "--hero") {
        state.hero_tag = next();
      } else if (option == "--module") {
        state.module = next();
      } else if (option == "--max-steps") {
        max_steps = static_cast<std::size_t>(std::stoul(next()));
      } else {
        throw std::runtime_error("unknown option " + option);
      }
    }

    const auto bytes = read_file(path);
    const auto script = dao::content::read_ncs_bytes(bytes, path.string());
    dao::content::Machine machine(script, variables, max_steps);
    if (have_event) {
      machine.set_event(event);
    }
    machine.set_state(state);
    dao::content::ExecutionResult result;
    std::string failure;
    std::optional<std::uint16_t> routine;
    try {
      result = machine.run(bytes);
    } catch (const dao::content::UnimplementedRoutine& error) {
      // An unimplemented engine call is a result about the script, not a tool fault.
      result = machine.result();
      result.halted = "unimplemented";
      failure = error.what();
      routine = error.routine();
    } catch (const dao::content::ScriptVmError& error) {
      result = machine.result();
      result.halted = "error";
      failure = error.what();
    }

    std::cout << "{\"path\":" << quote(path.string())
              << ",\"instructions\":" << result.instructions << ",\"halted\":"
              << quote(result.halted) << ",\"stopped_at\":" << result.stopped_at
              << ",\"error\":" << quote(failure) << ",\"routine\":";
    if (routine.has_value()) {
      std::cout << *routine;
    } else {
      std::cout << "null";
    }
    std::cout << ",\"decision_count\":" << result.decisions.size() << ",\"decisions\":[";
    for (std::size_t index = 0; index < result.decisions.size(); ++index) {
      const auto& decision = result.decisions[index];
      if (index != 0) {
        std::cout << ",";
      }
      std::cout << "{\"offset\":" << decision.offset << ",\"left\":" << quote(render(decision.left))
                << ",\"op\":" << quote(decision.op) << ",\"right\":"
                << quote(render(decision.right))
                << ",\"taken\":" << (decision.taken ? "true" : "false") << "}";
    }
    std::cout << "],\"writes\":[";
    for (std::size_t index = 0; index < result.writes.size(); ++index) {
      if (index != 0) {
        std::cout << ",";
      }
      std::cout << "[" << quote(result.writes[index].first) << ","
                << quote(result.writes[index].second) << "]";
    }
    std::cout << "],\"dispatched\":[";
    for (std::size_t index = 0; index < result.dispatched.size(); ++index) {
      const auto& event = result.dispatched[index];
      if (index != 0) {
        std::cout << ",";
      }
      std::cout << "[" << event.event_id << "," << quote(event.object_tag) << ","
                << quote(event.target_tag) << "," << event.param1 << "," << event.param2
                << "," << quote(event.string1) << "," << quote(event.string2) << ","
                << quote(event.event_type) << "]";
    }
    std::cout << "]}\n";
    return 0;
  } catch (const std::exception& error) {
    std::cerr << "error: " << error.what() << "\n";
    return 1;
  }
}
