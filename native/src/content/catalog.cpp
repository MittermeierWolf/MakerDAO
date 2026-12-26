#include "dao/content/catalog.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <optional>
#include <stdexcept>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "dao/xml/xml.hpp"

namespace dao::content {
namespace {

namespace fs = std::filesystem;

[[nodiscard]] std::string lower_ascii(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(), [](unsigned char character) {
    return static_cast<char>(std::tolower(character));
  });
  return value;
}

[[nodiscard]] bool is_space(unsigned char character) {
  return character == ' ' || character == '\t' || character == '\r' || character == '\n' ||
         character == '\f' || character == '\v';
}

[[nodiscard]] std::string strip(std::string value) {
  const auto not_space = [](unsigned char character) { return !is_space(character); };
  value.erase(value.begin(), std::find_if(value.begin(), value.end(), not_space));
  value.erase(std::find_if(value.rbegin(), value.rend(), not_space).base(), value.end());
  return value;
}

/// ElementTree strips a ``{namespace}`` prefix; the parser keeps names verbatim.
[[nodiscard]] std::string local_name(std::string_view tag) {
  const auto brace = tag.rfind('}');
  if (brace == std::string_view::npos) {
    return std::string(tag);
  }
  return std::string(tag.substr(brace + 1));
}

[[nodiscard]] std::optional<std::string> attribute(const xml::Node& node, std::string_view name) {
  const auto* value = node.attribute(name);
  if (value == nullptr) {
    return std::nullopt;
  }
  return *value;
}

[[nodiscard]] std::optional<std::int64_t> int_attribute(
    const std::optional<std::string>& value, const fs::path& manifest, std::string_view name,
    std::vector<CatalogDiagnostic>& diagnostics) {
  if (!value || value->empty()) {
    return std::nullopt;
  }
  std::string text = strip(*value);
  bool negative = false;
  std::size_t index = 0;
  if (index < text.size() && (text[index] == '+' || text[index] == '-')) {
    negative = text[index] == '-';
    ++index;
  }
  bool any_digit = false;
  std::int64_t result = 0;
  for (; index < text.size(); ++index) {
    const char character = text[index];
    if (character == '_') {
      continue;
    }
    if (character < '0' || character > '9') {
      diagnostics.push_back(
          {"warning", "invalid integer attribute '" + std::string(name) + "': '" + *value + "'",
           manifest.string(), std::nullopt});
      return std::nullopt;
    }
    any_digit = true;
    const auto digit = static_cast<std::int64_t>(character - '0');
    if (result > (std::numeric_limits<std::int64_t>::max() - digit) / 10) {
      diagnostics.push_back(
          {"warning", "invalid integer attribute '" + std::string(name) + "': '" + *value + "'",
           manifest.string(), std::nullopt});
      return std::nullopt;
    }
    result = result * 10 + digit;
  }
  if (!any_digit) {
    diagnostics.push_back(
        {"warning", "invalid integer attribute '" + std::string(name) + "': '" + *value + "'",
         manifest.string(), std::nullopt});
    return std::nullopt;
  }
  return negative ? -result : result;
}

[[nodiscard]] std::optional<bool> bool_attribute(const std::optional<std::string>& value,
                                                 const fs::path& manifest, std::string_view name,
                                                 std::vector<CatalogDiagnostic>& diagnostics) {
  if (!value || value->empty()) {
    return std::nullopt;
  }
  const auto normalized = lower_ascii(strip(*value));
  if (normalized == "1" || normalized == "true" || normalized == "yes") {
    return true;
  }
  if (normalized == "0" || normalized == "false" || normalized == "no") {
    return false;
  }
  diagnostics.push_back({"warning",
                         "invalid boolean attribute '" + std::string(name) + "': '" + *value + "'",
                         manifest.string(), std::nullopt});
  return std::nullopt;
}

[[nodiscard]] std::optional<std::string> nested_text(const xml::Node& node) {
  const auto text = strip(node.text);
  if (!text.empty()) {
    return text;
  }
  for (const auto& child : node.children) {
    auto found = nested_text(child);
    if (found) {
      return found;
    }
  }
  return std::nullopt;
}

std::string normalize_newlines(std::string value) {
  std::string normalized;
  normalized.reserve(value.size());
  for (std::size_t index = 0; index < value.size(); ++index) {
    if (value[index] == '\r') {
      normalized.push_back('\n');
      if (index + 1 < value.size() && value[index + 1] == '\n') {
        ++index;
      }
    } else {
      normalized.push_back(value[index]);
    }
  }
  return normalized;
}

[[nodiscard]] std::optional<std::string> localized_child(const xml::Node& child) {
  for (const auto& nested : child.children) {
    if (lower_ascii(local_name(nested.name)) != "en-us") {
      continue;
    }
    auto text = nested_text(nested);
    if (text) {
      return normalize_newlines(*text);
    }
  }
  if (const auto* default_text = child.attribute("DefaultText"); default_text != nullptr) {
    if (!default_text->empty()) {
      return normalize_newlines(strip(*default_text));
    }
  }
  auto fallback = nested_text(child);
  return fallback ? std::optional<std::string>(normalize_newlines(*fallback)) : std::nullopt;
}

[[nodiscard]] std::optional<std::string> child_localized_text(const xml::Node& element,
                                                              std::string_view name) {
  for (const auto& child : element.children) {
    if (lower_ascii(local_name(child.name)) != name) {
      continue;
    }
    if (auto found = localized_child(child); found) {
      return found;
    }
  }
  return std::nullopt;
}

[[nodiscard]] std::optional<std::string> title_of(const xml::Node& element) {
  for (const auto& child : element.children) {
    if (lower_ascii(local_name(child.name)) != "title") {
      continue;
    }
    if (const auto* default_text = child.attribute("DefaultText"); default_text != nullptr) {
      if (!default_text->empty()) {
        return strip(*default_text);
      }
    }
    std::optional<std::string> found;
    std::function<void(const xml::Node&)> visit = [&](const xml::Node& node) {
      if (found) {
        return;
      }
      const auto text = strip(node.text);
      if (!text.empty()) {
        found = text;
        return;
      }
      for (const auto& nested : node.children) {
        visit(nested);
        if (found) {
          return;
        }
      }
    };
    for (const auto& nested : child.children) {
      visit(nested);
      if (found) {
        return found;
      }
    }
    return std::nullopt;
  }
  return std::nullopt;
}

void read_file(const fs::path& path, std::string& out) {
  std::ifstream stream(path, std::ios::binary);
  if (!stream) {
    throw std::runtime_error("cannot open " + path.string());
  }
  std::ostringstream buffer;
  buffer << stream.rdbuf();
  out = buffer.str();
}

void process_item(const xml::Node& element, std::string_view local, const fs::path& manifest,
                  std::string_view root_type, ContentCatalog& catalog) {
  const auto kind = local == "offeritem" ? "offer" : "addin";
  const auto uid = strip(attribute(element, "UID").value_or(""));
  const auto name = strip(attribute(element, "Name").value_or(""));
  if (uid.empty() && name.empty()) {
    catalog.diagnostics.push_back(
        {"warning", "item has neither UID nor Name", manifest.string(), std::nullopt});
  }
  if (!root_type.empty() && local != (root_type == "offer" ? "offeritem" : "addinitem")) {
    catalog.diagnostics.push_back(
        {"warning", std::string(local) + " found in " + std::string(root_type) + " manifest",
         manifest.string(), uid.empty() ? std::nullopt : std::optional<std::string>(uid)});
  }

  const auto extended_attribute = attribute(element, "ExtendedModuleUID");
  std::optional<std::string> extended_text;
  if (extended_attribute && !extended_attribute->empty()) {
    extended_text = strip(*extended_attribute);
  }

  ContentItem item;
  item.kind = kind;
  item.manifest = manifest.string();
  item.uid = uid;
  item.name = name;
  item.extended_module_uid = extended_text;
  item.priority =
      int_attribute(attribute(element, "Priority"), manifest, "Priority", catalog.diagnostics);
  item.enabled =
      bool_attribute(attribute(element, "Enabled"), manifest, "Enabled", catalog.diagnostics);
  item.state = int_attribute(attribute(element, "State"), manifest, "State", catalog.diagnostics);
  item.requires_authorization =
      bool_attribute(attribute(element, "RequiresAuthorization"), manifest, "RequiresAuthorization",
                     catalog.diagnostics);
  item.presentation = int_attribute(attribute(element, "Presentation"), manifest, "Presentation",
                                    catalog.diagnostics);
  item.format =
      int_attribute(attribute(element, "Format"), manifest, "Format", catalog.diagnostics);
  item.bioware =
      bool_attribute(attribute(element, "BioWare"), manifest, "BioWare", catalog.diagnostics);
  item.title = title_of(element);
  item.description = child_localized_text(element, "description");
  item.publisher = child_localized_text(element, "publisher");
  item.release_date = child_localized_text(element, "releasedate");
  item.file_size = child_localized_text(element, "size");
  item.version = child_localized_text(element, "version");
  item.game_version = child_localized_text(element, "gameversion");
  item.image = child_localized_text(element, "image");
  if (extended_text && !extended_text->empty()) {
    item.dependencies.push_back(*extended_text);
  }
  catalog.items.push_back(std::move(item));
}

void walk(const xml::Node& node, const fs::path& manifest, std::string_view root_type,
          ContentCatalog& catalog) {
  const auto local = lower_ascii(local_name(node.name));
  if (local == "addinitem" || local == "offeritem") {
    process_item(node, local, manifest, root_type, catalog);
  }
  for (const auto& child : node.children) {
    walk(child, manifest, root_type, catalog);
  }
}

[[nodiscard]] fs::path resolve_root(const fs::path& root) {
  std::error_code error;
  const auto absolute = fs::absolute(root, error);
  if (error) {
    return root;
  }
  const auto canonical = fs::weakly_canonical(absolute, error);
  return error ? absolute : canonical;
}

[[nodiscard]] std::vector<fs::path> manifest_paths(const fs::path& root) {
  std::vector<fs::path> paths;
  for (const auto& name : {"Addins", "Offers"}) {
    const auto directory = root / name;
    std::error_code error;
    if (!fs::is_directory(directory, error)) {
      continue;
    }
    for (fs::directory_iterator iterator(directory, error), end; iterator != end;
         iterator.increment(error)) {
      if (error) {
        error.clear();
        continue;
      }
      const auto candidate = iterator->path() / "manifest.xml";
      if (fs::exists(candidate, error)) {
        paths.push_back(candidate);
      }
    }
  }
  std::sort(paths.begin(), paths.end(), [](const fs::path& left, const fs::path& right) {
    return left.string() < right.string();
  });
  return paths;
}

}  // namespace

