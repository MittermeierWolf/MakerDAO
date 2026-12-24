#include "dao/content/dialog.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string_view>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "dao/gff4/gff4.hpp"

namespace dao::content {
namespace {

using gff4::FieldValue4;
using gff4::Struct4;
using gff4::Struct4Ptr;
using gff4::ValueKind;

[[nodiscard]] std::string text_of(const FieldValue4* field) {
  if (field == nullptr || field->value.kind != ValueKind::text) {
    return {};
  }
  return field->value.text;
}

[[nodiscard]] std::uint32_t integer_of(const FieldValue4* field) {
  if (field == nullptr || field->value.kind != ValueKind::integer) {
    return 0;
  }
  return static_cast<std::uint32_t>(field->value.integer);
}

/// The node's talk slot is a ``generic`` struct with named fields: ``strref`` and
/// ``text``. ``text`` is empty in shipped files — the localized line lives in the
/// module talk table, and ``strref`` is the index into it.
void read_talk(const Struct4Ptr& node, DialogLine& line) {
  if (!node) {
    return;
  }
  const auto* talk = node->get(kDialogTalk);
  if (talk == nullptr) {
    return;
  }
  // The talk slot is a **talk reference** (``ValueKind::tlk``): the localized line is
  // not stored here, only the id that indexes the module talk table. The Python
  // oracle exposes the same field as ``{"strref": n, "text": ""}``.
  if (talk->value.kind == ValueKind::tlk) {
    line.strref = talk->value.strref;
    return;
  }
  if (!talk->value.structure) {
    return;
  }
  const auto& fields = talk->value.structure->fields;
  for (const auto& field : fields) {
    if (!field.label_name.has_value()) {
      continue;
    }
    if (*field.label_name == "strref" && field.value.kind == ValueKind::integer) {
      line.strref = static_cast<std::uint32_t>(field.value.integer);
    } else if (*field.label_name == "text" && field.value.kind == ValueKind::text) {
      line.text = field.value.text;
    }
  }
}

[[nodiscard]] std::string strip_nulls(std::string text) {
  while (!text.empty() && text.back() == '\0') {
    text.pop_back();
  }
  return text;
}

/// ``.dlg`` line field 12211 wraps the cut payload in a generic struct whose
/// field 0 is either ``CUT `` (an embedded CutScene) or ``CUTR`` (resref 12210).
void read_line_cut(const Struct4Ptr& node, DialogLine& line) {
  if (!node) {
    return;
  }
  const auto* cut = node->get(kDialogCut);
  if (cut == nullptr || cut->value.kind != ValueKind::struct_value ||
      !cut->value.structure) {
    return;
  }
  const auto* inner = cut->value.structure->get(0);
  if (inner == nullptr || inner->value.kind != ValueKind::struct_value ||
      !inner->value.structure) {
    return;
  }
  const auto& structure = *inner->value.structure;
  const std::string tag = structure.label_tag ? *structure.label_tag : std::string{};
  if (tag == "CUTR") {
    line.cut_kind = "resref";
    const auto* resref = structure.get(kDialogCutResref);
    if (resref != nullptr && resref->value.kind == ValueKind::text) {
      line.cut_resref = strip_nulls(resref->value.text);
    }
  } else if (tag == "CUT ") {
    line.cut_kind = "embedded";
    line.cut_struct = inner->value.structure;
  }
}

[[nodiscard]] std::vector<std::uint32_t> read_links(const Struct4Ptr& node) {
  std::vector<std::uint32_t> links;
  if (!node) {
    return links;
  }
  const auto* field = node->get(kDialogLinks);
  if (field == nullptr) {
    return links;
  }
  for (const auto& element : field->value.list) {
    if (element.kind == ValueKind::integer) {
      links.push_back(static_cast<std::uint32_t>(element.integer));
    }
  }
  return links;
}

}  // namespace

DialogFile read_dlg_bytes(std::span<const std::byte> data, std::string source) {
  auto document = gff4::parse_gff4(data, source);
  if (!document.top_level) {
    throw DialogError("dialogue payload has no top-level struct");
  }
  DialogFile dialog;
  dialog.source = std::move(source);

  if (const auto* roots = document.top_level->get(kDialogRoots); roots != nullptr) {
    for (const auto& element : roots->value.list) {
      if (element.kind == ValueKind::integer) {
        dialog.roots.push_back(static_cast<std::uint32_t>(element.integer));
      }
    }
  }

  const auto* nodes = document.top_level->get(kDialogNodes);
  if (nodes == nullptr || !nodes->value.structure) {
    throw DialogError("dialogue payload has no node struct");
  }
  // The node struct carries one field per line, in index order; the field's own
  // label is that index.
  for (const auto& node_field : nodes->value.structure->fields) {
    DialogLine line;
    const Struct4Ptr& node = node_field.value.structure;
    if (node) {
      line.speaker = strip_nulls(text_of(node->get(kDialogSpeaker)));
      line.listener = strip_nulls(text_of(node->get(kDialogListener)));
      read_talk(node, line);
      line.links = read_links(node);
      read_line_cut(node, line);
      line.stage_name = strip_nulls(text_of(node->get(kDialogStageName)));
      line.stage_at_current_location =
          integer_of(node->get(kDialogStageAtCurrentLocation)) != 0;
      if (node->template_index >= 0 &&
          static_cast<std::size_t>(node->template_index) <
              document.templates.size() &&
          document.templates[static_cast<std::size_t>(node->template_index)]
              .tag()
              .has_value()) {
        line.kind = strip_nulls(
            *document.templates[static_cast<std::size_t>(node->template_index)]
                 .tag());
      }
      if (const auto* condition = node->get(kDialogCondition);
          condition != nullptr && condition->value.kind == ValueKind::struct_value &&
          condition->value.structure) {
        line.condition_plot_guid =
            strip_nulls(text_of(condition->value.structure->get(kDialogCondPlotGuid)));
        line.condition_plot_flag = static_cast<int>(
            integer_of(condition->value.structure->get(kDialogCondPlotFlag)));
        const auto* test = condition->value.structure->get(kDialogCondPlotTest);
        line.condition_plot_test =
            test == nullptr || integer_of(test) != 0;
        line.condition_script =
            strip_nulls(text_of(condition->value.structure->get(kDialogCondScript)));
      }
      if (const auto* action = node->get(kDialogAction);
          action != nullptr && action->value.kind == ValueKind::struct_value &&
          action->value.structure) {
        const auto& slot = *action->value.structure;
        auto read_int = [&](std::uint32_t label, int fallback) {
          const auto* field = slot.get(label);
          if (field == nullptr || field->value.kind != ValueKind::integer) {
            return fallback;
          }
          return static_cast<int>(field->value.integer);
        };
        line.action_plot_guid = strip_nulls(text_of(slot.get(kDialogCondPlotGuid)));
        line.action_plot_flag = read_int(kDialogCondPlotFlag, -1);
        const auto* test = slot.get(kDialogCondPlotTest);
        line.action_plot_test =
            test == nullptr ||
            (test->value.kind == ValueKind::integer ? test->value.integer != 0 : true);
        line.action_script = strip_nulls(text_of(slot.get(kDialogCondScript)));
        line.action_script_parameter = read_int(kDialogScriptParameter, 0);
      }
      line.no_vo_in_game = integer_of(node->get(kDialogNoVOInGame)) != 0;
      line.skip = integer_of(node->get(kDialogSkip)) != 0;
    }
    dialog.lines.push_back(std::move(line));
  }
  if (const auto* end = document.top_level->get(kDialogEnd);
      end != nullptr && end->value.kind == ValueKind::struct_value &&
      end->value.structure) {
    const auto& slot = *end->value.structure;
    auto read_int = [&](std::uint32_t label, int fallback) {
      const auto* field = slot.get(label);
      if (field == nullptr || field->value.kind != ValueKind::integer) {
        return fallback;
      }
      return static_cast<int>(field->value.integer);
    };
    dialog.end_plot_guid = strip_nulls(text_of(slot.get(kDialogCondPlotGuid)));
    dialog.end_plot_flag = read_int(kDialogCondPlotFlag, -1);
    const auto* test = slot.get(kDialogCondPlotTest);
    dialog.end_plot_test =
        test == nullptr ||
        (test->value.kind == ValueKind::integer ? test->value.integer != 0 : true);
    dialog.end_script = strip_nulls(text_of(slot.get(kDialogCondScript)));
    dialog.end_script_parameter = read_int(kDialogScriptParameter, 0);
  }
  return dialog;
}

std::vector<DialogStep> walk_dialog(const DialogFile& dialog,
                                    const std::map<std::uint32_t, std::string>& texts,
                                    std::uint32_t start, std::string_view owner_tag,
                                    std::size_t max_depth, std::size_t max_steps) {
  std::vector<DialogStep> steps;
  std::set<std::uint32_t> seen;

  auto clean = [](std::string text) {
    std::string cleaned;
    cleaned.reserve(text.size());
    for (const char character : text) {
      if (character != '\0') {
        cleaned.push_back(character);
      }
    }
    while (!cleaned.empty() && (cleaned.back() == ' ' || cleaned.back() == '\n' ||
                                cleaned.back() == '\r')) {
      cleaned.pop_back();
    }
    return cleaned;
  };

  // Depth-first with an explicit stack so a chain of links cannot overflow.
  struct Visit {
    std::uint32_t index;
    std::size_t depth;
  };
  std::vector<Visit> pending{{start, 0}};
  while (!pending.empty()) {
    const Visit current = pending.back();
    pending.pop_back();
    if (current.index >= dialog.lines.size() || seen.count(current.index) != 0) {
      continue;
    }
    if (steps.size() >= max_steps || current.depth > max_depth) {
      continue;
    }
    seen.insert(current.index);
    const DialogLine& line = dialog.lines[current.index];
    const std::string role = clean(line.speaker);
    DialogStep step;
    step.index = current.index;
    step.depth = current.depth;
    if (role == "OWNER" && !owner_tag.empty()) {
      step.speaker = std::string(owner_tag);
    } else if (role == "PLAYER") {
      step.speaker = "player";
    } else {
      step.speaker = role;
    }
    if (const auto entry = texts.find(line.strref); entry != texts.end()) {
      step.text = clean(entry->second);
    }
    step.choices = line.links.size();
    steps.push_back(std::move(step));
    // Push in reverse so the first link is walked first.
    for (auto link = line.links.rbegin(); link != line.links.rend(); ++link) {
      pending.push_back({*link, current.depth + 1});
    }
  }
  return steps;
}

}  // namespace dao::content
