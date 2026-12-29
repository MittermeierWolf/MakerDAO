#include "dao/audio/fev.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <string_view>
#include <utility>

#include "dao/hash/fnv1a.hpp"

namespace dao::audio {
namespace {

class Reader {
 public:
  explicit Reader(std::span<const std::byte> data) : data_(data) {}

  void need(std::size_t count) const {
    if (cursor_ + count > data_.size()) {
      throw FevError("truncated at " + std::to_string(cursor_) + ": need " +
                     std::to_string(count) + " bytes, have " +
                     std::to_string(data_.size() - cursor_));
    }
  }

  void skip(std::size_t count) {
    need(count);
    cursor_ += count;
  }

  [[nodiscard]] std::uint32_t u32() {
    need(4);
    std::uint32_t value = 0;
    for (std::size_t index = 0; index < 4; ++index) {
      value |= static_cast<std::uint32_t>(
                   std::to_integer<unsigned char>(data_[cursor_ + index]))
               << (8 * index);
    }
    cursor_ += 4;
    return value;
  }

  [[nodiscard]] float f32() {
    const std::uint32_t raw = u32();
    float value = 0.0F;
    std::memcpy(&value, &raw, sizeof(value));
    return value;
  }

  [[nodiscard]] std::string string() {
    const std::uint32_t length = u32();
    if (length > 4096) {
      throw FevError("implausible string length " + std::to_string(length));
    }
    need(length);
    const char* raw = reinterpret_cast<const char*>(data_.data() + cursor_);
    std::string value(raw, strnlen(raw, length));
    cursor_ += length;
    return value;
  }

  [[nodiscard]] std::size_t cursor() const { return cursor_; }
  [[nodiscard]] std::size_t size() const { return data_.size(); }

