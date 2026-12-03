#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "dao/content/talk_table.hpp"
#include "dao/json/writer.hpp"

namespace fs = std::filesystem;
using dao::content::TalkTable;

namespace {

[[nodiscard]] std::string hex_digest(std::uint64_t value) {
  std::ostringstream text;
  text << std::hex << std::setw(16) << std::setfill('0') << value;
  return text.str();
}

[[nodiscard]] std::size_t empty_text_entries(const TalkTable& table) {
  std::size_t count = 0;
  for (const auto& entry : table.entries) {
    if (entry.text.empty()) {
      ++count;
    }
  }
  return count;
}

void write_summary(dao::json::Writer& writer, const TalkTable& table) {
  writer.begin_object();
  writer.key("path");
  writer.value(table.path.string());
  writer.key("entry_count");
  writer.value(static_cast<std::int64_t>(table.entries.size()));
  writer.key("unique_ids");
  writer.value(static_cast<std::int64_t>(table.unique_ids()));
  writer.key("duplicate_ids");
  writer.begin_array();
  for (const auto string_id : table.duplicate_ids()) {
    writer.value(static_cast<std::int64_t>(string_id));
  }
  writer.end_array();
  writer.key("empty_text_entries");
  writer.value(static_cast<std::int64_t>(empty_text_entries(table)));
  writer.key("digest");
  writer.value(hex_digest(dao::content::digest(table)));
  writer.end_object();
}

void write_entries(dao::json::Writer& writer, const TalkTable& table) {
  writer.key("entries");
  writer.begin_array();
  for (const auto& entry : table.entries) {
    writer.begin_object();
    writer.key("id");
    writer.value(static_cast<std::int64_t>(entry.string_id));
    writer.key("text");
    writer.value(entry.text);
    writer.end_object();
  }
  writer.end_array();
}

[[nodiscard]] int scan_directory(const fs::path& root, bool verbose) {
  const auto started = std::chrono::steady_clock::now();
  std::vector<fs::path> files;
  std::error_code error;
  for (auto iterator = fs::recursive_directory_iterator(
           root, fs::directory_options::skip_permission_denied, error);
       iterator != fs::recursive_directory_iterator(); iterator.increment(error)) {
    if (error) {
      error.clear();
      continue;
    }
    if (iterator->is_regular_file(error) && iterator->path().extension() == ".tlk") {
      files.push_back(iterator->path());
    }
  }

  const auto label_of = [&root](const fs::path& path) {
    return path.lexically_relative(root).generic_string();
  };
  std::sort(files.begin(), files.end(), [&label_of](const fs::path& left, const fs::path& right) {
    return label_of(left) < label_of(right);
  });

  std::uint64_t total_entries = 0;
  std::uint64_t errors = 0;
  for (const auto& path : files) {
    const auto label = label_of(path);
    try {
      const auto table = dao::content::read_talk_table(path);
      total_entries += table.entries.size();
      std::cout << label << '\t' << table.entries.size() << '\t' << table.unique_ids()
                << '\t' << hex_digest(dao::content::digest(table)) << '\n';
    } catch (const std::exception& exception) {
      ++errors;
      if (verbose) {
        std::cerr << label << ": " << exception.what() << '\n';
      }
    }
  }

  const auto seconds =
      std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
  std::cerr << "files\t" << files.size() << '\n'
            << "entries\t" << total_entries << '\n'
            << "errors\t" << errors << '\n'
            << "seconds\t" << std::fixed << std::setprecision(2) << seconds << '\n';
  return errors == 0 ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
  try {
    fs::path path;
    bool summary = false;
    bool entries = false;
    std::optional<std::uint32_t> lookup;
    bool pretty = false;
    bool verbose = false;
    for (int index = 1; index < argc; ++index) {
      const std::string_view argument = argv[index];
      if (argument == "-h" || argument == "--help") {
        std::cout << "usage: dao-talk-table <file-or-root> [--summary] [--entries] "
                     "[--id <n>] [--pretty] [-v]\n";
        return 0;
      }
      if (argument == "--summary") {
        summary = true;
      } else if (argument == "--entries") {
        entries = true;
      } else if (argument == "--id") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--id requires a value");
        }
        lookup = static_cast<std::uint32_t>(std::stoul(argv[++index]));
      } else if (argument == "--pretty") {
        pretty = true;
      } else if (argument == "-v" || argument == "--verbose") {
        verbose = true;
      } else if (argument.starts_with('-')) {
        throw std::runtime_error("unknown option: " + std::string(argument));
      } else if (path.empty()) {
        path = argument;
      } else {
        throw std::runtime_error("unexpected argument: " + std::string(argument));
      }
    }
    if (path.empty()) {
      throw std::runtime_error("missing talk table path");
    }

    std::error_code error;
    if (fs::is_directory(path, error)) {
      if (summary || entries || lookup) {
        throw std::runtime_error("--summary/--entries/--id require a single file");
      }
      return scan_directory(path, verbose);
    }
    if (!fs::is_regular_file(path, error)) {
      throw std::runtime_error("not a file or directory: " + path.string());
    }

    const auto table = dao::content::read_talk_table(path);
    dao::json::Writer writer(pretty);
    if (lookup) {
      const auto text = table.lookup(*lookup);
      writer.begin_object();
      writer.key("id");
      writer.value(static_cast<std::int64_t>(*lookup));
      writer.key("found");
      writer.value(text.has_value());
      writer.key("text");
      if (text) {
        writer.value(*text);
      } else {
        writer.null();
      }
      writer.end_object();
    } else if (summary) {
      write_summary(writer, table);
    } else {
      writer.begin_object();
      writer.key("path");
      writer.value(table.path.string());
      writer.key("entry_count");
      writer.value(static_cast<std::int64_t>(table.entries.size()));
      writer.key("unique_ids");
      writer.value(static_cast<std::int64_t>(table.unique_ids()));
      writer.key("duplicate_ids");
      writer.begin_array();
      for (const auto string_id : table.duplicate_ids()) {
        writer.value(static_cast<std::int64_t>(string_id));
      }
      writer.end_array();
      writer.key("empty_text_entries");
      writer.value(static_cast<std::int64_t>(empty_text_entries(table)));
      writer.key("digest");
      writer.value(hex_digest(dao::content::digest(table)));
      if (entries) {
        write_entries(writer, table);
      }
      writer.end_object();
    }
    std::cout << writer.take() << '\n';
    return 0;
  } catch (const std::exception& exception) {
    std::cerr << "dao-talk-table: " << exception.what() << '\n';
    return 2;
  }
}
