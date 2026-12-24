#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>

#include "dao/hash/fnv1a.hpp"
#include "dao/world/dialog.hpp"

using dao::world::canonical_dialog;
using dao::world::DialogFile;
using dao::world::DialogLine;
using dao::world::digest_dialog;

namespace {

#define CHECK(condition)                                                                        \
  do {                                                                                          \
    if (!(condition)) {                                                                         \
      throw std::runtime_error(std::string(__FILE__) + ":" + std::to_string(__LINE__) +         \
                               ": check failed: " #condition);                                   \
    }                                                                                           \
  } while (false)

[[nodiscard]] DialogLine line(std::string speaker = "OWNER", std::string listener = "PLAYER",
                              std::int64_t strref = 100, std::string text = "",
                              std::vector<int> links = {1, 2}, std::array<int, 5> flags = {}) {
  DialogLine value;
  value.speaker = std::move(speaker);
  value.listener = std::move(listener);
  value.strref = strref;
  value.text = std::move(text);
  value.links = std::move(links);
  value.flags = flags;
  return value;
}

void test_canonical_format() {
  DialogFile dialog;
  dialog.name = "alistair_main";
  dialog.roots = {0};
  dialog.lines = {line()};
  const std::string expected =
      std::string("alistair_main") + '\x1f' + "0" + '\x1f' + "" + '\x1f' + "-1" + '\x1f' +
      "1" + '\x1f' + "" + '\x1f' + "0" + '\x1f' +
      "OWNER|PLAYER|100|1,2|0,0,0,0,0|0|||0|0||||0||0|1|||-1|1||0|0|0|NTRY";
  CHECK(canonical_dialog(dialog) == expected);
}

void test_digest_excludes_text() {
  DialogFile a;
  a.name = "x";
  a.roots = {0};
  a.lines = {line("OWNER", "PLAYER", 100, "hello")};
  DialogFile b = a;
  b.lines = {line("OWNER", "PLAYER", 100, "goodbye")};
  CHECK(digest_dialog(a) == digest_dialog(b));
}

void test_digest_tracks_structure() {
  DialogFile base;
  base.name = "x";
  base.roots = {0};
  base.lines = {line("OWNER", "PLAYER", 1, "", {0})};
  DialogFile other_ref = base;
  other_ref.lines = {line("OWNER", "PLAYER", 2, "", {0})};
  DialogFile other_link = base;
  other_link.lines = {line("OWNER", "PLAYER", 1, "", {1})};
  CHECK(digest_dialog(base) != digest_dialog(other_ref));
  CHECK(digest_dialog(base) != digest_dialog(other_link));
}

void test_stage_token() {
  DialogFile dialog;
  dialog.name = "x";
  dialog.roots = {};
  DialogLine staged = line();
  staged.has_stage = true;
  staged.sound = "s.dlb";
  staged.stage = "s.stg";
  staged.actor_count = 3;
  staged.imap_count = 2;
  dialog.lines = {staged};
  const std::string expected =
      std::string("x") + '\x1f' + "" + '\x1f' + "" + '\x1f' + "-1" + '\x1f' + "1" + '\x1f' +
      "" + '\x1f' + "0" + '\x1f' +
      "OWNER|PLAYER|100|1,2|0,0,0,0,0|1|s.dlb|s.stg|3|2||||0||0|1|||-1|1||0|0|0|NTRY";
  CHECK(canonical_dialog(dialog) == expected);
}

void test_fnv_reference() {
  dao::hash::Fnv1a64 empty;
  CHECK(empty.value() == 0xCBF29CE484222325ULL);
  dao::hash::Fnv1a64 a;
  a.add("a");
  CHECK(a.value() == 0xAF63DC4C8601EC8CULL);
}

}  // namespace

int main() {
  try {
    test_canonical_format();
    test_digest_excludes_text();
    test_digest_tracks_structure();
    test_stage_token();
    test_fnv_reference();
    std::cout << "dialog tests passed\n";
    return 0;
  } catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