 private:
  std::span<const std::byte> data_;
  std::size_t cursor_ = 0;
};

[[nodiscard]] FevCategory read_category(Reader& reader) {
  FevCategory category;
  category.name = reader.string();
  category.volume = reader.f32();
  category.pitch = reader.f32();
  reader.skip(8);
  const auto count = reader.u32();
  category.children.reserve(count);
  for (std::uint32_t index = 0; index < count; ++index) {
    category.children.push_back(read_category(reader));
  }
  return category;
}

void append_u32(std::vector<std::byte>& out, std::uint32_t value) {
  for (std::size_t index = 0; index < 4; ++index) {
    out.push_back(static_cast<std::byte>((value >> (8 * index)) & 0xFF));
  }
}

void append_u16(std::vector<std::byte>& out, std::uint16_t value) {
  out.push_back(static_cast<std::byte>(value & 0xFF));
  out.push_back(static_cast<std::byte>((value >> 8) & 0xFF));
}

void append_string(std::vector<std::byte>& out, const std::string& text) {
  append_u16(out, static_cast<std::uint16_t>(text.size()));
  out.insert(out.end(), reinterpret_cast<const std::byte*>(text.data()),
             reinterpret_cast<const std::byte*>(text.data()) + text.size());
}

void append_float(std::vector<std::byte>& out, float value) {
  std::uint32_t raw = 0;
  std::memcpy(&raw, &value, sizeof(raw));
  append_u32(out, raw);
}

void append_category(std::vector<std::byte>& out, const FevCategory& category) {
  append_string(out, category.name);
  append_float(out, category.volume);
  append_float(out, category.pitch);
  append_u16(out, static_cast<std::uint16_t>(category.children.size()));
  for (const auto& child : category.children) {
    append_category(out, child);
  }
}

[[nodiscard]] std::string lower(std::string text) {
  std::transform(text.begin(), text.end(), text.begin(),
                 [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
  return text;
}

[[nodiscard]] std::string basename_of(const std::string& path) {
  const auto slash = path.find_last_of('/');
  return slash == std::string::npos ? path : path.substr(slash + 1);
}

/// Read a length-prefixed ASCII string; returns false when the candidate is not one.
[[nodiscard]] bool read_prefixed(std::span<const std::byte> data, std::size_t cursor,
                                 std::string& text, std::size_t& next,
                                 std::size_t limit = 200) {
  if (cursor + 4 > data.size()) {
    return false;
  }
  const std::uint32_t length = static_cast<std::uint32_t>(
      std::to_integer<unsigned char>(data[cursor]) |
      (std::to_integer<unsigned char>(data[cursor + 1]) << 8) |
      (std::to_integer<unsigned char>(data[cursor + 2]) << 16) |
      (static_cast<std::uint32_t>(std::to_integer<unsigned char>(data[cursor + 3])) << 24));
  if (length < 2 || length > limit || cursor + 4 + length > data.size()) {
    return false;
  }
  const char* raw = reinterpret_cast<const char*>(data.data() + cursor + 4);
  if (raw[length - 1] != '\0') {
    return false;
  }
  text.assign(raw, length - 1);
  for (const char character : text) {
    if (static_cast<unsigned char>(character) < 32) {
      return false;
    }
  }
  next = cursor + 4 + length;
  return true;
}

}  // namespace

std::pair<std::vector<FevSoundEntry>, std::string> extract_sound_table(
    std::span<const std::byte> data,
    const std::vector<std::pair<std::string, std::vector<std::string>>>& banks) {
  std::vector<std::pair<std::string, std::vector<std::string>>> wanted;
  for (const auto& [name, samples] : banks) {
    if (samples.empty()) {
      continue;
    }
    std::vector<std::string> lowered;
    lowered.reserve(samples.size());
    for (const auto& sample : samples) {
      lowered.push_back(lower(basename_of(sample)));
    }
    wanted.emplace_back(name, std::move(lowered));
  }
  if (wanted.empty()) {
    return {};
  }

  const FevFile file = read_fev(data);
  const std::size_t start = data.size() - file.unparsed_bytes;
  if (start >= data.size()) {
    return {};
  }

  for (std::size_t cursor = start; cursor + 4 < data.size(); ++cursor) {
    std::string text;
    std::size_t after = 0;
    if (!read_prefixed(data, cursor, text, after)) {
      continue;
    }
    const std::string base = lower(basename_of(text));
    bool belongs = false;
    for (const auto& [name, samples] : wanted) {
      if (std::find(samples.begin(), samples.end(), base) != samples.end()) {
        belongs = true;
        break;
      }
    }
    if (!belongs || cursor < 16) {
      continue;
    }
    const std::size_t preamble = cursor - 16;
    const std::uint32_t count = static_cast<std::uint32_t>(
        std::to_integer<unsigned char>(data[preamble + 4]) |
        (std::to_integer<unsigned char>(data[preamble + 5]) << 8) |
        (std::to_integer<unsigned char>(data[preamble + 6]) << 16) |
        (static_cast<std::uint32_t>(std::to_integer<unsigned char>(data[preamble + 7])) << 24));
    if (count < 1 || count > 5000) {
      continue;
    }

    std::vector<FevSoundEntry> records;
    std::size_t walk = cursor;
    bool ok = true;
    for (std::uint32_t index = 0; index < count; ++index) {
      std::string wave;
      std::string event;
      if (!read_prefixed(data, walk, wave, walk) || !read_prefixed(data, walk, event, walk)) {
        ok = false;
        break;
      }
      if (walk + 16 > data.size()) {
        ok = false;
        break;
      }
      auto read_word = [&](std::size_t offset) {
        return static_cast<std::uint32_t>(
            std::to_integer<unsigned char>(data[offset]) |
            (std::to_integer<unsigned char>(data[offset + 1]) << 8) |
            (std::to_integer<unsigned char>(data[offset + 2]) << 16) |
            (static_cast<std::uint32_t>(std::to_integer<unsigned char>(data[offset + 3])) << 24));
      };
      FevSoundEntry entry;
      entry.wave = wave;
      entry.event = event;
      entry.sample_index = read_word(walk);
      entry.duration_ms = read_word(walk + 4);
      entry.volume = read_word(walk + 12);
      walk += 16;
      records.push_back(std::move(entry));
    }
    if (!ok || records.empty()) {
      continue;
    }

    for (const auto& [bank_name, samples] : wanted) {
      bool valid = true;
      for (const auto& record : records) {
        if (record.sample_index >= samples.size() ||
            samples[record.sample_index] != lower(basename_of(record.wave)) ||
            std::find(samples.begin(), samples.end(), lower(basename_of(record.wave))) ==
                samples.end()) {
          valid = false;
          break;
        }
      }
      if (valid) {
        return {std::move(records), bank_name};
      }
    }
  }
  return {};
}

std::vector<std::byte> sound_table_bytes(const std::vector<FevSoundEntry>& entries,
                                         const std::string& bank_name) {
  std::vector<std::byte> out;
  append_string(out, bank_name);
  append_u32(out, static_cast<std::uint32_t>(entries.size()));
  for (const auto& entry : entries) {
    append_string(out, entry.wave);
    append_string(out, entry.event);
    append_u32(out, entry.sample_index);
    append_u32(out, entry.duration_ms);
    append_u32(out, entry.volume);
  }
  return out;
}

std::size_t FevFile::category_count() const {
  std::size_t count = 0;
  const auto visit = [&count](const auto& self, const FevCategory& node) -> void {
    ++count;
    for (const auto& child : node.children) {
      self(self, child);
    }
  };
  visit(visit, category);
  return count;
}

std::vector<FevEventRecord> extract_event_table(
    std::span<const std::byte> data,
    const std::vector<std::pair<std::string, std::vector<std::string>>>& banks) {
  std::map<std::string, std::pair<std::string, std::vector<std::string>>> wanted;
  for (const auto& [name, samples] : banks) {
    if (samples.empty()) {
      continue;
    }
    wanted.emplace(lower(name), std::make_pair(name, samples));
  }
  if (wanted.empty()) {
    return {};
  }
  const FevFile file = read_fev(data);
  const auto matches_wave = [](const std::string& wave, const std::string& sample) {
    std::string wave_name = lower(basename_of(wave));
    const std::string sample_name = lower(basename_of(sample));
    if (wave_name == sample_name) {
      return true;
    }
    if (wave_name.size() > 4 && wave_name.rfind(".wav") == wave_name.size() - 4) {
      const std::string trimmed = wave_name.substr(0, wave_name.size() - 1) + ".wa";
      if (trimmed == sample_name) {
        return true;
      }
    }
    return sample_name.size() >= 25 && wave_name.rfind(sample_name, 0) == 0;
  };
  std::vector<FevEventRecord> events;
  std::string current_path;
  bool have_event = false;
  std::vector<FevEventWave> current_waves;

  const std::size_t start =
      data.size() > file.unparsed_bytes ? data.size() - file.unparsed_bytes : 0;
  std::size_t cursor = start;
  while (cursor + 4 < data.size()) {
    std::string text;
    std::size_t after = 0;
    if (!read_prefixed(data, cursor, text, after, 300)) {
      ++cursor;
      continue;
    }
    if (!text.empty() && text[0] == '/') {
      if (have_event && !current_waves.empty()) {
        events.push_back(FevEventRecord{current_path, 0, std::move(current_waves)});
        current_waves.clear();
      }
      current_path = std::move(text);
      have_event = true;
      cursor = after;
      continue;
    }
    const std::string lowered = lower(text);
    const bool is_wave = lowered.size() > 4 && lowered.rfind(".wav") == lowered.size() - 4;
    if (have_event && is_wave) {
      std::string bank_name;
      std::size_t after_bank = 0;
      if (read_prefixed(data, after, bank_name, after_bank, 200)) {
        const auto found = wanted.find(lower(bank_name));
        if (found != wanted.end() && after_bank + 8 <= data.size()) {
          const auto read_u32_at = [&data](std::size_t offset) {
            return static_cast<std::uint32_t>(
                std::to_integer<unsigned char>(data[offset]) |
                (std::to_integer<unsigned char>(data[offset + 1]) << 8) |
                (std::to_integer<unsigned char>(data[offset + 2]) << 16) |
                (static_cast<std::uint32_t>(std::to_integer<unsigned char>(data[offset + 3])) << 24));
          };
          const std::uint32_t sample_index = read_u32_at(after_bank);
          const std::uint32_t duration = read_u32_at(after_bank + 4);
          const auto& samples = found->second.second;
          if (sample_index < samples.size() &&
              matches_wave(text, samples[sample_index])) {
            std::uint32_t volume = 100;
            if (cursor >= 4) {
              const std::uint32_t candidate = read_u32_at(cursor - 4);
              if (candidate <= 10000) {
                volume = candidate;
              }
            }
            current_waves.push_back(FevEventWave{std::move(text), std::move(bank_name),
                                                 sample_index, duration, volume});
            cursor = after_bank + 8;
            continue;
          }
        }
      }
    }
    cursor = after > cursor ? after : cursor + 1;
  }
  if (have_event && !current_waves.empty()) {
    events.push_back(FevEventRecord{std::move(current_path), 0, std::move(current_waves)});
  }
  return events;
}

std::vector<std::byte> event_table_bytes(const std::vector<FevEventRecord>& events) {
  std::vector<std::byte> out;
  append_u32(out, static_cast<std::uint32_t>(events.size()));
  for (const auto& event : events) {
    append_string(out, event.path);
    append_u32(out, event.flags);
    append_u32(out, static_cast<std::uint32_t>(event.waves.size()));
    for (const auto& wave : event.waves) {
      append_string(out, wave.wave);
      append_string(out, wave.bank);
      append_u32(out, wave.sample_index);
      append_u32(out, wave.duration_ms);
      append_u32(out, wave.volume);
    }
  }
  return out;
}

FevFile read_fev(std::span<const std::byte> data) {
  Reader reader(data);
  if (data.size() < 4) {
    throw FevError("short FEV header");
  }
  if (std::string_view(reinterpret_cast<const char*>(data.data()), 4) != "FEV1") {
    throw FevError("not a FEV1 file");
  }
  reader.skip(4);
  reader.skip(12);

  FevFile file;
  file.bank_name = reader.string();

  const auto bank_count = reader.u32();
  file.wave_banks.reserve(bank_count);
  for (std::uint32_t index = 0; index < bank_count; ++index) {
    FevWaveBank bank;
    bank.max_streams = reader.u32();
    bank.streaming_type = reader.u32();
    bank.name = reader.string();
    file.wave_banks.push_back(std::move(bank));
  }

  file.category = read_category(reader);
  file.unparsed_bytes = reader.size() - reader.cursor();
  return file;
}

std::vector<std::byte> canonical_bytes(const FevFile& file) {
  std::vector<std::byte> out;
  append_string(out, file.bank_name);
  append_u32(out, static_cast<std::uint32_t>(file.wave_banks.size()));
  for (const auto& bank : file.wave_banks) {
    append_string(out, bank.name);
    append_u32(out, bank.max_streams);
    append_u32(out, bank.streaming_type);
  }
  append_category(out, file.category);
  return out;
}

std::uint64_t fev_digest(const FevFile& file) {
  dao::hash::Fnv1a64 hasher;
  hasher.add(canonical_bytes(file));
  return hasher.value();
}

}  // namespace dao::audio
