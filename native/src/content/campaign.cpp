#include "dao/content/campaign.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace dao::content {
namespace {

namespace fs = std::filesystem;
using gff4::FieldValue4;
using gff4::Struct4;
using gff4::Value4;
using gff4::ValueKind;

[[nodiscard]] std::string strip_nul(std::string value) {
  while (!value.empty() && value.back() == '\0') {
    value.pop_back();
  }
  return value;
}

[[nodiscard]] const FieldValue4* present(const Struct4& structure, std::uint32_t label) {
  const auto* field = structure.get(label);
  if (field == nullptr || field->value.is_none()) {
    return nullptr;
  }
  return field;
}

[[nodiscard]] std::string text_or_empty(const Value4* value) {
  if (value == nullptr || value->kind != ValueKind::text) {
    return {};
  }
  return strip_nul(value->text);
}

[[nodiscard]] std::string text_field(const Struct4& structure, std::uint32_t label) {
  const auto* field = present(structure, label);
  return field == nullptr ? std::string{} : text_or_empty(&field->value);
}

[[nodiscard]] std::optional<std::array<double, 3>> vec3_field(const Struct4& structure,
                                                             std::uint32_t label) {
  const auto* field = present(structure, label);
  if (field == nullptr || field->value.kind != ValueKind::numbers ||
      field->value.numbers.size() < 3) {
    return std::nullopt;
  }
  return std::array<double, 3>{field->value.numbers[0], field->value.numbers[1],
                               field->value.numbers[2]};
}

[[nodiscard]] std::vector<std::string> string_list(const Struct4& structure,
                                                   std::uint32_t label) {
  std::vector<std::string> result;
  const auto* field = present(structure, label);
  if (field == nullptr || field->value.kind != ValueKind::list) {
    return result;
  }
  for (const auto& entry : field->value.list) {
    if (entry.kind != ValueKind::text) {
      continue;
    }
    auto text = strip_nul(entry.text);
    if (!text.empty()) {
      result.push_back(std::move(text));
    }
  }
  return result;
}

[[nodiscard]] RimNode read_rim_node(const Struct4& structure) {
  RimNode node;
  const auto rims = string_list(structure, kRimTreeRimList);
  node.tag = text_field(structure, kRimTreeNodeTag);
  node.area = text_field(structure, kRimTreeNodeResRef);
  if (rims.size() > 0) {
    node.environment = rims[0];
  }
  if (rims.size() > 1) {
    node.rim = rims[1];
  }
  if (const auto* children = present(structure, kRimTreeChildList);
      children != nullptr && children->value.kind == ValueKind::list) {
    for (const auto& child : children->value.list) {
      if (child.kind == ValueKind::struct_value && child.structure) {
        node.children.push_back(read_rim_node(*child.structure));
      }
    }
  }
  return node;
}

[[nodiscard]] std::optional<CampaignVariable> read_variable(const Struct4& structure) {
  auto name = text_field(structure, kScriptVarName);
  if (name.empty()) {
    return std::nullopt;
  }
  CampaignVariable variable;
  variable.name = std::move(name);
  if (const auto* type = present(structure, kScriptVarType)) {
    if (type->value.kind == ValueKind::integer) {
      variable.type = type->value.integer;
    } else if (type->value.kind == ValueKind::number &&
               std::isfinite(type->value.number)) {
      variable.type = static_cast<std::int64_t>(type->value.number);
    }
  }
  if (const auto* generic = present(structure, kScriptVarValue);
      generic != nullptr && generic->value.kind == ValueKind::struct_value &&
      generic->value.structure) {
    const auto& fields = generic->value.structure->fields;
    if (!fields.empty()) {
      variable.value = fields.front().value;
      if (variable.value.kind == ValueKind::text) {
        variable.value.text = strip_nul(variable.value.text);
      }
    }
  }
  if (variable.type == kVarTypeVoid) {
    variable.value = Value4{};
  }
  return variable;
}

[[nodiscard]] char fold_char(char character) noexcept {
  const auto value = static_cast<unsigned char>(character);
  if (value >= 'A' && value <= 'Z') {
    return static_cast<char>(value - 'A' + 'a');
  }
  return character;
}

[[nodiscard]] std::string fold_ascii(std::string_view text) {
  std::string result(text);
  std::transform(result.begin(), result.end(), result.begin(), fold_char);
  return result;
}

// Small streaming JSON writer so the tool and the comparer share one shape.
class JsonWriter {
 public:
  explicit JsonWriter(bool pretty) : pretty_(pretty) {}

