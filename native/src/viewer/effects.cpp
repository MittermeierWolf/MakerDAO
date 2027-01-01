// effects viewer module implementation.
#include "viewer/effects.hpp"
#include "viewer/common.hpp"

namespace dao::viewer {
[[nodiscard]] std::string trimmed_text(const std::string& text) {
  std::size_t end = text.find('\0');
  if (end == std::string::npos) {
    end = text.size();
  }
  while (end > 0 && (text[end - 1] == ' ' || text[end - 1] == '\t' ||
                     text[end - 1] == '\r' || text[end - 1] == '\n')) {
    --end;
  }
  return text.substr(0, end);
}

[[nodiscard]] float fx_number(const dao::gff4::FieldValue4* field, float fallback) {
  if (field == nullptr) {
    return fallback;
  }
  if (field->value.kind == dao::gff4::ValueKind::integer) {
    return static_cast<float>(field->value.integer);
  }
  if (field->value.kind == dao::gff4::ValueKind::number) {
    return static_cast<float>(field->value.number);
  }
  return fallback;
}

[[nodiscard]] std::array<float, 4> fx_vector4(const dao::gff4::FieldValue4* field,
                                              std::array<float, 4> fallback) {
  if (field == nullptr || field->value.numbers.size() < 4) {
    return fallback;
  }
  return {static_cast<float>(field->value.numbers[0]),
          static_cast<float>(field->value.numbers[1]),
          static_cast<float>(field->value.numbers[2]),
          static_cast<float>(field->value.numbers[3])};
}

[[nodiscard]] std::array<float, 3> fx_vector3(const dao::gff4::FieldValue4* field,
                                              std::array<float, 3> fallback) {
  if (field == nullptr || field->value.numbers.size() < 3) {
    return fallback;
  }
  return {static_cast<float>(field->value.numbers[0]),
          static_cast<float>(field->value.numbers[1]),
          static_cast<float>(field->value.numbers[2])};
}

void read_fx_curve(const dao::gff4::Struct4& amap, FxEmitterDef& emitter) {
  const auto* entries = amap.get(6999);
  if (entries == nullptr || entries->value.kind != dao::gff4::ValueKind::struct_value ||
      !entries->value.structure) {
    return;
  }
  for (const auto& child : entries->value.structure->fields) {
    if (child.value.kind != dao::gff4::ValueKind::struct_value ||
        !child.value.structure) {
      continue;
    }
    const auto& key = *child.value.structure;
    FxCurveKey curve;
    curve.time = fx_number(key.get(6040), 0.0F);
    curve.scale_y = fx_number(key.get(6041), 1.0F);
    curve.scale_x = fx_number(key.get(6042), 1.0F);
    const auto color = fx_vector4(key.get(6043), {1.0F, 1.0F, 1.0F, 1.0F});
    curve.r = color[0];
    curve.g = color[1];
    curve.b = color[2];
    curve.a = color[3];
    emitter.keys.push_back(curve);
  }
}

void parse_fx_emitter(const dao::gff4::Struct4& structure, FxEmitterDef& emitter) {
  if (const auto* name_field = structure.get(6000);
      name_field != nullptr && name_field->value.kind == dao::gff4::ValueKind::text) {
    emitter.name = trimmed_text(name_field->value.text);
  }
  emitter.particle_count =
      std::max(1, static_cast<int>(std::lround(fx_number(structure.get(6011), 1.0F))));
  emitter.lifetime = std::max(0.05F, fx_number(structure.get(6013), 1.0F));
  emitter.base_width = std::max(0.01F, fx_number(structure.get(6280), 1.0F));
  emitter.base_height = std::max(0.01F, fx_number(structure.get(6281), 1.0F));
  emitter.color = fx_vector4(structure.get(6279), {1.0F, 1.0F, 1.0F, 1.0F});
  emitter.fps = std::max(0.0F, fx_number(structure.get(6180), 0.0F));
  emitter.sheet_rows =
      std::max(1, static_cast<int>(std::lround(fx_number(structure.get(6181), 1.0F))));
  emitter.sheet_cols =
      std::max(1, static_cast<int>(std::lround(fx_number(structure.get(6182), 1.0F))));
  const auto* extra = structure.get(6999);
  if (extra == nullptr || extra->value.kind != dao::gff4::ValueKind::struct_value ||
      !extra->value.structure) {
    return;
  }
  for (const auto& child_field : extra->value.structure->fields) {
    if (child_field.value.kind != dao::gff4::ValueKind::struct_value ||
        !child_field.value.structure) {
      continue;
    }
    const auto& child = *child_field.value.structure;
    if (const auto* translation = child.get(6047); translation != nullptr) {
      emitter.offset = fx_vector3(translation, {0.0F, 0.0F, 0.0F});
    }
    if (const auto* rotation = child.get(6048); rotation != nullptr) {
      const auto quat = fx_vector4(rotation, {0.0F, 0.0F, 0.0F, 1.0F});
      const float length = std::sqrt(quat[0] * quat[0] + quat[1] * quat[1] +
                                     quat[2] * quat[2] + quat[3] * quat[3]);
      if (length > 1e-5F) {
        emitter.rotation = {quat[0] / length, quat[1] / length, quat[2] / length,
                            quat[3] / length};
      }
    }
    if (child.get(6285) != nullptr) {
      emitter.spawn_radius = std::max(0.0F, fx_number(child.get(6286), 0.0F));
      emitter.spawn_height = std::max(0.0F, fx_number(child.get(6287), 0.0F));
    }
    if (child.get(6039) != nullptr) {
      read_fx_curve(child, emitter);
    }
  }
}

void collect_fx_emitters(const dao::gff4::Struct4& structure,
                         std::vector<FxEmitterDef>& out) {
  const auto* model_field = structure.get(6001);
  const auto* mal_field = structure.get(6002);
  if (model_field != nullptr && model_field->value.kind == dao::gff4::ValueKind::text) {
    FxEmitterDef emitter;
    emitter.model = trimmed_text(model_field->value.text);
    if (mal_field != nullptr && mal_field->value.kind == dao::gff4::ValueKind::text) {
      emitter.material_library = trimmed_text(mal_field->value.text);
    }
    parse_fx_emitter(structure, emitter);
    if (!emitter.model.empty()) {
      out.push_back(std::move(emitter));
    }
    return;
  }
  for (const auto& field : structure.fields) {
    if (field.value.kind == dao::gff4::ValueKind::struct_value && field.value.structure) {
      collect_fx_emitters(*field.value.structure, out);
    } else if (field.value.kind == dao::gff4::ValueKind::list) {
      for (const auto& item : field.value.list) {
        if (item.kind == dao::gff4::ValueKind::struct_value && item.structure) {
          collect_fx_emitters(*item.structure, out);
        }
      }
    }
  }
}

[[nodiscard]] std::array<float, 3> fx_transform_point(
    const Mat4& matrix, const std::array<float, 3>& point) {
  return {matrix.m[0] * point[0] + matrix.m[4] * point[1] + matrix.m[8] * point[2] +
              matrix.m[12],
          matrix.m[1] * point[0] + matrix.m[5] * point[1] + matrix.m[9] * point[2] +
              matrix.m[13],
          matrix.m[2] * point[0] + matrix.m[6] * point[1] + matrix.m[10] * point[2] +
              matrix.m[14]};
}

[[nodiscard]] std::array<float, 3> fx_transform_direction(
    const Mat4& matrix, const std::array<float, 3>& direction) {
  return {matrix.m[0] * direction[0] + matrix.m[4] * direction[1] +
              matrix.m[8] * direction[2],
          matrix.m[1] * direction[0] + matrix.m[5] * direction[1] +
              matrix.m[9] * direction[2],
          matrix.m[2] * direction[0] + matrix.m[6] * direction[1] +
              matrix.m[10] * direction[2]};
}

[[nodiscard]] std::array<float, 3> fx_normalise(std::array<float, 3> value) {
  const float length =
      std::sqrt(value[0] * value[0] + value[1] * value[1] + value[2] * value[2]);
  if (length > 1e-6F) {
    value[0] /= length;
    value[1] /= length;
    value[2] /= length;
  }
  return value;
}

[[nodiscard]] std::array<float, 3> fx_rotate(const std::array<float, 4>& quat,
                                             const std::array<float, 3>& value) {
  const std::array<float, 3> q{quat[0], quat[1], quat[2]};
  const float w = quat[3];
  const std::array<float, 3> cross1{q[1] * value[2] - q[2] * value[1],
                                    q[2] * value[0] - q[0] * value[2],
                                    q[0] * value[1] - q[1] * value[0]};
  const std::array<float, 3> cross2{q[1] * cross1[2] - q[2] * cross1[1],
                                    q[2] * cross1[0] - q[0] * cross1[2],
                                    q[0] * cross1[1] - q[1] * cross1[0]};
  return {value[0] + 2.0F * (w * cross1[0] + cross2[0]),
          value[1] + 2.0F * (w * cross1[1] + cross2[1]),
          value[2] + 2.0F * (w * cross1[2] + cross2[2])};
}

[[nodiscard]] float fx_hash01(std::uint32_t seed) {
  seed ^= seed << 13;
  seed ^= seed >> 17;
  seed ^= seed << 5;
  return static_cast<float>(seed & 0x00FFFFFFU) / 16777216.0F;
}

[[nodiscard]] SkySettings read_sky_settings(const std::filesystem::path& path) {
  SkySettings settings;
  std::ifstream input(path, std::ios::binary);
  if (!input) {
    return settings;
  }
  std::vector<char> bytes((std::istreambuf_iterator<char>(input)),
                          std::istreambuf_iterator<char>());
  if (bytes.size() < 16) {
    return settings;
  }
  dao::gff4::LabelSet labels{3122, 3148, 3149, 3025, 3150, 3152, 22500};
  for (const std::uint32_t label : {22519u, 22520u, 22521u, 22522u, 22523u, 22524u, 22525u,
                                    22526u, 22527u, 22528u, 22529u, 22530u, 22531u, 22532u,
                                    22533u, 22534u, 22535u}) {
    labels.insert(label);
  }
  try {
    const auto document = dao::gff4::parse_gff4_selected(
        std::as_bytes(std::span(bytes.data(), bytes.size())), &labels, {}, path.string());
    if (!document.top_level) {
      return settings;
    }
    if (const auto* field = document.top_level->get(3025);
        field != nullptr && field->value.kind == dao::gff4::ValueKind::text) {
      settings.skydome_model = trimmed_text(field->value.text);
    }
    settings.sun_direction = fx_vector3(document.top_level->get(3150), settings.sun_direction);
    settings.sun_color = fx_vector3(document.top_level->get(3152), settings.sun_color);
    settings.sun_color_char = fx_vector3(document.top_level->get(3149), settings.sun_color);
    if (const auto* field = document.top_level->get(3122)) {
      if (field->value.kind == dao::gff4::ValueKind::integer) {
        settings.is_chunk = field->value.integer != 0;
      } else if (field->value.kind == dao::gff4::ValueKind::number) {
        settings.is_chunk = field->value.number != 0.0;
      }
    }
    if (const auto* field = document.top_level->get(3148)) {
      if (field->value.kind == dao::gff4::ValueKind::integer) {
        settings.sun_can_be_occluded = field->value.integer != 0;
      } else if (field->value.kind == dao::gff4::ValueKind::number) {
        settings.sun_can_be_occluded = field->value.number != 0.0;
      }
    }
    if (const auto* atmo_field = document.top_level->get(22500);
        atmo_field != nullptr && atmo_field->value.structure) {
      const auto& atmo = *atmo_field->value.structure;
      const auto field_number = [&](std::uint32_t label, double fallback) {
        const auto* field = atmo.get(label);
        if (field == nullptr) {
          return fallback;
        }
        if (!field->value.numbers.empty()) {
          return field->value.numbers.front();
        }
        return field->value.number;
      };
      const auto field_vector3 = [&](std::uint32_t label, std::array<float, 3> fallback) {
        const auto* field = atmo.get(label);
        if (field == nullptr || field->value.numbers.size() < 3) {
          return fallback;
        }
        return std::array<float, 3>{static_cast<float>(field->value.numbers[0]),
                                    static_cast<float>(field->value.numbers[1]),
                                    static_cast<float>(field->value.numbers[2])};
      };
      settings.fog_color = field_vector3(22529, settings.fog_color);
      settings.fog_intensity = static_cast<float>(field_number(22530, 0.0));
      settings.fog_cap = static_cast<float>(field_number(22531, 1.0));
      settings.fog_tactical_multiplier = static_cast<float>(field_number(22535, 0.0));
    }
  } catch (const std::exception&) {
    settings = SkySettings{};
  }
  return settings;
}

}  // namespace dao::viewer
