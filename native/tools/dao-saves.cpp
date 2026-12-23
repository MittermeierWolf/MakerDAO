#include <filesystem>
#include <iostream>
#include <string>

#include "dao/content/savegame.hpp"

int main(int argc, char** argv) {
  if (argc < 2) {
    std::cerr << "usage: dao-saves <documents-dir (contains Characters/ and Settings/)>\n";
    return 2;
  }
  try {
    const auto slots = dao::content::discover_save_slots(argv[1]);
    for (const auto& line : dao::content::discovery_canonical_lines(slots)) {
      std::cout << line << '\n';
    }
    std::cerr << "slots " << slots.size() << '\n';
  } catch (const std::exception& error) {
    std::cerr << "dao-saves: " << error.what() << '\n';
    return 1;
  }
  return 0;
}
