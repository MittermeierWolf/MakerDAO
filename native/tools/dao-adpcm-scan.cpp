// Decodes the IMA ADPCM samples of the loose sample banks and prints a PCM digest
// per sample, so the native decoder can be compared with the Python oracle.
//
// Pairs with native/tools/compare_adpcm_scan.py.

#include <algorithm>
#include <cstdlib>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "dao/audio/adpcm.hpp"
#include "dao/audio/fsb.hpp"
#include "dao/hash/fnv1a.hpp"

namespace fs = std::filesystem;

namespace {

[[nodiscard]] bool has_extension(const fs::path& path, std::string_view extension) {
  const std::string name = path.filename().string();
  if (name.size() < extension.size()) {
    return false;
  }
  std::string suffix = name.substr(name.size() - extension.size());
  std::transform(suffix.begin(), suffix.end(), suffix.begin(),
                 [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
  return suffix == extension;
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
    std::cerr << "usage: dao-adpcm-scan <install-root> [--limit N]\n";
    return 2;
  }
  const fs::path root = argv[1];
  std::size_t limit = 0;
  std::size_t stride = 1;
  for (int index = 2; index + 1 < argc; ++index) {
    if (std::string_view(argv[index]) == "--limit") {
      limit = static_cast<std::size_t>(std::stoul(argv[index + 1]));
    } else if (std::string_view(argv[index]) == "--stride") {
      stride = std::max<std::size_t>(1, std::stoul(argv[index + 1]));
    }
  }
  if (!fs::is_directory(root)) {
    std::cerr << "install root not found: \"" << root.string() << "\"\n";
    return 1;
  }

  std::vector<fs::path> banks;
  for (const auto& entry : fs::recursive_directory_iterator(
           root, fs::directory_options::skip_permission_denied)) {
    if (entry.is_regular_file() && has_extension(entry.path(), ".fsb")) {
      banks.push_back(entry.path());
    }
  }
  std::sort(banks.begin(), banks.end());

  std::size_t decoded_samples = 0;
  std::size_t sample_count = 0;
  std::size_t mismatched = 0;

  for (std::size_t bank_index = 0; bank_index < banks.size(); bank_index += stride) {
    const auto& path = banks[bank_index];
    const std::string relative = fs::relative(path, root).generic_string();
    std::string raw;
    dao::audio::FsbBank bank;
    try {
      raw = read_file(path);
      bank = dao::audio::read_fsb(std::span<const std::byte>(
          reinterpret_cast<const std::byte*>(raw.data()), raw.size()));
    } catch (const std::exception& error) {
      std::fprintf(stderr, "failed %s: %s\n", relative.c_str(), error.what());
      continue;
    }
    for (const auto& sample : bank.samples) {
      if (limit != 0 && sample_count >= limit) {
        break;
      }
      if (dao::audio::sample_codec(sample) != "ima_adpcm") {
        continue;
      }
      const std::size_t end = std::min<std::size_t>(sample.offset + sample.size, raw.size());
      const auto payload = std::span<const std::byte>(
          reinterpret_cast<const std::byte*>(raw.data()) + sample.offset, end - sample.offset);
      std::vector<std::int16_t> pcm;
      try {
        pcm = dao::audio::decode_ima_adpcm(payload, sample.channels);
      } catch (const std::exception& error) {
        std::fprintf(stderr, "decode failed %s:%s: %s\n", relative.c_str(), sample.name.c_str(),
                     error.what());
        ++mismatched;
        continue;
      }
      if (std::getenv("DAO_ADPCM_DUMP") != nullptr) {
        std::fprintf(stderr, "dump %s offset %u size %u first %zu:", sample.name.c_str(),
                     sample.offset, sample.size, pcm.size());
        for (std::size_t index = 0; index < pcm.size() && index < 400; ++index) {
          std::fprintf(stderr, " %d", static_cast<int>(pcm[index]));
        }
        std::fprintf(stderr, "\n");
      }
      dao::hash::Fnv1a64 hasher;
      const auto bytes = std::span<const std::byte>(
          reinterpret_cast<const std::byte*>(pcm.data()), pcm.size() * sizeof(std::int16_t));
      hasher.add(bytes);
      // The bank's ``length`` counts frames (samples per channel), not the
      // interleaved sample count.
      const std::size_t channels = sample.channels == 0 ? 1U : sample.channels;
      const std::size_t frames = pcm.size() / channels;
      const bool length_ok = frames == sample.length;
      if (!length_ok) {
        ++mismatched;
      }
      decoded_samples += pcm.size();
      ++sample_count;
      std::printf("%s\t%s\t%u\t%d\t%zu\t%zu\t%d\t%016llx\n", relative.c_str(),
                  sample.name.c_str(), static_cast<unsigned>(sample.channels), sample.frequency,
                  frames, pcm.size(), length_ok ? 1 : 0,
                  static_cast<unsigned long long>(hasher.value()));
    }
  }

  std::printf("TOTAL\tsamples %zu\tpcm %zu\tmismatched %zu\n", sample_count, decoded_samples,
              mismatched);
  return mismatched == 0 ? 0 : 1;
}
