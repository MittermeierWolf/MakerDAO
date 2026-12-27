#include "dao/content/plot_table.hpp"

#include <algorithm>
#include <cctype>
#include <optional>
#include <stdexcept>
#include <utility>

#include "dao/gff4/gff4.hpp"

namespace dao::content {
namespace {

constexpr std::uint32_t kPlotPlots = 13016;
constexpr std::uint32_t kPlotEntryType = 13022;
constexpr std::uint32_t kPlotFlagId = 13001;
constexpr std::uint32_t kPlotFlagName = 13002;
constexpr std::uint32_t kPlotFlagReward = 13003;
constexpr std::uint32_t kPlotFlagJournal = 13004;
constexpr std::uint32_t kPlotFlagEndsPlot = 13005;
constexpr std::uint32_t kPlotFlagMultiReward = 13006;
constexpr std::uint32_t kPlotGuid = 13007;
constexpr std::uint32_t kPlotName = 13008;
constexpr std::uint32_t kPlotScript = 13009;
constexpr std::uint32_t kPlotPriority = 13010;
constexpr std::uint32_t kPlotFlags1 = 13011;
constexpr std::uint32_t kPlotFlags2 = 13012;
constexpr std::uint32_t kPlotFlags3 = 13013;
constexpr std::uint32_t kPlotFlags4 = 13014;
constexpr std::uint32_t kPlotJournalImage = 13015;
constexpr std::uint32_t kPlotParent = 13017;
constexpr std::uint32_t kPlotFlagAreaLocationTag = 13018;
constexpr std::uint32_t kPlotAssistList = 13019;
constexpr std::uint32_t kPlotAssistTag = 13020;
constexpr std::uint32_t kPlotAssistAdvances = 13021;
constexpr std::uint32_t kPlotAllowPausing = 13023;
constexpr std::uint32_t kPlotFlagOfferId = 13024;
constexpr std::uint32_t kPlotParentGuid = 13025;
constexpr std::uint32_t kPlotTemplateResRef = 3;
constexpr std::uint32_t kPlotFlagsList = 13000;
constexpr std::uint32_t kPlotTypeRowList = 10003;
constexpr std::uint32_t kPlotTypeId = 10005;
constexpr std::uint32_t kPlotTypeName = 10006;
constexpr std::uint32_t kPlotTypeCodex = 10008;
constexpr std::uint32_t kPlotTypeTutorial = 10009;
constexpr std::size_t kMaxGdaElements = 1'000'000;

std::string lower_ascii(std::string text) {
  for (char& character : text) {
    character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
  }
  return text;
}

/// Strip NUL padding and trailing whitespace, matching Python ``_clean``.
std::string clean(std::string text) {
  std::string result;
  result.reserve(text.size());
  for (const char character : text) {
    if (character != '\0') {
      result.push_back(character);
    }
  }
  while (!result.empty() && (result.back() == ' ' || result.back() == '\t' ||
                             result.back() == '\r' || result.back() == '\n')) {
    result.pop_back();
  }
  return result;
}

const gff4::FieldValue4* field(const gff4::Struct4* structure, std::uint32_t label) {
  return structure != nullptr ? structure->get(label) : nullptr;
}

std::int64_t integer(const gff4::FieldValue4* value, std::int64_t fallback = 0) {
  if (value == nullptr) {
    return fallback;
  }
  if (value->value.kind == gff4::ValueKind::integer) {
    return value->value.integer;
  }
  if (value->value.kind == gff4::ValueKind::number) {
    return static_cast<std::int64_t>(value->value.number);
  }
  return fallback;
}

std::string text(const gff4::FieldValue4* value) {
  if (value != nullptr && value->value.kind == gff4::ValueKind::text) {
    return clean(value->value.text);
  }
  return {};
}

std::pair<std::uint32_t, std::string> tlk(const gff4::FieldValue4* value) {
  if (value != nullptr && value->value.kind == gff4::ValueKind::tlk) {
    return {value->value.strref, clean(value->value.text)};
  }
  return {0, {}};
}

/// Struct elements of a GFF4 struct list in either the direct-list or the
/// generic-list (indexed fields) shape.
std::vector<const gff4::Struct4*> struct_elements(const gff4::FieldValue4* value) {
  std::vector<const gff4::Struct4*> elements;
  if (value == nullptr) {
    return elements;
  }
  const gff4::Value4& payload = value->value;
  if (payload.kind == gff4::ValueKind::list) {
    for (const auto& item : payload.list) {
      if (item.kind == gff4::ValueKind::struct_value && item.structure) {
        elements.push_back(item.structure.get());
      }
    }
  } else if (payload.kind == gff4::ValueKind::struct_value && payload.structure) {
    // A generic list decodes to a struct whose fields are the indexed elements.
    for (const auto& item : payload.structure->fields) {
      if (item.value.kind == gff4::ValueKind::struct_value && item.value.structure) {
        elements.push_back(item.value.structure.get());
      }
    }
  }
  return elements;
}

PlotAssist read_assist(const gff4::Struct4& structure) {
  PlotAssist assist;
  assist.tag = text(field(&structure, kPlotAssistTag));
  assist.advances_plot = integer(field(&structure, kPlotAssistAdvances)) != 0;
  return assist;
}

PlotFlagDefinition read_flag(const gff4::Struct4& structure) {
  PlotFlagDefinition flag;
  flag.flag_id = static_cast<std::int32_t>(integer(field(&structure, kPlotFlagId), -1));
  flag.name = text(field(&structure, kPlotFlagName));
  flag.reward_id = static_cast<std::int32_t>(integer(field(&structure, kPlotFlagReward)));
  const auto [strref, journal] = tlk(field(&structure, kPlotFlagJournal));
  flag.journal_strref = strref;
  flag.journal_text = journal;
  flag.ends_plot = integer(field(&structure, kPlotFlagEndsPlot)) != 0;
  flag.multi_reward = integer(field(&structure, kPlotFlagMultiReward)) != 0;
  flag.area_location_tag = text(field(&structure, kPlotFlagAreaLocationTag));
  flag.offer_id = text(field(&structure, kPlotFlagOfferId));
  for (const auto* assist : struct_elements(field(&structure, kPlotAssistList))) {
    flag.assists.push_back(read_assist(*assist));
  }
  return flag;
}

}  // namespace

const PlotFlagDefinition* PlotDefinition::flag(std::int32_t flag_id) const {
  for (const auto& entry : flags) {
    if (entry.flag_id == flag_id) {
      return &entry;
    }
  }
  return nullptr;
}

std::vector<PlotDefinition> parse_plot_bytes(std::span<const std::byte> data, std::string source) {
  const auto document = gff4::parse_gff4(data, source, 1'000'000);
  if (!document.top_level) {
    throw gff4::GFF4Error(source + ": plot resource has no top-level struct");
  }
  std::string file_type = document.header.file_type;
  while (!file_type.empty() && (file_type.back() == ' ' || file_type.back() == '\0')) {
    file_type.pop_back();
  }
  if (file_type != "PLTS") {
    throw gff4::GFF4Error(source + ": not a PLTS plot resource");
  }
  std::vector<PlotDefinition> plots;
  for (const auto* plot : struct_elements(field(document.top_level.get(), kPlotPlots))) {
    PlotDefinition definition;
    definition.guid = text(field(plot, kPlotGuid));
    definition.resref = clean(text(field(plot, kPlotTemplateResRef)));
    const auto [strref, name] = tlk(field(plot, kPlotName));
    definition.name_strref = strref;
    definition.name_text = name;
    definition.script = text(field(plot, kPlotScript));
    definition.priority = static_cast<std::int32_t>(integer(field(plot, kPlotPriority)));
    definition.entry_type = static_cast<std::int32_t>(integer(field(plot, kPlotEntryType)));
    definition.allow_pausing = integer(field(plot, kPlotAllowPausing)) != 0;
    definition.flags_words = {
        static_cast<std::uint32_t>(integer(field(plot, kPlotFlags1))),
        static_cast<std::uint32_t>(integer(field(plot, kPlotFlags2))),
        static_cast<std::uint32_t>(integer(field(plot, kPlotFlags3))),
        static_cast<std::uint32_t>(integer(field(plot, kPlotFlags4))),
    };
    for (const auto* flag : struct_elements(field(plot, kPlotFlagsList))) {
      definition.flags.push_back(read_flag(*flag));
    }
    definition.journal_image = text(field(plot, kPlotJournalImage));
    definition.parent_plot = text(field(plot, kPlotParent));
    definition.parent_plot_guid = text(field(plot, kPlotParentGuid));
    plots.push_back(std::move(definition));
  }
  return plots;
}

PlotTable PlotTable::load(const ResourceManager& manager,
                          const std::set<std::string>* excluded_addins) {
  PlotTable table;
  if (const auto type_resolution = manager.resolve("plottypes.gda"); !type_resolution.missing()) {
    try {
      const auto document = gff4::parse_gff4(
          manager.read_resolution(type_resolution),
          type_resolution.winner ? type_resolution.winner->name : "plottypes.gda", kMaxGdaElements);
      if (document.top_level) {
        for (const auto* row : struct_elements(field(document.top_level.get(), kPlotTypeRowList))) {
          PlotTypeDefinition type;
          type.type_id = static_cast<std::int32_t>(integer(field(row, kPlotTypeId)));
          type.name = text(field(row, kPlotTypeName));
          type.is_codex = integer(field(row, kPlotTypeCodex)) != 0;
          type.is_tutorial = integer(field(row, kPlotTypeTutorial)) != 0;
          table.plot_types[type.type_id] = std::move(type);
        }
      }
    } catch (const std::exception&) {
      table.plot_types.clear();
    }
  }
  for (const auto& name : manager.list_extension("plo")) {
    const auto resolution = manager.resolve(name);
    if (resolution.missing()) {
      ++table.skipped_resources;
      continue;
    }
    if (excluded_addins != nullptr && resolution.winner.has_value()) {
      const auto addin = addin_of(resolution.winner->container);
      if (addin.has_value() && excluded_addins->count(*addin) != 0) {
        ++table.skipped_resources;
        continue;
      }
    }
    std::vector<std::byte> payload;
    try {
      payload = manager.read_resolution(resolution);
      // Protected V2.2 payloads stay opaque; count them, never try to decrypt.
      if (resolution.winner && resolution.winner->version &&
          *resolution.winner->version == "V2.2") {
        ++table.skipped_protected;
        continue;
      }
      const auto definitions = parse_plot_bytes(payload, name);
      ++table.parsed_resources;
      for (const auto& definition : definitions) {
        std::string key = lower_ascii(definition.guid);
        if (key.empty()) {
          continue;
        }
        const auto existing = table.entries.find(key);
        if (existing != table.entries.end() &&
            lower_ascii(definition.resref + ".plo") != lower_ascii(name)) {
          continue;
        }
        table.entries[key] = definition;
        table.by_resref[lower_ascii(definition.resref)] = key;
      }
    } catch (const gff4::GFF4Error&) {
      if (resolution.winner && resolution.winner->version &&
          *resolution.winner->version == "V2.2") {
        ++table.skipped_protected;
      } else {
        ++table.failed_resources;
      }
    } catch (const std::exception&) {
      ++table.failed_resources;
    }
  }
  return table;
}

const PlotDefinition* PlotTable::find_guid(std::string_view guid) const {
  const auto found = entries.find(lower_ascii(std::string(guid)));
  return found == entries.end() ? nullptr : &found->second;
}

const PlotDefinition* PlotTable::find_resref(std::string_view resref) const {
  const auto key = by_resref.find(lower_ascii(std::string(resref)));
  if (key == by_resref.end()) {
    return nullptr;
  }
  const auto entry = entries.find(key->second);
  return entry == entries.end() ? nullptr : &entry->second;
}

std::vector<std::string> PlotTable::canonical_lines() const {
  std::vector<std::string> lines;
  lines.reserve(entries.size());
  for (const auto& [key, entry] : entries) {
    (void)key;
    std::string flag_text;
    for (std::size_t index = 0; index < entry.flags.size(); ++index) {
      if (index != 0) {
        flag_text += "||";
      }
      const auto& flag = entry.flags[index];
      std::string assists;
      for (std::size_t a = 0; a < flag.assists.size(); ++a) {
        if (a != 0) {
          assists += ";";
        }
        assists += flag.assists[a].tag + ":" + (flag.assists[a].advances_plot ? "1" : "0");
      }
      flag_text += std::to_string(flag.flag_id) + "|" + flag.name + "|" +
                   std::to_string(flag.reward_id) + "|" + std::to_string(flag.journal_strref) +
                   "|" + (flag.ends_plot ? "1" : "0") + "|" + (flag.multi_reward ? "1" : "0") +
                   "|" + flag.area_location_tag + "|" + flag.offer_id + "|" + assists;
    }
    lines.push_back(entry.guid + "\t" + entry.resref + "\t" + std::to_string(entry.name_strref) +
                    "\t" + entry.script + "\t" + std::to_string(entry.priority) + "\t" +
                    std::to_string(entry.entry_type) + "\t" + (entry.allow_pausing ? "1" : "0") +
                    "\t" + std::to_string(entry.flags_words[0]) + "," +
                    std::to_string(entry.flags_words[1]) + "," +
                    std::to_string(entry.flags_words[2]) + "," +
                    std::to_string(entry.flags_words[3]) + "\t" + entry.journal_image + "\t" +
                    entry.parent_plot + "\t" + entry.parent_plot_guid + "\t" + flag_text);
  }
  return lines;
}

PlotState::PlotState(std::shared_ptr<const PlotTable> table) : table_(std::move(table)) {
  if (!table_) {
    table_ = std::make_shared<PlotTable>();
  }
  for (const auto& [key, definition] : table_->entries) {
    words.emplace(key, definition.flags_words);
  }
}

bool PlotState::stored_bit(const std::array<std::uint32_t, 4>& words, int flag) {
  if (flag < 0 || (flag >> 5) > 3) {
    return false;
  }
  return (words[static_cast<std::size_t>(flag >> 5)] & (1U << (flag & 31))) != 0;
}

void PlotState::set_stored_bit(std::array<std::uint32_t, 4>& words, int flag, bool value) {
  if (flag < 0 || (flag >> 5) > 3) {
    return;
  }
  const auto bit = 1U << (flag & 31);
  auto& word = words[static_cast<std::size_t>(flag >> 5)];
  if (value) {
    word |= bit;
  } else {
    word &= ~bit;
  }
}

bool PlotState::get_flag(std::string_view guid, std::int32_t flag) const {
  const std::string key = lower_ascii(std::string(guid));
  if (table_->entries.find(key) == table_->entries.end()) {
    return false;
  }
  if (flag > 127) {
    const auto found = computed.find(key);
    return found != computed.end() && found->second.count(flag) != 0;
  }
  const auto found = words.find(key);
  if (found == words.end()) {
    return false;
  }
  return stored_bit(found->second, flag);
}

bool PlotState::set_flag(std::string_view guid, std::int32_t flag, bool value, bool call_script) {
  const std::string key = lower_ascii(std::string(guid));
  const auto entry = table_->entries.find(key);
  if (entry == table_->entries.end()) {
    return false;
  }
  const auto* declared = entry->second.flag(flag);
  if (declared == nullptr) {
    return false;
  }
  if (flag > 127) {
    // The engine runs the plot script for high flags; this runtime only exposes
    // host-computed read values, never persisted words for them.
    return false;
  }
  auto [word, inserted] = words.emplace(key, std::array<std::uint32_t, 4>{0, 0, 0, 0});
  (void)inserted;
  const bool old = stored_bit(word->second, flag);
  // PlotManager::SetPlotFlag calls the plot's script before storing the word;
  // live dialogue/area/module scripts pass call_script=true, save/session replay
  // rebuilds the stored words without re-entering every plot script.
  if (call_script && plot_script_hook && !entry->second.script.empty()) {
    plot_script_hook(entry->second, flag, value, old);
  }
  set_stored_bit(word->second, flag, value);
  journal.apply_flag(entry->second, *declared, old, value, table_->plot_types);
  return true;
}

bool PlotState::set_story_plot(std::string_view guid) {
  const auto* definition = table_->find_guid(guid);
  if (definition == nullptr) {
    return false;
  }
  journal.set_story_plot(definition->resref);
  return true;
}

void JournalState::set_story_plot(std::string resref) { story_plot = std::move(resref); }

void JournalState::set_active_plot(std::string resref) { active_plot = std::move(resref); }

void JournalState::mark_all_quests_read() {
  for (auto& entry : active) {
    entry.updated = false;
  }
}

void JournalState::mark_all_codex_read() {
  for (auto& entry : codex) {
    entry.updated = false;
    entry.unread = false;
  }
}

void JournalState::mark_codex_read(std::string_view resref) {
  const auto wanted = lower_ascii(std::string(resref));
  for (auto& entry : codex) {
    if (lower_ascii(entry.resref) == wanted) {
      entry.updated = false;
      entry.unread = false;
    }
  }
}

void JournalState::begin_conversation_record() {
  // Journal::BeginConversationRecord inserts at the front and keeps 25 records.
  conversations.insert(conversations.begin(), JournalConversation{});
  constexpr std::size_t kMaxConversationRecords = 25;
  while (conversations.size() > kMaxConversationRecords) {
    conversations.pop_back();
  }
}

void JournalState::add_conversation_line(std::uint32_t speaker_name_strref,
                                         std::uint32_t line_strref) {
  if (conversations.empty()) {
    return;
  }
  conversations.front().lines.push_back(
      JournalConversationLine{speaker_name_strref, line_strref, false});
}

void JournalState::add_player_conversation_line(std::uint32_t line_strref) {
  if (conversations.empty()) {
    return;
  }
  conversations.front().lines.push_back(JournalConversationLine{0, line_strref, true});
}

void JournalState::apply_flag(const PlotDefinition& definition, const PlotFlagDefinition& flag,
                              bool old, bool value,
                              const std::map<std::int32_t, PlotTypeDefinition>& plot_types) {
  const auto has_text = [&flag, this] {
    if (!flag.journal_text.empty()) {
      return true;
    }
    if (flag.journal_strref == 0) {
      return false;
    }
    return !flag_text_lookup || flag_text_lookup(flag.journal_strref);
  };
  auto find_entry = [](std::vector<JournalEntry>& entries,
                       const std::string& resref) -> JournalEntry* {
    const auto wanted = lower_ascii(resref);
    for (auto& entry : entries) {
      if (lower_ascii(entry.resref) == wanted) {
        return &entry;
      }
    }
    return nullptr;
  };
  if (!value) {
    return;
  }
  for (const auto& assist : flag.assists) {
    auto& guids = destinations[lower_ascii(assist.tag)];
    if (assist.advances_plot) {
      guids.insert(lower_ascii(definition.guid));
    } else {
      guids.erase(lower_ascii(definition.guid));
    }
  }
  if (definition.entry_type == 2 && lower_ascii(definition.resref) == lower_ascii(story_plot)) {
    story_text = flag.journal_text;
    story_text_strref = flag.journal_strref;
  }
  if (value == old) {
    return;
  }
  if (definition.entry_type == 1) {
    const std::string title =
        definition.name_text.empty() ? definition.resref : definition.name_text;
    if (flag.ends_plot) {
      JournalEntry entry;
      if (auto* active_entry = find_entry(active, definition.resref); active_entry != nullptr) {
        entry = *active_entry;
        active.erase(active.begin() + (active_entry - active.data()));
      } else {
        entry.resref = definition.resref;
      }
      entry.title = title;
      entry.title_strref = definition.name_strref;
      entry.text = flag.journal_text;
      entry.text_strref = flag.journal_strref;
      entry.parent_plot = definition.parent_plot;
      entry.area_tag = flag.area_location_tag;
      entry.offer_id = flag.offer_id;
      entry.completed = true;
      if (auto* existing = find_entry(completed, definition.resref); existing != nullptr) {
        *existing = entry;
      } else {
        completed.push_back(std::move(entry));
      }
      return;
    }
    if (!has_text()) {
      return;
    }
    JournalEntry* entry = find_entry(active, definition.resref);
    const bool newly_added = entry == nullptr;
    if (newly_added) {
      active.push_back(JournalEntry{});
      entry = &active.back();
      entry->resref = definition.resref;
    }
    entry->title = title;
    entry->title_strref = definition.name_strref;
    entry->text = flag.journal_text;
    entry->text_strref = flag.journal_strref;
    entry->parent_plot = definition.parent_plot;
    entry->area_tag = flag.area_location_tag;
    entry->offer_id = flag.offer_id;
    entry->group_name = definition.parent_plot;
    entry->completed = false;
    entry->updated = true;
    // Journal::UpdateEntry auto-activates the first added quest when no active
    // plot is selected yet.
    if (newly_added && active_plot.empty()) {
      active_plot = definition.resref;
    }
    return;
  }
  const auto type = plot_types.find(definition.entry_type);
  const bool is_codex = type != plot_types.end() && type->second.is_codex;
  const bool is_tutorial = type != plot_types.end() && type->second.is_tutorial;
  if (is_codex && has_text()) {
    CodexEntry* entry = nullptr;
    for (auto& item : codex) {
      if (lower_ascii(item.resref) == lower_ascii(definition.resref)) {
        entry = &item;
        break;
      }
    }
    if (entry == nullptr) {
      codex.push_back(CodexEntry{});
      entry = &codex.back();
      entry->resref = definition.resref;
    }
    entry->entry_type = definition.entry_type;
    entry->flag = flag.flag_id;
    entry->text = flag.journal_text;
    entry->text_strref = flag.journal_strref;
    entry->updated = true;
    entry->unread = !is_tutorial;
  }
}

std::vector<std::string> JournalState::unread_codex() const {
  std::set<std::string> names;
  for (const auto& entry : codex) {
    if (entry.unread) {
      names.insert(entry.resref);
    }
  }
  return {names.begin(), names.end()};
}

void PlotState::set_computed(std::string_view guid, std::int32_t flag, bool value) {
  const std::string key = lower_ascii(std::string(guid));
  auto [entry, inserted] = computed.emplace(key, std::set<std::int32_t>{});
  (void)inserted;
  if (value) {
    entry->second.insert(flag);
  } else {
    entry->second.erase(flag);
  }
}

}  // namespace dao::content
