#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "dao/platform/platform.hpp"

namespace {

int failures = 0;

void check(bool condition, const char* message) {
  if (!condition) {
    std::cerr << "platform test failed: " << message << '\n';
    ++failures;
  }
}

void restore_environment(std::string_view name, std::optional<std::string> previous) {
  if (previous) {
    static_cast<void>(dao::platform::set_environment_variable(name, *previous));
  } else {
    static_cast<void>(dao::platform::unset_environment_variable(name));
  }
}

}  // namespace

int main(int argc, char** argv) {
  using namespace dao::platform;
  const auto self = executable_path();
  check(!self.empty(), "executable_path is resolved");
  check(std::filesystem::is_regular_file(self), "executable_path is a regular file");
  check(self.parent_path() == executable_directory(),
        "executable_directory is the executable parent");
  if (argc > 0 && argv[0] != nullptr) {
    const auto from_argv = executable_path_from(argv[0]);
    check(!from_argv.empty(), "executable_path_from(argv0) is resolved");
    const auto sibling = sibling_executable(argv[0], self.filename().string());
    check(std::filesystem::is_regular_file(sibling),
          "sibling_executable finds the current executable");
    check(std::filesystem::equivalent(sibling, self),
          "sibling_executable points at the current executable");
  }
  check(process_id() > 0, "process_id is positive");

  if (const auto home = home_directory(); home && !home->empty()) {
    check(expand_user_path("~") == *home, "~ expands to home_directory");
    check(expand_user_path("~/child") == *home / "child",
          "~ child expands under home_directory");
  }
  check(expand_user_path("relative/path") == std::filesystem::path("relative/path"),
        "relative path without ~ is unchanged");
  check(expand_user_path("/absolute") == std::filesystem::path("/absolute"),
        "absolute path is unchanged");

  const std::string variable =
      "DAO_PLATFORM_TEST_" + std::to_string(static_cast<long long>(process_id()));
  const auto previous = environment_variable(variable);
  check(set_environment_variable(variable, "platform-value"),
        "environment variable can be set");
  const auto set_value = environment_variable(variable);
  check(set_value && *set_value == "platform-value",
        "environment variable reads back");
  check(unset_environment_variable(variable), "environment variable can be unset");
  check(!environment_variable(variable), "unset environment variable is absent");
  restore_environment(variable, previous);

  std::error_code error;
  const auto directory =
      std::filesystem::temp_directory_path() /
      ("dao_platform_tests_" + std::to_string(static_cast<long long>(process_id())));
  std::filesystem::remove_all(directory, error);
  std::filesystem::create_directories(directory, error);
  const auto file_path = directory / "payload.bin";
  const std::vector<unsigned char> expected = {0, 1, 2, 127, 128, 255};
  if (std::FILE* file = open_file(file_path, "wb"); file != nullptr) {
    const auto written = std::fwrite(expected.data(), 1, expected.size(), file);
    std::fclose(file);
    check(written == expected.size(), "open_file writes the payload");
  } else {
    check(false, "open_file can create a file");
  }
  if (std::FILE* file = open_file(file_path, "rb"); file != nullptr) {
    std::vector<unsigned char> actual(expected.size(), 0);
    const auto read = std::fread(actual.data(), 1, actual.size(), file);
    std::fclose(file);
    check(read == expected.size() && actual == expected,
          "open_file reads the payload back");
  } else {
    check(false, "open_file can reopen a file");
  }
  std::filesystem::remove_all(directory, error);

  const auto epoch = local_time(std::time_t{0});
  check(epoch.tm_year >= 69 && epoch.tm_year <= 70 && epoch.tm_mon >= 0 &&
            epoch.tm_mon <= 11 && epoch.tm_mday >= 1 && epoch.tm_mday <= 31,
        "local_time converts the epoch");

  if (failures != 0) {
    std::cerr << failures << " platform test failure(s)\n";
    return 1;
  }
  std::cout << "platform tests passed\n";
  return 0;
}
