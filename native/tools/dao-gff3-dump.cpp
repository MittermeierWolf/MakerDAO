#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

#include "dao/gff3/gff3.hpp"

namespace {

using dao::gff3::Field3;
using dao::gff3::LocString;
using dao::gff3::Struct3;
using dao::gff3::Value;

void write_json_string(std::ostream& out, std::string_view text) {
  out << '"';
  for (const auto character : text) {
    const auto value = static_cast<unsigned char>(character);
    switch (value) {
      case '"':
        out << "\\\"";
        break;
      case '\\':
        out << "\\\\";
        break;
      case '\n':
        out << "\\n";
        break;
      case '\r':
        out << "\\r";
        break;
      case '\t':
        out << "\\t";
        break;
      default:
        if (value < 0x20) {
          out << "\\u" << std::hex << std::setw(4) << std::setfill('0') << value << std::dec;
        } else {
          out << character;
        }
        break;
    }
  }
  out << '"';
}

void write_value(std::ostream& out, const Value& value);

void write_struct(std::ostream& out, const Struct3& value) {
  out << "{\"__type\": " << value.type_id;
  for (const auto& field : value.fields) {
    out << ", ";
    write_json_string(out, field.label);
    out << ": ";
    write_value(out, field.value);
  }
  out << '}';
}

void write_value(std::ostream& out, const Value& value) {
  using namespace dao::gff3;
  if (const auto* number = std::get_if<std::int64_t>(&value.storage)) {
    out << *number;
  } else if (const auto* real = std::get_if<double>(&value.storage)) {
    out << std::setprecision(17) << *real;
  } else if (const auto* text = std::get_if<std::string>(&value.storage)) {
    write_json_string(out, *text);
  } else if (const auto* loc = std::get_if<LocString>(&value.storage)) {
    out << "{\"total_size\": " << loc->total_size << ", \"string_ref\": " << loc->string_ref
        << ", \"strings\": {";
    bool first = true;
    for (const auto& [language, content] : loc->strings) {
      if (!first) {
        out << ", ";
      }
      first = false;
      write_json_string(out, std::to_string(language));
      out << ": ";
      write_json_string(out, content);
    }
    out << "}}";
  } else if (const auto* raw = std::get_if<VoidValue>(&value.storage)) {
    out << "{\"offset\": " << raw->offset << ", \"bytes\": null}";
  } else if (const auto* child = std::get_if<StructPtr>(&value.storage)) {
    if (*child) {
      write_struct(out, **child);
    } else {
      out << "null";
    }
  } else if (const auto* list = std::get_if<std::vector<StructPtr>>(&value.storage)) {
    out << '[';
    bool first = true;
    for (const auto& entry : *list) {
      if (!first) {
        out << ", ";
      }
      first = false;
      if (entry) {
        write_struct(out, *entry);
      } else {
        out << "null";
      }
    }
    out << ']';
  } else {
    out << "null";
  }
}

void print_usage(std::ostream& out) {
  out << "usage: dao-gff3-dump <file> [--summary]\n";
}

}  // namespace

int main(int argc, char** argv) {
  try {
    std::filesystem::path path;
    bool summary = false;
    for (int index = 1; index < argc; ++index) {
      const std::string_view argument = argv[index];
      if (argument == "--summary") {
        summary = true;
      } else if (argument == "-h" || argument == "--help") {
        print_usage(std::cout);
        return 0;
      } else if (argument.starts_with('-')) {
        throw std::runtime_error("unknown option: " + std::string(argument));
      } else if (path.empty()) {
        path = argument;
      } else {
        throw std::runtime_error("unexpected argument: " + std::string(argument));
      }
    }
    if (path.empty()) {
      print_usage(std::cerr);
      return 2;
    }

    const auto file = dao::gff3::read_gff3(path);
    if (summary) {
      std::cout << "file_type\t" << file.header.file_type << '\n';
      std::cout << "version\t" << file.header.version << '\n';
      std::cout << "structs\t" << file.struct_count << '\n';
      std::cout << "fields\t" << file.header.field_count << '\n';
      std::cout << "labels\t" << file.header.label_count << '\n';
      return 0;
    }

    std::ostringstream out;
    out << "{\"file_type\": ";
    write_json_string(out, file.header.file_type);
    out << ", \"version\": ";
    write_json_string(out, file.header.version);
    out << ", \"structs\": " << file.struct_count;
    out << ", \"fields\": " << file.header.field_count;
    out << ", \"labels\": " << file.header.label_count;
    out << ", \"root\": ";
    if (file.root) {
      write_struct(out, *file.root);
    } else {
      out << "null";
    }
    out << "}\n";
    std::cout << out.str();
    return 0;
  } catch (const std::exception& exception) {
    std::cerr << "dao-gff3-dump: " << exception.what() << '\n';
    return 2;
  }
}
