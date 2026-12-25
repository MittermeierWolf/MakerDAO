#pragma once

#include <cstdint>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

/// Small OS boundary for path and process assumptions that otherwise drift
/// toward one platform. Linux is the primary build; Windows x86_64 is the
/// next target (MSVC). Keep platform-specific headers out of callers.
namespace dao::platform {

/// Resolve this running executable from the OS. On Linux this reads
/// /proc/self/exe; on Windows it calls GetModuleFileNameW. Returns an empty
/// path when the OS cannot answer.
[[nodiscard]] std::filesystem::path executable_path();

/// executable_path(), falling back to argv[0] (made absolute) if the OS query
/// fails and argv0 is non-empty.
[[nodiscard]] std::filesystem::path executable_path_from(std::string_view argv0);

/// Parent directory of executable_path(), or empty if unresolved.
[[nodiscard]] std::filesystem::path executable_directory();

/// Look for `name` next to this executable (or argv0 fallback), then fall back
/// to the bare name so PATH resolution still works. On Windows a sibling is
/// tried with the ".exe" suffix before the bare name.
[[nodiscard]] std::filesystem::path sibling_executable(std::string_view argv0,
                                                       std::string_view name);

/// User's home directory from USERPROFILE / HOMEDRIVE+HOMEPATH (Windows) or
/// HOME (POSIX). Returns empty when no variable is set.
[[nodiscard]] std::optional<std::filesystem::path> home_directory();

/// Expand a leading "~", "~/..." or "~\\..." component against home_directory().
/// Other paths are returned unchanged.
[[nodiscard]] std::filesystem::path expand_user_path(const std::filesystem::path& path);

/// Open a file by std::filesystem::path. On Windows this uses the wide path
/// (_wfopen), so non-ASCII install/save directories work; on POSIX it is fopen.
[[nodiscard]] std::FILE* open_file(const std::filesystem::path& path,
                                   std::string_view mode);

/// Current process id (POSIX getpid, Windows GetCurrentProcessId).
[[nodiscard]] std::int64_t process_id();

/// Narrow (ASCII) environment variable helpers. `set`/`unset` wrap setenv on
/// POSIX and _putenv_s on Windows.
[[nodiscard]] std::optional<std::string> environment_variable(std::string_view name);
[[nodiscard]] bool set_environment_variable(std::string_view name,
                                            std::string_view value);
[[nodiscard]] bool unset_environment_variable(std::string_view name);

/// Portable localtime: localtime_r on POSIX, localtime_s on Windows. Returns a
/// zero-initialised tm on failure.
[[nodiscard]] std::tm local_time(std::time_t time);

}  // namespace dao::platform