std::string ContentItem::effective_id() const {
  if (!uid.empty()) {
    return uid;
  }
  if (!name.empty()) {
    return name;
  }
  return manifest;
}

std::vector<const ContentItem*> ContentCatalog::enabled_items() const {
  std::vector<const ContentItem*> result;
  for (const auto& item : items) {
    if (item.enabled == true) {
      result.push_back(&item);
    }
  }
  return result;
}

std::vector<const ContentItem*> ContentCatalog::ordered_items(bool enabled_only) const {
  std::vector<const ContentItem*> source;
  if (enabled_only) {
    source = enabled_items();
  } else {
    source.reserve(items.size());
    for (const auto& item : items) {
      source.push_back(&item);
    }
  }
  std::stable_sort(source.begin(), source.end(),
                   [](const ContentItem* left, const ContentItem* right) {
                     const bool left_missing = !left->priority.has_value();
                     const bool right_missing = !right->priority.has_value();
                     if (left_missing != right_missing) {
                       return left_missing < right_missing;
                     }
                     const auto left_priority = left->priority.value_or(0);
                     const auto right_priority = right->priority.value_or(0);
                     if (left_priority != right_priority) {
                       return left_priority > right_priority;
                     }
                     if (left->kind != right->kind) {
                       return left->kind < right->kind;
                     }
                     return lower_ascii(left->effective_id()) < lower_ascii(right->effective_id());
                   });
  return source;
}

