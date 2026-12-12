// Scans loose FMOD event files (``.fev``) and prints one digest line per file.
//
// Pairs with native/tools/compare_fev_scan.py: both emit the same lines for the
// verified part of the format (header, wave banks, category tree).

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "dao/audio/fev.hpp"
#include "dao/hash/fnv1a.hpp"

namespace fs = std::filesystem;

namespace {

[[nodiscard]] bool has_fev_extension(const fs::path& path) {
  const std::string name = path.filename().string();
  if (name.size() < 4) {
    return false;
  }
  std::string suffix = name.substr(name.size() - 4);
  std::transform(suffix.begin(), suffix.end(), suffix.begin(),
                 [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
  return suffix == ".fev";
}

[[nodiscard]] std::string read_file(const fs::path& path) {
  std::ifstream stream(path, std::ios::binary);
  if (!stream) {
    throw std::runtime_error("failed to open " + path.string());
  }
  return std::string((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::cerr << "usage: dao-fev-scan <install-root> [--limit N]\n";
    return 2;
  }
  const fs::path root = argv[1];
  std::size_t limit = 0;
  for (int index = 2; index + 1 < argc; ++index) {
    if (std::string_view(argv[index]) == "--limit") {
      limit = static_cast<std::size_t>(std::stoul(argv[index + 1]));
    }
  }
  if (!fs::is_directory(root)) {
    std::cerr << "install root not found: \"" << root.string() << "\"\n";
    return 1;
  }

  std::vector<fs::path> files;
  for (const auto& entry : fs::recursive_directory_iterator(
           root, fs::directory_options::skip_permission_denied)) {
    if (entry.is_regular_file() && has_fev_extension(entry.path())) {
      files.push_back(entry.path());
    }
  }
  std::sort(files.begin(), files.end());

  std::size_t scanned = 0;
  std::size_t failed = 0;
  std::size_t categories = 0;
  std::uint64_t total = dao::hash::Fnv1a64::kOffset;

  for (const auto& path : files) {
    if (limit != 0 && scanned >= limit) {
      break;
    }
    const std::string relative = fs::relative(path, root).generic_string();
    try {
      const std::string raw = read_file(path);
      const auto span = std::span<const std::byte>(reinterpret_cast<const std::byte*>(raw.data()),
                                                   raw.size());
      const auto file = dao::audio::read_fev(span);
      for (const auto byte : dao::audio::canonical_bytes(file)) {
        total ^= std::to_integer<unsigned char>(byte);
        total *= dao::hash::Fnv1a64::kPrime;
      }
      categories += file.category_count();
      std::printf("%s\t%zu\t%zu\t%zu\t%016llx\n", relative.c_str(), file.wave_banks.size(),
                  file.category_count(), file.unparsed_bytes,
                  static_cast<unsigned long long>(dao::audio::fev_digest(file)));
    } catch (const std::exception& error) {
      ++failed;
      std::fprintf(stderr, "failed %s: %s\n", relative.c_str(), error.what());
      continue;
    }
    ++scanned;
  }

  std::printf("TOTAL\tfiles %zu\tcategories %zu\tfailed %zu\tdigest %016llx\n", scanned,
              categories, failed, static_cast<unsigned long long>(total));
  return failed == 0 ? 0 : 1;
}
