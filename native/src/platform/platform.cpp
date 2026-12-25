#include "dao/platform/platform.hpp"

#include <cstdlib>
#include <system_error>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace dao::platform {
namespace {

#ifdef _WIN32
[[nodiscard]] std::optional<std::wstring> wide_environment(const wchar_t* name) {
  for (DWORD size = 256; size <= 32768; size *= 2) {
    std::wstring buffer(static_cast<std::size_t>(size), L'\0');
    const DWORD length = GetEnvironmentVariableW(name, buffer.data(), size);
    if (length == 0) {
      return std::nullopt;
    }
    if (length < size) {
      buffer.resize(static_cast<std::size_t>(length));
      return buffer;
    }
  }
  return std::nullopt;
}

[[nodiscard]] std::wstring wide_mode(std::string_view mode) {
  return std::wstring(mode.begin(), mode.end());
}
#else
[[nodiscard]] std::optional<std::string> narrow_environment(const char* name) {
  const char* value = std::getenv(name);
  if (value == nullptr || *value == '\0') {
    return std::nullopt;
  }
  return std::string(value);
}
#endif

}  // namespace

std::filesystem::path executable_path() {
#ifdef _WIN32
  std::wstring buffer(MAX_PATH, L'\0');
  for (;;) {
    const DWORD capacity = static_cast<DWORD>(buffer.size());
    const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), capacity);
    if (length == 0) {
      return {};
    }
    if (length < capacity) {
      buffer.resize(static_cast<std::size_t>(length));
      return std::filesystem::path(buffer);
    }
    if (buffer.size() >= static_cast<std::size_t>(32768)) {
      return {};
    }
    buffer.resize(buffer.size() * 2);
  }
#else
  std::error_code error;
  auto target = std::filesystem::read_symlink("/proc/self/exe", error);
  if (!error && !target.empty()) {
    return target;
  }
  return {};
#endif
}

std::filesystem::path executable_path_from(std::string_view argv0) {
  const auto self = executable_path();
  if (!self.empty()) {
    return self;
  }
  if (argv0.empty()) {
    return {};
  }
  std::error_code error;
  std::filesystem::path candidate(argv0);
  if (candidate.is_relative()) {
    candidate = std::filesystem::absolute(candidate, error);
    if (error) {
      return std::filesystem::path(argv0);
    }
  }
  std::error_code canonical_error;
  const auto canonical = std::filesystem::weakly_canonical(candidate, canonical_error);
  return canonical_error ? candidate : canonical;
}

std::filesystem::path executable_directory() {
  const auto self = executable_path();
  return self.empty() ? std::filesystem::path() : self.parent_path();
}

std::filesystem::path sibling_executable(std::string_view argv0, std::string_view name) {
  const auto self = executable_path_from(argv0);
  const std::filesystem::path base = std::filesystem::path(std::string(name));
  const std::filesystem::path directory =
      self.empty() ? std::filesystem::path() : self.parent_path();
  if (!directory.empty()) {
    std::error_code error;
#ifdef _WIN32
    std::filesystem::path exe_candidate = base;
    if (!exe_candidate.has_extension()) {
      exe_candidate += L".exe";
    }
    const auto exe_path = directory / exe_candidate;
    if (std::filesystem::is_regular_file(exe_path, error)) {
      return exe_path;
    }
#endif
    const auto candidate = directory / base;
    if (std::filesystem::is_regular_file(candidate, error)) {
      return candidate;
    }
  }
  return base;
}

std::optional<std::filesystem::path> home_directory() {
#ifdef _WIN32
  if (const auto profile = wide_environment(L"USERPROFILE"); profile &&
                                                              !profile->empty()) {
    return std::filesystem::path(*profile);
  }
  const auto drive = wide_environment(L"HOMEDRIVE");
  const auto home_path = wide_environment(L"HOMEPATH");
  if (drive && home_path) {
    std::wstring combined = *drive;
    combined += *home_path;
    if (!combined.empty()) {
      return std::filesystem::path(combined);
    }
  }
  return std::nullopt;
#else
  if (const auto home = narrow_environment("HOME")) {
    return std::filesystem::path(*home);
  }
  return std::nullopt;
#endif
}

std::filesystem::path expand_user_path(const std::filesystem::path& path) {
  const auto& text = path.native();
  const auto tilde = static_cast<std::filesystem::path::value_type>('~');
  const auto slash = static_cast<std::filesystem::path::value_type>('/');
  const auto backslash = static_cast<std::filesystem::path::value_type>('\\');
  if (text.empty() || text.front() != tilde) {
    return path;
  }
  if (text.size() > 1 && text[1] != slash && text[1] != backslash) {
    return path;
  }
  const auto home = home_directory();
  if (!home) {
    return path;
  }
  if (text.size() == 1) {
    return *home;
  }
  return *home / std::filesystem::path(text.substr(2));
}

std::FILE* open_file(const std::filesystem::path& path, std::string_view mode) {
#ifdef _WIN32
  const auto mode_text = wide_mode(mode);
  return _wfopen(path.c_str(), mode_text.c_str());
#else
  const std::string mode_text(mode);
  return std::fopen(path.c_str(), mode_text.c_str());
#endif
}

std::int64_t process_id() {
#ifdef _WIN32
  return static_cast<std::int64_t>(GetCurrentProcessId());
#else
  return static_cast<std::int64_t>(getpid());
#endif
}

std::optional<std::string> environment_variable(std::string_view name) {
  const std::string key(name);
  const char* value = std::getenv(key.c_str());
  if (value == nullptr) {
    return std::nullopt;
  }
  return std::string(value);
}

bool set_environment_variable(std::string_view name, std::string_view value) {
  const std::string key(name);
  const std::string text(value);
#ifdef _WIN32
  return _putenv_s(key.c_str(), text.c_str()) == 0;
#else
  return setenv(key.c_str(), text.c_str(), 1) == 0;
#endif
}

bool unset_environment_variable(std::string_view name) {
  const std::string key(name);
#ifdef _WIN32
  return _putenv_s(key.c_str(), "") == 0;
#else
  return unsetenv(key.c_str()) == 0;
#endif
}

std::tm local_time(std::time_t time) {
  std::tm result{};
#ifdef _WIN32
  if (localtime_s(&result, &time) != 0) {
    return {};
  }
#else
  if (localtime_r(&time, &result) == nullptr) {
    return {};
  }
#endif
  return result;
}

}  // namespace dao::platform
