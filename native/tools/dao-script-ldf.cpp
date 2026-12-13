// Read a script definition file and print how many actions it declares, plus a
// digest the Python oracle can compare against.

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>

#include "dao/content/script_ldf.hpp"

int main(int argc, char** argv) {
  if (argc < 2) {
    std::cerr << "usage: dao-script-ldf <script.ldf>\n";
    return 2;
  }
  try {
    const std::filesystem::path path = argv[1];
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
      std::cerr << "error: cannot open " << path << "\n";
      return 1;
    }
    std::ostringstream buffer;
    buffer << stream.rdbuf();
    const std::string text = buffer.str();
    const auto actions = dao::content::parse_script_ldf(text);

    std::ostringstream digest;
    digest << std::hex << std::setw(16) << std::setfill('0')
           << dao::content::ldf_digest(actions);

    std::uint32_t highest = 0;
    for (const auto& [action_id, action] : actions) {
      (void)action;
      highest = action_id > highest ? action_id : highest;
    }
    std::cout << "{\"path\":\"" << path.string() << "\""
              << ",\"actions\":" << actions.size()
              << ",\"highest_id\":" << highest
              << ",\"digest\":\"" << digest.str() << "\"}\n";
    return 0;
  } catch (const std::exception& error) {
    std::cerr << "error: " << error.what() << "\n";
    return 1;
  }
}