  [[nodiscard]] std::string take() { return std::move(out_); }

  void begin_object() { open('{'); }
  void end_object() { close('}'); }
  void begin_array() { open('['); }
  void end_array() { close(']'); }

  void key(std::string_view name) {
    before_item();
    write_quoted(name);
    out_ += pretty_ ? ": " : ":";
    after_key_ = true;
  }

  void value(std::string_view text) {
    before_item();
    write_quoted(text);
  }

  void value(std::int64_t number) {
    before_item();
    out_ += std::to_string(number);
  }

  void value(std::size_t number) {
    before_item();
    out_ += std::to_string(number);
  }

  void value(bool flag) {
    before_item();
    out_ += flag ? "true" : "false";
  }

  void value(double number) {
    before_item();
    out_ += format_double(number);
  }

  void null() {
    before_item();
    out_ += "null";
  }

 private:
  void open(char bracket) {
    before_item();
    out_ += bracket;
    stack_.push_back(0);
  }

  void close(char bracket) {
    const bool had_items = !stack_.empty() && stack_.back() > 0;
    if (!stack_.empty()) {
      stack_.pop_back();
    }
    if (pretty_ && had_items) {
      out_ += '\n';
      indent(stack_.size());
    }
    out_ += bracket;
  }

  void before_item() {
    if (after_key_) {
      after_key_ = false;
      return;
    }
    if (stack_.empty()) {
      return;
    }
    if (stack_.back() > 0) {
      out_ += ',';
    }
    ++stack_.back();
    if (pretty_) {
      out_ += '\n';
      indent(stack_.size());
    }
  }

  void indent(std::size_t depth) { out_.append(depth * 2, ' '); }

  void write_quoted(std::string_view text) {
    out_ += '"';
    for (const char character : text) {
      switch (character) {
        case '"':
          out_ += "\\\"";
          break;
        case '\\':
          out_ += "\\\\";
          break;
        case '\b':
          out_ += "\\b";
          break;
        case '\f':
          out_ += "\\f";
          break;
        case '\n':
          out_ += "\\n";
          break;
        case '\r':
          out_ += "\\r";
          break;
        case '\t':
          out_ += "\\t";
          break;
        default:
          if (static_cast<unsigned char>(character) < 0x20) {
            constexpr char digits[] = "0123456789abcdef";
            const auto value = static_cast<unsigned char>(character);
            out_ += "\\u00";
            out_ += digits[(value >> 4) & 0x0F];
            out_ += digits[value & 0x0F];
          } else {
            out_ += character;
          }
          break;
      }
    }
    out_ += '"';
  }

  [[nodiscard]] static std::string format_double(double number) {
    if (std::isnan(number)) {
      return "NaN";
    }
    if (std::isinf(number)) {
      return number < 0 ? "-Infinity" : "Infinity";
    }
    std::array<char, 64> buffer{};
    const auto result = std::to_chars(buffer.data(), buffer.data() + buffer.size(), number);
    if (result.ec != std::errc{}) {
      return "null";
    }
    std::string text(buffer.data(), result.ptr);
    if (text.find('.') == std::string::npos && text.find('e') == std::string::npos &&
        text.find('E') == std::string::npos) {
      text += ".0";
    }
    return text;
  }