std::vector<const ContentItem*> ContentCatalog::dependency_order(bool enabled_only) {
  const auto source = ordered_items(enabled_only);
  std::unordered_map<std::string, const ContentItem*> by_id;
  for (const auto* item : source) {
    by_id[item->effective_id()] = item;
  }
  std::unordered_set<std::string> visiting;
  std::unordered_set<std::string> visited;
  std::vector<const ContentItem*> result;

  std::function<void(const ContentItem&)> visit = [&](const ContentItem& item) {
    const auto key = item.effective_id();
    if (visited.count(key) != 0) {
      return;
    }
    if (visiting.count(key) != 0) {
      diagnostics.push_back({"error", "dependency cycle detected", item.manifest, key});
      return;
    }
    visiting.insert(key);
    for (const auto& dependency : item.dependencies) {
      const auto found = by_id.find(dependency);
      if (found != by_id.end() && found->second != nullptr) {
        visit(*found->second);
      }
    }
    visiting.erase(key);
    visited.insert(key);
    result.push_back(&item);
  };

  for (const auto* item : source) {
    visit(*item);
  }
  return result;
}

void parse_manifest(const fs::path& manifest, ContentCatalog& catalog) {
  std::string text;
  try {
    read_file(manifest, text);
  } catch (const std::exception& error) {
    catalog.diagnostics.push_back({"error",
                                   std::string("could not parse manifest: ") + error.what(),
                                   manifest.string(), std::nullopt});
    return;
  }

  xml::Node root;
  try {
    root = xml::parse(text);
  } catch (const std::exception& error) {
    catalog.diagnostics.push_back({"error",
                                   std::string("could not parse manifest: ") + error.what(),
                                   manifest.string(), std::nullopt});
    return;
  }

  const auto root_type = lower_ascii(attribute(root, "Type").value_or(""));
  walk(root, manifest, root_type, catalog);
}

ContentCatalog load_catalog(const fs::path& root) {
  ContentCatalog catalog;
  const auto root_path = resolve_root(root);
  catalog.root = root_path.string();

  std::error_code error;
  if (!fs::is_directory(root_path, error)) {
    catalog.diagnostics.push_back({"error",
                                   "installation root does not exist or is not a directory",
                                   catalog.root, std::nullopt});
    return catalog;
  }

  const auto paths = manifest_paths(root_path);
  if (paths.empty()) {
    catalog.diagnostics.push_back({"warning",
                                   "no Addins/*/manifest.xml or Offers/*/manifest.xml files found",
                                   catalog.root, std::nullopt});
  }
  for (const auto& path : paths) {
    parse_manifest(path, catalog);
  }

  std::unordered_set<std::string> known_ids;
  for (const auto& item : catalog.items) {
    known_ids.insert(item.effective_id());
  }
  for (const auto& item : catalog.items) {
    for (const auto& dependency : item.dependencies) {
      if (known_ids.count(dependency) == 0 && dependency != "Single Player") {
        catalog.diagnostics.push_back({"info", "unknown module dependency: " + dependency,
                                       item.manifest, item.effective_id()});
      }
    }
  }
  return catalog;
}

}  // namespace dao::content
