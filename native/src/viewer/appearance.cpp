// appearance viewer module implementation.
#include "viewer/appearance.hpp"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <limits>
#include <map>
#include <set>
#include <memory>
#include <string>
#include <thread>
#include <vector>
#include "viewer/common.hpp"

namespace dao::viewer {
namespace {
/// Run a per-row pixel pass in parallel. The face bake was ~15 ms of tight
/// single-threaded pixel loops on every skin/makeup slider tick; splitting rows
/// across cores brings it into the frame budget with deterministic output.
template <typename Fn>
void parallel_rows(int height, Fn&& fn) {
  if (height <= 0) {
    return;
  }
  unsigned threads = std::thread::hardware_concurrency();
  if (threads == 0) {
    threads = 4;
  }
  threads = std::clamp(threads, 1U, 8U);
  if (height < 128 || threads <= 1) {
    for (int y = 0; y < height; ++y) {
      fn(y);
    }
    return;
  }
  const int band = (height + static_cast<int>(threads) - 1) / static_cast<int>(threads);
  std::vector<std::thread> workers;
  workers.reserve(threads);
  for (unsigned worker = 0; worker < threads; ++worker) {
    const int begin = static_cast<int>(worker) * band;
    const int end = std::min(height, begin + band);
    if (begin >= end) {
      break;
    }
    workers.emplace_back([&, begin, end]() {
      for (int y = begin; y < end; ++y) {
        fn(y);
      }
    });
  }
  for (auto& worker : workers) {
    worker.join();
  }
}
/// Decoded DDS cache for the appearance shading layers (age map, stubble mask,
/// tattoo mask, face detail normal). Reading/decoding each DDS from the ERF
/// cost ~3-5 ms per bake/normal rebuild; entries are immutable and shared by
/// pointer (bounded LRU so slider exploration cannot grow without limit).
[[nodiscard]] std::shared_ptr<dao::render::Texture> load_dds_shared(
    const ResourceManager& manager, std::string_view raw_name) {
  const std::string name = normalized_dds_name(std::string(raw_name));
  static std::map<std::string, std::shared_ptr<dao::render::Texture>> cache;
  static std::deque<std::string> order;
  const auto found = cache.find(name);
  if (found != cache.end()) {
    const auto position = std::find(order.begin(), order.end(), name);
    if (position != order.end()) {
      order.erase(position);
    }
    order.push_back(name);
    return found->second;
  }
  auto texture = std::make_shared<dao::render::Texture>();
  if (!load_dds_resource(manager, name, *texture) || texture->width <= 0 ||
      texture->height <= 0) {
    return nullptr;
  }
  cache[name] = texture;
  order.push_back(name);
  while (order.size() > 24) {
    cache.erase(order.front());
    order.pop_front();
  }
  return texture;
}
}  // namespace

[[nodiscard]] std::int64_t gff3_integer(const dao::gff3::Struct3& root, std::string_view label,
                                        std::int64_t fallback) {
  const auto* field = root.find(label);
  if (field == nullptr) {
    return fallback;
  }
  if (const auto* value = std::get_if<std::int64_t>(&field->value.storage)) {
    return *value;
  }
  return fallback;
}

[[nodiscard]] std::optional<std::uint32_t> appearance_type(const dao::gff3::Struct3& root) {
  const auto* data = root.find("Appearance Data");
  if (data == nullptr) {
    return std::nullopt;
  }
  const auto* structure = std::get_if<dao::gff3::StructPtr>(&data->value.storage);
  if (structure == nullptr || !*structure) {
    return std::nullopt;
  }
  const auto* entry = (*structure)->find("Appearance_Type");
  if (entry == nullptr) {
    return std::nullopt;
  }
  const auto* number = std::get_if<std::int64_t>(&entry->value.storage);
  if (number == nullptr) {
    return std::nullopt;
  }
  return static_cast<std::uint32_t>(*number);
}

[[nodiscard]] std::string trim_nul(std::string text) {
  const auto end = text.find('\0');
  if (end != std::string::npos) {
    text.resize(end);
  }
  return text;
}

namespace {
void parse_head_morph_document(const dao::gff4::GFF4File& document,
                               std::string_view entry_view, HeadMorph& morph) {
  const std::string entry(entry_view);
  if (const auto* meshes = document.top_level->get(23000); meshes != nullptr) {
    for (const auto& value : meshes->value.list) {
      const auto text = trim_nul(value.text);
      if (!text.empty()) {
        morph.meshes.push_back(text);
      }
    }
  }
  if (const auto* weights = document.top_level->get(23018); weights != nullptr) {
    for (const auto& value : weights->value.list) {
      if (value.kind != dao::gff4::ValueKind::struct_value || !value.structure) {
        continue;
      }
      const auto* name_field = value.structure->get(23016);
      const auto* weight_field = value.structure->get(23017);
      if (name_field == nullptr || weight_field == nullptr ||
          name_field->value.kind != dao::gff4::ValueKind::text) {
        continue;
      }
      HeadMorph::ModelWeight entry;
      entry.mesh = trim_nul(name_field->value.text);
      if (weight_field->value.kind == dao::gff4::ValueKind::number) {
        entry.weight = static_cast<float>(weight_field->value.number);
      } else if (weight_field->value.kind == dao::gff4::ValueKind::integer) {
        entry.weight = static_cast<float>(weight_field->value.integer);
      }
      if (!entry.mesh.empty()) {
        morph.morph_weights.push_back(std::move(entry));
      }
    }
  }
  if (const auto* textures = document.top_level->get(23001); textures != nullptr) {
    for (const auto& value : textures->value.list) {
      const auto text = trim_nul(value.text);
      if (text.rfind("t3_har_", 0) == 0 && morph.hair_tint.empty()) {
        morph.hair_tint = text;
      } else if (text.rfind("t1_skn_", 0) == 0 && morph.skin_tint.empty()) {
        morph.skin_tint = text;
      } else if (text.rfind("t3_eye_", 0) == 0 && morph.eye_tint.empty()) {
        morph.eye_tint = text;
      }
    }
  }
  // Character-creator presets (``.mop``) store the FaceM1 material overrides in
  // flattened GFF4 lists (0x59e6 scalars, 0x59e7 vector4s, 0x59ee textures)
  // instead of the ``.mor`` per-node structs below. Defaults follow
  // ``face.mat.xml`` (tints 2..9 white, opacities 0 for 0/1).
  bool is_preset_morph = false;
  if (document.top_level->get(0x59e6) != nullptr ||
      document.top_level->get(0x59e7) != nullptr ||
      document.top_level->get(0x59ee) != nullptr) {
    is_preset_morph = true;
    for (std::size_t index = 0; index < morph.tint_mask_colours.size(); ++index) {
      for (std::size_t component = 0; component < 4; ++component) {
        morph.tint_mask_colours[index][component] = index >= 2 ? 1.0F : 0.0F;
      }
    }
  }
  if (is_preset_morph) {
    std::array<float, 24> age_weights{};
    bool saw_age_weights = false;
    auto apply_float = [](const dao::gff4::FieldValue4& field) -> float {
      if (field.value.kind == dao::gff4::ValueKind::number) {
        return static_cast<float>(field.value.number);
      }
      if (field.value.kind == dao::gff4::ValueKind::integer) {
        return static_cast<float>(field.value.integer);
      }
      if (!field.value.numbers.empty()) {
        return static_cast<float>(field.value.numbers[0]);
      }
      return 0.0F;
    };
    auto apply_int = [](const dao::gff4::FieldValue4& field) -> int {
      if (field.value.kind == dao::gff4::ValueKind::integer) {
        return static_cast<int>(field.value.integer);
      }
      if (field.value.kind == dao::gff4::ValueKind::number) {
        return static_cast<int>(field.value.number);
      }
      if (!field.value.numbers.empty()) {
        return static_cast<int>(field.value.numbers[0]);
      }
      return 0;
    };
    auto read_text_field = [](const dao::gff4::FieldValue4* field) -> std::string {
      if (field != nullptr && field->value.kind == dao::gff4::ValueKind::text) {
        return trim_nul(field->value.text);
      }
      return {};
    };
    if (const auto* scalars = document.top_level->get(0x59e6);
        scalars != nullptr && scalars->value.kind == dao::gff4::ValueKind::list) {
      for (const auto& item : scalars->value.list) {
        if (item.kind != dao::gff4::ValueKind::struct_value || !item.structure) {
          continue;
        }
        const auto node = read_text_field(item.structure->get(0x59e1));
        if (node != "FaceM1") {
          continue;
        }
        const auto param = read_text_field(item.structure->get(0x59e2));
        const auto* index_field = item.structure->get(0x59e3);
        const auto* value_field = item.structure->get(0x59e4);
        if (index_field == nullptr || value_field == nullptr) {
          continue;
        }
        const int index = apply_int(*index_field);
        const float value = apply_float(*value_field);
        if (param == "g_vFacialHairWeights" && index >= 0 && index < 8) {
          morph.facial_hair_weights[static_cast<std::size_t>(index / 4)]
                                    [static_cast<std::size_t>(index % 4)] = value;
          morph.has_facial_hair = true;
        } else if (param == "g_vFacialHairColour" && index >= 0 && index < 4) {
          morph.facial_hair_colour[static_cast<std::size_t>(index)] = value;
          morph.has_facial_hair = true;
        } else if (param == "mml_fAgeBlendWeight" && index >= 0 && index < 24) {
          age_weights[static_cast<std::size_t>(index)] = value;
          saw_age_weights = true;
        } else if (param == "mml_vTintMaskColours" && index >= 0 && index < 40) {
          morph.tint_mask_colours[static_cast<std::size_t>(index / 4)]
                                 [static_cast<std::size_t>(index % 4)] = value;
          morph.has_tint_mask_colours = true;
        } else if (param == "mml_vTattooParameters" && index >= 0 && index < 4) {
          morph.tattoo_weights[static_cast<std::size_t>(index)] = value;
          morph.has_tattoo = true;
        }
      }
    }
    if (const auto* vectors = document.top_level->get(0x59e7);
        vectors != nullptr && vectors->value.kind == dao::gff4::ValueKind::list) {
      for (const auto& item : vectors->value.list) {
        if (item.kind != dao::gff4::ValueKind::struct_value || !item.structure) {
          continue;
        }
        const auto node = read_text_field(item.structure->get(0x59e1));
        if (node != "FaceM1") {
          continue;
        }
        const auto param = read_text_field(item.structure->get(0x59e2));
        const auto* index_field = item.structure->get(0x59e3);
        const auto* value_field = item.structure->get(0x59e5);
        if (index_field == nullptr || value_field == nullptr ||
            value_field->value.numbers.size() < 4) {
          continue;
        }
        const int index = apply_int(*index_field);
        std::array<float, 4> vector{};
        for (std::size_t component = 0; component < 4; ++component) {
          vector[component] = static_cast<float>(value_field->value.numbers[component]);
        }
        if (param == "g_vFacialHairColour" && index == 0) {
          morph.facial_hair_colour = vector;
          morph.has_facial_hair = true;
        } else if (param == "mml_vTintMaskColours" && index >= 0 && index < 10) {
          morph.tint_mask_colours[static_cast<std::size_t>(index)] = vector;
          morph.has_tint_mask_colours = true;
        } else if (param == "mml_fAgeBlendWeight" && index >= 0 && index < 6) {
          for (std::size_t component = 0; component < 4; ++component) {
            age_weights[static_cast<std::size_t>(index) * 4 + component] = vector[component];
          }
          saw_age_weights = true;
        } else if (param == "mml_vTattooParameters" && index == 0) {
          morph.tattoo_weights = vector;
          morph.has_tattoo = true;
        }
      }
    }
    if (const auto* textures = document.top_level->get(0x59ee);
        textures != nullptr && textures->value.kind == dao::gff4::ValueKind::list) {
      for (const auto& item : textures->value.list) {
        if (item.kind != dao::gff4::ValueKind::struct_value || !item.structure) {
          continue;
        }
        const auto node = read_text_field(item.structure->get(0x59eb));
        if (node != "FaceM1") {
          continue;
        }
        const auto param = read_text_field(item.structure->get(0x59ec));
        const auto value = read_text_field(item.structure->get(0x59ed));
        if (param == "mml_tDiffuse") {
          morph.face_diffuse = value;
        } else if (param == "mml_tNormalMap") {
          morph.face_normal = value;
        } else if (param == "mml_tAgeDiffuseMap") {
          morph.face_age_diffuse = value;
        } else if (param == "mml_tAgeNormalMap") {
          morph.face_age_normal = value;
        } else if (param == "mml_tBrowStubble") {
          morph.face_brow_stubble = value;
        } else if (param == "mml_tTattooMask") {
          morph.tattoo_mask = value;
          morph.has_tattoo = true;
        }
      }
    }
    if (saw_age_weights) {
      float total = 0.0F;
      for (const float weight : age_weights) {
        total += std::clamp(weight, 0.0F, 1.0F);
      }
      morph.face_age_weight = std::clamp(total, 0.0F, 1.0F);
    }
  }
  // 23002 lists per-material morph nodes; FaceM1 carries texture parameter
  // overrides (0x59dc: name/value pairs) and vector parameters (0x59dd).
  if (const auto* nodes = document.top_level->get(23002); nodes != nullptr) {
    for (const auto& node_value : nodes->value.list) {
      if (node_value.kind != dao::gff4::ValueKind::struct_value ||
          !node_value.structure) {
        continue;
      }
      const auto& node = *node_value.structure;
      const auto* name_field = node.get(2);
      if (name_field == nullptr ||
          name_field->value.kind != dao::gff4::ValueKind::text ||
          trim_nul(name_field->value.text) != "FaceM1") {
        continue;
      }
      if (const auto* texture_params = node.get(0x59dc);
          texture_params != nullptr &&
          texture_params->value.kind == dao::gff4::ValueKind::list) {
        for (const auto& item : texture_params->value.list) {
          if (item.kind != dao::gff4::ValueKind::struct_value || !item.structure) {
            continue;
          }
          const auto* key_field = item.structure->get(2);
          const auto* value_field = item.structure->get(0x59db);
          if (key_field == nullptr || value_field == nullptr ||
              key_field->value.kind != dao::gff4::ValueKind::text ||
              value_field->value.kind != dao::gff4::ValueKind::text) {
            continue;
          }
          const auto key = trim_nul(key_field->value.text);
          const auto value = trim_nul(value_field->value.text);
          if (key == "mml_tDiffuse") {
            morph.face_diffuse = value;
          } else if (key == "mml_tNormalMap") {
            morph.face_normal = value;
          } else if (key == "mml_tAgeDiffuseMap") {
            morph.face_age_diffuse = value;
          } else if (key == "mml_tAgeNormalMap") {
            morph.face_age_normal = value;
          } else if (key == "mml_tBrowStubble") {
            morph.face_brow_stubble = value;
          } else if (key == "mml_tTattooMask") {
            morph.tattoo_mask = value;
            morph.has_tattoo = true;
          }
        }
      }
      if (const auto* vector_params = node.get(0x59dd);
          vector_params != nullptr &&
          vector_params->value.kind == dao::gff4::ValueKind::list) {
        for (const auto& item : vector_params->value.list) {
          if (item.kind != dao::gff4::ValueKind::struct_value || !item.structure) {
            continue;
          }
          const auto* key_field = item.structure->get(2);
          if (key_field == nullptr ||
              key_field->value.kind != dao::gff4::ValueKind::text) {
            continue;
          }
          const auto key = trim_nul(key_field->value.text);
          const auto* values = item.structure->get(0x11);
          if (key == "g_vFacialHairColour" || key == "g_vFacialHairWeights") {
            if (values == nullptr) {
              continue;
            }
            std::vector<std::array<float, 4>> vectors;
            if (values->value.kind == dao::gff4::ValueKind::list) {
              for (const auto& vec : values->value.list) {
                if (vec.numbers.size() < 4) {
                  continue;
                }
                std::array<float, 4> parsed{};
                for (int component = 0; component < 4; ++component) {
                  parsed[static_cast<std::size_t>(component)] =
                      static_cast<float>(vec.numbers[static_cast<std::size_t>(component)]);
                }
                vectors.push_back(parsed);
              }
            } else if (values->value.numbers.size() >= 4) {
              std::array<float, 4> parsed{};
              for (int component = 0; component < 4; ++component) {
                parsed[static_cast<std::size_t>(component)] =
                    static_cast<float>(values->value.numbers[static_cast<std::size_t>(component)]);
              }
              vectors.push_back(parsed);
            }
            if (key == "g_vFacialHairColour" && !vectors.empty()) {
              morph.facial_hair_colour = vectors[0];
              morph.has_facial_hair = true;
            } else if (key == "g_vFacialHairWeights" && !vectors.empty()) {
              for (std::size_t index = 0; index < 2 && index < vectors.size(); ++index) {
                morph.facial_hair_weights[index] = vectors[index];
              }
              morph.has_facial_hair = true;
            }
            continue;
          }
          if (key == "mml_vTattooParameters") {
            if (values == nullptr) {
              continue;
            }
            if (values->value.kind == dao::gff4::ValueKind::list &&
                !values->value.list.empty() && values->value.list[0].numbers.size() >= 4) {
              for (std::size_t component = 0; component < 4; ++component) {
                morph.tattoo_weights[component] = static_cast<float>(
                    values->value.list[0].numbers[component]);
              }
              morph.has_tattoo = true;
            } else if (values->value.numbers.size() >= 4) {
              for (std::size_t component = 0; component < 4; ++component) {
                morph.tattoo_weights[component] =
                    static_cast<float>(values->value.numbers[component]);
              }
              morph.has_tattoo = true;
            }
            continue;
          }
          if (key == "mml_vTintMaskColours") {
            if (values == nullptr) {
              continue;
            }
            std::size_t slot = 0;
            if (values->value.kind == dao::gff4::ValueKind::list) {
              for (const auto& vec : values->value.list) {
                if (slot >= morph.tint_mask_colours.size() || vec.numbers.size() < 4) {
                  break;
                }
                for (int component = 0; component < 4; ++component) {
                  morph.tint_mask_colours[slot][static_cast<std::size_t>(component)] =
                      static_cast<float>(vec.numbers[static_cast<std::size_t>(component)]);
                }
                ++slot;
              }
            } else if (values->value.numbers.size() >= 40) {
              for (std::size_t index = 0; index < 10; ++index) {
                for (std::size_t component = 0; component < 4; ++component) {
                  morph.tint_mask_colours[index][component] = static_cast<float>(
                      values->value.numbers[index * 4 + component]);
                }
              }
              slot = 10;
            }
            if (slot == morph.tint_mask_colours.size()) {
              morph.has_tint_mask_colours = true;
            }
            continue;
          }
          if (key != "mml_fAgeBlendWeight") {
            continue;
          }
          if (values == nullptr) {
            continue;
          }
          if (values->value.kind == dao::gff4::ValueKind::list) {
            for (const auto& vec : values->value.list) {
              for (const auto number : vec.numbers) {
                morph.face_age_weight +=
                    std::clamp(static_cast<float>(number), 0.0F, 1.0F);
              }
            }
          } else {
            for (const auto number : values->value.numbers) {
              morph.face_age_weight +=
                  std::clamp(static_cast<float>(number), 0.0F, 1.0F);
            }
          }
          morph.face_age_weight = std::clamp(morph.face_age_weight, 0.0F, 1.0F);
        }
      }
    }
  }
  if (std::getenv("DAO_MORPH_DEBUG") != nullptr &&
      (!morph.face_diffuse.empty() || !morph.face_age_diffuse.empty() ||
       morph.face_age_weight > 0.0F)) {
    std::fprintf(stderr, "morph %s face=%s age=%s weight=%g\n", entry.c_str(),
                 morph.face_diffuse.c_str(), morph.face_age_diffuse.c_str(),
                 morph.face_age_weight);
  }
  if (std::getenv("DAO_MORPH_DEBUG") != nullptr && morph.has_facial_hair) {
    std::fprintf(stderr,
                 "morph %s hair colour=(%g,%g,%g) brow=(%g,%g,%g,%g) beard=(%g,%g,%g,%g)\n",
                 entry.c_str(), morph.facial_hair_colour[0], morph.facial_hair_colour[1],
                 morph.facial_hair_colour[2], morph.facial_hair_weights[0][0],
                 morph.facial_hair_weights[0][1], morph.facial_hair_weights[0][2],
                 morph.facial_hair_weights[0][3], morph.facial_hair_weights[1][0],
                 morph.facial_hair_weights[1][1], morph.facial_hair_weights[1][2],
                 morph.facial_hair_weights[1][3]);
  }
}
}  // namespace

[[nodiscard]] HeadMorph read_head_morph(const ResourceManager& manager, std::string_view name) {
  HeadMorph morph;
  const std::string entry =
      std::string(name).find('.') == std::string::npos ? std::string(name) + ".mor"
                                                       : std::string(name);
  const auto resolution = manager.resolve(entry);
  if (resolution.missing() || (resolution.winner->version &&
                               *resolution.winner->version == "V2.2")) {
    return morph;
  }
  const auto bytes =
      dao::content::read_entry_payload(manager.root() / resolution.winner->container,
                                       resolution.winner->name);
  const auto document = dao::gff4::parse_gff4(bytes, resolution.winner->name);
  if (!document.top_level) {
    return morph;
  }
  parse_head_morph_document(document, entry, morph);
  if (std::getenv("DAO_MORPH_DEBUG") != nullptr) {
    std::fprintf(stderr, "head morph %s meshes", entry.c_str());
    for (const auto& mesh : morph.meshes) {
      std::fprintf(stderr, " [%s]", mesh.c_str());
    }
    std::fprintf(stderr, " weights:");
    for (const auto& weight : morph.morph_weights) {
      std::fprintf(stderr, " %s=%.3f", weight.mesh.c_str(), static_cast<double>(weight.weight));
    }
    std::fprintf(stderr, "\n");
  }
  return morph;
}

[[nodiscard]] HeadMorph read_head_morph_blob(std::span<const std::byte> bytes,
                                             std::string_view source) {
  HeadMorph morph;
  if (bytes.empty()) {
    return morph;
  }
  try {
    const auto document = dao::gff4::parse_gff4(bytes, std::string(source));
    if (document.top_level) {
      parse_head_morph_document(document, source, morph);
    }
  } catch (const std::exception&) {
    return HeadMorph{};
  }
  return morph;
}

namespace {

std::string lowered_material(std::string text) {
  for (char& character : text) {
    character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
  }
  return text;
}

std::vector<unsigned char> duplicate_flags(const std::vector<dao::world::RenderVertex>& vertices,
                                           std::size_t& unique_count) {
  std::vector<unsigned char> flags(vertices.size(), 0);
  float previous[3] = {std::numeric_limits<float>::quiet_NaN(),
                       std::numeric_limits<float>::quiet_NaN(),
                       std::numeric_limits<float>::quiet_NaN()};
  unique_count = 0;
  for (std::size_t index = 0; index < vertices.size(); ++index) {
    const float position[3] = {vertices[index].px, vertices[index].py, vertices[index].pz};
    bool duplicate = true;
    for (int axis = 0; axis < 3; ++axis) {
      duplicate = duplicate && previous[axis] == position[axis];
      previous[axis] = position[axis];
    }
    flags[index] = duplicate ? 1 : 0;
    if (!duplicate) {
      ++unique_count;
    }
  }
  return flags;
}

/// Lower-cased submesh role suffix (e.g. ``facem1`` / ``eyesm1`` / ``lashesm1``).
/// Shared morph targets use the male material name (``uh_hed_masa``) while the
/// female base head uses ``uh_hed_fema`` (lashes ``pm_ulm_bas`` vs
/// ``pf_ulm_basa``), so matching target submeshes to the base by material
/// rejected every face/lash target on females. Retail matches morph nodes by
/// node name; the role suffix identifies the same node across race/gender
/// prefixes.
[[nodiscard]] std::string submesh_role(std::string name) {
  for (char& character : name) {
    character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
  }
  const auto underscore = name.rfind('_');
  return underscore == std::string::npos ? name : name.substr(underscore + 1);
}

[[nodiscard]] dao::world::RenderModel load_morph_target_model(const ResourceManager& manager,
                                                             const std::string& weight_mesh) {
  dao::world::RenderModel target;
  const std::string entry = weight_mesh.find('.') == std::string::npos
                                ? weight_mesh + ".mmh"
                                : weight_mesh;
  const auto hierarchy_resolution = manager.resolve(entry);
  if (hierarchy_resolution.missing()) {
    return target;
  }
  try {
    const auto hierarchy_bytes = manager.read_resolution(hierarchy_resolution);
    const auto hierarchy = dao::world::parse_mmh(hierarchy_bytes, entry);
    const std::string mesh_entry = hierarchy.mesh_name.find('.') == std::string::npos
                                       ? hierarchy.mesh_name + ".msh"
                                       : hierarchy.mesh_name;
    const auto mesh_resolution = manager.resolve(mesh_entry);
    if (!mesh_resolution.missing()) {
      const auto mesh = dao::world::parse_msh(manager.read_resolution(mesh_resolution),
                                              hierarchy.mesh_name);
      target = dao::world::build_render_model(mesh, hierarchy);
    }
  } catch (const std::exception&) {
    target = dao::world::RenderModel{};
  }
  return target;
}

}  // namespace

void apply_head_morph_targets(const ResourceManager& manager, const HeadMorph& morph,
                              dao::world::RenderModel& model,
                              std::unordered_map<std::string, dao::world::RenderModel>& target_cache) {
  if (morph.morph_weights.empty() || model.submeshes.empty()) {
    return;
  }
  // Preset/slider changes reference morph-target meshes that may not have been
  // decoded yet. Loading them lazily one at a time inside the submesh loop
  // caused 15-40 ms first-use spikes; decode each missing target once (in
  // parallel across targets when several are new) before applying weights.
  std::vector<std::pair<std::string, std::string>> missing_targets;
  std::set<std::string> queued;
  for (const auto& weight_entry : morph.morph_weights) {
    if (weight_entry.weight == 0.0F) {
      continue;
    }
    const std::string key = lowered_material(weight_entry.mesh);
    if (target_cache.find(key) != target_cache.end() || !queued.insert(key).second) {
      continue;
    }
    missing_targets.emplace_back(key, weight_entry.mesh);
  }
  if (!missing_targets.empty()) {
    std::vector<dao::world::RenderModel> loaded(missing_targets.size());
    unsigned threads = std::thread::hardware_concurrency();
    if (threads == 0) {
      threads = 4;
    }
    threads = std::clamp(threads, 1U, 8U);
    threads = std::min<unsigned>(threads, static_cast<unsigned>(missing_targets.size()));
    if (threads <= 1) {
      for (std::size_t index = 0; index < missing_targets.size(); ++index) {
        loaded[index] = load_morph_target_model(manager, missing_targets[index].second);
      }
    } else {
      const std::size_t band =
          (missing_targets.size() + static_cast<std::size_t>(threads) - 1) /
          static_cast<std::size_t>(threads);
      std::vector<std::thread> workers;
      workers.reserve(threads);
      for (unsigned worker = 0; worker < threads; ++worker) {
        const std::size_t begin = static_cast<std::size_t>(worker) * band;
        const std::size_t end =
            std::min(missing_targets.size(), begin + band);
        if (begin >= end) {
          break;
        }
        workers.emplace_back([&, begin, end]() {
          for (std::size_t index = begin; index < end; ++index) {
            loaded[index] = load_morph_target_model(manager, missing_targets[index].second);
          }
        });
      }
      for (auto& worker : workers) {
        worker.join();
      }
    }
    for (std::size_t index = 0; index < missing_targets.size(); ++index) {
      target_cache.emplace(missing_targets[index].first, std::move(loaded[index]));
    }
  }
  for (auto& submesh : model.submeshes) {
    if (submesh.vertices.empty()) {
      continue;
    }
    const std::string base_material = lowered_material(submesh.material);
    if (base_material.empty()) {
      continue;
    }
    const std::string base_role = submesh_role(submesh.name);
    std::size_t base_unique = 0;
    const auto base_flags = duplicate_flags(submesh.vertices, base_unique);
    std::vector<std::array<float, 3>> deltas(submesh.vertices.size(),
                                            std::array<float, 3>{0.0F, 0.0F, 0.0F});
    bool any_delta = false;
    std::size_t targets_applied = 0;
    float max_abs_delta = 0.0F;
    for (const auto& weight_entry : morph.morph_weights) {
      if (weight_entry.weight == 0.0F) {
        continue;
      }
      const std::string key = lowered_material(weight_entry.mesh);
      const auto cached = target_cache.find(key);
      if (cached == target_cache.end() || cached->second.submeshes.empty()) {
        continue;
      }
      const dao::world::RenderSubmesh* target_submesh = nullptr;
      for (const auto& candidate : cached->second.submeshes) {
        if (lowered_material(candidate.material) == base_material) {
          target_submesh = &candidate;
          break;
        }
      }
      if (target_submesh == nullptr && !base_role.empty()) {
        for (const auto& candidate : cached->second.submeshes) {
          if (submesh_role(candidate.name) == base_role) {
            target_submesh = &candidate;
            break;
          }
        }
      }
      if (target_submesh == nullptr || target_submesh->vertices.empty()) {
        continue;
      }
      std::size_t target_unique = 0;
      const auto target_flags = duplicate_flags(target_submesh->vertices, target_unique);
      if (target_unique != base_unique) {
        continue;
      }
      const int base_count = static_cast<int>(submesh.vertices.size());
      const int target_count = static_cast<int>(target_submesh->vertices.size());
      int base_index = 0;
      int target_index = 0;
      while (base_index < base_count && target_index >= 0 && target_index < target_count) {
        if (target_flags[static_cast<std::size_t>(target_index)] != 0 &&
            base_flags[static_cast<std::size_t>(base_index)] == 0) {
          ++target_index;
          continue;
        }
        if (base_flags[static_cast<std::size_t>(base_index)] != 0 &&
            target_flags[static_cast<std::size_t>(target_index)] == 0) {
          --target_index;
        }
        if (target_index < 0 || target_index >= target_count) {
          break;
        }
        const auto& base_vertex = submesh.vertices[static_cast<std::size_t>(base_index)];
        const auto& target_vertex =
            target_submesh->vertices[static_cast<std::size_t>(target_index)];
        const float base_position[3] = {base_vertex.px, base_vertex.py, base_vertex.pz};
        const float target_position[3] = {target_vertex.px, target_vertex.py, target_vertex.pz};
        for (int axis = 0; axis < 3; ++axis) {
          const float delta = target_position[axis] - base_position[axis];
          if (delta != 0.0F) {
            any_delta = true;
          }
          const float scaled = delta * weight_entry.weight;
          max_abs_delta = std::max(max_abs_delta, std::fabs(scaled));
          deltas[static_cast<std::size_t>(base_index)][static_cast<std::size_t>(axis)] += scaled;
        }
        ++base_index;
        ++target_index;
      }
      ++targets_applied;
    }
    if (std::getenv("DAO_MORPH_DEBUG") != nullptr && (targets_applied > 0 || any_delta)) {
      std::fprintf(stderr,
                   "morph targets: model=%s material=%s vertices=%zu weights=%zu applied=%zu "
                   "max_delta=%.5f\n",
                   model.name.c_str(), submesh.material.c_str(), submesh.vertices.size(),
                   morph.morph_weights.size(), targets_applied, max_abs_delta);
    }
    if (any_delta) {
      for (std::size_t index = 0; index < submesh.vertices.size(); ++index) {
        submesh.vertices[index].px += deltas[index][0];
        submesh.vertices[index].py += deltas[index][1];
        submesh.vertices[index].pz += deltas[index][2];
      }
    }
  }
}

/// Tint palette in a ``.tnt``; hair/eyes use ``14000``, skin carries its tone in
/// ``14006``.
[[nodiscard]] bool read_tint(const ResourceManager& manager, std::string_view id,
                             std::uint32_t field_label, float out[4]) {
  const auto resolution = manager.resolve(std::string(id) + ".tnt");
  if (resolution.missing() || (resolution.winner->version &&
                               *resolution.winner->version == "V2.2")) {
    return false;
  }
  const auto bytes =
      dao::content::read_entry_payload(manager.root() / resolution.winner->container,
                                       resolution.winner->name);
  const auto document = dao::gff4::parse_gff4(bytes, resolution.winner->name);
  if (!document.top_level) {
    return false;
  }
  const auto* field = document.top_level->get(field_label);
  if (field == nullptr || field->value.numbers.size() < 4) {
    return false;
  }
  for (int index = 0; index < 4; ++index) {
    out[index] = static_cast<float>(field->value.numbers[static_cast<std::size_t>(index)]);
  }
  return true;
}

/// Mesh prefix (race letter + gender letter) used by the modular body parts,
/// e.g. ``em`` for an elf man and ``df`` for a dwarf woman.
[[nodiscard]] std::string body_mesh_prefix(const dao::world::Appearance& appearance,
                                           std::string_view gender) {
  std::string name = appearance.name;
  std::transform(name.begin(), name.end(), name.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  char race = 'h';
  if (name.rfind("elf", 0) == 0) {
    race = 'e';
  } else if (name.rfind("dwarf", 0) == 0) {
    race = 'd';
  } else if (name.rfind("qunari", 0) == 0) {
    race = 'q';
  }
  const char sex = gender.empty() ? 'm' : static_cast<char>(std::tolower(gender.back()));
  return std::string{race, sex};
}

/// Head recipe for templates that leave ``HeadMorph`` empty (the player
/// placeholders and any un-morphed humanoid). Without a hair mesh the generic
/// face part has no scalp and the back/top of the skull is missing, so pick the
/// game's default preset for the race/gender: ``hm_gen_player.mor`` for the
/// human man, otherwise the ``<race><gender>`` character preset (``.mop``), and
/// finally the bald armory default (which still supplies the scalp cap).
[[nodiscard]] HeadMorph default_head_morph(const ResourceManager& manager,
                                           const dao::world::Appearance& appearance,
                                           std::string_view gender) {
  const std::string prefix = body_mesh_prefix(appearance, gender);
  if (prefix.size() != 2) {
    return HeadMorph{};
  }
  std::vector<std::string> candidates;
  if (prefix == "hm") {
    candidates.push_back("hm_gen_player.mor");
  }
  candidates.push_back(prefix + "_" + prefix + "1.mop");
  candidates.push_back(prefix + "_zz_armorydefault.mor");
  for (const auto& candidate : candidates) {
    if (manager.resolve(candidate).missing()) {
      continue;
    }
    HeadMorph morph;
    try {
      morph = read_head_morph(manager, candidate);
    } catch (const std::exception&) {
      continue;
    }
    if (!morph.meshes.empty()) {
      return morph;
    }
  }
  return HeadMorph{};
}

namespace {

std::string morph_name_key(std::string name) {
  std::transform(name.begin(), name.end(), name.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return name;
}

float take_model_weight(HeadMorph& morph, const std::string& name) {
  const std::string key = morph_name_key(name);
  float removed = 0.0F;
  for (auto& entry : morph.morph_weights) {
    if (morph_name_key(entry.mesh) == key) {
      removed += entry.weight;
      entry.weight = 0.0F;
    }
  }
  return removed;
}

void add_model_weight(HeadMorph& morph, const std::string& name, float delta) {
  if (std::fabs(delta) <= 1.0e-7F) {
    return;
  }
  const std::string key = morph_name_key(name);
  for (auto& entry : morph.morph_weights) {
    if (morph_name_key(entry.mesh) == key) {
      entry.weight += delta;
      return;
    }
  }
  morph.morph_weights.push_back(HeadMorph::ModelWeight{name, delta});
}

void prune_zero_weights(HeadMorph& morph) {
  morph.morph_weights.erase(
      std::remove_if(morph.morph_weights.begin(), morph.morph_weights.end(),
                     [](const HeadMorph::ModelWeight& entry) {
                       return std::fabs(entry.weight) <= 1.0e-6F;
                     }),
      morph.morph_weights.end());
}

void apply_eye_pair_slider(HeadMorph& morph,
                           const std::array<const char*, 3>& negative_names,
                           const std::array<const char*, 3>& positive_names, float weight) {
  static constexpr std::array<const char*, 3> kBases = {"UH_UHM_BASa_0", "UH_UEM_BASa_0",
                                                        "UH_ULM_BASa_0"};
  for (std::size_t mesh = 0; mesh < 3; ++mesh) {
    const float old = take_model_weight(morph, negative_names[mesh]) +
                      take_model_weight(morph, positive_names[mesh]);
    add_model_weight(morph, kBases[mesh], old);
    if (weight > 0.0F) {
      add_model_weight(morph, positive_names[mesh], weight);
      add_model_weight(morph, kBases[mesh], -weight);
    } else if (weight < 0.0F) {
      add_model_weight(morph, negative_names[mesh], -weight);
      add_model_weight(morph, kBases[mesh], weight);
    }
  }
}

void apply_eye_shape_override(HeadMorph& morph, const std::string& selected_face,
                              const std::string& selected_lashes, float selected_weight) {
  static constexpr const char* kEyeShapes[6][4][2] = {
      {{"UHM_CHM_09a_0", "ULM_CHM_09a_0"},
       {"UHM_CHM_10a_0", "ULM_CHM_10a_0"},
       {"UHM_CHM_11a_0", "ULM_CHM_11a_0"},
       {"UHM_CHM_12a_0", "ULM_CHM_12a_0"}},
      {{"UHM_CHF_07a_0", "ULM_CHF_07a_0"},
       {"UHM_CHF_08a_0", "ULM_CHF_08a_0"},
       {"UHM_CHF_09a_0", "ULM_CHF_09a_0"},
       {"UHM_CHF_10a_0", "ULM_CHF_10a_0"}},
      {{"UHM_CDM_02a_0", "ULM_CDM_02a_0"},
       {"UHM_CDM_03a_0", "ULM_CDM_03a_0"},
       {"UHM_CDM_04a_0", "ULM_CDM_04a_0"},
       {"UHM_CDM_05a_0", "ULM_CDM_05a_0"}},
      {{"UHM_CDF_02a_0", "ULM_CDF_02a_0"},
       {"UHM_CDF_03a_0", "ULM_CDF_03a_0"},
       {"UHM_CDF_04a_0", "ULM_CDF_04a_0"},
       {"UHM_CDF_05a_0", "ULM_CDF_05a_0"}},
      {{"UHM_CEM_03a_0", "ULM_CEM_03a_0"},
       {"UHM_CEM_04a_0", "ULM_CEM_04a_0"},
       {"UHM_CEM_05a_0", "ULM_CEM_05a_0"},
       {"UHM_CEM_06a_0", "ULM_CEM_06a_0"}},
      {{"UHM_CEF_02a_0", "ULM_CEF_02a_0"},
       {"UHM_CEF_03a_0", "ULM_CEF_03a_0"},
       {"UHM_CEF_04a_0", "ULM_CEF_04a_0"},
       {"UHM_CEF_05a_0", "ULM_CEF_05a_0"}},
  };
  for (const auto& race_row : kEyeShapes) {
    for (const auto& pair : race_row) {
      const float face_old = take_model_weight(morph, pair[0]);
      const float lash_old = take_model_weight(morph, pair[1]);
      add_model_weight(morph, "UH_UHM_BASa_0", face_old);
      add_model_weight(morph, "UH_ULM_BASa_0", lash_old);
    }
  }
  if (!selected_face.empty() && selected_weight != 0.0F) {
    add_model_weight(morph, selected_face, selected_weight);
    add_model_weight(morph, "UH_UHM_BASa_0", -selected_weight);
  }
  if (!selected_lashes.empty() && selected_weight != 0.0F) {
    add_model_weight(morph, selected_lashes, selected_weight);
    add_model_weight(morph, "UH_ULM_BASa_0", -selected_weight);
  }
}

void apply_face_pair_slider(HeadMorph& morph, const char* negative_name,
                            const char* positive_name, float weight) {
  const float old = take_model_weight(morph, negative_name) +
                    take_model_weight(morph, positive_name);
  add_model_weight(morph, "UH_UHM_BASa_0", old);
  if (weight > 0.0F) {
    add_model_weight(morph, positive_name, weight);
    add_model_weight(morph, "UH_UHM_BASa_0", -weight);
  } else if (weight < 0.0F) {
    add_model_weight(morph, negative_name, -weight);
    add_model_weight(morph, "UH_UHM_BASa_0", weight);
  }
}

void apply_face_positive_slider(HeadMorph& morph, const char* target_name, float weight) {
  const float old = take_model_weight(morph, target_name);
  add_model_weight(morph, "UH_UHM_BASa_0", old);
  if (weight > 0.0F) {
    add_model_weight(morph, target_name, weight);
    add_model_weight(morph, "UH_UHM_BASa_0", -weight);
  }
}

void apply_nose_shape_override(HeadMorph& morph, const std::string& selected_target,
                               float selected_weight) {
  static constexpr const char* kNoseShapes[6][6] = {
      {"UH_CHM_04a_0", "UH_CHM_02a_0", "UH_CHM_01a_0", "UH_CHM_03a_0", "UH_CHM_05a_0",
       "UH_CHM_06a_0"},
      {"UH_CHF_02a_0", "UH_CHF_04a_0", "UH_CHF_01a_0", "UH_CHF_03a_0", nullptr, nullptr},
      {"UH_CDM_04a_0", "UH_CDM_03a_0", "UH_CDM_08a_0", "UH_CDM_09a_0", "UH_CDM_01a_0",
       "UH_CDM_02a_0"},
      {"UH_CDF_06a_0", "UH_CDF_03a_0", "UH_CDF_05a_0", "UH_CDF_01a_0", "UH_CDF_01a_0",
       "UH_CDF_04a_0"},
      {"UH_CEM_04a_0", "UH_CEM_03a_0", "UH_CEM_05a_0", "UH_CEM_02a_0", "UH_CEM_01a_0",
       nullptr},
      {"UH_CEF_03a_0", "UH_CEF_02a_0", "UH_CEF_06a_0", "UH_CEF_01a_0", "UH_CEF_04a_0",
       "UH_CEF_05a_0"},
  };
  for (const auto& race_row : kNoseShapes) {
    for (const char* target : race_row) {
      if (target == nullptr) {
        continue;
      }
      const float old = take_model_weight(morph, target);
      add_model_weight(morph, "UH_UHM_BASa_0", old);
    }
  }
  if (!selected_target.empty() && selected_weight != 0.0F) {
    add_model_weight(morph, selected_target, selected_weight);
    add_model_weight(morph, "UH_UHM_BASa_0", -selected_weight);
  }
}

}  // namespace

void apply_head_morph_overrides(const ResourceManager& manager,
                                const HeadMorphOverrides& overrides, HeadMorph& morph) {
  auto lowered = [](std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
  };
  auto replace_slot = [&](const std::string& token, const std::string& replacement,
                          bool erase_when_empty) {
    auto found = morph.meshes.end();
    for (auto it = morph.meshes.begin(); it != morph.meshes.end(); ++it) {
      if (lowered(*it).find(token) != std::string::npos) {
        found = it;
        break;
      }
    }
    if (replacement.empty()) {
      if (erase_when_empty) {
        morph.meshes.erase(std::remove_if(morph.meshes.begin(), morph.meshes.end(),
                                          [&](const std::string& mesh) {
                                            return lowered(mesh).find(token) != std::string::npos;
                                          }),
                           morph.meshes.end());
      }
      return;
    }
    if (found != morph.meshes.end()) {
      *found = replacement;
    } else {
      morph.meshes.push_back(replacement);
    }
  };
  if (overrides.override_hair) {
    replace_slot("_har_", overrides.hair_mesh, false);
  }
  if (overrides.override_beard) {
    replace_slot("_brd_", overrides.beard_mesh, true);
  }
  float tint[4] = {1.0F, 1.0F, 1.0F, 1.0F};
  if (overrides.override_hair_colour && !overrides.hair_tint.empty()) {
    morph.hair_tint = overrides.hair_tint;
    if (read_tint(manager, morph.hair_tint, 14000, tint)) {
      for (std::size_t i = 0; i < 4; ++i) {
        morph.facial_hair_colour[i] = tint[i];
      }
      morph.has_facial_hair = true;
    }
  }
  if (overrides.override_brow_colour && !overrides.brow_tint.empty() &&
      read_tint(manager, overrides.brow_tint, 14000, tint)) {
    for (std::size_t i = 0; i < 4; ++i) {
      morph.facial_hair_colour[i] = tint[i];
    }
    morph.has_facial_hair = true;
  }
  if (overrides.eyebrows != -2) {
    for (std::size_t i = 0; i < 4; ++i) {
      morph.facial_hair_weights[0][i] = 0.0F;
    }
    if (overrides.eyebrows >= 0 && overrides.eyebrows <= 3) {
      morph.facial_hair_weights[0][static_cast<std::size_t>(overrides.eyebrows)] = 1.0F;
    }
    morph.has_facial_hair = true;
  }
  if (overrides.stubble != -2) {
    for (std::size_t i = 0; i < 4; ++i) {
      morph.facial_hair_weights[1][i] =
          (overrides.stubble & (1 << i)) != 0 ? 1.0F : 0.0F;
    }
    morph.has_facial_hair = true;
  }
  if (overrides.override_skin_complexion && !overrides.skin_diffuse.empty()) {
    morph.face_diffuse = overrides.skin_diffuse;
    std::string normal = overrides.skin_diffuse;
    if (!normal.empty()) {
      normal.back() = 'n';
    }
    morph.face_normal = std::move(normal);
  }
  if (overrides.override_skin_tone && !overrides.skin_tone_tint.empty()) {
    morph.skin_tint = overrides.skin_tone_tint;
    // The baked face palette uses mml_vTintMaskColours slot 8 (the skin
    // channel colour) instead of the body tint, so carry the palette colour
    // across or the head keeps the preset's skin tone.
    float colour[4] = {1.0F, 1.0F, 1.0F, 1.0F};
    if (read_tint(manager, morph.skin_tint, 14006, colour)) {
      for (std::size_t component = 0; component < 4; ++component) {
        morph.tint_mask_colours[8][component] = colour[component];
      }
      morph.has_tint_mask_colours = true;
    }
  }
  auto apply_makeup = [&](bool colour_set, const std::string& palette, bool intensity_set,
                          float intensity, std::size_t opacity_component, std::size_t colour_slot,
                          std::uint32_t palette_field) {
    bool disabled = false;
    if (colour_set) {
      morph.has_tint_mask_colours = true;
      if (palette.empty()) {
        morph.tint_mask_colours[0][opacity_component] = 0.0F;
        disabled = true;
      } else {
        float colour[4] = {1.0F, 1.0F, 1.0F, 1.0F};
        if (read_tint(manager, palette, palette_field, colour)) {
          for (std::size_t component = 0; component < 4; ++component) {
            morph.tint_mask_colours[colour_slot][component] = colour[component];
          }
        }
      }
    }
    if (intensity_set && !disabled) {
      morph.has_tint_mask_colours = true;
      morph.tint_mask_colours[0][opacity_component] =
          std::clamp(intensity, 0.0F, 1.0F);
    }
  };
  apply_makeup(overrides.override_lip_colour, overrides.lip_palette, overrides.override_lip_intensity,
               overrides.lip_intensity, 0, 2, 14000);
  apply_makeup(overrides.override_eye_shadow_colour, overrides.eye_shadow_palette,
               overrides.override_eye_shadow_intensity, overrides.eye_shadow_intensity, 1, 4, 14001);
  apply_makeup(overrides.override_blush_colour, overrides.blush_palette, overrides.override_blush_intensity,
               overrides.blush_intensity, 2, 6, 14002);
  if (overrides.override_tattoo) {
    morph.has_tattoo = true;
    morph.tattoo_mask = overrides.tattoo_mask;
    morph.tattoo_weights.fill(0.0F);
    if (!morph.tattoo_mask.empty()) {
      const int channel = std::clamp(overrides.tattoo_channel, 0, 3);
      morph.tattoo_weights[static_cast<std::size_t>(channel)] =
          overrides.override_tattoo_intensity ? std::clamp(overrides.tattoo_intensity, 0.0F, 1.0F)
                                              : 1.0F;
    }
  }
  if (overrides.override_tattoo_intensity && !morph.tattoo_mask.empty()) {
    morph.has_tattoo = true;
    const int channel = std::clamp(overrides.tattoo_channel, 0, 3);
    morph.tattoo_weights.fill(0.0F);
    morph.tattoo_weights[static_cast<std::size_t>(channel)] =
        std::clamp(overrides.tattoo_intensity, 0.0F, 1.0F);
  }
  if (overrides.override_tattoo_colour && !overrides.tattoo_palette.empty()) {
    float colour[4] = {0.0F, 0.0F, 0.0F, 1.0F};
    if (read_tint(manager, overrides.tattoo_palette, 14000, colour)) {
      for (std::size_t component = 0; component < 4; ++component) {
        morph.tattoo_colour[component] = colour[component];
      }
      morph.has_tattoo = true;
    }
  }
  if (overrides.override_eye_colour && !overrides.eye_tint.empty()) {
    morph.eye_tint = overrides.eye_tint;
  }
  if (overrides.override_eye_shape) {
    apply_eye_shape_override(morph, overrides.eye_shape_face, overrides.eye_shape_lashes,
                             overrides.eye_shape_weight);
  }
  if (overrides.override_eye_spacing) {
    apply_eye_pair_slider(morph, {"UHM_EYE_03a_0", "UEM_EYE_03a_0", "ULM_EYE_03a_0"},
                          {"UHM_EYE_08a_0", "UEM_EYE_08a_0", "ULM_EYE_08a_0"},
                          overrides.eye_spacing_weight);
  }
  if (overrides.override_eye_height) {
    apply_eye_pair_slider(morph, {"UHM_EYE_19a_0", "UEM_EYE_19a_0", "ULM_EYE_19a_0"},
                          {"UHM_EYE_20a_0", "UEM_EYE_20a_0", "ULM_EYE_20a_0"},
                          overrides.eye_height_weight);
  }
  if (overrides.override_eye_size) {
    apply_eye_pair_slider(morph, {"UHM_EYE_09a_0", "UEM_EYE_09a_0", "ULM_EYE_09a_0"},
                          {"UHM_EYE_06a_0", "UEM_EYE_06a_0", "ULM_EYE_06a_0"},
                          overrides.eye_size_weight);
  }
  if (overrides.override_nose_shape) {
    apply_nose_shape_override(morph, overrides.nose_shape_target,
                              overrides.nose_shape_weight);
  }
  if (overrides.override_bridge_depth) {
    apply_face_pair_slider(morph, "UH_NOS_07a_0", "UH_NOS_08a_0",
                           overrides.bridge_depth_weight);
  }
  if (overrides.override_bridge_width) {
    apply_face_pair_slider(morph, "UH_NOS_09a_0", "UH_NOS_10a_0",
                           overrides.bridge_width_weight);
  }
  if (overrides.override_nose_height) {
    apply_face_pair_slider(morph, "UH_NOS_11a_0", "UH_NOS_18a_0",
                           overrides.nose_height_weight);
  }
  if (overrides.override_nose_depth) {
    apply_face_pair_slider(morph, "UH_NOS_36a_0", "UH_NOS_35a_0",
                           overrides.nose_depth_weight);
  }
  if (overrides.override_tip_width) {
    apply_face_pair_slider(morph, "UH_NOS_13a_0", "UH_NOS_15a_0",
                           overrides.tip_width_weight);
  }
  if (overrides.override_nose_size) {
    apply_face_pair_slider(morph, "UH_NOS_33a_0", "UH_NOS_34a_0",
                           overrides.nose_size_weight);
  }
  if (overrides.override_tip_depth) {
    apply_face_pair_slider(morph, "UH_NOS_38a_0", "UH_NOS_37a_0",
                           overrides.tip_depth_weight);
  }
  if (overrides.override_nostril_width) {
    apply_face_pair_slider(morph, "UH_NOS_02a_0", "UH_NOS_01a_0",
                           overrides.nostril_width_weight);
  }
  if (overrides.override_mouth_height) {
    apply_face_pair_slider(morph, "UH_MTH_05a_0", "UH_MTH_14a_0",
                           overrides.mouth_height_weight);
  }
  if (overrides.override_lip_size) {
    apply_face_pair_slider(morph, "UH_MTH_08a_0", "UH_MTH_07a_0",
                           overrides.lip_size_weight);
  }
  if (overrides.override_mouth_width) {
    apply_face_pair_slider(morph, "UH_MTH_11a_0", "UH_MTH_17a_0",
                           overrides.mouth_width_weight);
  }
  if (overrides.override_overbite_underbite) {
    apply_face_pair_slider(morph, "UH_MTH_12a_0", "UH_MTH_13a_0",
                           overrides.overbite_underbite_weight);
  }
  if (overrides.override_cheekbone_depth) {
    apply_face_pair_slider(morph, "UH_CHK_01a_0", "UH_CHK_06a_0",
                           overrides.cheekbone_depth_weight);
  }
  if (overrides.override_cheekbone_width) {
    apply_face_pair_slider(morph, "UH_CHK_02a_0", "UH_CHK_03a_0",
                           overrides.cheekbone_width_weight);
  }
  if (overrides.override_cheek_shallow_full) {
    apply_face_positive_slider(morph, "UH_CHK_07a_0", overrides.cheek_shallow_full_weight);
  }
  if (overrides.override_cheekbone_height) {
    apply_face_pair_slider(morph, "UH_CHK_13a_0", "UH_CHK_08a_0",
                           overrides.cheekbone_height_weight);
  }
  if (overrides.override_cheek_width) {
    apply_face_positive_slider(morph, "UH_CHK_04a_0", overrides.cheek_width_weight);
  }
  if (overrides.override_brow_depth) {
    apply_face_pair_slider(morph, "UH_BRW_02a_0", "UH_BRW_01a_0",
                           overrides.brow_depth_weight);
  }
  if (overrides.override_brow_height) {
    apply_face_pair_slider(morph, "UH_BRW_05a_0", "UH_BRW_04a_0",
                           overrides.brow_height_weight);
  }
  if (overrides.override_chin_height) {
    apply_face_pair_slider(morph, "UH_JAW_02a_0", "UH_JAW_06a_0",
                           overrides.chin_height_weight);
  }
  if (overrides.override_chin_depth) {
    apply_face_pair_slider(morph, "UH_JAW_03a_0", "UH_JAW_04a_0",
                           overrides.chin_depth_weight);
  }
  if (overrides.override_chin_width) {
    apply_face_pair_slider(morph, "UH_JAW_05a_0", "UH_JAW_07a_0",
                           overrides.chin_width_weight);
  }
  if (overrides.override_jaw_width) {
    apply_face_pair_slider(morph, "UH_JAW_09a_0", "UH_JAW_10a_0",
                           overrides.jaw_width_weight);
  }
  if (overrides.override_ear_height) {
    apply_face_pair_slider(morph, "UH_EAR_01a_0", "UH_EAR_06a_0",
                           overrides.ear_height_weight);
  }
  if (overrides.override_ear_size) {
    apply_face_pair_slider(morph, "UH_EAR_05a_0", "UH_EAR_03a_0",
                           overrides.ear_size_weight);
  }
  if (overrides.override_neck_thickness) {
    apply_face_pair_slider(morph, "UH_NEC_02a_0", "UH_NEC_03a_0",
                           overrides.neck_thickness_weight);
  }
  prune_zero_weights(morph);
}

[[nodiscard]] FaceShadeInputs face_shade_from_morph(const HeadMorph& morph) {
  FaceShadeInputs inputs;
  inputs.diffuse = morph.face_diffuse;
  inputs.age_diffuse = morph.face_age_diffuse;
  inputs.normal = morph.face_normal;
  inputs.age_normal = morph.face_age_normal;
  inputs.brow_stubble = morph.face_brow_stubble;
  inputs.age_weight = morph.face_age_weight;
  inputs.tint_mask_colours = morph.tint_mask_colours;
  inputs.has_tint_mask_colours = morph.has_tint_mask_colours;
  inputs.hair_weights = morph.facial_hair_weights;
  inputs.hair_colour = morph.facial_hair_colour;
  inputs.has_facial_hair = morph.has_facial_hair;
  inputs.tattoo_mask = morph.tattoo_mask;
  inputs.tattoo_weights = morph.tattoo_weights;
  inputs.tattoo_colour = morph.tattoo_colour;
  inputs.has_tattoo = morph.has_tattoo;
  return inputs;
}

[[nodiscard]] std::string normalized_dds_name(std::string raw) {
  std::transform(raw.begin(), raw.end(), raw.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  if (raw.size() < 4 || raw.compare(raw.size() - 4, 4, ".dds") != 0) {
    raw += ".dds";
  }
  return raw;
}

[[nodiscard]] bool is_face_material_name(int tint_class, std::string_view name) {
  if (tint_class != 2) {
    return false;
  }
  std::string lowered(name);
  std::transform(lowered.begin(), lowered.end(), lowered.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return lowered.find("_hed") != std::string::npos;
}

[[nodiscard]] bool face_hair_active(const FaceShadeInputs& inputs) {
  if (!inputs.has_facial_hair) {
    return false;
  }
  for (const auto& weights : inputs.hair_weights) {
    for (const float value : weights) {
      if (std::fabs(value) > 0.001F) {
        return true;
      }
    }
  }
  return false;
}

/// Bake the ``Face.mat`` morph layers (age diffuse blend, tint-mask palette with
/// RGB lip/eye/blush and alpha skin weights, eyebrow/beard mask) into `output`.
[[nodiscard]] bool bake_morph_face_texture(const ResourceManager& manager,
                                           const dao::render::Texture& source,
                                           const dao::render::Texture* tint_mask,
                                           const FaceShadeInputs& shade,
                                           dao::render::Texture& output,
                                           bool& palette_baked) {
  const bool bake_prof = std::getenv("DAO_PLAYER_PROFILE") != nullptr;
  auto stamp = [] { return std::chrono::steady_clock::now(); };
  auto elapsed = [](auto a, auto b) {
    return std::chrono::duration<double, std::milli>(b - a).count();
  };
  auto b0 = stamp();
  output = dao::render::Texture{};
  bool loaded = false;
  if (!shade.diffuse.empty()) {
    if (const auto diffuse = load_dds_shared(manager, shade.diffuse); diffuse != nullptr) {
      output = *diffuse;
      loaded = true;
    }
  } else if (source.width > 0 && source.height > 0) {
    output = source;
    loaded = true;
  }
  if (!loaded) {
    return false;
  }
  auto b1 = stamp();
  if (!shade.age_diffuse.empty() && shade.age_weight > 0.0F) {
    const auto age_ptr = load_dds_shared(manager, shade.age_diffuse);
    if (age_ptr != nullptr && age_ptr->width == output.width && age_ptr->height == output.height) {
      const dao::render::Texture& age_texture = *age_ptr;
      const float weight = std::clamp(shade.age_weight, 0.0F, 1.0F);
      const float inverse = 1.0F - weight;
      parallel_rows(output.height, [&](int y) {
        for (std::int32_t x = 0; x < output.width; ++x) {
          const std::size_t pixel =
              (static_cast<std::size_t>(y) * static_cast<std::size_t>(output.width) +
               static_cast<std::size_t>(x)) *
              4;
          if (pixel + 3 >= output.rgba.size() || pixel + 3 >= age_texture.rgba.size()) {
            continue;
          }
          for (int channel = 0; channel < 3; ++channel) {
            const float blended =
                static_cast<float>(output.rgba[pixel + channel]) * inverse +
                static_cast<float>(age_texture.rgba[pixel + channel]) * weight;
            output.rgba[pixel + channel] =
                static_cast<std::uint8_t>(std::clamp(blended + 0.5F, 0.0F, 255.0F));
          }
        }
      });
    }
  }
  auto b2 = stamp();
  palette_baked = shade.has_tint_mask_colours && tint_mask != nullptr &&
                  tint_mask->width > 0 && output.width > 0 && output.height > 0;
  if (palette_baked) {
    const auto& mask_texture = *tint_mask;
    const auto& diffuse_opacity = shade.tint_mask_colours[0];
    parallel_rows(output.height, [&](int y) {
      const int my = std::clamp(static_cast<int>((y * mask_texture.height) / output.height),
                                0, mask_texture.height - 1);
      for (std::int32_t x = 0; x < output.width; ++x) {
        const int mx = std::clamp(static_cast<int>((x * mask_texture.width) / output.width),
                                  0, mask_texture.width - 1);
        const auto* mask =
            mask_texture.rgba.data() +
            (static_cast<std::size_t>(my) * mask_texture.width + mx) * 4;
        const std::size_t pixel = (static_cast<std::size_t>(y) * output.width + x) * 4;
        float result[3] = {static_cast<float>(output.rgba[pixel + 0]),
                           static_cast<float>(output.rgba[pixel + 1]),
                           static_cast<float>(output.rgba[pixel + 2])};
        for (int channel = 0; channel < 4; ++channel) {
          const float weight =
              static_cast<float>(mask[channel]) / 255.0F *
              std::clamp(diffuse_opacity[static_cast<std::size_t>(channel)], 0.0F, 1.0F);
          if (weight <= 0.0F) {
            continue;
          }
          const auto& tint = shade.tint_mask_colours[2 + 2 * channel];
          for (int component = 0; component < 3; ++component) {
            result[component] *=
                1.0F + (tint[static_cast<std::size_t>(component)] - 1.0F) * weight;
          }
        }
        for (int component = 0; component < 3; ++component) {
          output.rgba[pixel + component] = static_cast<std::uint8_t>(
              std::clamp(result[component] + 0.5F, 0.0F, 255.0F));
        }
      }
    });
  }
  auto b3 = stamp();
  if (face_hair_active(shade) && output.width > 0 && output.height > 0) {
    const auto stubble_ptr = load_dds_shared(
        manager, shade.brow_stubble.empty() ? "uh_hed_stb_0t.dds" : shade.brow_stubble);
    if (stubble_ptr != nullptr && stubble_ptr->width > 0 && stubble_ptr->height > 0) {
      const dao::render::Texture& stubble = *stubble_ptr;
      const float hair_r = std::clamp(shade.hair_colour[0], 0.0F, 1.0F) * 255.0F;
      const float hair_g = std::clamp(shade.hair_colour[1], 0.0F, 1.0F) * 255.0F;
      const float hair_b = std::clamp(shade.hair_colour[2], 0.0F, 1.0F) * 255.0F;
      parallel_rows(output.height, [&](int y) {
        const int sy = std::clamp(static_cast<int>((y * stubble.height) / output.height), 0,
                                  stubble.height - 1);
        for (std::int32_t x = 0; x < output.width; ++x) {
          const int sx = std::clamp(static_cast<int>((x * stubble.width) / output.width), 0,
                                    stubble.width - 1);
          const auto* texel = stubble.rgba.data() +
                              (static_cast<std::size_t>(sy) * stubble.width + sx) * 4;
          float brow_mask = 0.0F;
          float beard_mask = 0.0F;
          for (int channel = 0; channel < 4; ++channel) {
            const float mask = static_cast<float>(texel[channel]) / 255.0F;
            if (sy <= 120) {
              brow_mask += mask *
                           std::clamp(shade.hair_weights[0][static_cast<std::size_t>(channel)],
                                      0.0F, 1.0F);
            } else {
              beard_mask += mask *
                            std::clamp(shade.hair_weights[1][static_cast<std::size_t>(channel)],
                                       0.0F, 1.0F);
            }
          }
          const float mask = std::clamp(brow_mask + beard_mask, 0.0F, 1.0F);
          if (mask <= 0.0F) {
            continue;
          }
          const std::size_t pixel = (static_cast<std::size_t>(y) * output.width + x) * 4;
          const float inverse = 1.0F - mask;
          const float hair[3] = {hair_r, hair_g, hair_b};
          for (int component = 0; component < 3; ++component) {
            const float blended =
                static_cast<float>(output.rgba[pixel + component]) * inverse +
                hair[component] * mask;
            output.rgba[pixel + component] = static_cast<std::uint8_t>(
                std::clamp(blended + 0.5F, 0.0F, 255.0F));
          }
        }
      });
    }
  }
  auto b4 = stamp();
  static_cast<void>(apply_tattoo_layer(manager, shade, output));
  auto b5 = stamp();
  if (bake_prof) {
    std::fprintf(stderr, "face bake: src=%.2f age=%.2f palette=%.2f stubble=%.2f tattoo=%.2f total=%.2f\n",
                 elapsed(b0, b1), elapsed(b1, b2), elapsed(b2, b3), elapsed(b3, b4),
                 elapsed(b4, b5), elapsed(b0, b5));
  }
  return true;
}

[[nodiscard]] bool apply_tattoo_layer(const ResourceManager& manager,
                                      const FaceShadeInputs& shade,
                                      dao::render::Texture& face_texture) {
  if (!shade.has_tattoo || shade.tattoo_mask.empty() || face_texture.width <= 0 ||
      face_texture.height <= 0) {
    return false;
  }
  float total_weight = 0.0F;
  for (const float weight : shade.tattoo_weights) {
    total_weight += std::clamp(weight, 0.0F, 1.0F);
  }
  if (total_weight <= 0.0001F) {
    return false;
  }
  const auto mask_ptr = load_dds_shared(manager, shade.tattoo_mask);
  if (mask_ptr == nullptr || mask_ptr->width <= 0 || mask_ptr->height <= 0) {
    return false;
  }
  const dao::render::Texture& mask = *mask_ptr;
  const float colour[3] = {std::clamp(shade.tattoo_colour[0], 0.0F, 1.0F) * 255.0F,
                           std::clamp(shade.tattoo_colour[1], 0.0F, 1.0F) * 255.0F,
                           std::clamp(shade.tattoo_colour[2], 0.0F, 1.0F) * 255.0F};
  parallel_rows(face_texture.height, [&](int y) {
    const int my = std::clamp(static_cast<int>((y * mask.height) / face_texture.height), 0,
                              mask.height - 1);
    for (std::int32_t x = 0; x < face_texture.width; ++x) {
      const int mx = std::clamp(static_cast<int>((x * mask.width) / face_texture.width), 0,
                                mask.width - 1);
      const auto* texel = mask.rgba.data() +
                          (static_cast<std::size_t>(my) * mask.width + mx) * 4;
      float weight = 0.0F;
      for (std::size_t channel = 0; channel < 4; ++channel) {
        weight += static_cast<float>(texel[channel]) / 255.0F *
                  std::clamp(shade.tattoo_weights[channel], 0.0F, 1.0F);
      }
      weight = std::clamp(weight, 0.0F, 1.0F);
      if (weight <= 0.0F) {
        continue;
      }
      const std::size_t pixel =
          (static_cast<std::size_t>(y) * face_texture.width + x) * 4;
      const float inverse = 1.0F - weight;
      for (int component = 0; component < 3; ++component) {
        const float blended = static_cast<float>(face_texture.rgba[pixel + component]) * inverse +
                              colour[component] * weight;
        face_texture.rgba[pixel + component] =
            static_cast<std::uint8_t>(std::clamp(blended + 0.5F, 0.0F, 255.0F));
      }
    }
  });
  return true;
}

/// Load and blend the face's base/age normal map and perturb `batch` vertex
/// normals (walk-mode player and live actors both need the same shading).
void apply_morph_face_normal_map(const ResourceManager& manager,
                                 const std::string& material_name,
                                 const FaceShadeInputs& shade, Batch& batch,
                                 const dao::render::Texture* shared_normal) {
  if (batch.vertices.empty()) {
    return;
  }
  // Fast path: the shared material cache already decoded and unpacked the
  // material's normal map (DXT5nm). Reusing it avoids re-reading/unpacking the
  // DDS on every chargen slider tick; only the cheap per-vertex lookup remains.
  if (shared_normal != nullptr && shared_normal->width > 0 && shared_normal->height > 0 &&
      shade.normal.empty() &&
      (shade.age_normal.empty() || shade.age_weight <= 0.0F)) {
    apply_vertex_normal_map(batch, *shared_normal);
    return;
  }
  std::string normal_name = shade.normal;
  if (normal_name.empty()) {
    normal_name = material_texture_name(manager, material_name, "mml_tNormalMap");
  }
  if (normal_name.empty()) {
    return;
  }
  const bool use_age = !shade.age_normal.empty() && shade.age_weight > 0.0F;
  std::string cache_key = normalized_dds_name(normal_name);
  if (use_age) {
    char suffix[48];
    std::snprintf(suffix, sizeof(suffix), "|%s|%.5f", normalized_dds_name(shade.age_normal).c_str(),
                  static_cast<double>(std::clamp(shade.age_weight, 0.0F, 1.0F)));
    cache_key += suffix;
  }
  // Decoding a DXT5nm DDS and unpacking/blending every pixel cost ~11 ms on
  // each chargen rebuild even for sliders that do not touch the face normal;
  // cache the processed map by its source resources (bounded LRU).
  static std::map<std::string, std::shared_ptr<dao::render::Texture>> normal_cache;
  static std::deque<std::string> normal_order;
  auto found = normal_cache.find(cache_key);
  std::shared_ptr<dao::render::Texture> cached_normal;
  if (found != normal_cache.end()) {
    cached_normal = found->second;
  } else {
    const auto base_normal = load_dds_shared(manager, normal_name);
    if (base_normal == nullptr) {
      return;
    }
    auto processed = std::make_shared<dao::render::Texture>(*base_normal);
    unpack_dxt5nm_normal(*processed);
    if (use_age) {
      const auto age_ptr = load_dds_shared(manager, shade.age_normal);
      if (age_ptr != nullptr && age_ptr->width == processed->width &&
          age_ptr->height == processed->height) {
        dao::render::Texture age_normal = *age_ptr;
        unpack_dxt5nm_normal(age_normal);
        const float weight = std::clamp(shade.age_weight, 0.0F, 1.0F);
        const float inverse = 1.0F - weight;
        parallel_rows(processed->height, [&](int y) {
          for (std::int32_t x = 0; x < processed->width; ++x) {
            const std::size_t pixel =
                (static_cast<std::size_t>(y) * static_cast<std::size_t>(processed->width) +
                 static_cast<std::size_t>(x)) *
                4;
            if (pixel + 3 >= processed->rgba.size() || pixel + 3 >= age_normal.rgba.size()) {
              continue;
            }
            float vector[3]{};
            for (int channel = 0; channel < 3; ++channel) {
              const float base_value =
                  static_cast<float>(processed->rgba[pixel + channel]) / 127.5F - 1.0F;
              const float age_value =
                  static_cast<float>(age_normal.rgba[pixel + channel]) / 127.5F - 1.0F;
              vector[channel] = base_value * inverse + age_value * weight;
            }
            const float length =
                std::sqrt(vector[0] * vector[0] + vector[1] * vector[1] + vector[2] * vector[2]);
            if (length < 1e-5F) {
              vector[2] = 1.0F;
            } else {
              for (int channel = 0; channel < 3; ++channel) {
                vector[channel] /= length;
              }
            }
            for (int channel = 0; channel < 3; ++channel) {
              processed->rgba[pixel + channel] = static_cast<std::uint8_t>(std::clamp(
                  (vector[channel] * 0.5F + 0.5F) * 255.0F + 0.5F, 0.0F, 255.0F));
            }
          }
        });
      }
    }
    cached_normal = processed;
    normal_cache[cache_key] = cached_normal;
    normal_order.push_back(cache_key);
    while (normal_order.size() > 8) {
      normal_cache.erase(normal_order.front());
      normal_order.pop_front();
    }
  }
  apply_vertex_normal_map(batch, *cached_normal);
}

}  // namespace dao::viewer