  std::string out_;
  std::vector<std::size_t> stack_;
  bool pretty_ = false;
  bool after_key_ = false;
};

void write_value(JsonWriter& writer, const Value4& value);

void write_numbers(JsonWriter& writer, const std::vector<double>& numbers) {
  writer.begin_array();
  for (const double number : numbers) {
    writer.value(number);
  }
  writer.end_array();
}

void write_value(JsonWriter& writer, const Value4& value) {
  switch (value.kind) {
    case ValueKind::none:
      writer.null();
      return;
    case ValueKind::integer:
      writer.value(value.integer);
      return;
    case ValueKind::number:
      writer.value(value.number);
      return;
    case ValueKind::text:
      writer.value(strip_nul(value.text));
      return;
    case ValueKind::tlk:
      writer.begin_object();
      writer.key("strref");
      writer.value(static_cast<std::int64_t>(value.strref));
      writer.key("text");
      writer.value(strip_nul(value.text));
      writer.end_object();
      return;
    case ValueKind::numbers:
      write_numbers(writer, value.numbers);
      return;
    case ValueKind::struct_value:
      // Campaign variables unwrap one field; a nested struct is not part of
      // the documented CIF shape and has no JSON representation.
      writer.null();
      return;
    case ValueKind::list:
      writer.begin_array();
      for (const auto& entry : value.list) {
        write_value(writer, entry);
      }
      writer.end_array();
      return;
  }
}

void write_optional_text(JsonWriter& writer, const std::optional<std::string>& value) {
  if (value) {
    writer.value(*value);
  } else {
    writer.null();
  }
}

void write_optional_vec3(JsonWriter& writer, const std::optional<std::array<double, 3>>& value) {
  if (!value) {
    writer.null();
    return;
  }
  writer.begin_array();
  for (const double component : *value) {
    writer.value(component);
  }
  writer.end_array();
}

void write_node(JsonWriter& writer, const RimNode& node) {
  writer.begin_object();
  writer.key("tag");
  writer.value(node.tag);
  writer.key("area");
  writer.value(node.area);
  writer.key("environment");
  write_optional_text(writer, node.environment);
  writer.key("rim");
  write_optional_text(writer, node.rim);
  writer.key("children");
  writer.begin_array();
  for (const auto& child : node.children) {
    write_node(writer, child);
  }
  writer.end_array();
  writer.end_object();
}

void write_string_map(JsonWriter& writer, const std::map<std::string, std::string>& values) {
  writer.begin_object();
  for (const auto& [key, value] : values) {
    writer.key(key);
    writer.value(value);
  }
  writer.end_object();
}

void write_string_list(JsonWriter& writer, const std::vector<std::string>& values) {
  writer.begin_array();
  for (const auto& value : values) {
    writer.value(value);
  }
  writer.end_array();
}

}  // namespace

std::string CampaignVariable::kind() const {
  switch (type) {
    case kVarTypeInt:
      return "int";
    case kVarTypeFloat:
      return "float";
    case kVarTypeString:
      return "string";
    case kVarTypeVoid:
      return "void";
    case kVarTypeResource:
      return "resource";
    default:
      return "unknown_" + std::to_string(type);
  }
}

void RimNode::walk(const std::function<void(const RimNode&)>& visit) const {
  visit(*this);
  for (const auto& child : children) {
    child.walk(visit);
  }
}

std::vector<const RimNode*> CampaignConfig::area_nodes() const {
  std::vector<const RimNode*> areas;
  if (!rim_root) {
    return areas;
  }
  rim_root->walk([&areas](const RimNode& node) {
    if (node.is_area()) {
      areas.push_back(&node);
    }
  });
  return areas;
}

std::map<std::string, const RimNode*> CampaignConfig::area_map() const {
  std::map<std::string, const RimNode*> areas;
  for (const auto* node : area_nodes()) {
    areas[node->area] = node;
  }
  return areas;
}

std::map<std::string, const CampaignVariable*> CampaignConfig::variable_map() const {
  std::map<std::string, const CampaignVariable*> index;
  for (const auto& variable : variables) {
    index[variable.name] = &variable;
  }
  return index;
}

