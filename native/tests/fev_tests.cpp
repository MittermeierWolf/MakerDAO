// Unit tests for the decoded FEV event table (path -> validated wave list).

#include <cstdint>
#include <cstring>
#include <span>
#include <string>
#include <vector>

#include "dao/audio/fev.hpp"
#include "test_support.hpp"

namespace {

void put_u32(std::vector<std::byte>& out, std::uint32_t value) {
  for (std::size_t index = 0; index < 4; ++index) {
    out.push_back(static_cast<std::byte>((value >> (8 * index)) & 0xFF));
  }
}

void put_float(std::vector<std::byte>& out, float value) {
  std::uint32_t raw = 0;
  std::memcpy(&raw, &value, sizeof(raw));
  put_u32(out, raw);
}

void put_string(std::vector<std::byte>& out, const std::string& text) {
  put_u32(out, static_cast<std::uint32_t>(text.size() + 1));
  for (char character : text) {
    out.push_back(static_cast<std::byte>(character));
  }
  out.push_back(std::byte{0});
}

std::vector<std::byte> build_fev(const std::vector<std::string>& banks,
                                 const std::vector<std::byte>& tail) {
  std::vector<std::byte> out;
  for (const char character : std::string("FEV1")) {
    out.push_back(static_cast<std::byte>(character));
  }
  for (int index = 0; index < 12; ++index) {
    out.push_back(std::byte{0});
  }
  put_string(out, "test_bank");
  put_u32(out, static_cast<std::uint32_t>(banks.size()));
  for (const auto& bank : banks) {
    put_u32(out, 4);
    put_u32(out, 2);
    put_string(out, bank);
  }
  put_string(out, "master");
  put_float(out, 1.0F);
  put_float(out, 0.0F);
  for (int index = 0; index < 8; ++index) {
    out.push_back(std::byte{0});
  }
  put_u32(out, 0);
  out.insert(out.end(), tail.begin(), tail.end());
  return out;
}

void put_wave(std::vector<std::byte>& tail, const std::string& wave, const std::string& bank,
              std::uint32_t sample_index, std::uint32_t duration, std::uint32_t volume) {
  put_u32(tail, 0);
  put_u32(tail, volume);
  put_string(tail, wave);
  put_string(tail, bank);
  put_u32(tail, sample_index);
  put_u32(tail, duration);
}

void test_extracts_event_table() {
  std::vector<std::byte> tail;
  put_string(tail, "/bark");
  put_u32(tail, 0);
  put_u32(tail, 2);
  put_wave(tail, "bank/a.wav", "bank", 0, 1200, 100);
  put_wave(tail, "bank/b.wav", "bank", 1, 2400, 80);

  const auto payload = build_fev({"bank"}, tail);
  const std::vector<std::pair<std::string, std::vector<std::string>>> banks{
      {"bank", {"a.wav", "b.wav"}}};
  const auto events = dao::audio::extract_event_table(payload, banks);
  CHECK_MSG(events.size() == 1, "one event extracted");
  if (events.empty()) {
    return;
  }
  CHECK_MSG(events[0].path == "/bark", "event path");
  CHECK_MSG(events[0].waves.size() == 2, "two waves");
  if (events[0].waves.size() == 2) {
    CHECK_MSG(events[0].waves[0].bank == "bank", "wave bank");
    CHECK_MSG(events[0].waves[1].sample_index == 1, "validated sample index");
    CHECK_MSG(events[0].waves[1].duration_ms == 2400, "duration");
    CHECK_MSG(events[0].waves[1].volume == 80, "volume");
  }
  CHECK_MSG(!dao::audio::event_table_bytes(events).empty(), "canonical bytes");
}

void test_rejects_wrong_sample_index() {
  std::vector<std::byte> tail;
  put_string(tail, "/bark");
  put_u32(tail, 0);
  put_u32(tail, 1);
  put_wave(tail, "bank/b.wav", "bank", 0, 1200, 100);
  const auto payload = build_fev({"bank"}, tail);
  const std::vector<std::pair<std::string, std::vector<std::string>>> banks{
      {"bank", {"a.wav", "b.wav"}}};
  const auto events = dao::audio::extract_event_table(payload, banks);
  CHECK_MSG(events.empty(), "wave whose name disagrees with the sample index is rejected");
}

}  // namespace

int main() {
  return dao::test::run("fev events", [] {
    test_extracts_event_table();
    test_rejects_wrong_sample_index();
  });
}
