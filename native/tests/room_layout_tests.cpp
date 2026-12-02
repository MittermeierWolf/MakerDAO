#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "dao/world/room_layout.hpp"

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

constexpr std::uint16_t kTypeSint8 = 1;
constexpr std::uint16_t kTypeSint32 = 5;
constexpr std::uint16_t kTypeFloat32 = 8;
constexpr std::uint16_t kTypeVector3f = 10;
constexpr std::uint16_t kTypeQuaternionf = 13;
constexpr std::uint16_t kTypeString = 14;
constexpr std::uint16_t kFlagList = 0x8000;
constexpr std::uint16_t kFlagStruct = 0x4000;

constexpr std::size_t kRoomSize = 112;
constexpr std::size_t kModelSize = 96;

// Data-relative offsets of the synthetic payload.
constexpr std::size_t kRoomAt = 0;
constexpr std::size_t kScatterAt = 208;
constexpr std::size_t kScatterMsiAt = 240;
constexpr std::size_t kNameAt = 272;
constexpr std::size_t kFileAt = 304;
constexpr std::size_t kInstanceAt = 336;
constexpr std::size_t kAnimationAt = 368;
constexpr std::size_t kBlendAt = 400;
constexpr std::size_t kModelListAt = 432;
constexpr std::size_t kModelElementAt = kModelListAt + 4;

void add_room_template(Builder& builder) {
  const auto room = builder.add_template(0x524F4F4DU, static_cast<std::uint32_t>(kRoomSize));
  builder.add_field(room, 4, kTypeVector3f, 0x0000, 0);
  builder.add_field(room, 5, kTypeQuaternionf, 0x0000, 16);
  builder.add_field(room, 3050, 1, kFlagList | kFlagStruct, 104);
  builder.add_field(room, 3165, kTypeVector3f, 0x0000, 48);
  builder.add_field(room, 3166, kTypeFloat32, 0x0000, 68);
  builder.add_field(room, 3167, kTypeFloat32, 0x0000, 72);
  builder.add_field(room, 3168, kTypeSint8, 0x0000, 109);
  builder.add_field(room, 3169, kTypeFloat32, 0x0000, 64);
  builder.add_field(room, 3373, kTypeString, 0x0000, 96);
  builder.add_field(room, 3374, kTypeString, 0x0000, 100);
}

void add_model_template(Builder& builder) {
  const auto model = builder.add_template(0x4D444C20U, static_cast<std::uint32_t>(kModelSize));
  builder.add_field(model, 4, kTypeVector3f, 0x0000, 0);
  builder.add_field(model, 5, kTypeQuaternionf, 0x0000, 16);
  builder.add_field(model, 3059, kTypeFloat32, 0x0000, 60);
  builder.add_field(model, 3061, kTypeSint32, 0x0000, 48);
  builder.add_field(model, 3062, kTypeString, 0x0000, 52);
  builder.add_field(model, 3063, kTypeString, 0x0000, 56);
  builder.add_field(model, 3320, kTypeString, 0x0000, 64);
  builder.add_field(model, 3321, kTypeVector3f, 0x0000, 32);
  builder.add_field(model, 3322, kTypeFloat32, 0x0000, 72);
  builder.add_field(model, 3504, kTypeString, 0x0000, 76);
  builder.add_field(model, 3505, kTypeString, 0x0000, 80);
}

Bytes make_rml_payload(bool with_model) {
  Builder builder;
  add_room_template(builder);
  add_model_template(builder);

  builder.put_f32(kRoomAt + 0, 1.5F);
  builder.put_f32(kRoomAt + 4, 2.5F);
  builder.put_f32(kRoomAt + 8, 3.5F);
  builder.put_f32(kRoomAt + 16, 0.0F);
  builder.put_f32(kRoomAt + 20, 0.0F);
  builder.put_f32(kRoomAt + 24, 0.0F);
  builder.put_f32(kRoomAt + 28, 1.0F);
  builder.put_f32(kRoomAt + 48, 0.25F);
  builder.put_f32(kRoomAt + 52, 0.5F);
  builder.put_f32(kRoomAt + 56, 0.75F);
  builder.put_f32(kRoomAt + 64, 10.0F);
  builder.put_f32(kRoomAt + 68, 240.0F);
  builder.put_f32(kRoomAt + 72, 0.4F);
  builder.put_u32(kRoomAt + 96, static_cast<std::uint32_t>(kScatterAt));
  builder.put_u32(kRoomAt + 100, static_cast<std::uint32_t>(kScatterMsiAt));
  builder.put_u32(kRoomAt + 104, static_cast<std::uint32_t>(kModelListAt));
  builder.put_u8(kRoomAt + 109, 1);

  builder.put_utf16(kScatterAt, u"scatter_proto");
  builder.put_utf16(kScatterMsiAt, u"scatter_msi");
  builder.put_utf16(kNameAt, u"model_name\0");
  builder.put_utf16(kFileAt, u"model_file");
  builder.put_utf16(kInstanceAt, u"instance_1");
  builder.put_utf16(kAnimationAt, u"idle");
  builder.put_utf16(kBlendAt, u"blend");

  builder.put_u32(kModelListAt, with_model ? 1U : 0U);
  if (with_model) {
    const auto element = kModelElementAt;
    builder.put_f32(element + 0, -5.0F);
    builder.put_f32(element + 4, -6.0F);
    builder.put_f32(element + 8, 7.0F);
    builder.put_f32(element + 16, 0.0F);
    builder.put_f32(element + 20, 0.0F);
    builder.put_f32(element + 24, 0.70710678F);
    builder.put_f32(element + 28, 0.70710678F);
    builder.put_f32(element + 32, -5.5F);
    builder.put_f32(element + 36, -6.5F);
    builder.put_f32(element + 40, 7.5F);
    builder.put_u32(element + 48, 42);
    builder.put_u32(element + 52, static_cast<std::uint32_t>(kNameAt));
    builder.put_u32(element + 56, static_cast<std::uint32_t>(kFileAt));
    builder.put_f32(element + 60, 2.0F);
    builder.put_u32(element + 64, static_cast<std::uint32_t>(kInstanceAt));
    builder.put_f32(element + 72, 8.25F);
    builder.put_u32(element + 76, static_cast<std::uint32_t>(kAnimationAt));
    builder.put_u32(element + 80, static_cast<std::uint32_t>(kBlendAt));
  }
  return builder.build("RML ");
}

