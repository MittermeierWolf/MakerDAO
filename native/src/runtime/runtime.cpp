#include "dao/runtime/runtime.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "dao/json/writer.hpp"

namespace dao::runtime {
namespace {

namespace fs = std::filesystem;

[[nodiscard]] double seconds_since(const std::chrono::steady_clock::time_point& started) {
  return std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
}

[[nodiscard]] double round3(double value) { return std::round(value * 1000.0) / 1000.0; }

[[nodiscard]] std::string hex_digest(std::uint64_t value) {
  std::ostringstream text;
  text << std::hex << std::setw(16) << std::setfill('0') << value;
  return text.str();
}

[[nodiscard]] fs::path expand_user(const fs::path& path) {
  const auto text = path.string();
  if (text.empty() || text.front() != '~') {
    return path;
  }
  if (text.size() > 1 && text[1] != '/' && text[1] != '\\') {
    return path;
  }
  const char* home = std::getenv("HOME");
  if (home == nullptr) {
    return path;
  }
  if (text.size() == 1) {
    return fs::path(home);
  }
  return fs::path(home) / text.substr(2);
}

void log_info(std::string_view message) {
  std::cerr << "INFO dao.runtime: " << message << '\n';
}

void log_debug(bool enabled, std::string_view message) {
  if (enabled) {
    std::cerr << "DEBUG dao.runtime: " << message << '\n';
  }
}

[[nodiscard]] std::string latin1_to_utf8(std::string_view value) {
  std::string result;
  result.reserve(value.size() * 2);
  for (const auto raw : value) {
    const auto character = static_cast<unsigned char>(raw);
    if (character < 0x80) {
      result.push_back(static_cast<char>(character));
    } else {
      result.push_back(static_cast<char>(0xC0U | (character >> 6)));
      result.push_back(static_cast<char>(0x80U | (character & 0x3FU)));
    }
  }
  return result;
}

void write_optional_template_text(json::Writer& writer,
                                  const std::optional<std::string>& value) {
  if (value) {
    writer.value(latin1_to_utf8(*value));
  } else {
    writer.null();
  }
}

void write_locstring_summary(json::Writer& writer,
                             const std::optional<gff3::LocString>& value) {
  if (!value) {
    writer.null();
    return;
  }
  writer.begin_object();
  writer.key("total_size");
  writer.value(static_cast<std::int64_t>(value->total_size));
  writer.key("string_ref");
  writer.value(static_cast<std::int64_t>(value->string_ref));
  writer.key("inline_string_count");
  writer.value(static_cast<std::int64_t>(value->strings.size()));
  writer.end_object();
}

void write_talk_string_resolution(json::Writer& writer,
                                  const content::TalkStringResolution& value) {
  writer.begin_object();
  writer.key("string_ref");
  writer.value(static_cast<std::int64_t>(value.string_ref));
  writer.key("status");
  writer.value(value.status);
  writer.key("base_text");
  if (value.base_text) {
    writer.value(*value.base_text);
  } else {
    writer.null();
  }
  writer.key("f_variant_text");
  if (value.f_variant_text) {
    writer.value(*value.f_variant_text);
  } else {
    writer.null();
  }
  writer.key("base_sources");
  writer.begin_array();
  for (const auto& source : value.base_sources) {
    writer.value(source);
  }
  writer.end_array();
  writer.key("f_variant_sources");
  writer.begin_array();
  for (const auto& source : value.f_variant_sources) {
    writer.value(source);
  }
  writer.end_array();
  writer.key("base_conflict");
  writer.value(value.base_conflict);
  writer.key("f_variant_conflict");
  writer.value(value.f_variant_conflict);
  writer.end_object();
}

void write_template_reference_resolution(
    json::Writer& writer, const world::TemplateReferenceResolution& value) {
  writer.begin_object();
  writer.key("field");
  writer.value(value.field);
  writer.key("resref");
  write_optional_template_text(writer, value.resref);
  writer.key("extension");
  writer.value(value.extension);
  writer.key("resource_name");
  write_optional_template_text(writer, value.resource_name);
  writer.key("status");
  writer.value(value.status);
  writer.key("container");
  write_optional_template_text(writer, value.container);
  writer.key("ambiguous");
  writer.value(value.ambiguous);
  writer.key("tied");
  writer.value(value.tied);
  writer.end_object();
}

void write_optional_int(json::Writer& writer, const std::optional<std::int64_t>& value) {
  if (value) {
    writer.value(*value);
  } else {
    writer.null();
  }
}

void write_optional_bool(json::Writer& writer, const std::optional<bool>& value) {
  if (value) {
    writer.value(*value);
  } else {
    writer.null();
  }
}

void write_optional_double(json::Writer& writer, const std::optional<double>& value) {
  if (value) {
    writer.value(*value);
  } else {
    writer.null();
  }
}

void write_optional_vec3(json::Writer& writer, const std::optional<std::array<double, 3>>& value) {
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

void write_optional_vec4(json::Writer& writer, const std::optional<std::array<double, 4>>& value) {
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

void write_gff3_value(json::Writer& writer, const gff3::Value& value);

void write_gff3_struct(json::Writer& writer, const gff3::Struct3& structure) {
  writer.begin_object();
  writer.key("type_id");
  writer.value(static_cast<std::int64_t>(structure.type_id));
  writer.key("index");
  writer.value(static_cast<std::int64_t>(structure.index));
  writer.key("fields");
  writer.begin_object();
  for (const auto& field : structure.fields) {
    writer.key(field.label);
    write_gff3_value(writer, field.value);
  }
  writer.end_object();
  writer.end_object();
}

void write_gff3_value(json::Writer& writer, const gff3::Value& value) {
  if (std::holds_alternative<std::monostate>(value.storage)) {
    writer.null();
    return;
  }
  if (const auto* integer = std::get_if<std::int64_t>(&value.storage)) {
    writer.value(*integer);
    return;
  }
  if (const auto* number = std::get_if<double>(&value.storage)) {
    writer.value(*number);
    return;
  }
  if (const auto* text = std::get_if<std::string>(&value.storage)) {
    writer.value(*text);
    return;
  }
  if (const auto* loc = std::get_if<gff3::LocString>(&value.storage)) {
    writer.begin_object();
    writer.key("total_size");
    writer.value(static_cast<std::int64_t>(loc->total_size));
    writer.key("string_ref");
    writer.value(static_cast<std::int64_t>(loc->string_ref));
    writer.key("strings");
    writer.begin_object();
    for (const auto& [language, content] : loc->strings) {
      writer.key(std::to_string(language));
      writer.value(content);
    }
    writer.end_object();
    writer.end_object();
    return;
  }
  if (const auto* raw = std::get_if<gff3::VoidValue>(&value.storage)) {
    writer.begin_object();
    writer.key("offset");
    writer.value(static_cast<std::int64_t>(raw->offset));
    writer.end_object();
    return;
  }
  if (const auto* structure = std::get_if<gff3::StructPtr>(&value.storage)) {
    if (*structure) {
      write_gff3_struct(writer, **structure);
    } else {
      writer.null();
    }
    return;
  }
  if (const auto* list = std::get_if<std::vector<gff3::StructPtr>>(&value.storage)) {
    writer.begin_array();
    for (const auto& entry : *list) {
      if (entry) {
        write_gff3_struct(writer, *entry);
      } else {
        writer.null();
      }
    }
    writer.end_array();
  }
}

}  // namespace

Runtime::Runtime(RuntimeConfig config) : config_(std::move(config)) {
  const auto expanded = expand_user(config_.root);
  std::error_code error;
  if (!fs::is_directory(expanded, error)) {
    throw RuntimeSetupError("installation root not found: " + expanded.string());
  }
  const auto resolved = fs::canonical(expanded, error);
  if (error) {
    throw RuntimeSetupError("cannot resolve installation root: " + expanded.string());
  }
  config_.root = resolved;
  log_debug(config_.verbose, "runtime root " + config_.root.string());
}

content::ResourceManager& Runtime::resources() {
  if (!resources_) {
    const auto started = std::chrono::steady_clock::now();
    log_debug(config_.verbose, "building resource index for " + config_.root.string());
    content::ResourceManagerOptions options;
    options.language = config_.language;
    options.include_disabled = config_.include_disabled;
    if (!config_.addins.empty()) {
      options.active_addins = std::set<std::string>(config_.addins.begin(),
                                                    config_.addins.end());
    }
    resources_.emplace(config_.root, options);
    timings_["index"] = seconds_since(started);
    std::ostringstream message;
    message << "resource index ready: " << resources_->name_count() << " names in "
            << std::fixed << std::setprecision(2) << timings_["index"] << " s";
    log_info(message.str());
  }
  return *resources_;
}

std::filesystem::path Runtime::campaign_path() const {
  return config_.root / "modules" / "single player" / "singleplayer.cif";
}

const content::CampaignConfig& Runtime::load_campaign(
    std::optional<std::filesystem::path> cif) {
  fs::path path = cif ? *cif : campaign_path();
  if (!path.is_absolute()) {
    path = config_.root / path;
  }
  std::error_code error;
  if (!fs::is_regular_file(path, error)) {
    throw RuntimeSetupError("campaign config not found: " + path.string());
  }
  const auto started = std::chrono::steady_clock::now();
  try {
    campaign_ = content::read_campaign(path);
  } catch (const std::exception& exception) {
    throw RuntimeSetupError(exception.what());
  }
  timings_["campaign"] = seconds_since(started);
  std::ostringstream message;
  message << "campaign " << path.filename().string() << " ready in " << std::fixed
          << std::setprecision(2) << timings_["campaign"] << " s: "
          << campaign_->area_nodes().size() << " areas, entry area '"
          << campaign_->entry_area << "'";
  log_info(message.str());
  return *campaign_;
}

content::AreaPath Runtime::area_path(std::string_view area) const {
  if (!campaign_) {
    throw RuntimeSetupError("load a campaign before resolving area names");
  }
  try {
    return content::locate_area_files(config_.root, *campaign_, area);
  } catch (const content::CampaignError& error) {
    throw RuntimeSetupError(error.what());
  }
}

std::filesystem::path Runtime::area_environment(std::string_view area) const {
  const auto located = area_path(area);
  if (!located.environment || !located.environment_rim) {
    throw RuntimeSetupError("area '" + std::string(area) + "' has no environment");
  }
  std::error_code error;
  if (!fs::is_regular_file(*located.environment_rim, error)) {
    throw RuntimeSetupError("area '" + std::string(area) +
                            "' environment not found: " +
                            located.environment_rim->string());
  }
  return located.environment_rim->parent_path();
}

world::AreaObjects Runtime::load_area_objects(std::string_view area) {
  const auto located = area_path(area);
  std::error_code error;
  if (!located.layout_rim_path || !fs::is_regular_file(*located.layout_rim_path, error)) {
    throw RuntimeSetupError("area '" + std::string(area) + "' has no layout RIM");
  }
  const auto started = std::chrono::steady_clock::now();
  log_info("reading area objects '" + std::string(area) + "' from " +
           located.layout_rim_path->filename().string());
  auto objects = world::read_area_objects_from_rim(*located.layout_rim_path,
                                                   std::string(area) + ".are");
  timings_["objects"] = seconds_since(started);
  std::ostringstream message;
  message << "area '" << area << "' objects ready in " << std::fixed
          << std::setprecision(2) << timings_["objects"] << " s: "
          << objects.objects.size() << " objects (" << objects.counts.creatures
          << " creatures, " << objects.counts.placeables << " placeables)";
  log_info(message.str());
  return objects;
}

world::AreaTemplateBindings Runtime::load_area_object_templates(const world::AreaObjects& area) {
  const auto started = std::chrono::steady_clock::now();
  auto bindings = world::resolve_area_object_templates(area, resources());
  timings_["templates"] = seconds_since(started);
  std::ostringstream message;
  message << "area object templates ready in " << std::fixed << std::setprecision(2)
          << timings_["templates"] << " s: " << bindings.bindings.size() << " bindings, "
          << bindings.templates.size() << " unique templates";
  log_info(message.str());
  return bindings;
}

content::TalkTableSet Runtime::load_talk_tables(
    const std::vector<std::string>& active_offers) {
  if (!campaign_) {
    throw RuntimeSetupError("load a campaign before selecting talk tables");
  }
  if (!config_.language) {
    throw RuntimeSetupError("select a language before resolving talk strings");
  }
  const auto started = std::chrono::steady_clock::now();
  std::optional<std::set<std::string>> active_addins;
  if (!config_.addins.empty()) {
    active_addins.emplace();
    for (const auto& addin : config_.addins) {
      active_addins->insert(addin);
    }
  }
  const std::set<std::string> offers(active_offers.begin(), active_offers.end());
  try {
    auto tables = content::load_runtime_talk_tables(
        config_.root, *campaign_, *config_.language, active_addins,
        config_.include_disabled, offers);
    timings_["talk_tables"] = seconds_since(started);
    std::ostringstream message;
    message << "talk tables ready in " << std::fixed << std::setprecision(2)
            << timings_["talk_tables"] << " s: " << tables.base_tables().size()
            << " base, " << tables.f_variant_tables().size() << " _f, language "
            << tables.language();
    log_info(message.str());
    return tables;
  } catch (const std::exception& error) {
    throw RuntimeSetupError(error.what());
  }
}

world::AreaScene Runtime::load_area_by_name(std::string_view area, bool include_navigation,
                                            bool include_collision) {
  const auto directory = area_environment(area);
  log_info("area '" + std::string(area) + "' maps to environment " +
           directory.filename().string());
  return load_area(directory, include_navigation, include_collision);
}

world::AreaScene Runtime::load_area(const std::filesystem::path& target,
                                    bool include_navigation, bool include_collision) {
  const std::map<std::string, std::vector<content::ResourceCandidate>>* index = nullptr;
  if (include_collision) {
    index = &resources().index();
  }
  const auto started = std::chrono::steady_clock::now();
  log_info("loading area " + target.string());
  world::AreaSceneOptions options;
  options.include_navigation = include_navigation;
  options.include_collision = include_collision;
  options.root = config_.root;
  options.index = index;
  options.max_triangles = config_.max_triangles;
  auto scene = world::load_area_scene(target.string(), options);
  timings_["area"] = seconds_since(started);
  std::ostringstream message;
  message << "area " << scene.environment << " ready in " << std::fixed
          << std::setprecision(2) << timings_["area"] << " s: " << scene.room_count()
          << " rooms, " << scene.model_instances() << " instances, ";
  if (scene.navigation) {
    message << (scene.navigation_cells() ? std::to_string(*scene.navigation_cells()) : "0")
            << " cells navigation, ";
  } else {
    message << "no navigation, ";
  }
  if (scene.collision) {
    message << scene.collision->triangle_count() << " triangles collision";
  } else {
    message << "no collision";
  }
  log_info(message.str());
  return scene;
}

std::string Runtime::describe_json(bool pretty) const {
  json::Writer writer(pretty);
  writer.begin_object();
  writer.key("root");
  writer.value(config_.root.string());
  writer.key("language");
  if (config_.language) {
    writer.value(*config_.language);
  } else {
    writer.null();
  }
  writer.key("addins");
  writer.begin_array();
  for (const auto& addin : config_.addins) {
    writer.value(addin);
  }
  writer.end_array();
  writer.key("include_disabled");
  writer.value(config_.include_disabled);
  writer.key("max_triangles");
  writer.value(static_cast<std::int64_t>(config_.max_triangles));
  writer.key("use_cache");
  writer.value(config_.use_cache);
  writer.key("index_names");
  if (resources_) {
    writer.value(resources_->name_count());
  } else {
    writer.null();
  }
  writer.key("campaign");
  if (campaign_) {
    writer.begin_object();
    writer.key("path");
    writer.value(campaign_->path.string());
    writer.key("areas");
    writer.value(campaign_->area_nodes().size());
    writer.key("entry_area");
    writer.value(campaign_->entry_area);
    writer.end_object();
  } else {
    writer.null();
  }
  writer.key("timings");
  writer.begin_object();
  for (const auto& [stage, seconds] : timings_) {
    writer.key(stage);
    writer.value(round3(seconds));
  }
  writer.end_object();
  writer.end_object();
  return writer.take();
}

std::string area_entry_json(const world::AreaScene& scene,
                            const world::AreaObjects* objects, bool include_rooms,
                            bool pretty, const world::AreaTemplateBindings* templates,
                            const content::TalkTableSet* talk_tables,
                            bool include_references) {
  json::Writer writer(pretty);
  writer.begin_object();
  writer.key("environment");
  writer.value(scene.environment);
  writer.key("directory");
  writer.value(scene.directory.string());
  writer.key("arl");
  writer.value(scene.arl_path.string());
  writer.key("area");
  writer.value(scene.layout.area_name);
  writer.key("layout_name");
  writer.value(scene.layout.layout_name);
  writer.key("start_point");
  writer.value(scene.layout.start_point_name);
  writer.key("skydome_model");
  writer.value(scene.layout.skydome_model);
  writer.key("cutoff_height");
  write_optional_int(writer, scene.layout.cutoff_height);
  writer.key("cutoff_enabled");
  write_optional_bool(writer, scene.layout.cutoff_enabled);
  writer.key("rooms");
  writer.value(scene.room_count());
  writer.key("model_instances");
  writer.value(scene.model_instances());
  writer.key("navigation");
  if (scene.navigation) {
    const auto& grid = *scene.navigation;
    writer.begin_object();
    writer.key("columns");
    write_optional_int(writer, grid.columns);
    writer.key("rows");
    write_optional_int(writer, grid.rows);
    writer.key("cells");
    write_optional_int(writer, scene.navigation_cells());
    writer.key("cell_size");
    write_optional_double(writer, grid.cell_size);
    writer.key("clearance");
    write_optional_double(writer, grid.clearance);
    writer.key("base_position");
    write_optional_vec3(writer, grid.base_position);
    writer.key("normal");
    write_optional_vec3(writer, grid.normal);
    writer.key("data_count");
    writer.value(static_cast<std::int64_t>(grid.data_count));
    writer.key("height_count");
    writer.value(static_cast<std::int64_t>(grid.height_count));
    writer.key("room_id_count");
    writer.value(static_cast<std::int64_t>(grid.room_id_count));
    writer.key("link_count");
    writer.value(static_cast<std::int64_t>(grid.link_count));
    writer.key("link_id_count");
    writer.value(static_cast<std::int64_t>(grid.link_id_count));
    writer.end_object();
  } else {
    writer.null();
  }
  writer.key("collision");
  if (scene.collision) {
    const auto& collision = *scene.collision;
    std::size_t model_triangles = 0;
    for (const auto& instance : collision.models) {
      model_triangles += instance.collision.triangle_count();
    }
    writer.begin_object();
    writer.key("static_triangles");
    writer.value(collision.static_soup ? collision.static_soup->triangle_count() : 0);
    writer.key("model_instances");
    writer.value(collision.models.size());
    writer.key("model_triangles");
    writer.value(model_triangles);
    writer.key("triangles");
    writer.value(collision.triangle_count());
    writer.key("vertices");
    writer.value(collision.vertices());
    writer.key("primitives");
    writer.value(collision.primitive_count());
    writer.key("empty_instances");
    writer.value(collision.empty_instances());
    writer.key("missing");
    writer.begin_array();
    for (const auto& name : collision.missing) {
      writer.value(name);
    }
    writer.end_array();
    writer.key("bounds_min");
    write_optional_vec3(writer, collision.soup.bounds_min);
    writer.key("bounds_max");
    write_optional_vec3(writer, collision.soup.bounds_max);
    writer.end_object();
  } else {
    writer.null();
  }
  if (include_rooms) {
    writer.key("room_list");
    writer.begin_array();
    for (const auto& room : scene.rooms) {
      writer.begin_object();
      writer.key("entry");
      writer.value(room.entry);
      writer.key("position");
      write_optional_vec3(writer, room.position);
      writer.key("orientation");
      write_optional_vec4(writer, room.orientation);
      writer.key("models");
      writer.value(room.models.size());
      writer.end_object();
    }
    writer.end_array();
  }
  if (objects != nullptr) {
    writer.key("objects");
    writer.raw(area_objects_json(*objects, pretty));
  }
  if (templates != nullptr) {
    writer.key("object_templates");
    writer.raw(area_template_bindings_json(*templates, pretty, talk_tables, include_references));
  }
  writer.end_object();
  return writer.take();
}

std::string area_scene_json(const world::AreaScene& scene, bool include_rooms, bool pretty) {
  return area_entry_json(scene, nullptr, include_rooms, pretty, nullptr);
}

std::string area_objects_json(const world::AreaObjects& area, bool pretty) {
  json::Writer writer(pretty);
  writer.begin_object();
  writer.key("path");
  if (area.path) {
    writer.value(area.path->string());
  } else {
    writer.null();
  }
  writer.key("tag");
  if (area.tag) {
    writer.value(*area.tag);
  } else {
    writer.null();
  }
  writer.key("layout");
  if (area.layout) {
    writer.value(*area.layout);
  } else {
    writer.null();
  }
  writer.key("music_preset");
  if (area.music_preset) {
    writer.value(*area.music_preset);
  } else {
    writer.null();
  }
  writer.key("reverb_preset");
  if (area.reverb_preset) {
    writer.value(*area.reverb_preset);
  } else {
    writer.null();
  }
  writer.key("no_teleport");
  write_optional_bool(writer, area.no_teleport);
  writer.key("north");
  write_optional_int(writer, area.north);
  writer.key("counts");
  writer.begin_object();
  writer.key("creature");
  writer.value(area.counts.creatures);
  writer.key("placeable");
  writer.value(area.counts.placeables);
  writer.key("trigger");
  writer.value(area.counts.triggers);
  writer.key("waypoint");
  writer.value(area.counts.waypoints);
  writer.key("sound");
  writer.value(area.counts.sounds);
  writer.key("stage");
  writer.value(area.counts.stages);
  writer.end_object();
  writer.key("object_count");
  writer.value(area.objects.size());
  writer.key("variables");
  writer.begin_array();
  for (const auto& variable : area.variables) {
    writer.begin_object();
    writer.key("name");
    writer.value(variable.name);
    writer.key("type");
    writer.value(variable.type);
    writer.key("value");
    write_gff3_value(writer, variable.value);
    writer.end_object();
  }
  writer.end_array();
  writer.end_object();
  return writer.take();
}

std::string area_template_bindings_json(const world::AreaTemplateBindings& bindings,
                                        bool pretty,
                                        const content::TalkTableSet* talk_tables,
                                        bool include_references) {
  json::Writer writer(pretty);
  writer.begin_object();
  writer.key("binding_count");
  writer.value(static_cast<std::int64_t>(bindings.bindings.size()));
  writer.key("counts");
  writer.begin_object();
  for (const auto& [status, count] : bindings.counts) {
    writer.key(status);
    writer.value(static_cast<std::int64_t>(count));
  }
  writer.end_object();
  writer.key("bindings");
  writer.begin_array();
  for (const auto& binding : bindings.bindings) {
    writer.begin_object();
    writer.key("object_index");
    writer.value(static_cast<std::int64_t>(binding.object_index));
    writer.key("kind");
    writer.value(binding.kind);
    writer.key("template_resref");
    write_optional_template_text(writer, binding.template_resref);
    writer.key("resource_name");
    if (binding.resource_name) {
      writer.value(*binding.resource_name);
    } else {
      writer.null();
    }
    writer.key("status");
    writer.value(binding.status);
    writer.key("container");
    if (binding.container) {
      writer.value(*binding.container);
    } else {
      writer.null();
    }
    writer.key("ambiguous");
    writer.value(binding.ambiguous);
    writer.key("tied");
    writer.value(binding.tied);
    writer.key("template_index");
    if (binding.template_index) {
      writer.value(static_cast<std::int64_t>(*binding.template_index));
    } else {
      writer.null();
    }
    writer.end_object();
  }
  writer.end_array();
  writer.key("templates");
  writer.begin_array();
  for (const auto& resolved : bindings.templates) {
    const auto& value = resolved.value;
    writer.begin_object();
    writer.key("resource_name");
    writer.value(resolved.resource_name);
    writer.key("container");
    writer.value(resolved.container);
    writer.key("ambiguous");
    writer.value(resolved.ambiguous);
    writer.key("tied");
    writer.value(resolved.tied);
    writer.key("file_type");
    writer.value(value.file_type);
    writer.key("version");
    writer.value(value.version);
    writer.key("struct_count");
    writer.value(static_cast<std::int64_t>(value.struct_count));
    writer.key("template_resref");
    write_optional_template_text(writer, value.template_resref);
    writer.key("tag");
    write_optional_template_text(writer, value.tag);
    writer.key("loc_name");
    write_locstring_summary(writer, value.loc_name);
    writer.key("description");
    write_locstring_summary(writer, value.description);
    writer.key("conversation");
    write_optional_template_text(writer, value.conversation);
    writer.key("dialog_resref");
    write_optional_template_text(writer, value.dialog_resref);
    writer.key("event_script");
    write_optional_template_text(writer, value.event_script);
    writer.key("top_level_fields");
    writer.begin_array();
    for (const auto& field : value.root->fields) {
      writer.value(field.label);
    }
    writer.end_array();
    writer.key("digest");
    writer.value(hex_digest(dao::world::template_digest(value)));
    if (talk_tables != nullptr) {
      writer.key("loc_name_resolution");
      if (value.loc_name) {
        write_talk_string_resolution(writer, talk_tables->resolve(value.loc_name->string_ref));
      } else {
        writer.null();
      }
      writer.key("description_resolution");
      if (value.description) {
        write_talk_string_resolution(writer,
                                     talk_tables->resolve(value.description->string_ref));
      } else {
        writer.null();
      }
    }
    if (include_references) {
      writer.key("references");
      writer.begin_object();
      for (const auto& reference : resolved.references) {
        writer.key(reference.field);
        write_template_reference_resolution(writer, reference);
      }
      writer.end_object();
    }
    writer.end_object();
  }
  writer.end_array();
  writer.end_object();
  return writer.take();
}

}  // namespace dao::runtime