CampaignConfig read_campaign(const std::filesystem::path& path) {
  CampaignConfig config;
  config.path = path;
  config.document = gff4::read_gff4(path);
  if (config.document.header.file_type != "CIF ") {
    throw CampaignError("not a CIF file: '" + config.document.header.file_type + "'");
  }
  if (config.document.header.type_version != "V0.1") {
    throw CampaignError("unsupported CIF version: '" +
                        config.document.header.type_version + "'");
  }
  if (!config.document.top_level) {
    throw CampaignError("CIF has no top-level struct");
  }
  const auto& top = *config.document.top_level;

  if (const auto* root = present(top, kRimTreeRoot);
      root != nullptr && root->value.kind == ValueKind::struct_value &&
      root->value.structure) {
    config.rim_root = read_rim_node(*root->value.structure);
  }

  if (const auto* table = present(top, kScriptVarTable);
      table != nullptr && table->value.kind == ValueKind::list) {
    for (const auto& item : table->value.list) {
      if (item.kind == ValueKind::struct_value && item.structure) {
        if (auto variable = read_variable(*item.structure)) {
          config.variables.push_back(std::move(*variable));
        }
      }
    }
  }

  config.entry_area = text_field(top, kEntryArea);
  config.entry_area_list = text_field(top, kEntryAreaList);
  config.entry_script = text_field(top, kEntryScript);
  config.entry_client_script = text_field(top, kEntryClientScript);
  config.entry_position = vec3_field(top, kEntryPosition);
  config.entry_orientation = vec3_field(top, kEntryOrientation);
  for (const auto& labels : kLocalizedLabels) {
    config.display_names[std::string(labels.language)] =
        text_field(top, labels.display_name);
    config.descriptions[std::string(labels.language)] =
        text_field(top, labels.description);
  }
  config.packages = string_list(top, kPackagesList);
  return config;
}

std::optional<std::filesystem::path> resolve_path_ci(const std::filesystem::path& base,
                                                     std::span<const std::string> parts) {
  fs::path current = base;
  for (const auto& part : parts) {
    const auto candidate = current / part;
    std::error_code error;
    if (fs::exists(candidate, error)) {
      current = candidate;
      continue;
    }
    if (!fs::is_directory(current, error)) {
      return std::nullopt;
    }
    const auto folded = fold_ascii(part);
    bool found = false;
    for (fs::directory_iterator iterator(
             current, fs::directory_options::skip_permission_denied, error);
         iterator != fs::directory_iterator(); iterator.increment(error)) {
      if (error) {
        break;
      }
      if (fold_ascii(iterator->path().filename().string()) == folded) {
        current = iterator->path();
        found = true;
        break;
      }
    }
    if (!found) {
      return std::nullopt;
    }
  }
  return current;
}

AreaPath locate_area_files(const std::filesystem::path& root, const CampaignConfig& config,
                           std::string_view area) {
  const auto nodes = config.area_map();
  const auto found = nodes.find(std::string(area));
  if (found == nodes.end()) {
    throw CampaignError("area not present in the campaign: '" + std::string(area) + "'");
  }
  const auto& node = *found->second;

  AreaPath result;
  result.area = node.area;
  result.environment = node.environment;
  result.layout_rim = node.rim;
  if (node.environment) {
    const std::vector<std::string> parts = {"packages", "core", "env", *node.environment,
                                            *node.environment + ".rim"};
    if (auto resolved = resolve_path_ci(root, parts)) {
      result.environment_rim = *resolved;
    } else {
      result.environment_rim =
          root / "packages" / "core" / "env" / *node.environment /
          (*node.environment + ".rim");
    }
  }
  if (node.rim) {
    const std::vector<std::string> parts = {"data", *node.rim + ".rim"};
    if (auto resolved = resolve_path_ci(config.module_directory(), parts)) {
      result.layout_rim_path = *resolved;
    } else {
      result.layout_rim_path = config.module_directory() / "data" / (*node.rim + ".rim");
    }
  }
  return result;
}

AreaValidation validate_areas(const std::filesystem::path& root,
                              const CampaignConfig& config) {
  AreaValidation validation;
  std::set<std::string> missing_environment;
  std::set<std::string> missing_layout;
  for (const auto* node : config.area_nodes()) {
    ++validation.areas;
    if (node->environment) {
      const auto expected = *node->environment + ".rim";
      const std::vector<std::string> parts = {"packages", "core", "env", *node->environment,
                                              expected};
      const auto resolved = resolve_path_ci(root, parts);
      if (!resolved) {
        missing_environment.insert(*node->environment);
      } else if (resolved->filename().string() != expected ||
                 resolved->parent_path().filename().string() != *node->environment) {
        validation.case_matches.push_back(
            CaseMatch{"environment", *node->environment, resolved->string()});
      }
    }
    if (node->rim) {
      const auto expected = *node->rim + ".rim";
      const std::vector<std::string> parts = {"data", expected};
      const auto resolved = resolve_path_ci(config.module_directory(), parts);
      if (!resolved) {
        missing_layout.insert(*node->rim);
      } else if (resolved->filename().string() != expected) {
        validation.case_matches.push_back(
            CaseMatch{"layout", *node->rim, resolved->string()});
      }
    }
  }
  validation.missing_environment.assign(missing_environment.begin(),
                                        missing_environment.end());
  validation.missing_layout.assign(missing_layout.begin(), missing_layout.end());
  return validation;
}

