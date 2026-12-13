// Walk a compiled NWScript file and print its shape and digest the same way
// ``python -m dao_port.ncs`` does, so the two implementations can be compared.

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "dao/content/ncs.hpp"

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

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::cerr << "usage: dao-ncs-scan <script.ncs>\n";
    return 2;
  }
  try {
    const std::filesystem::path path = argv[1];
    const auto bytes = read_file(path);
    const auto script = dao::content::read_ncs_bytes(bytes, path.string());

    std::ostringstream digest;
    digest << std::hex << std::setw(16) << std::setfill('0')
           << dao::content::script_digest(script);

    std::cout << "{\"path\":\"" << path.string() << "\""
              << ",\"length\":" << script.length
              << ",\"instructions\":" << script.instructions.size()
              << ",\"strings\":" << script.strings.size()
              << ",\"digest\":\"" << digest.str() << "\"}\n";
    return 0;
  } catch (const std::exception& error) {
    std::cerr << "error: " << error.what() << "\n";
    return 1;
  }
}
