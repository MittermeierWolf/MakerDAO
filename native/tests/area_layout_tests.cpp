#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "dao/world/area_layout.hpp"
#include "dao/world/navigation.hpp"

namespace {

using Bytes = std::vector<std::byte>;

#define CHECK(condition)                                                                        \
  do {                                                                                          \
    if (!(condition)) {                                                                         \
      throw std::runtime_error(std::string(__FILE__) + ":" + std::to_string(__LINE__) +         \
                               ": check failed: " #condition);                                   \
    }                                                                                           \
  } while (false)

void check_close(double actual, double expected, double tolerance = 1e-9) {
  if (std::abs(actual - expected) > tolerance) {
    throw std::runtime_error(std::string(__FILE__) + ":" + std::to_string(__LINE__) +
                             ": expected " + std::to_string(expected) + " but got " +
                             std::to_string(actual));
  }
}

void set_u8(Bytes& data, std::size_t offset, std::uint8_t value) {
  data[offset] = static_cast<std::byte>(value);
}

void set_u16(Bytes& data, std::size_t offset, std::uint16_t value) {
  for (std::size_t index = 0; index < 2; ++index) {
    data[offset + index] = static_cast<std::byte>((value >> (8 * index)) & 0xFF);
  }
}

void set_u32(Bytes& data, std::size_t offset, std::uint32_t value) {
  for (std::size_t index = 0; index < 4; ++index) {
    data[offset + index] = static_cast<std::byte>((value >> (8 * index)) & 0xFF);
  }
}

void set_u32be(Bytes& data, std::size_t offset, std::uint32_t value) {
  for (std::size_t index = 0; index < 4; ++index) {
    data[offset + index] = static_cast<std::byte>((value >> (8 * (3 - index))) & 0xFF);
  }
}

void set_ascii(Bytes& data, std::size_t offset, std::string_view text) {
  for (std::size_t index = 0; index < text.size(); ++index) {
    data[offset + index] = static_cast<std::byte>(static_cast<unsigned char>(text[index]));
  }
}

class Builder {
 public:
  std::size_t add_template(std::uint32_t label, std::uint32_t size) {
    templates_.push_back({label, size, {}});
    return templates_.size() - 1;
  }

  void add_field(std::size_t template_index, std::uint32_t label, std::uint16_t type,
                 std::uint16_t flags, std::uint32_t offset) {
    templates_[template_index].fields.push_back({label, type, flags, offset});
  }

  void put_u8(std::size_t offset, std::uint8_t value) {
    ensure(offset + 1);
    set_u8(data_, offset, value);
  }

  void put_u16(std::size_t offset, std::uint16_t value) {
    ensure(offset + 2);
    set_u16(data_, offset, value);
  }

  void put_u32(std::size_t offset, std::uint32_t value) {
    ensure(offset + 4);
    set_u32(data_, offset, value);
  }

  void put_f32(std::size_t offset, float value) {
    put_u32(offset, std::bit_cast<std::uint32_t>(value));
  }

  void put_utf16(std::size_t offset, std::u16string_view text) {
    put_u32(offset, static_cast<std::uint32_t>(text.size()));
    for (std::size_t index = 0; index < text.size(); ++index) {
      put_u16(offset + 4 + index * 2, text[index]);
    }
  }

  [[nodiscard]] Bytes build(std::string_view file_type) {
    constexpr std::size_t kHeaderSize = 0x1C;
    constexpr std::size_t kTemplateSize = 16;
    constexpr std::size_t kFieldSize = 12;

    std::size_t field_total = 0;
    for (const auto& structure : templates_) {
      field_total += structure.fields.size();
    }
    const std::size_t fields_base = kHeaderSize + templates_.size() * kTemplateSize;
    const std::size_t data_offset = fields_base + field_total * kFieldSize;

    Bytes out(data_offset + data_.size(), std::byte{0});
    set_ascii(out, 0, "GFF ");
    set_ascii(out, 4, "V4.0");
    set_ascii(out, 8, "PC  ");
    set_ascii(out, 12, file_type.substr(0, 4));
    set_ascii(out, 16, "V4.0");
    set_u32(out, 0x14, static_cast<std::uint32_t>(templates_.size()));
    set_u32(out, 0x18, static_cast<std::uint32_t>(data_offset));

    std::size_t cursor = 0;
    for (std::size_t index = 0; index < templates_.size(); ++index) {
      const auto base = kHeaderSize + index * kTemplateSize;
      const auto& structure = templates_[index];
      set_u32be(out, base, structure.label);
      set_u32(out, base + 4, static_cast<std::uint32_t>(structure.fields.size()));
      const auto field_offset =
          structure.fields.empty()
              ? 0xFFFFFFFFU
              : static_cast<std::uint32_t>(fields_base + cursor * kFieldSize);
      set_u32(out, base + 8, field_offset);
      set_u32(out, base + 12, structure.size);
      for (const auto& field : structure.fields) {
        const auto field_base = fields_base + cursor * kFieldSize;
        set_u32(out, field_base, field.label);
        const auto type_and_flags =
            static_cast<std::uint32_t>(field.type) | (static_cast<std::uint32_t>(field.flags) << 16);
        set_u32(out, field_base + 4, type_and_flags);
        set_u32(out, field_base + 8, field.offset);
        ++cursor;
      }
    }
    for (std::size_t index = 0; index < data_.size(); ++index) {
      out[data_offset + index] = data_[index];
    }
    return out;
  }

 private:
  struct FieldSpec {
    std::uint32_t label;
    std::uint16_t type;
    std::uint16_t flags;
    std::uint32_t offset;
  };
  struct TemplateSpec {
    std::uint32_t label;
    std::uint32_t size;
    std::vector<FieldSpec> fields;
  };

  void ensure(std::size_t size) {
    if (data_.size() < size) {
      data_.resize(size, std::byte{0});
    }
  }

  std::vector<TemplateSpec> templates_;
  Bytes data_;
};

constexpr std::uint16_t kTypeUint8 = 0;
constexpr std::uint16_t kTypeSint8 = 1;
constexpr std::uint16_t kTypeSint16 = 3;
constexpr std::uint16_t kTypeSint32 = 5;
constexpr std::uint16_t kTypeFloat32 = 8;
constexpr std::uint16_t kTypeVector3f = 10;
constexpr std::uint16_t kTypeString = 14;
constexpr std::uint16_t kFlagList = 0x8000;
constexpr std::uint16_t kFlagStruct = 0x4000;
constexpr std::uint16_t kFlagReference = 0x2000;

constexpr std::size_t kAreaAt = 0;
constexpr std::size_t kRoomAt = 124;
constexpr std::size_t kArpaAt = 160;
constexpr std::size_t kNaviAt = 176;
constexpr std::size_t kPhysicsAt = 256;
constexpr std::size_t kAreaNameAt = 272;
constexpr std::size_t kRoomFileAt = 300;
constexpr std::size_t kDataBlockAt = 340;
constexpr std::size_t kHeightBlockAt = 360;
constexpr std::size_t kRoomIdBlockAt = 384;
constexpr std::size_t kLinkBlockAt = 400;

Bytes make_arl_payload() {
  Builder builder;
  const auto area = builder.add_template(0x41524541U, 60);
  builder.add_field(area, dao::world::kAreaId, kTypeSint32, 0, 0);
  builder.add_field(area, dao::world::kAreaName, kTypeString, 0, 4);
  builder.add_field(area, dao::world::kAreaCenter, kTypeVector3f, 0, 8);
  builder.add_field(area, dao::world::kAreaChunkIsChunk, kTypeSint8, 0, 20);
  builder.add_field(area, dao::world::kAreaChunkRows, kTypeSint32, 0, 24);
  builder.add_field(area, dao::world::kAreaChunkColumns, kTypeSint32, 0, 28);
  builder.add_field(area, dao::world::kAreaChunkWidth, kTypeFloat32, 0, 32);
  builder.add_field(area, dao::world::kAreaChunkHeight, kTypeFloat32, 0, 36);
  builder.add_field(area, dao::world::kAreaRoomList, 1, kFlagList | kFlagStruct, 40);
  builder.add_field(area, dao::world::kAreaPathfindExport, 2, kFlagStruct | kFlagReference, 44);
  builder.add_field(area, dao::world::kAreaCutoffHeight, kTypeSint32, 0, 48);
  builder.add_field(area, dao::world::kAreaCutoffEnabled, kTypeSint32, 0, 52);
  builder.add_field(area, dao::world::kAreaLightSubsetTotal, kTypeSint32, 0, 56);

  const auto room = builder.add_template(0x524F4F4DU, 32);
  builder.add_field(room, dao::world::kRoomId, kTypeSint32, 0, 0);
  builder.add_field(room, dao::world::kRoomFile, kTypeString, 0, 4);
  builder.add_field(room, dao::world::kRoomLowerLeft, kTypeVector3f, 0, 8);
  builder.add_field(room, dao::world::kRoomUpperRight, kTypeVector3f, 0, 20);

  const auto arpa = builder.add_template(0x41525041U, 4);
  builder.add_field(arpa, dao::world::kArpaAreaGrid, 3, kFlagStruct | kFlagReference, 0);

  const auto navi = builder.add_template(0x4E415649U, 68);
  builder.add_field(navi, dao::world::kNavColumns, kTypeSint32, 0, 0);
  builder.add_field(navi, dao::world::kNavRows, kTypeSint32, 0, 4);
  builder.add_field(navi, dao::world::kNavCellSize, kTypeFloat32, 0, 8);
  builder.add_field(navi, dao::world::kNavClearance, kTypeFloat32, 0, 12);
  builder.add_field(navi, dao::world::kNavBasePosition, kTypeVector3f, 0, 16);
  builder.add_field(navi, dao::world::kNavNormal, kTypeVector3f, 0, 28);
  builder.add_field(navi, dao::world::kNavAbstractSectorSize, kTypeSint32, 0, 40);
  builder.add_field(navi, dao::world::kNavLinkRoomId, kTypeFloat32, 0, 44);
  builder.add_field(navi, dao::world::kNavStaticPhysics, 4, kFlagStruct | kFlagReference, 48);
  builder.add_field(navi, dao::world::kNavGridData, kTypeUint8, kFlagList, 52);
  builder.add_field(navi, dao::world::kNavGridHeight, kTypeSint16, kFlagList, 56);
  builder.add_field(navi, dao::world::kNavRoomId, kTypeSint8, kFlagList, 60);
  builder.add_field(navi, dao::world::kNavLink, kTypeUint8, kFlagList, 64);

  builder.add_template(0x53504859U, 4);

  builder.put_u32(kAreaAt + 0, 42);
  builder.put_u32(kAreaAt + 4, static_cast<std::uint32_t>(kAreaNameAt));
  builder.put_f32(kAreaAt + 8, 1.0F);
  builder.put_f32(kAreaAt + 12, 2.0F);
  builder.put_f32(kAreaAt + 16, 3.0F);
  builder.put_u8(kAreaAt + 20, 1);
  builder.put_u32(kAreaAt + 24, 2);
  builder.put_u32(kAreaAt + 28, 3);
  builder.put_f32(kAreaAt + 32, 64.0F);
  builder.put_f32(kAreaAt + 36, 32.0F);
  builder.put_u32(kAreaAt + 40, static_cast<std::uint32_t>(kRoomAt - 4));
  builder.put_u32(kAreaAt + 44, static_cast<std::uint32_t>(kArpaAt));
  builder.put_u32(kAreaAt + 48, 12);
  builder.put_u32(kAreaAt + 52, 0);
  builder.put_u32(kAreaAt + 56, 5);

  builder.put_u32(kRoomAt + 0, 7);
  builder.put_u32(kRoomAt + 4, static_cast<std::uint32_t>(kRoomFileAt));
  builder.put_f32(kRoomAt + 8, -1.0F);
  builder.put_f32(kRoomAt + 12, -2.0F);
  builder.put_f32(kRoomAt + 16, -3.0F);
  builder.put_f32(kRoomAt + 20, 4.0F);
  builder.put_f32(kRoomAt + 24, 5.0F);
  builder.put_f32(kRoomAt + 28, 6.0F);

  builder.put_u32(kArpaAt, static_cast<std::uint32_t>(kNaviAt));

  builder.put_u32(kNaviAt + 0, 2);
  builder.put_u32(kNaviAt + 4, 2);
  builder.put_f32(kNaviAt + 8, 0.5F);
  builder.put_f32(kNaviAt + 12, 2.0F);
  builder.put_f32(kNaviAt + 16, 10.0F);
  builder.put_f32(kNaviAt + 20, 20.0F);
  builder.put_f32(kNaviAt + 24, 30.0F);
  builder.put_f32(kNaviAt + 28, 0.0F);
  builder.put_f32(kNaviAt + 32, 0.0F);
  builder.put_f32(kNaviAt + 36, 1.0F);
  builder.put_u32(kNaviAt + 40, 16);
  builder.put_f32(kNaviAt + 44, 0.25F);
  builder.put_u32(kNaviAt + 48, static_cast<std::uint32_t>(kPhysicsAt));
  builder.put_u32(kNaviAt + 52, static_cast<std::uint32_t>(kDataBlockAt));
  builder.put_u32(kNaviAt + 56, static_cast<std::uint32_t>(kHeightBlockAt));
  builder.put_u32(kNaviAt + 60, static_cast<std::uint32_t>(kRoomIdBlockAt));
  builder.put_u32(kNaviAt + 64, static_cast<std::uint32_t>(kLinkBlockAt));

  builder.put_utf16(kAreaNameAt, u"AreaName\0");
  builder.put_utf16(kRoomFileAt, u"room_0\0");

  // The room list block starts four bytes before the first element.
  builder.put_u32(kRoomAt - 4, 1);

  builder.put_u32(kDataBlockAt, 4);
  builder.put_u8(kDataBlockAt + 4, 1);
  builder.put_u8(kDataBlockAt + 5, 2);
  builder.put_u8(kDataBlockAt + 6, 3);
  builder.put_u8(kDataBlockAt + 7, 4);

  builder.put_u32(kHeightBlockAt, 4);
  builder.put_u16(kHeightBlockAt + 4, static_cast<std::uint16_t>(-10));
  builder.put_u16(kHeightBlockAt + 6, 0);
  builder.put_u16(kHeightBlockAt + 8, 10);
  builder.put_u16(kHeightBlockAt + 10, 20);

  builder.put_u32(kRoomIdBlockAt, 4);
  builder.put_u8(kRoomIdBlockAt + 4, static_cast<std::uint8_t>(-1));
  builder.put_u8(kRoomIdBlockAt + 5, 0);
  builder.put_u8(kRoomIdBlockAt + 6, 1);
  builder.put_u8(kRoomIdBlockAt + 7, 2);

  builder.put_u32(kLinkBlockAt, 4);
  builder.put_u8(kLinkBlockAt + 4, 0);
  builder.put_u8(kLinkBlockAt + 5, 1);
  builder.put_u8(kLinkBlockAt + 6, 1);
  builder.put_u8(kLinkBlockAt + 7, 0);

  return builder.build("ARL ");
}

void test_area_layout_metadata() {
  const auto payload = make_arl_payload();
  const auto layout = dao::world::parse_area_layout(payload, "synthetic.arl");

  CHECK(layout.source == "synthetic.arl");
  CHECK(layout.area_id.has_value());
  CHECK(*layout.area_id == 42);
  CHECK(layout.area_name == "AreaName");
  CHECK(layout.center.has_value());
  check_close((*layout.center)[0], 1.0);
  check_close((*layout.center)[1], 2.0);
  check_close((*layout.center)[2], 3.0);
  CHECK(layout.cutoff_height.has_value());
  CHECK(*layout.cutoff_height == 12);
  CHECK(layout.cutoff_enabled.has_value());
  CHECK(!*layout.cutoff_enabled);
  CHECK(layout.light_subset_entries.has_value());
  CHECK(*layout.light_subset_entries == 5);

  CHECK(layout.rooms.size() == 1);
  const auto& room = layout.rooms.front();
  CHECK(room.room_id.has_value());
  CHECK(*room.room_id == 7);
  CHECK(room.file == "room_0");
  CHECK(room.lower_left.has_value());
  check_close((*room.lower_left)[0], -1.0);
  CHECK(room.upper_right.has_value());
  check_close((*room.upper_right)[2], 6.0);

  CHECK(layout.chunk.has_value());
  CHECK(layout.chunk->is_chunk);
  CHECK(layout.chunk->rows.has_value());
  CHECK(*layout.chunk->rows == 2);
  CHECK(layout.chunk->columns.has_value());
  CHECK(*layout.chunk->columns == 3);
  CHECK(layout.chunk->width.has_value());
  check_close(*layout.chunk->width, 64.0);
  CHECK(layout.chunk->height.has_value());
  check_close(*layout.chunk->height, 32.0);

  CHECK(layout.navigation.has_value());
  const auto& navigation = *layout.navigation;
  CHECK(navigation.columns.has_value());
  CHECK(*navigation.columns == 2);
  CHECK(navigation.rows.has_value());
  CHECK(*navigation.rows == 2);
  CHECK(navigation.cell_size.has_value());
  check_close(*navigation.cell_size, 0.5);
  CHECK(navigation.clearance.has_value());
  check_close(*navigation.clearance, 2.0);
  CHECK(navigation.base_position.has_value());
  check_close((*navigation.base_position)[2], 30.0);
  CHECK(navigation.normal.has_value());
  check_close((*navigation.normal)[2], 1.0);
  CHECK(navigation.abstract_sector_size.has_value());
  CHECK(*navigation.abstract_sector_size == 16);
  CHECK(navigation.link_room_id.has_value());
  check_close(*navigation.link_room_id, 0.25);
  CHECK(navigation.has_static_physics);
}

void test_navigation_grid() {
  const auto payload = make_arl_payload();
  const auto grid = dao::world::parse_navigation(payload, "synthetic.arl");

  CHECK(grid.columns.has_value());
  CHECK(*grid.columns == 2);
  CHECK(grid.rows.has_value());
  CHECK(*grid.rows == 2);
  CHECK(grid.cells().has_value());
  CHECK(*grid.cells() == 4);
  CHECK(grid.data_count == 4);
  CHECK(grid.height_count == 4);
  CHECK(grid.room_id_count == 4);
  CHECK(grid.link_count == 4);
  CHECK(grid.link_id_count == 0);

  CHECK(grid.data.has_value());
  CHECK(grid.data->element_type == kTypeUint8);
  CHECK(grid.data->range_text() == std::optional<std::string>("1 4"));
  CHECK(grid.heights.has_value());
  CHECK(grid.heights->range_text() == std::optional<std::string>("-10 20"));
  CHECK(grid.room_ids.has_value());
  CHECK(grid.room_ids->range_text() == std::optional<std::string>("-1 2"));
  CHECK(grid.links.has_value());
  CHECK(grid.links->range_text() == std::optional<std::string>("0 1"));
  CHECK(!grid.link_ids.has_value());

  const auto height = grid.heights->integer_at(0);
  CHECK(height.has_value());
  CHECK(*height == -10);

  const auto metadata_only = dao::world::parse_navigation(payload, "synthetic.arl", false);
  CHECK(!metadata_only.data.has_value());
  CHECK(metadata_only.data_count == 0);
  CHECK(metadata_only.columns.has_value());
  CHECK(*metadata_only.columns == 2);
}

void test_rejects_other_file_type() {
  Builder builder;
  const auto area = builder.add_template(0x41524541U, 4);
  builder.add_field(area, dao::world::kAreaId, kTypeSint32, 0, 0);
  const auto payload = builder.build("ARE ");
  bool layout_rejected = false;
  try {
    static_cast<void>(dao::world::parse_area_layout(payload));
  } catch (const dao::world::AreaLayoutError&) {
    layout_rejected = true;
  }
  CHECK(layout_rejected);

  bool navigation_rejected = false;
  try {
    static_cast<void>(dao::world::parse_navigation(payload));
  } catch (const dao::world::NavigationError&) {
    navigation_rejected = true;
  }
  CHECK(navigation_rejected);
}

void test_typed_array_numbers() {
  dao::world::TypedArray floats;
  floats.element_type = 8;
  floats.element_size = 4;
  floats.count = 2;
  const auto first = std::bit_cast<std::uint32_t>(1.5F);
  const auto second = std::bit_cast<std::uint32_t>(-2.25F);
  floats.bytes.resize(8);
  set_u32(floats.bytes, 0, first);
  set_u32(floats.bytes, 4, second);
  CHECK(floats.range_text() == std::optional<std::string>("-2.250000 1.500000"));
  const auto value = floats.number_at(1);
  CHECK(value.has_value());
  check_close(*value, -2.25);
}

}  // namespace

int main() {
  try {
    test_area_layout_metadata();
    test_navigation_grid();
    test_rejects_other_file_type();
    test_typed_array_numbers();
    std::cout << "area layout tests passed\n";
    return 0;
  } catch (const std::exception& exception) {
    std::cerr << "area layout tests failed: " << exception.what() << '\n';
    return 1;
  }
}
