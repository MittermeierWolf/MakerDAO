// Scans loose FMOD event files (``.fev``) and prints one digest line per file.
//
// Pairs with native/tools/compare_fev_scan.py: both emit the same lines for the
// verified part of the format (header, wave banks, category tree).

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <map>
#include <set>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "dao/audio/fev.hpp"
#include "dao/audio/fsb.hpp"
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

[[nodiscard]] std::string read_file_prefix(const fs::path& path, std::size_t size) {
  std::ifstream stream(path, std::ios::binary);
  if (!stream) {
    throw std::runtime_error("failed to open " + path.string());
  }
  std::string bytes(size, '\0');
  stream.read(bytes.data(), static_cast<std::streamsize>(size));
  bytes.resize(static_cast<std::size_t>(std::max<std::streamsize>(0, stream.gcount())));
  return bytes;
}

[[nodiscard]] int preferred_rank(const std::string& relative) {
  const std::string lowered = [&relative]() {
    std::string text = relative;
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
    return text;
  }();
  if (lowered.rfind("packages/core/audio/sound/", 0) == 0) {
    return 0;
  }
  if (lowered.rfind("modules/single player/audio/sound/", 0) == 0) {
    return 1;
  }
  if (lowered.find("/audio/vo/en-us/") != std::string::npos ||
      lowered.rfind("modules/single player/audio/vo/", 0) == 0) {
    return 2;
  }
  if (lowered.rfind("packages/core/audio/", 0) == 0) {
    return 4;
  }
  if (lowered.find("addins/") != std::string::npos) {
    return 6;
  }
  return 5;
}

