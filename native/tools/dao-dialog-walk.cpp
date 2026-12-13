// Walk a conversation the way the game would: decode the .dlg, resolve each line
// through the talk tables (module first, core second) and print the reachable branch.

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "dao/content/dialog.hpp"
#include "dao/content/resource_manager.hpp"
#include "dao/content/talk_table.hpp"

namespace {

[[nodiscard]] std::string quote(const std::string& text) {
  std::string quoted = "\"";
  for (const char character : text) {
    switch (character) {
      case '"':
      case '\\':
        quoted.push_back('\\');
        quoted.push_back(character);
        break;
      case '\n':
        quoted += "\\n";
        break;
      case '\r':
        quoted += "\\r";
        break;
      default:
        quoted.push_back(character);
        break;
    }
  }
  quoted.push_back('"');
  return quoted;
}

void merge_table(const std::filesystem::path& path,
                 std::map<std::uint32_t, std::string>& texts) {
  if (!std::filesystem::exists(path)) {
    return;
  }
  const auto table = dao::content::read_talk_table(path);
  for (const auto& entry : table.entries) {
    texts[entry.string_id] = entry.text;
  }
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) {
    std::cerr << "usage: dao-dialog-walk <root> <resref> [--start N] [--owner TAG] "
                 "[--steps N] [--depth N]\n";
    return 2;
  }
  try {
    const std::filesystem::path root = argv[1];
    const std::string resref = argv[2];
    std::uint32_t start = 0;
    std::size_t steps = 20;
    std::size_t depth = 6;
    std::string owner;

    for (int index = 3; index < argc; ++index) {
      const std::string option = argv[index];
      auto next = [&argc, &argv, &index]() -> std::string {
        if (index + 1 >= argc) {
          throw std::runtime_error("missing value for " + std::string(argv[index]));
        }
        return argv[++index];
      };
      if (option == "--start") {
        start = static_cast<std::uint32_t>(std::stoul(next()));
      } else if (option == "--steps") {
        steps = static_cast<std::size_t>(std::stoul(next()));
      } else if (option == "--depth") {
        depth = static_cast<std::size_t>(std::stoul(next()));
      } else if (option == "--owner") {
        owner = next();
      } else {
        throw std::runtime_error("unknown option " + option);
      }
    }

    dao::content::ResourceManager manager(root);
    const auto payload = manager.read(resref + ".dlg");
    const auto dialog = dao::content::read_dlg_bytes(payload, resref);

    // Core first, module second: the module table owns the conversation's ids.
    std::map<std::uint32_t, std::string> texts;
    for (const auto& entry :
         std::filesystem::directory_iterator(root / "packages" / "core" / "data" /
                                             "talktables")) {
      if (entry.is_regular_file() && entry.path().extension() == ".tlk") {
        merge_table(entry.path(), texts);
      }
    }
    const auto modules = root / "modules";
    if (std::filesystem::exists(modules)) {
      for (const auto& module : std::filesystem::directory_iterator(modules)) {
        const auto tables = module.path() / "data" / "talktables";
        if (!std::filesystem::exists(tables)) {
          continue;
        }
        for (const auto& entry : std::filesystem::directory_iterator(tables)) {
          if (entry.is_regular_file() && entry.path().extension() == ".tlk") {
            merge_table(entry.path(), texts);
          }
        }
      }
    }

    const auto walk = dao::content::walk_dialog(dialog, texts, start, owner, depth, steps);
    std::cout << "{\"resref\":" << quote(resref) << ",\"lines\":" << dialog.lines.size()
              << ",\"texts\":" << texts.size()
              << ",\"roots\":[";
    for (std::size_t index = 0; index < dialog.roots.size(); ++index) {
      if (index != 0) {
        std::cout << ",";
      }
      std::cout << dialog.roots[index];
    }
    std::cout << "],\"walk\":[";
    for (std::size_t index = 0; index < walk.size(); ++index) {
      const auto& step = walk[index];
      if (index != 0) {
        std::cout << ",";
      }
      std::cout << "{\"index\":" << step.index << ",\"depth\":" << step.depth
                << ",\"speaker\":" << quote(step.speaker) << ",\"text\":"
                << quote(step.text) << ",\"choices\":" << step.choices << "}";
    }
    std::cout << "]}\n";
    return 0;
  } catch (const std::exception& error) {
    std::cerr << "error: " << error.what() << "\n";
    return 1;
  }
}