CampaignSummary summarize(const CampaignConfig& config) {
  CampaignSummary summary;
  summary.entry_area = config.entry_area;
  summary.entry_script = config.entry_script;
  if (const auto found = config.display_names.find("en-us");
      found != config.display_names.end()) {
    summary.display_name_en_us = found->second;
  }
  summary.variables = config.variables.size();
  if (config.rim_root) {
    std::size_t nodes = 0;
    config.rim_root->walk([&nodes](const RimNode&) { ++nodes; });
    summary.rim_nodes = nodes;
  }
  const auto areas = config.area_nodes();
  summary.areas = areas.size();
  std::set<std::string> environments;
  std::set<std::string> layout_rims;
  for (const auto* node : areas) {
    if (node->environment) {
      environments.insert(*node->environment);
    }
    if (node->rim) {
      layout_rims.insert(*node->rim);
    }
  }
  summary.environments = environments.size();
  summary.layout_rims = layout_rims.size();
  summary.packages = config.packages;
  return summary;
}

std::string campaign_json(const CampaignConfig& config, bool pretty) {
  JsonWriter writer(pretty);
  writer.begin_object();
  writer.key("path");
  writer.value(config.path.string());
  writer.key("module_directory");
  writer.value(config.module_directory().string());
  writer.key("entry_area");
  writer.value(config.entry_area);
  writer.key("entry_area_list");
  writer.value(config.entry_area_list);
  writer.key("entry_script");
  writer.value(config.entry_script);
  writer.key("entry_client_script");
  writer.value(config.entry_client_script);
  writer.key("entry_position");
  write_optional_vec3(writer, config.entry_position);
  writer.key("entry_orientation");
  write_optional_vec3(writer, config.entry_orientation);
  writer.key("display_names");
  write_string_map(writer, config.display_names);
  writer.key("descriptions");
  write_string_map(writer, config.descriptions);
  writer.key("packages");
  write_string_list(writer, config.packages);
  writer.key("variables");
  writer.begin_array();
  for (const auto& variable : config.variables) {
    writer.begin_object();
    writer.key("name");
    writer.value(variable.name);
    writer.key("type");
    writer.value(variable.kind());
    writer.key("value");
    write_value(writer, variable.value);
    writer.end_object();
  }
  writer.end_array();
  writer.key("rim_root");
  if (config.rim_root) {
    write_node(writer, *config.rim_root);
  } else {
    writer.null();
  }
  writer.end_object();
  return writer.take();
}

std::string summary_json(const CampaignSummary& summary, bool pretty) {
  JsonWriter writer(pretty);
  writer.begin_object();
  writer.key("entry_area");
  writer.value(summary.entry_area);
  writer.key("entry_script");
  writer.value(summary.entry_script);
  writer.key("display_name_en_us");
  writer.value(summary.display_name_en_us);
  writer.key("variables");
  writer.value(summary.variables);
  writer.key("rim_nodes");
  writer.value(summary.rim_nodes);
  writer.key("areas");
  writer.value(summary.areas);
  writer.key("environments");
  writer.value(summary.environments);
  writer.key("layout_rims");
  writer.value(summary.layout_rims);
  writer.key("packages");
  write_string_list(writer, summary.packages);
  writer.end_object();
  return writer.take();
}

std::string validation_json(const AreaValidation& validation, bool pretty) {
  JsonWriter writer(pretty);
  writer.begin_object();
  writer.key("areas");
  writer.value(validation.areas);
  writer.key("missing_environment");
  write_string_list(writer, validation.missing_environment);
  writer.key("missing_layout");
  write_string_list(writer, validation.missing_layout);
  writer.key("case_matches");
  writer.begin_array();
  for (const auto& match : validation.case_matches) {
    writer.begin_object();
    writer.key("kind");
    writer.value(match.kind);
    writer.key("reference");
    writer.value(match.reference);
    writer.key("path");
    writer.value(match.path);
    writer.end_object();
  }
  writer.end_array();
  writer.end_object();
  return writer.take();
}

}  // namespace dao::content
