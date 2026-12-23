#include <filesystem>
#include <iostream>
#include <string>

#include "dao/content/savegame.hpp"

int main(int argc, char** argv) {
  if (argc < 2) {
    std::cerr << "usage: dao-save <savegame.das> [--met FILE] [--summary] [--limit N]\n";
    return 2;
  }
  const std::filesystem::path save_path = argv[1];
  std::optional<std::filesystem::path> met_path;
  std::optional<std::filesystem::path> patch_out_path;
  std::string portable_slot;
  bool summary = false;
  std::size_t limit = 0;
  for (int index = 2; index < argc; ++index) {
    const std::string argument = argv[index];
    if (argument == "--met" && index + 1 < argc) {
      met_path = std::filesystem::path(argv[++index]);
    } else if (argument == "--patch-out" && index + 1 < argc) {
      patch_out_path = std::filesystem::path(argv[++index]);
    } else if (argument == "--portable-slot" && index + 1 < argc) {
      portable_slot = argv[++index];
    } else if (argument == "--summary") {
      summary = true;
    } else if (argument == "--limit" && index + 1 < argc) {
      limit = std::stoull(argv[++index]);
    } else {
      std::cerr << "dao-save: unknown argument " << argument << '\n';
      return 2;
    }
  }
  try {
    const auto save = dao::content::read_save(save_path, met_path);
    if (!portable_slot.empty()) {
      const auto slash = portable_slot.find('/');
      if (slash == std::string::npos || slash == 0 || slash + 1 >= portable_slot.size()) {
        std::cerr << "dao-save: --portable-slot expects <character>/<slot>\n";
        return 2;
      }
      const auto documents = dao::content::portable_documents_root();
      const auto output = dao::content::portable_save_path(
          portable_slot.substr(0, slash), portable_slot.substr(slash + 1), documents);
      std::error_code error;
      std::filesystem::create_directories(output.parent_path(), error);
      const auto written = dao::content::write_save(save_path, output, save);
      const bool xml_copied = dao::content::copy_character_xml_for(save_path, output);
      std::printf("portable save: wrote %zu bytes to %s (character XML %s)\n", written,
                  output.string().c_str(), xml_copied ? "copied" : "not present");
      return 0;
    }
    if (patch_out_path.has_value()) {
      const auto written =
          dao::content::write_save(save_path, *patch_out_path, save);
      std::cout << "patched " << written << " bytes -> " << patch_out_path->string() << '\n';
      return 0;
    }
    if (summary) {
      const auto& area = save.area();
      std::size_t nonzero = 0;
      for (const auto& plot : save.plot_flags) {
        if (plot.any_set()) {
          ++nonzero;
        }
      }
      std::cout << "build=" << save.version_build << " area=" << area.resref
                << " player='" << save.player.name << "' pos=(" << save.player.position[0]
                << "," << save.player.position[1] << "," << save.player.position[2] << ")"
                << " placeables=" << area.placeables.size()
                << " creatures=" << area.creatures.size()
                << " waypoints=" << area.waypoints.size()
                << " plots=" << save.plot_flags.size() << " nonzero_plots=" << nonzero << '\n';
      if (save.metadata) {
        std::cout << "meta: name='" << save.metadata->name << "' area='"
                  << save.metadata->area_name << "' level=" << save.metadata->level
                  << " gender=" << save.metadata->gender << " race=" << save.metadata->race
                  << " class=" << save.metadata->class_id
                  << " background=" << save.metadata->background << '\n';
      }
      return 0;
    }
    const auto lines = save.canonical_lines();
    for (std::size_t index = 0; index < lines.size(); ++index) {
      if (limit != 0 && index >= limit) {
        break;
      }
      std::cout << lines[index] << '\n';
    }
  } catch (const std::exception& error) {
    std::cerr << "dao-save: " << error.what() << '\n';
    return 1;
  }
  return 0;
}
