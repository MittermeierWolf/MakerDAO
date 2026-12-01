#include "dao/gff4/gff4.hpp"

#include <cstddef>
#include <cstdint>
#include <fstream>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "dao/bytes.hpp"

namespace dao::gff4 {
namespace {

constexpr std::size_t kHeaderSize = 0x1C;
constexpr std::size_t kTemplateSize = 16;
constexpr std::size_t kFieldSize = 12;
constexpr std::uint32_t kNoOffset = 0xFFFFFFFFU;

[[nodiscard]] std::string ascii_copy(std::span<const std::byte> data) {
  std::string out;
  out.reserve(data.size());
  for (const auto value : data) {
    out.push_back(std::to_integer<char>(value));
  }
  return out;
}

[[nodiscard]] std::uint32_t read_u32be(std::span<const std::byte> data, std::size_t offset) {
  return (static_cast<std::uint32_t>(std::to_integer<unsigned char>(data[offset])) << 24) |
         (static_cast<std::uint32_t>(std::to_integer<unsigned char>(data[offset + 1])) << 16) |
         (static_cast<std::uint32_t>(std::to_integer<unsigned char>(data[offset + 2])) << 8) |
         static_cast<std::uint32_t>(std::to_integer<unsigned char>(data[offset + 3]));
}

struct HeaderAndTemplates {
  GFF4Header header;
  std::vector<StructTemplate> templates;
};

[[nodiscard]] HeaderAndTemplates parse(std::span<const std::byte> data) {
  if (data.size() < kHeaderSize) {
    throw GFF4Error("file is shorter than a GFF4 header");
  }
  const ByteReader reader(data);
  if (std::string_view(reinterpret_cast<const char*>(data.data()), 4) != "GFF ") {
    throw GFF4Error("missing GFF signature");
  }
  const auto signature = ascii_copy(data.subspan(4, 4));
  if (signature != "V4.0" && signature != "V4.1") {
    throw GFF4Error("unsupported GFF version: " + signature);
  }
  if (signature == "V4.1") {
    throw GFF4Error("GFF V4.1 shared strings are not supported yet");
  }

  HeaderAndTemplates result;
  result.header.signature = signature;
  result.header.platform = ascii_copy(data.subspan(8, 4));
  result.header.file_type = ascii_copy(data.subspan(12, 4));
  result.header.type_version = ascii_copy(data.subspan(16, 4));
  result.header.struct_count = reader.u32le(0x14);
  result.header.data_offset = reader.u32le(0x18);

  if (result.header.struct_count == 0) {
    throw GFF4Error("GFF4 declares no struct templates");
  }
  if (result.header.data_offset < kHeaderSize || result.header.data_offset > data.size()) {
    throw GFF4Error("data offset 0x" + std::to_string(result.header.data_offset) +
                    " is outside the file");
  }

  const auto end =
      static_cast<std::uint64_t>(kHeaderSize) + result.header.struct_count * kTemplateSize;
  if (end > data.size()) {
    throw GFF4Error("struct template array exceeds file size");
  }

  result.templates.reserve(result.header.struct_count);
  for (std::uint32_t index = 0; index < result.header.struct_count; ++index) {
    const auto base = kHeaderSize + static_cast<std::size_t>(index) * kTemplateSize;
    StructTemplate structure;
    structure.index = index;
    structure.label = read_u32be(data, base);
    const auto field_count = reader.u32le(base + 4);
    const auto field_offset = reader.u32le(base + 8);
    structure.size = reader.u32le(base + 12);

    if (field_count != 0 && field_offset == kNoOffset) {
      throw GFF4Error("template " + std::to_string(index) + " has fields but no field offset");
    }
    if (field_count != 0) {
      const auto field_end =
          static_cast<std::uint64_t>(field_offset) + static_cast<std::uint64_t>(field_count) * kFieldSize;
      if (field_end > data.size()) {
        throw GFF4Error("field declarations of template " + std::to_string(index) +
                        " exceed file size");
      }
      structure.fields.reserve(field_count);
      for (std::uint32_t position = 0; position < field_count; ++position) {
        const auto field_base = static_cast<std::size_t>(field_offset) + position * kFieldSize;
        const auto type_and_flags = reader.u32le(field_base + 4);
        FieldDeclaration field;
        field.label = reader.u32le(field_base);
        field.type = static_cast<std::uint16_t>(type_and_flags & 0xFFFFU);
        field.flags = static_cast<std::uint16_t>((type_and_flags >> 16) & 0xFFFFU);
        field.offset = reader.u32le(field_base + 8);
        structure.fields.push_back(field);
      }
    }
    result.templates.push_back(std::move(structure));
  }
  return result;
}

}  // namespace

std::string_view to_string(FieldType type) noexcept {
  switch (type) {
    case FieldType::uint8:
      return "uint8";
    case FieldType::sint8:
      return "sint8";
    case FieldType::uint16:
      return "uint16";
    case FieldType::sint16:
      return "sint16";
    case FieldType::uint32:
      return "uint32";
    case FieldType::sint32:
      return "sint32";
    case FieldType::uint64:
      return "uint64";
    case FieldType::sint64:
      return "sint64";
    case FieldType::float32:
      return "float32";
    case FieldType::float64:
      return "float64";
    case FieldType::vector3f:
      return "vector3f";
    case FieldType::vector4f:
      return "vector4f";
    case FieldType::quaternionf:
      return "quaternionf";
    case FieldType::string:
      return "string";
    case FieldType::color4f:
      return "color4f";
    case FieldType::matrix4x4f:
      return "matrix4x4f";
    case FieldType::tlkstring:
      return "tlkstring";
    case FieldType::nds_fixed:
      return "nds_fixed";
    case FieldType::ascii_string:
      return "ascii_string";
    case FieldType::struct_value:
      return "struct";
    case FieldType::generic:
      return "generic";
  }
  return "unknown";
}

std::string_view type_name(std::uint16_t type) noexcept {
  return to_string(static_cast<FieldType>(type));
}

std::string type_name_string(std::uint16_t type) {
  const auto name = type_name(type);
  if (name == "unknown") {
    return "unknown_" + std::to_string(type);
  }
  return std::string(name);
}

std::optional<std::string> label_tag(std::uint32_t label) {
  std::string tag;
  tag.reserve(4);
  for (int shift = 24; shift >= 0; shift -= 8) {
    const auto character = static_cast<unsigned char>((label >> shift) & 0xFFU);
    if (character < 32 || character >= 127) {
      return std::nullopt;
    }
    tag.push_back(static_cast<char>(character));
  }
  return tag;
}

std::optional<std::string_view> known_field_label(std::uint32_t label) noexcept {
  switch (label) {
    case 3290:
      return "RimTreeRootNode";
    case 3291:
      return "RimTreeRimList";
    case 3292:
      return "RimTreeChildList";
    case 3293:
      return "RimTreeNodeTag";
    case 3294:
      return "RimTreeNodeResRef";
    case 17000:
      return "ScriptVarTable";
    case 17001:
      return "ScriptVarTableName";
    case 17002:
      return "ScriptVarTableType";
    case 17003:
      return "ScriptVarTableValue";
    case 17100:
      return "CampaignCIFEntryAreaList";
    case 17101:
      return "CampaignCIFEntryArea";
    case 17102:
      return "CampaignCIFEntryPosition";
    case 17103:
      return "CampaignCIFEntryOrientation";
    case 17104:
      return "CampaignCIFEntryScript";
    case 17105:
      return "CampaignCIFEntryClientScript";
    case 17106:
      return "CampaignCIFDisplayNameENUS";
    case 17107:
      return "CampaignCIFDisplayNameFRFR";
    case 17108:
      return "CampaignCIFDisplayNameDEDE";
    case 17109:
      return "CampaignCIFDisplayNamePLPL";
    case 17110:
      return "CampaignCIFDisplayNameRURU";
    case 17111:
      return "CampaignCIFDisplayNameITIT";
    case 17112:
      return "CampaignCIFDisplayNameESES";
    case 17113:
      return "CampaignCIFDisplayNameHUHU";
    case 17114:
      return "CampaignCIFDisplayNameCSCZ";
    case 17115:
      return "CampaignCIFDescriptionENUS";
    case 17116:
      return "CampaignCIFDescriptionFRFR";
    case 17117:
      return "CampaignCIFDescriptionDEDE";
    case 17118:
      return "CampaignCIFDescriptionPLPL";
    case 17119:
      return "CampaignCIFDescriptionRURU";
    case 17120:
      return "CampaignCIFDescriptionITIT";
    case 17121:
      return "CampaignCIFDescriptionESES";
    case 17122:
      return "CampaignCIFDescriptionHUHU";
    case 17123:
      return "CampaignCIFDescriptionCSCZ";
    case 17124:
      return "CampaignCIFPackagesList";
    default:
      return std::nullopt;
  }
}

GFF4Structure parse_gff4_structure(std::span<const std::byte> data, std::string source) {
  auto parsed = parse(data);
  GFF4Structure result;
  result.source = std::move(source);
  result.header = std::move(parsed.header);
  result.templates = std::move(parsed.templates);
  return result;
}

GFF4Structure read_gff4_structure(const std::filesystem::path& path) {
  std::ifstream stream(path, std::ios::binary);
  if (!stream) {
    throw GFF4Error("cannot open " + path.string());
  }
  stream.seekg(0, std::ios::end);
  const auto end = stream.tellg();
  if (end < 0) {
    throw GFF4Error("cannot determine the size of " + path.string());
  }
  std::vector<std::byte> data(static_cast<std::size_t>(end));
  stream.seekg(0, std::ios::beg);
  if (!data.empty()) {
    stream.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()));
    if (!stream) {
      throw GFF4Error("short read for " + path.string());
    }
  }
  return parse_gff4_structure(data, path.string());
}

}  // namespace dao::gff4
