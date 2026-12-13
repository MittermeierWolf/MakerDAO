// The C++ script.ldf reader, pinned to the same digest the Python oracle produces.

#include <cstdint>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string>

#include "dao/content/script_ldf.hpp"

namespace {

using dao::content::ldf_digest;
using dao::content::parse_script_ldf;
using dao::content::ScriptLdfError;

#define CHECK(condition)                                                                        \
  do {                                                                                          \
    if (!(condition)) {                                                                         \
      throw std::runtime_error(std::string(__FILE__) + ":" + std::to_string(__LINE__) +         \
                               ": check failed: " #condition);                                   \
    }                                                                                           \
  } while (false)

constexpr std::string_view kSample =
    "int Foo( int a, int b ) = 63;\n"
    "int Bar (object o) = 726;\n"
    "int Foo(int a, int b) = 64;\n"
    "// int Commented() = 1;\n";

void test_declarations_parse_with_and_without_space_before_the_paren() {
  const auto actions = parse_script_ldf(kSample);
  CHECK(actions.size() == 3);
  CHECK(actions.count(63) == 1);
  CHECK(actions.count(64) == 1);
  CHECK(actions.count(726) == 1);
  CHECK(actions.count(1) == 0);  // the commented line is not a declaration
  CHECK(actions.at(726).signature() == "int Bar(object o)");
  CHECK(actions.at(63).signature() == "int Foo(int a, int b)");
  CHECK(actions.at(63).parameters.size() == 2);
  // Same value the Python oracle produces for this text.
  CHECK(ldf_digest(actions) == 0xC1AA861E52D1BCF4ULL);
}

void test_later_declarations_win() {
  const auto actions = parse_script_ldf("int A() = 5;\nfloat A() = 5;\n");
  CHECK(actions.size() == 1);
  CHECK(actions.at(5).return_type == "float");
}

void test_empty_input_is_an_error() {
  bool thrown = false;
  try {
    (void)parse_script_ldf("// nothing here\n");
  } catch (const ScriptLdfError&) {
    thrown = true;
  }
  CHECK(thrown);
}

void test_merge_keeps_the_primary_definition() {
  const auto primary = parse_script_ldf("int A() = 5;\n");
  const auto secondary = parse_script_ldf("float A() = 5;\nint B() = 6;\n");
  const auto merged = dao::content::merge_definitions(primary, secondary);
  CHECK(merged.size() == 2);
  CHECK(merged.at(5).return_type == "int");
  CHECK(merged.at(6).name == "B");
}

}  // namespace

int main() {
  try {
    test_declarations_parse_with_and_without_space_before_the_paren();
    test_later_declarations_win();
    test_empty_input_is_an_error();
    test_merge_keeps_the_primary_definition();
    std::cout << "script-ldf: 4 checks passed\n";
    return 0;
  } catch (const std::exception& error) {
    std::cerr << "script-ldf: " << error.what() << "\n";
    return 1;
  }
}