void test_room_layout() {
  const auto payload = make_rml_payload(true);
  const auto layout = dao::world::parse_room_layout(payload, "synthetic.rml");

  CHECK(layout.entry == "synthetic.rml");
  CHECK(layout.position.has_value());
  check_close((*layout.position)[0], 1.5);
  check_close((*layout.position)[1], 2.5);
  check_close((*layout.position)[2], 3.5);
  CHECK(layout.orientation.has_value());
  check_close((*layout.orientation)[3], 1.0);
  CHECK(layout.fog.enabled.has_value());
  CHECK(*layout.fog.enabled);
  CHECK(layout.fog.color.has_value());
  check_close((*layout.fog.color)[0], 0.25);
  check_close((*layout.fog.color)[1], 0.5);
  check_close((*layout.fog.color)[2], 0.75);
  CHECK(layout.fog.min_distance.has_value());
  check_close(*layout.fog.min_distance, 10.0);
  CHECK(layout.fog.max_distance.has_value());
  check_close(*layout.fog.max_distance, 240.0);
  CHECK(layout.fog.max_intensity.has_value());
  check_close(*layout.fog.max_intensity, 0.4F);
  CHECK(layout.scatter_prototype == "scatter_proto");
  CHECK(layout.scatter_msi_data == "scatter_msi");

  CHECK(layout.models.size() == 1);
  const auto& model = layout.models.front();
  CHECK(model.model_id.has_value());
  CHECK(*model.model_id == 42);
  CHECK(model.name == "model_name");
  CHECK(model.file == "model_file");
  CHECK(model.scale.has_value());
  check_close(*model.scale, 2.0);
  CHECK(model.position.has_value());
  check_close((*model.position)[0], -5.0);
  check_close((*model.position)[1], -6.0);
  check_close((*model.position)[2], 7.0);
  CHECK(model.orientation.has_value());
  check_close((*model.orientation)[2], 0.70710678, 1e-6);
  CHECK(model.bounds_center.has_value());
  check_close((*model.bounds_center)[0], -5.5);
  CHECK(model.bounds_radius.has_value());
  check_close(*model.bounds_radius, 8.25);
  CHECK(model.instance_id == "instance_1");
  CHECK(model.default_animation == "idle");
  CHECK(model.blend_tree == "blend");
}

void test_empty_model_list() {
  const auto payload = make_rml_payload(false);
  const auto layout = dao::world::parse_room_layout(payload);
  CHECK(layout.models.empty());
  CHECK(layout.position.has_value());
  CHECK(layout.fog.enabled.has_value());
}

void test_rejects_other_type() {
  Builder builder;
  const auto room = builder.add_template(0x524F4F4DU, 4);
  builder.add_field(room, 4, kTypeVector3f, 0x0000, 0);
  const auto payload = builder.build("ARE ");
  bool rejected = false;
  try {
    static_cast<void>(dao::world::parse_room_layout(payload));
  } catch (const dao::world::RoomLayoutError&) {
    rejected = true;
  }
  CHECK(rejected);
}

}  // namespace

int main() {
  try {
    test_room_layout();
    test_empty_model_list();
    test_rejects_other_type();
    std::cout << "room layout tests passed\n";
    return 0;
  } catch (const std::exception& exception) {
    std::cerr << "room layout tests failed: " << exception.what() << '\n';
    return 1;
  }
}
