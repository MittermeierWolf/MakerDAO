// Scans loose FMOD sample banks (``.fsb``) and prints one digest line per bank.
//
// The banks ship as plain files under modules/, packages/ and Addins/, not inside
// ERF containers, so this walks the installation read-only instead of using the
// container index. The Python oracle emits the same lines
// (``native/tools/compare_fsb_scan.py``) and the two must match byte for byte.

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "dao/audio/fsb.hpp"
#include "dao/hash/fnv1a.hpp"

namespace fs = std::filesystem;

namespace {

[[nodiscard]] bool has_fsb_extension(const fs::path& path) {
  const std::string name = path.filename().string();
  if (name.size() < 4) {
    return false;
  }
  std::string suffix = name.substr(name.size() - 4);
  std::transform(suffix.begin(), suffix.end(), suffix.begin(),
                 [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
  return suffix == ".fsb";
}

[[nodiscard]] std::string read_file(const fs::path& path) {
  std::ifstream stream(path, std::ios::binary);
  if (!stream) {
    throw std::runtime_error("failed to open " + path.string());
  }
  std::string data((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
  return data;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::cerr << "usage: dao-fsb-scan <install-root> [--limit N]\n";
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

  std::vector<fs::path> banks;
  for (const auto& entry : fs::recursive_directory_iterator(
           root, fs::directory_options::skip_permission_denied)) {
    if (entry.is_regular_file() && has_fsb_extension(entry.path())) {
      banks.push_back(entry.path());
    }
  }
  std::sort(banks.begin(), banks.end());

  std::size_t scanned = 0;
  std::size_t failed = 0;
  std::uint64_t samples = 0;
  std::uint64_t total = dao::hash::Fnv1a64::kOffset;

  for (const auto& path : banks) {
    if (limit != 0 && scanned >= limit) {
      break;
    }
    std::string relative = fs::relative(path, root).generic_string();
    try {
      const std::string raw = read_file(path);
      const auto span = std::span<const std::byte>(reinterpret_cast<const std::byte*>(raw.data()),
                                                   raw.size());
      const auto bank = dao::audio::read_fsb(span);
      const auto canonical = dao::audio::canonical_bytes(bank);
      for (const auto byte : canonical) {
        total ^= std::to_integer<unsigned char>(byte);
        total *= dao::hash::Fnv1a64::kPrime;
      }
      samples += bank.samples.size();
      std::printf("%s\t%u\t%zu\t%016llx\n", relative.c_str(), bank.sample_count,
                  bank.samples.size(),
                  static_cast<unsigned long long>(dao::audio::bank_digest(bank)));
    } catch (const std::exception& error) {
      ++failed;
      std::fprintf(stderr, "failed %s: %s\n", relative.c_str(), error.what());
      continue;
    }
    ++scanned;
  }

  std::printf("TOTAL\tbanks %zu\tsamples %llu\tfailed %zu\tdigest %016llx\n", scanned,
              static_cast<unsigned long long>(samples), failed,
              static_cast<unsigned long long>(total));
  return failed == 0 ? 0 : 1;
}
