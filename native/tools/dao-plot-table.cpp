#include <cstddef>
#include <filesystem>
#include <iostream>
#include <string>

#include "dao/content/plot_table.hpp"
#include "dao/content/resource_manager.hpp"

int main(int argc, char** argv) {
  if (argc < 2) {
    std::cerr << "usage: dao-plot-table <install-root> [--limit N]\n";
    return 2;
  }
  const std::filesystem::path root = argv[1];
  std::size_t limit = 0;
  for (int index = 2; index < argc; ++index) {
    const std::string argument = argv[index];
    if (argument == "--limit" && index + 1 < argc) {
      try {
        limit = std::stoull(argv[++index]);
      } catch (const std::exception&) {
        std::cerr << "dao-plot-table: invalid --limit\n";
        return 2;
      }
    }
  }
  try {
    const dao::content::ResourceManager manager(root);
    const auto table = dao::content::PlotTable::load(manager);
    const auto lines = table.canonical_lines();
    for (std::size_t index = 0; index < lines.size(); ++index) {
      if (limit != 0 && index >= limit) {
        break;
      }
      std::cout << lines[index] << '\n';
    }
    std::cerr << "plots " << table.entries.size() << " resources "
              << table.parsed_resources << " skipped " << table.skipped_resources
              << " protected " << table.skipped_protected << " failed "
              << table.failed_resources << '\n';
  } catch (const std::exception& error) {
    std::cerr << "dao-plot-table: " << error.what() << '\n';
    return 1;
  }
  return 0;
}
