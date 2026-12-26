#include <cstdint>
#include <filesystem>
#include <iostream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

#include "dao/content/catalog.hpp"

namespace fs = std::filesystem;

namespace {

[[nodiscard]] std::string optional_text(const std::optional<std::string>& value) {
  return value ? *value : "<null>";
}

[[nodiscard]] std::string optional_integer(const std::optional<std::int64_t>& value) {
  return value ? std::to_string(*value) : "<null>";
}

[[nodiscard]] std::string optional_boolean(const std::optional<bool>& value) {
  if (!value) {
    return "<null>";
  }
  return *value ? "1" : "0";
}

[[nodiscard]] std::string escaped_text(const std::optional<std::string>& value) {
  if (!value) {
    return "<null>";
  }
  std::string escaped;
  for (const char character : *value) {
    if (character == '\\') {
      escaped += "\\\\";
    } else if (character == '\r') {
      escaped += "\\r";
    } else if (character == '\n') {
      escaped += "\\n";
    } else if (character == '\t') {
      escaped += "\\t";
    } else {
      escaped.push_back(character);
    }
  }
  return escaped;
}

[[nodiscard]] std::string join(const std::vector<std::string>& values) {
  std::string joined;
  for (const auto& value : values) {
    if (!joined.empty()) {
      joined.push_back('|');
    }
    joined += value;
  }
  return joined;
}

}  // namespace

int main(int argc, char** argv) {
  try {
    fs::path root;
    for (int index = 1; index < argc; ++index) {
      const std::string_view argument = argv[index];
      if (argument == "-h" || argument == "--help") {
        std::cout << "usage: dao-content-catalog <root>\n";
        return 0;
      }
      if (argument.starts_with('-')) {
        throw std::runtime_error("unknown option: " + std::string(argument));
      }
      if (!root.empty()) {
        throw std::runtime_error("unexpected argument: " + std::string(argument));
      }
      root = argument;
    }
    if (root.empty()) {
      throw std::runtime_error("missing installation root");
    }
    if (!fs::is_directory(root)) {
      throw std::runtime_error("not a directory: " + root.string());
    }

    auto catalog = dao::content::load_catalog(root);
    const auto root_path = fs::path(catalog.root);
    std::uint64_t addins = 0;
    std::uint64_t offers = 0;
    std::uint64_t enabled = 0;
    for (const auto* item : catalog.dependency_order()) {
      if (item->kind == "addin") {
        ++addins;
      } else if (item->kind == "offer") {
        ++offers;
      }
      if (item->enabled == true) {
        ++enabled;
      }
      std::error_code error;
      auto manifest = fs::path(item->manifest).lexically_relative(root_path);
      if (manifest.empty()) {
        manifest = item->manifest;
      }
      std::ostringstream line;
      line << item->kind << '\t' << item->uid << '\t' << item->name << '\t'
           << optional_text(item->extended_module_uid) << '\t' << optional_integer(item->priority)
           << '\t' << optional_boolean(item->enabled) << '\t' << optional_integer(item->state)
           << '\t' << optional_boolean(item->requires_authorization) << '\t'
           << optional_integer(item->presentation) << '\t' << optional_integer(item->format) << '\t'
           << optional_boolean(item->bioware) << '\t' << optional_text(item->title) << '\t'
           << join(item->dependencies) << '\t' << manifest.generic_string();
      line << static_cast<char>(9) << escaped_text(item->description) << static_cast<char>(9)
           << escaped_text(item->publisher) << static_cast<char>(9)
           << escaped_text(item->release_date) << static_cast<char>(9)
           << escaped_text(item->file_size) << static_cast<char>(9) << escaped_text(item->version)
           << static_cast<char>(9) << escaped_text(item->game_version) << static_cast<char>(9)
           << escaped_text(item->image);
      std::cout << line.str() << '\n';
    }

    std::uint64_t errors = 0;
    std::uint64_t warnings = 0;
    for (const auto& diagnostic : catalog.diagnostics) {
      if (diagnostic.severity == "error") {
        ++errors;
      } else if (diagnostic.severity == "warning") {
        ++warnings;
      }
    }
    std::cerr << "items\t" << catalog.items.size() << '\n';
    std::cerr << "addins\t" << addins << '\n';
    std::cerr << "offers\t" << offers << '\n';
    std::cerr << "enabled\t" << enabled << '\n';
    std::cerr << "diagnostics_errors\t" << errors << '\n';
    std::cerr << "diagnostics_warnings\t" << warnings << '\n';
    return errors == 0 ? 0 : 1;
  } catch (const std::exception& exception) {
    std::cerr << "dao-content-catalog: " << exception.what() << '\n';
    return 2;
  }
}
