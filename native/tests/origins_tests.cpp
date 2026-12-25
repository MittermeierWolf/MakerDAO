#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "dao/content/origins.hpp"
#include "test_support.hpp"

namespace {

using dao::content::BackgroundNameRow;
using dao::content::BackgroundRow;
using dao::content::OriginDataError;
using dao::gff4::FieldValue4;
using dao::gff4::GFF4File;
using dao::gff4::Struct4;
using dao::gff4::Value4;
using dao::gff4::ValueKind;

FieldValue4 integer_field(std::uint32_t label, std::int64_t value) {
  FieldValue4 field;
  field.label = label;
  field.type = 0;
  field.value.kind = ValueKind::integer;
  field.value.integer = value;
  return field;
}

FieldValue4 text_field(std::uint32_t label, std::string value) {
  FieldValue4 field;
  field.label = label;
  field.type = 10;
  field.value.kind = ValueKind::text;
  field.value.text = std::move(value);
  return field;
}

GFF4File gda_document(std::initializer_list<FieldValue4> row_fields) {
  auto row = std::make_shared<Struct4>();
  row->fields.assign(row_fields.begin(), row_fields.end());

  Value4 item;
  item.kind = ValueKind::struct_value;
  item.structure = row;

  Value4 rows;
  rows.kind = ValueKind::list;
  rows.list.push_back(item);

  FieldValue4 columns_field;
  columns_field.label = 10002;
  columns_field.value.kind = ValueKind::list;

  FieldValue4 rows_field;
  rows_field.label = 10003;
  rows_field.value = std::move(rows);

  auto top = std::make_shared<Struct4>();
  top->fields.push_back(std::move(columns_field));
  top->fields.push_back(std::move(rows_field));

  GFF4File document;
  document.top_level = top;
  return document;
}

BackgroundRow row(int id, std::string label = {}, std::string area = {}) {
  BackgroundRow result;
  result.id = id;
  result.race = id / 1000;
  result.class_id = (id / 100) % 10;
  result.background = id % 100;
  result.label = std::move(label);
  result.area = std::move(area);
  return result;
}

void test_parse_background_defaults() {
  const auto document = gda_document({
      integer_field(10005, 3105),
      text_field(10006, "Human, Noble Warrior\0"),
      text_field(10007, "bhn100ar_castle_cousland\0"),
      text_field(10008, "bhn100wp_start\0"),
      text_field(10009, "default_hm_noble.utc\0"),
  });
  const auto rows = dao::content::parse_background_defaults(document);
  CHECK(rows.size() == 1);
  CHECK(rows[0].id == 3105);
  CHECK(rows[0].race == 3);
  CHECK(rows[0].class_id == 1);
  CHECK(rows[0].background == 5);
  CHECK(rows[0].label == "Human, Noble Warrior");
  CHECK(rows[0].area == "bhn100ar_castle_cousland");
  CHECK(rows[0].waypoint == "bhn100wp_start");
  CHECK(rows[0].default_template == "default_hm_noble.utc");
}

void test_parse_background_names() {
  const auto document = gda_document({
      integer_field(10005, 5),
      text_field(10006, "Noble\0"),
      integer_field(10007, 238909),
      integer_field(10008, 0),
      integer_field(10009, 323988),
  });
  const auto rows = dao::content::parse_background_names(document);
  CHECK(rows.size() == 1);
  CHECK(rows[0].id == 5);
  CHECK(rows[0].label == "Noble");
  CHECK(rows[0].dwarf == 238909);
  CHECK(rows[0].elf == 0);
  CHECK(rows[0].human == 323988);
}

void test_invalid_default_id_is_rejected() {
  auto document = gda_document({
      integer_field(10005, 4159),
      text_field(10006, "Bad\0"),
  });
  bool rejected = false;
  try {
    static_cast<void>(dao::content::parse_background_defaults(document));
  } catch (const OriginDataError&) {
    rejected = true;
  }
  CHECK(rejected);
}

void test_choose_prefers_lowest_class_id() {
  const std::vector<BackgroundRow> rows = {
      row(3305, "Human, Noble Rogue"),
      row(3105, "Human, Noble Warrior"),
      row(3204, "Human, Mage"),
  };
  const auto noble = dao::content::choose_background_row(rows, 3, 5);
  CHECK(noble.has_value());
  CHECK(noble->id == 3105);
  CHECK(noble->label == "Human, Noble Warrior");
  const auto mage = dao::content::choose_background_row(rows, 3, 4);
  CHECK(mage.has_value());
  CHECK(mage->id == 3204);
  CHECK(!dao::content::choose_background_row(rows, 1, 5).has_value());
}

void test_name_strref_and_race_tokens() {
  BackgroundNameRow row;
  row.id = 5;
  row.dwarf = 238909;
  row.elf = 7;
  row.human = 323988;
  CHECK(dao::content::background_name_strref(row, 1) == 238909);
  CHECK(dao::content::background_name_strref(row, 2) == 7);
  CHECK(dao::content::background_name_strref(row, 3) == 323988);
  CHECK(dao::content::background_name_strref(row, 4) == 0);
  CHECK(dao::content::origin_race_token(1) == "dwarf");
  CHECK(dao::content::origin_race_token(2) == "elf");
  CHECK(dao::content::origin_race_token(3) == "human");
  CHECK(dao::content::origin_race_token(0).empty());
}

void test_first_head_preset() {
  const auto root =
      dao::xml::parse(std::string_view("<morph_config><heads><human_male>"
                                       "<resource name=\"HM_CPS_P01.mop\"/>"
                                       "<resource name=\"HM_CPS_P02.mop\"/>"
                                       "</human_male><dwarf_male>"
                                       "<resource name=\"DM_CPS_P01.mop\"/>"
                                       "</dwarf_male></heads></morph_config>"));
  CHECK(dao::content::first_head_preset(root, "human_male") == "HM_CPS_P01.mop");
  CHECK(dao::content::first_head_preset(root, "dwarf_male") == "DM_CPS_P01.mop");
  CHECK(dao::content::first_head_preset(root, "elf_male").empty());
}

void test_utf8_bom_is_skipped() {
  const std::string text =
      "\xEF\xBB\xBF<morph_config><heads><elf_male>"
      "<resource name=\"EM_CPS_P01.mop\"/>"
      "</elf_male></heads></morph_config>";
  const auto root = dao::xml::parse(std::string_view(text));
  CHECK(dao::content::first_head_preset(root, "elf_male") == "EM_CPS_P01.mop");
}

}  // namespace

int main() {
  return dao::test::run("origins", [] {
    test_parse_background_defaults();
    test_parse_background_names();
    test_invalid_default_id_is_rejected();
    test_choose_prefers_lowest_class_id();
    test_name_strref_and_race_tokens();
    test_first_head_preset();
    test_utf8_bom_is_skipped();
  });
}
