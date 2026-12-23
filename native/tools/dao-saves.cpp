#include <filesystem>
#include <iostream>
#include <string>

#include "dao/content/savegame.hpp"

int main(int argc, char** argv) {
  std::filesystem::path documents;
  bool documents_given = false;
  if (argc >= 2 && std::string_view(argv[1]) == "--print-root") {
    std::cout << dao::content::portable_documents_root().string() << '\n';
    return 0;
  }
  if (argc >= 2 && std::string_view(argv[1]) != "--portable") {
    documents = argv[1];
    documents_given = true;
  }
  if (!documents_given) {
    documents = dao::content::portable_documents_root();
  }
  try {
    const auto slots = dao::content::discover_save_slots(documents);
    for (const auto& line : dao::content::discovery_canonical_lines(slots)) {
      std::cout << line << '\n';
    }
    std::cerr << "root " << documents.string() << '\n';
    std::cerr << "slots " << slots.size() << '\n';
  } catch (const std::exception& error) {
    std::cerr << "dao-saves: " << error.what() << '\n';
    return 1;
  }
  return 0;
}
