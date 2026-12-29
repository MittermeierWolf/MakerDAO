#include "dao/world/area_objects.hpp"

#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "dao/content/container.hpp"

namespace dao::world {
namespace {

[[nodiscard]] std::optional<std::string> string_field(const gff3::Struct3& value,
                                                      std::string_view label) {
  const auto* field = value.find(label);
  if (field == nullptr) {
    return std::nullopt;
  }
  if (const auto* text = std::get_if<std::string>(&field->value.storage)) {
    return *text;
  }
  return std::nullopt;
}

[[nodiscard]] std::optional<double> number_field(const gff3::Struct3& value,
                                                 std::string_view label) {
  const auto* field = value.find(label);
  if (field == nullptr) {
    return std::nullopt;
  }
  if (const auto* integer = std::get_if<std::int64_t>(&field->value.storage)) {
    return static_cast<double>(*integer);
  }
  if (const auto* real = std::get_if<double>(&field->value.storage)) {
    return *real;
  }
  return std::nullopt;
}

[[nodiscard]] double number_or_zero(const gff3::Struct3& value, std::string_view label) {
  const auto number = number_field(value, label);
  // The oracle writes ``_number(...) or 0.0``, which turns every zero
  // (including -0.0) into positive zero. Keep the same bits for the digest.
  if (!number || *number == 0.0) {
    return 0.0;
  }
  return *number;
}

[[nodiscard]] std::optional<bool> boolean_field(const gff3::Struct3& value,
                                                std::string_view label) {
  const auto number = number_field(value, label);
  if (!number) {
    return std::nullopt;
  }
  return *number != 0.0;
}

[[nodiscard]] std::optional<std::int64_t> integer_field(const gff3::Struct3& value,
                                                        std::string_view label) {
  const auto number = number_field(value, label);
  if (!number) {
    return std::nullopt;
  }
  return static_cast<std::int64_t>(*number);
}

[[nodiscard]] AreaObject read_object(std::string_view kind, const gff3::Struct3& value) {
  AreaObject object;
  object.kind = std::string(kind);
  object.template_resref = string_field(value, "TemplateResRef");
  object.tag = string_field(value, "Tag");
  object.position = {number_or_zero(value, "XPosition"), number_or_zero(value, "YPosition"),
                     number_or_zero(value, "ZPosition")};
  object.orientation = {number_or_zero(value, "XOrientation"),
                        number_or_zero(value, "YOrientation"),
                        number_or_zero(value, "ZOrientation"),
                        number_or_zero(value, "WOrientation")};
  object.active = boolean_field(value, "Active");
  object.initial_state = integer_field(value, "InitialState");
  object.room_id = integer_field(value, "RoomID1");
  object.sound = string_field(value, "Sound");
  if (object.sound.has_value()) {
    object.sound_volume_db = number_field(value, "Volume").value_or(0.0);
    object.sound_pitch = number_field(value, "Pitch").value_or(0.0);
    object.sound_fade_in_ms = number_field(value, "FadeIn");
    object.sound_fade_out_ms = number_field(value, "FadeOut");
    object.sound_max_distance_mult = number_field(value, "MaxDistanceMult");
    object.sound_cone_inside = number_field(value, "ConeInside").value_or(360.0);
    object.sound_cone_outside = number_field(value, "ConeOutside").value_or(360.0);
    object.sound_cone_volume_db = number_field(value, "ConeVolume").value_or(0.0);
    object.sound_priority = integer_field(value, "Priority");
    object.sound_occludable = boolean_field(value, "Occludable");
  }
  object.group = integer_field(value, "Group");
  // Placed rows carry their own TeamId override; an absent field inherits the
  // creature template's TeamId (rats in the larder use 1 and 25 in the ARE).
  if (const auto team = integer_field(value, "TeamId"); team.has_value()) {
    object.team_id = static_cast<std::int32_t>(*team);
  }
  if (const auto* geometry = value.find("Geometry"); geometry != nullptr) {
    if (const auto* points =
            std::get_if<std::vector<gff3::StructPtr>>(&geometry->value.storage);
        points != nullptr) {
      for (const auto& point : *points) {
        if (!point) {
          continue;
        }
        object.geometry.push_back({number_or_zero(*point, "XPoint"),
                                   number_or_zero(*point, "YPoint"),
                                   number_or_zero(*point, "ZPoint")});
      }
    }
  }
  // A placed object may carry its own VarTable; on a trigger these override the ones
  // the template declares, which is how a single .utt serves differently-configured
  // triggers.
  if (const auto* table = value.find("VarTable"); table != nullptr) {
    if (const auto* list = std::get_if<std::vector<gff3::StructPtr>>(&table->value.storage);
        list != nullptr) {
      for (const auto& entry : *list) {
        if (!entry) {
          continue;
        }
        AreaVariable variable;
        variable.name = string_field(*entry, "Name").value_or("");
        variable.type = integer_field(*entry, "Type").value_or(0);
        if (const auto* field = entry->find("Value"); field != nullptr) {
          variable.value = field->value;
        }
        if (!variable.name.empty()) {
          object.variables.push_back(std::move(variable));
        }
      }
    }
  }
  return object;
}

[[nodiscard]] const std::vector<gff3::StructPtr>* list_field(const gff3::Struct3& root,
                                                             std::string_view label,
                                                             bool required) {
  const auto* field = root.find(label);
  if (field == nullptr) {
    return nullptr;
  }
  const auto* list = std::get_if<std::vector<gff3::StructPtr>>(&field->value.storage);
  if (list == nullptr && required) {
    throw AreaObjectsError(std::string(label) + " is not a list");
  }
  return list;
}

}  // namespace

AreaObjects parse_area_objects(const gff3::GFF3File& file,
                               std::optional<std::filesystem::path> path) {
  if (file.header.file_type != "ARE") {
    throw AreaObjectsError("payload is not an ARE file: '" + file.header.file_type + "'");
  }
  if (!file.root) {
    throw AreaObjectsError("ARE payload has no root struct");
  }
  const auto& root = *file.root;

  AreaObjects area;
  area.path = std::move(path);
  area.tag = string_field(root, "Tag");
  area.layout = string_field(root, "Layout");
  area.music_preset = string_field(root, "MusicPreset");
  area.reverb_preset = string_field(root, "ReverbPreset");
  area.no_teleport = boolean_field(root, "NoTeleport");
  area.north = integer_field(root, "North");

  for (std::size_t index = 0; index < kAreaObjectLists.size(); ++index) {
    const auto label = kAreaObjectLists[index];
    const auto kind = kAreaObjectKinds[index];
    const auto* entries = list_field(root, label, true);
    const std::size_t count = entries == nullptr ? 0 : entries->size();
    switch (index) {
      case 0:
        area.counts.creatures = count;
        break;
      case 1:
        area.counts.placeables = count;
        break;
      case 2:
        area.counts.triggers = count;
        break;
      case 3:
        area.counts.waypoints = count;
        break;
      case 4:
        area.counts.sounds = count;
        break;
      default:
        area.counts.stages = count;
        break;
    }
    if (entries == nullptr) {
      continue;
    }
    for (const auto& entry : *entries) {
      if (entry) {
        area.objects.push_back(read_object(kind, *entry));
      }
    }
  }

  if (const auto* table = list_field(root, "VarTable", false)) {
    for (const auto& entry : *table) {
      if (!entry) {
        continue;
      }
      const auto name = string_field(*entry, "Name");
      if (!name) {
        continue;
      }
      AreaVariable variable;
      variable.name = *name;
      variable.type =
          static_cast<std::int64_t>(number_field(*entry, "Type").value_or(0.0));
      if (const auto* field = entry->find("Value")) {
        variable.value = field->value;
      }
      area.variables.push_back(std::move(variable));
    }
  }
  return area;
}

AreaObjects parse_area_objects(std::span<const std::byte> data,
                               std::optional<std::filesystem::path> path) {
  try {
    const auto file = gff3::parse_gff3(data, path ? path->string() : std::string{});
    return parse_area_objects(file, std::move(path));
  } catch (const AreaObjectsError&) {
    throw;
  } catch (const gff3::GFF3Error& error) {
    throw AreaObjectsError(std::string("cannot read ARE payload: ") + error.what());
  }
}

AreaObjects read_area_objects(const std::filesystem::path& path) {
  std::ifstream stream(path, std::ios::binary);
  if (!stream) {
    throw AreaObjectsError("cannot open " + path.string());
  }
  stream.seekg(0, std::ios::end);
  const auto size = stream.tellg();
  if (size < 0) {
    throw AreaObjectsError("cannot size " + path.string());
  }
  stream.seekg(0, std::ios::beg);
  std::vector<std::byte> data(static_cast<std::size_t>(size));
  if (!data.empty()) {
    stream.read(reinterpret_cast<char*>(data.data()),
                static_cast<std::streamsize>(data.size()));
    if (!stream) {
      throw AreaObjectsError("cannot read " + path.string());
    }
  }
  return parse_area_objects(data, path);
}

AreaObjects read_area_objects_from_rim(const std::filesystem::path& container,
                                       std::string_view entry) {
  const auto data = content::read_entry_payload(container, entry);
  return parse_area_objects(data, container);
}

}  // namespace dao::world
