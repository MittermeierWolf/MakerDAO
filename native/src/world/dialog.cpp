#include "dao/world/dialog.hpp"

#include <fstream>
#include <iterator>
#include <utility>

#include "dao/gff4/gff4.hpp"
#include "dao/hash/fnv1a.hpp"

namespace dao::world {

namespace {

constexpr std::uint32_t kName = 0x2EE4;
constexpr std::uint32_t kRoots = 0x2EE0;
constexpr std::uint32_t kLines = 0x2EE2;

constexpr std::uint32_t kSpeaker = 0x2FAA;
constexpr std::uint32_t kListener = 0x2FAB;
constexpr std::uint32_t kTalk = 0x2FA9;
constexpr std::uint32_t kLinks = 0x3070;
constexpr std::uint32_t kStage = 0x2FB3;
constexpr std::uint32_t kImap = 0x30D4;
constexpr std::array<std::uint32_t, 5> kFlags{0x2FAD, 0x2FAE, 0x2FB7, 0x2FB8, 0x2FB9};

constexpr std::uint32_t kStageInner = 0x0;
constexpr std::uint32_t kStageSound = 0x138F;
constexpr std::uint32_t kStageScene = 0x1399;
constexpr std::uint32_t kStageActors = 0x1450;
constexpr std::uint32_t kCutResref = 12210;
constexpr std::uint32_t kStageName = 12100;
constexpr std::uint32_t kStageAtCurrentLocation = 12104;
constexpr std::uint32_t kCondition = 12208;
constexpr std::uint32_t kAction = 12209;
constexpr std::uint32_t kEnd = 12003;
constexpr std::uint32_t kCondPlotGuid = 12300;
constexpr std::uint32_t kCondPlotFlag = 12301;
constexpr std::uint32_t kCondPlotTest = 12302;
constexpr std::uint32_t kCondScript = 12303;
constexpr std::uint32_t kCondScriptParameter = 12304;
constexpr std::uint32_t kNoVOInGame = 12216;
constexpr std::uint32_t kSkip = 12214;

[[nodiscard]] std::string strip_nulls(std::string text) {
  while (!text.empty() && text.back() == '\0') {
    text.pop_back();
  }
  return text;
}

[[nodiscard]] std::string text_of(const gff4::Struct4& structure, std::uint32_t label) {
  const auto* field = structure.get(label);
  if (field == nullptr || field->value.kind != gff4::ValueKind::text) {
    return {};
  }
  return strip_nulls(field->value.text);
}

[[nodiscard]] int int_of(const gff4::Struct4& structure, std::uint32_t label) {
  const auto* field = structure.get(label);
  if (field == nullptr) {
    return 0;
  }
  if (field->value.kind == gff4::ValueKind::integer) {
    return static_cast<int>(field->value.integer);
  }
  if (field->value.kind == gff4::ValueKind::number) {
    return static_cast<int>(field->value.number);
  }
  return 0;
}

[[nodiscard]] const gff4::Struct4* as_struct(const gff4::Value4& value) {
  if (value.kind != gff4::ValueKind::struct_value || !value.structure) {
    return nullptr;
  }
  return value.structure.get();
}

[[nodiscard]] const gff4::Struct4* child_struct(const gff4::Struct4& structure,
                                                std::uint32_t label) {
  const auto* field = structure.get(label);
  if (field == nullptr) {
    return nullptr;
  }
  return as_struct(field->value);
}

/// Number of elements of a list-ish field (list value or struct fields).
[[nodiscard]] std::size_t element_count(const gff4::Struct4& structure, std::uint32_t label) {
  const auto* field = structure.get(label);
  if (field == nullptr) {
    return 0;
  }
  if (field->value.kind == gff4::ValueKind::list) {
    return field->value.list.size();
  }
  if (field->value.kind == gff4::ValueKind::struct_value && field->value.structure) {
    return field->value.structure->fields.size();
  }
  return 0;
}

/// Visit the elements of a list-ish field: a plain list value, or the
/// struct-keyed shim the reader builds for a generic (0xFFFF) list.
template <typename Fn>
void for_each_element(const gff4::Struct4& structure, std::uint32_t label, Fn&& visit) {
  const auto* field = structure.get(label);
  if (field == nullptr) {
    return;
  }
  if (field->value.kind == gff4::ValueKind::list) {
    for (const auto& item : field->value.list) {
      visit(item);
    }
  } else if (field->value.kind == gff4::ValueKind::struct_value &&
             field->value.structure) {
    for (const auto& item : field->value.structure->fields) {
      visit(item.value);
    }
  }
}

[[nodiscard]] std::vector<int> ints_of(const gff4::Struct4& structure, std::uint32_t label) {
  std::vector<int> values;
  const auto* field = structure.get(label);
  if (field == nullptr || field->value.kind != gff4::ValueKind::list) {
    return values;
  }
  for (const auto& item : field->value.list) {
    if (item.kind == gff4::ValueKind::integer) {
      values.push_back(static_cast<int>(item.integer));
    } else if (item.kind == gff4::ValueKind::number) {
      values.push_back(static_cast<int>(item.number));
    }
  }
  return values;
}

void read_stage(const gff4::Struct4& line, DialogLine& out) {
  out.stage_name = text_of(line, kStageName);
  out.stage_at_current_location = int_of(line, kStageAtCurrentLocation) != 0;
  const auto* inner = child_struct(line, kStage);
  if (inner == nullptr) {
    return;
  }
  const auto* stage_struct = child_struct(*inner, kStageInner);
  if (stage_struct == nullptr) {
    return;
  }
  out.has_stage = true;
  out.sound = text_of(*stage_struct, kStageSound);
  out.stage = text_of(*stage_struct, kStageScene);
  out.actor_count = static_cast<int>(element_count(*stage_struct, kStageActors));
  const std::string tag = stage_struct->label_tag ? *stage_struct->label_tag : std::string{};
  if (tag == "CUTR") {
    out.cut_kind = "resref";
    out.cut_resref = text_of(*stage_struct, kCutResref);
  } else if (tag == "CUT ") {
    out.cut_kind = "embedded";
  }
}

[[nodiscard]] DialogLine read_line(const gff4::Struct4& line) {
  DialogLine out;
  const auto* talk = line.get(kTalk);
  if (talk != nullptr && talk->value.kind == gff4::ValueKind::tlk) {
    out.strref = static_cast<std::int64_t>(talk->value.strref);
    out.text = talk->value.text;
  }
  out.links = ints_of(line, kLinks);
  for (std::size_t index = 0; index < kFlags.size(); ++index) {
    out.flags[index] = int_of(line, kFlags[index]);
  }
  out.speaker = text_of(line, kSpeaker);
  out.listener = text_of(line, kListener);
  read_stage(line, out);
  out.imap_count = static_cast<int>(element_count(line, kImap));
  if (const auto* condition = child_struct(line, kCondition); condition != nullptr) {
    out.condition_plot_guid = text_of(*condition, kCondPlotGuid);
    out.condition_plot_flag = int_of(*condition, kCondPlotFlag);
    const auto* test = condition->get(kCondPlotTest);
    out.condition_plot_test = test == nullptr || int_of(*condition, kCondPlotTest) != 0;
    out.condition_script = text_of(*condition, kCondScript);
  }
  if (const auto* action = child_struct(line, kAction); action != nullptr) {
    out.action_plot_guid = text_of(*action, kCondPlotGuid);
    out.action_plot_flag = int_of(*action, kCondPlotFlag);
    const auto* test = action->get(kCondPlotTest);
    out.action_plot_test = test == nullptr || int_of(*action, kCondPlotTest) != 0;
    out.action_script = text_of(*action, kCondScript);
    out.action_script_parameter = int_of(*action, kCondScriptParameter);
  }
  out.no_vo_in_game = int_of(line, kNoVOInGame) != 0;
  out.skip = int_of(line, kSkip) != 0;
  return out;
}
void append_numbers(std::string& out, const std::vector<int>& values) {
  for (std::size_t index = 0; index < values.size(); ++index) {
    if (index != 0) {
      out.push_back(',');
    }
    out += std::to_string(values[index]);
  }
}

}  // namespace

std::string canonical_dialog(const DialogFile& dialog) {
  std::string out = dialog.name;
  out.push_back('\x1f');
  append_numbers(out, dialog.roots);
  out.push_back('\x1f');
  out += dialog.end_plot_guid;
  out.push_back('\x1f');
  out += std::to_string(dialog.end_plot_flag);
  out.push_back('\x1f');
  out += dialog.end_plot_test ? "1" : "0";
  out.push_back('\x1f');
  out += dialog.end_script;
  out.push_back('\x1f');
  out += std::to_string(dialog.end_script_parameter);
  for (const auto& line : dialog.lines) {
    out.push_back('\x1f');
    out += line.speaker;
    out.push_back('|');
    out += line.listener;
    out.push_back('|');
    out += std::to_string(line.strref);
    out.push_back('|');
    append_numbers(out, line.links);
    out.push_back('|');
    for (std::size_t index = 0; index < line.flags.size(); ++index) {
      if (index != 0) {
        out.push_back(',');
      }
      out += std::to_string(line.flags[index]);
    }
    out.push_back('|');
    out += line.has_stage ? "1" : "0";
    out.push_back('|');
    out += line.sound;
    out.push_back('|');
    out += line.stage;
    out.push_back('|');
    out += std::to_string(line.actor_count);
    out.push_back('|');
    out += std::to_string(line.imap_count);
    out.push_back('|');
    out += line.cut_kind;
    out.push_back('|');
    out += line.cut_resref;
    out.push_back('|');
    out += line.stage_name;
    out.push_back('|');
    out += line.stage_at_current_location ? "1" : "0";
    out.push_back('|');
    out += line.condition_plot_guid;
    out.push_back('|');
    out += std::to_string(line.condition_plot_flag);
    out.push_back('|');
    out += line.condition_plot_test ? "1" : "0";
    out.push_back('|');
    out += line.condition_script;
    out.push_back('|');
    out += line.action_plot_guid;
    out.push_back('|');
    out += std::to_string(line.action_plot_flag);
    out.push_back('|');
    out += line.action_plot_test ? "1" : "0";
    out.push_back('|');
    out += line.action_script;
    out.push_back('|');
    out += std::to_string(line.action_script_parameter);
    out.push_back('|');
    out += line.no_vo_in_game ? "1" : "0";
    out.push_back('|');
    out += line.skip ? "1" : "0";
    out.push_back('|');
    out += line.kind;
  }
  return out;
}

std::uint64_t digest_dialog(const DialogFile& dialog) {
  hash::Fnv1a64 digest;
  digest.add(canonical_dialog(dialog));
  return digest.value();
}

DialogFile parse_dlg(std::span<const std::byte> data, std::string source) {
  auto document = gff4::parse_gff4(data, std::move(source));
  if (!document.top_level) {
    throw DialogError("missing .dlg top-level struct");
  }
  const auto& top = *document.top_level;
  DialogFile dialog;
  dialog.name = text_of(top, kName);
  dialog.roots = ints_of(top, kRoots);
  if (const auto* end = child_struct(top, kEnd); end != nullptr) {
    dialog.end_plot_guid = text_of(*end, kCondPlotGuid);
    dialog.end_plot_flag = int_of(*end, kCondPlotFlag);
    const auto* test = end->get(kCondPlotTest);
    dialog.end_plot_test = test == nullptr || int_of(*end, kCondPlotTest) != 0;
    dialog.end_script = text_of(*end, kCondScript);
    dialog.end_script_parameter = int_of(*end, kCondScriptParameter);
  }

  const auto* lines = top.get(kLines);
  if (lines != nullptr) {
    for_each_element(top, kLines, [&dialog, &document](const gff4::Value4& item) {
      if (const auto* line = as_struct(item); line != nullptr) {
        DialogLine parsed = read_line(*line);
        if (line->template_index >= 0 &&
            static_cast<std::size_t>(line->template_index) <
                document.templates.size()) {
          const auto label_tag =
              document.templates[static_cast<std::size_t>(line->template_index)].tag();
          if (label_tag.has_value()) {
            parsed.kind = *label_tag;
            while (!parsed.kind.empty() && parsed.kind.back() == '\0') {
              parsed.kind.pop_back();
            }
          }
        }
        dialog.lines.push_back(std::move(parsed));
      }
    });
  }
  dialog.digest = digest_dialog(dialog);
  return dialog;
}

DialogFile read_dlg(const std::filesystem::path& path) {
  std::ifstream stream(path, std::ios::binary);
  if (!stream) {
    throw DialogError("cannot open .dlg file: " + path.string());
  }
  const std::vector<char> bytes{std::istreambuf_iterator<char>(stream),
                                std::istreambuf_iterator<char>()};
  return parse_dlg(std::span<const std::byte>(reinterpret_cast<const std::byte*>(bytes.data()),
                                              bytes.size()),
                   path.string());
}

}  // namespace dao::world
