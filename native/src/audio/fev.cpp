#include "dao/audio/fev.hpp"

#include <cstdint>
#include <cstring>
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

}  // namespace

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