[[nodiscard]] std::vector<std::string> read_fsb_sample_names(const fs::path& path) {
  const std::string header = read_file_prefix(path, 48);
  if (header.size() < 48) {
    throw std::runtime_error("short FSB header");
  }
  const auto info_size = static_cast<std::uint32_t>(
      static_cast<unsigned char>(header[8]) |
      (static_cast<std::uint32_t>(static_cast<unsigned char>(header[9])) << 8) |
      (static_cast<std::uint32_t>(static_cast<unsigned char>(header[10])) << 16) |
      (static_cast<std::uint32_t>(static_cast<unsigned char>(header[11])) << 24));
  if (info_size >= (1U << 24)) {
    throw std::runtime_error("implausible FSB info size");
  }
  std::string bytes = read_file_prefix(path, 48ULL + info_size);
  if (bytes.size() < 48ULL + info_size) {
    throw std::runtime_error("truncated FSB info table");
  }
  const auto span = std::span<const std::byte>(reinterpret_cast<const std::byte*>(bytes.data()),
                                               bytes.size());
  const auto bank = dao::audio::read_fsb(span);
  std::vector<std::string> names;
  names.reserve(bank.samples.size());
  for (const auto& sample : bank.samples) {
    names.push_back(sample.name);
  }
  return names;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::cerr << "usage: dao-fev-scan <install-root> [--limit N]\n";
    return 2;
  }
  const fs::path root = argv[1];
  std::size_t limit = 0;
  bool sounds = false;
  bool events = false;
  for (int index = 2; index + 1 < argc; ++index) {
    if (std::string_view(argv[index]) == "--limit") {
      limit = static_cast<std::size_t>(std::stoul(argv[index + 1]));
      break;
    }
  }
  for (int index = 2; index < argc; ++index) {
    if (std::string_view(argv[index]) == "--sounds") {
      sounds = true;
    } else if (std::string_view(argv[index]) == "--events") {
      events = true;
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

  // Bank lookup by base name, mirroring the Python loose index: shortest path wins,
  // ties broken lexicographically.
  std::map<std::string, std::vector<std::string>> bank_paths;
  if (sounds || events) {
    for (const auto& entry : fs::recursive_directory_iterator(
             root, fs::directory_options::skip_permission_denied)) {
      if (!entry.is_regular_file()) {
        continue;
      }
      const std::string filename = entry.path().filename().string();
      if (filename.size() < 4) {
        continue;
      }
      std::string suffix = filename.substr(filename.size() - 4);
      std::transform(suffix.begin(), suffix.end(), suffix.begin(), [](unsigned char character) {
        return static_cast<char>(std::tolower(character));
      });
      if (suffix != ".fsb") {
        continue;
      }
      std::string key = filename.substr(0, filename.size() - 4);
      std::transform(key.begin(), key.end(), key.begin(), [](unsigned char character) {
        return static_cast<char>(std::tolower(character));
      });
      bank_paths[key].push_back(fs::relative(entry.path(), root).generic_string());
    }
  }

  std::map<std::string, std::string> event_bank_paths;
  if (events) {
    for (const auto& [key, candidates] : bank_paths) {
      if (candidates.empty()) {
        continue;
      }
      const auto best = std::min_element(
          candidates.begin(), candidates.end(),
          [](const std::string& left, const std::string& right) {
            const int left_rank = preferred_rank(left);
            const int right_rank = preferred_rank(right);
            if (left_rank != right_rank) {
              return left_rank < right_rank;
            }
            return left.size() != right.size() ? left.size() < right.size() : left < right;
          });
      event_bank_paths[key] = *best;
    }
  }
  std::map<std::string, std::vector<std::string>> bank_samples_cache;
  std::set<std::string> bank_sample_attempted;

  std::size_t scanned = 0;
  std::size_t failed = 0;
  std::size_t categories = 0;
  std::size_t tables = 0;
  std::size_t sound_entries = 0;
  std::size_t event_entries = 0;
  std::size_t wave_entries = 0;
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
      std::string bank_name = "-";
      std::size_t entry_count = 0;
      std::uint64_t table_digest = 0;
      std::size_t event_count = 0;
      std::size_t wave_count = 0;
      std::uint64_t event_digest = 0;
      if (events) {
        std::vector<std::pair<std::string, std::vector<std::string>>> banks;
        for (const auto& wave_bank : file.wave_banks) {
          std::string key = wave_bank.name;
          std::transform(key.begin(), key.end(), key.begin(), [](unsigned char character) {
            return static_cast<char>(std::tolower(character));
          });
          const auto found = event_bank_paths.find(key);
          if (found == event_bank_paths.end()) {
            continue;
          }
          if (bank_sample_attempted.insert(key).second) {
            try {
              bank_samples_cache[key] = read_fsb_sample_names(root / found->second);
            } catch (const std::exception&) {
              bank_samples_cache[key] = {};
            }
          }
          auto& samples = bank_samples_cache[key];
          if (!samples.empty()) {
            banks.emplace_back(wave_bank.name, samples);
          }
        }
        const auto span = std::span<const std::byte>(reinterpret_cast<const std::byte*>(raw.data()),
                                                     raw.size());
        const auto decoded = dao::audio::extract_event_table(span, banks);
        event_count = decoded.size();
        for (const auto& event : decoded) {
          wave_count += event.waves.size();
        }
        const auto bytes = dao::audio::event_table_bytes(decoded);
        dao::hash::Fnv1a64 hasher;
        hasher.add(bytes);
        event_digest = hasher.value();
        event_entries += event_count;
        wave_entries += wave_count;
      }
      if (sounds && !file.wave_banks.empty()) {
        std::vector<std::pair<std::string, std::vector<std::string>>> banks;
        for (const auto& wave_bank : file.wave_banks) {
          std::string key = wave_bank.name;
          std::transform(key.begin(), key.end(), key.begin(), [](unsigned char character) {
            return static_cast<char>(std::tolower(character));
          });
          const auto found = bank_paths.find(key);
          if (found == bank_paths.end() || found->second.empty()) {
            continue;
          }
          const auto& candidates = found->second;
          const auto best = std::min_element(
              candidates.begin(), candidates.end(), [](const std::string& left, const std::string& right) {
                return left.size() != right.size() ? left.size() < right.size() : left < right;
              });
          try {
            const std::string raw = read_file(root / *best);
            const auto span = std::span<const std::byte>(
                reinterpret_cast<const std::byte*>(raw.data()), raw.size());
            const auto bank = dao::audio::read_fsb(span);
            std::vector<std::string> samples;
            samples.reserve(bank.samples.size());
            for (const auto& sample : bank.samples) {
              samples.push_back(sample.name);
            }
            if (!samples.empty()) {
              banks.emplace_back(wave_bank.name, std::move(samples));
            }
          } catch (const std::exception&) {
            continue;
          }
        }
        const auto span = std::span<const std::byte>(reinterpret_cast<const std::byte*>(raw.data()),
                                                     raw.size());
        const auto [entries, used] = dao::audio::extract_sound_table(span, banks);
        if (!entries.empty()) {
          bank_name = used;
          entry_count = entries.size();
          const auto bytes = dao::audio::sound_table_bytes(entries, used);
          dao::hash::Fnv1a64 table_hasher;
          table_hasher.add(bytes);
          table_digest = table_hasher.value();
          ++tables;
          sound_entries += entries.size();
        }
      }
      std::printf("%s\t%zu\t%zu\t%zu\t%016llx\t%s\t%zu\t%016llx", relative.c_str(),
                  file.wave_banks.size(), file.category_count(), file.unparsed_bytes,
                  static_cast<unsigned long long>(dao::audio::fev_digest(file)), bank_name.c_str(),
                  entry_count, static_cast<unsigned long long>(table_digest));
      if (events) {
        std::printf("\t%zu\t%zu\t%016llx", event_count, wave_count,
                    static_cast<unsigned long long>(event_digest));
      }
      std::printf("\n");
    } catch (const std::exception& error) {
      ++failed;
      std::fprintf(stderr, "failed %s: %s\n", relative.c_str(), error.what());
      continue;
    }
    ++scanned;
  }

  std::printf("TOTAL\tfiles %zu\tcategories %zu\tfailed %zu\tdigest %016llx", scanned,
              categories, failed, static_cast<unsigned long long>(total));
  if (sounds) {
    std::printf("\tsound tables %zu\tentries %zu", tables, sound_entries);
  }
  if (events) {
    std::printf("\tevents %zu\twaves %zu", event_entries, wave_entries);
  }
  std::printf("\n");
  return failed == 0 ? 0 : 1;
}
