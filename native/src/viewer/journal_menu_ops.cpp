#include "viewer/journal_menu_ops.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

namespace dao::viewer {

namespace {

std::string lower_ascii(std::string value) {
  for (char& character : value) {
    if (character >= 'A' && character <= 'Z') {
      character = static_cast<char>(character - 'A' + 'a');
    }
  }
  return value;
}

std::string clean_text(std::string value) {
  while (!value.empty() && (value.back() == '\0' || value.back() == '\r' || value.back() == '\n' ||
                            value.back() == ' ')) {
    value.pop_back();
  }
  return value;
}

std::string display_player_name(std::string_view player_name) {
  return player_name.empty() ? std::string("Player") : std::string(player_name);
}

void replace_all_tokens(std::string& text, std::string_view token, std::string_view replacement) {
  if (text.empty() || token.empty()) {
    return;
  }
  std::size_t position = 0;
  while ((position = text.find(token, position)) != std::string::npos) {
    text.replace(position, token.size(), replacement);
    position += replacement.size();
  }
}

std::string resolve_journal_tokens(std::string text, std::string_view player_name,
                                   std::string_view dog_name) {
  const std::string player = display_player_name(player_name);
  replace_all_tokens(text, "<FirstName/>", player);
  replace_all_tokens(text, "<CurrentCharacterName/>", player);
  replace_all_tokens(text, "<DogName/>", dog_name.empty() ? std::string_view("Dog") : dog_name);
  return text;
}

std::string resolve_text(const TalkTexts* texts, std::uint32_t strref, std::string_view fallback) {
  if (texts != nullptr && strref != 0 && strref != dao::content::kMissingStringRef) {
    const auto found = texts->find(strref);
    if (found != texts->end()) {
      const std::string cleaned = clean_text(found->second);
      if (!cleaned.empty()) {
        return cleaned;
      }
    }
  }
  return clean_text(std::string(fallback));
}

std::string plot_title(const dao::content::PlotTable& table, const TalkTexts* texts,
                       std::string_view resref, std::string_view fallback) {
  if (!resref.empty()) {
    if (const auto* definition = table.find_resref(resref); definition != nullptr) {
      const std::string title = resolve_text(
          texts, definition->name_strref,
          definition->name_text.empty() ? fallback : std::string_view(definition->name_text));
      if (!title.empty()) {
        return title;
      }
    }
  }
  const std::string cleaned = clean_text(std::string(fallback));
  return cleaned.empty() ? std::string(resref) : cleaned;
}

/// The journal's visible category names come from the localized talk-table
/// strings 296632..296641 / 399130 ("Creatures", "Magic and Religion",
/// "Culture and History", "Controls", ...), not from plottypes.gda's internal
/// "Codex - ..." row labels.
std::uint32_t codex_group_name_strref(std::int32_t type_id) {
  switch (type_id) {
    case 3:
      return 296632;
    case 4:
      return 296633;
    case 5:
      return 296634;
    case 6:
      return 296635;
    case 7:
      return 296636;
    case 8:
      return 296637;
    case 9:
      return 296638;
    case 10:
      return 296639;
    case 11:
      return 296640;
    case 13:
      return 296641;
    case 16:
      return 399130;
    default:
      return 0;
  }
}

std::string codex_group_label(std::int32_t type_id, const std::string& fallback,
                              const TalkTexts* texts) {
  const std::uint32_t strref = codex_group_name_strref(type_id);
  if (strref != 0) {
    const std::string resolved = resolve_text(texts, strref, "");
    if (!resolved.empty()) {
      return resolved;
    }
  }
  std::string cleaned = clean_text(fallback);
  for (const char* prefix : {"Codex - ", "Tutorial - "}) {
    const std::string_view view(prefix);
    if (cleaned.starts_with(view)) {
      cleaned.erase(0, view.size());
      break;
    }
  }
  return cleaned;
}

void build_quest_tab(dao::ui::JournalMenuState& state, dao::ui::JournalTab tab,
                     const std::vector<dao::content::JournalEntry>& entries,
                     const dao::content::PlotTable& table, const dao::content::PlotState& plot,
                     const TalkTexts* texts) {
  auto& rows = state.lists[static_cast<std::size_t>(tab)];
  rows.clear();
  std::vector<std::string> order;
  std::map<std::string, std::vector<const dao::content::JournalEntry*>> groups;
  std::map<std::string, std::string> group_titles;
  for (const auto& entry : entries) {
    std::string key = lower_ascii(entry.group_name);
    if (key.empty()) {
      key = lower_ascii(entry.parent_plot);
    }
    if (key.empty()) {
      key = "__other";
    }
    if (!groups.contains(key)) {
      order.push_back(key);
      std::string title = plot_title(table, texts, entry.group_name, "Other");
      if (title.empty() || title == "Other") {
        title = plot_title(table, texts, entry.parent_plot, "Other");
      }
      group_titles[key] = title.empty() ? std::string("Other") : title;
    }
    groups[key].push_back(&entry);
  }
  for (const auto& key : order) {
    dao::ui::JournalListRow header;
    header.kind = dao::ui::JournalListRow::Kind::QuestGroup;
    header.key = key;
    header.label = group_titles[key];
    header.expanded = true;
    rows.push_back(std::move(header));
    for (const auto* entry : groups[key]) {
      dao::ui::JournalListRow row;
      row.kind = dao::ui::JournalListRow::Kind::QuestEntry;
      row.key = key;
      row.resref = entry->resref;
      row.parent_plot = entry->parent_plot;
      row.label = resolve_text(texts, entry->title_strref,
                               entry->title.empty() ? entry->resref : entry->title);
      row.title = row.label;
      row.description = resolve_text(texts, entry->text_strref, entry->text);
      row.updated = entry->updated;
      row.completed = tab == dao::ui::JournalTab::CompletedQuests;
      row.active = tab == dao::ui::JournalTab::CurrentQuests && !plot.journal.active_plot.empty() &&
                   lower_ascii(entry->resref) == lower_ascii(plot.journal.active_plot);
      rows.push_back(std::move(row));
    }
  }
}

void build_codex_tab(dao::ui::JournalMenuState& state, const dao::content::PlotState& plot,
                     const dao::content::PlotTable& table, const TalkTexts* texts) {
  auto& rows = state.lists[static_cast<std::size_t>(dao::ui::JournalTab::Codex)];
  rows.clear();

  struct EntryData {
    std::string resref;
    std::string title;
    std::string description;
    bool discovered = false;
    bool locked = true;
    bool updated = false;
    bool unread = false;
  };
  std::map<std::int32_t, std::vector<EntryData>> by_type;
  std::map<std::int32_t, std::string> type_titles;
  std::set<std::string> mapped_resrefs;

  const auto runtime_entry_for = [&](std::string_view resref) -> const dao::content::CodexEntry* {
    const std::string wanted = lower_ascii(std::string(resref));
    for (const auto& entry : plot.journal.codex) {
      if (lower_ascii(entry.resref) == wanted) {
        return &entry;
      }
    }
    return nullptr;
  };

  for (const auto& [guid, definition] : table.entries) {
    (void)guid;
    const auto type_it = table.plot_types.find(definition.entry_type);
    if (type_it == table.plot_types.end() || !type_it->second.is_codex) {
      continue;
    }
    mapped_resrefs.insert(lower_ascii(definition.resref));
    EntryData data;
    data.resref = definition.resref;
    data.title = resolve_text(
        texts, definition.name_strref,
        definition.name_text.empty() ? definition.resref : std::string_view(definition.name_text));
    const auto* runtime = runtime_entry_for(definition.resref);
    bool discovered = false;
    bool updated = false;
    bool unread = false;
    if (runtime != nullptr) {
      discovered = true;
      updated = runtime->updated;
      unread = runtime->unread;
      data.description = resolve_text(texts, runtime->text_strref, runtime->text);
    }
    std::string combined;
    for (const auto& flag : definition.flags) {
      if (!plot.get_flag(definition.guid, flag.flag_id)) {
        continue;
      }
      discovered = true;
      if (flag.journal_strref != 0 || !flag.journal_text.empty()) {
        const std::string text = resolve_text(texts, flag.journal_strref, flag.journal_text);
        if (!text.empty()) {
          if (!combined.empty()) {
            combined.push_back('\n');
          }
          combined += text;
        }
      }
    }
    // CodexEntry::SetDescription stores one description per flag index; the
    // UI concatenates the discovered slots in flag order (e.g. Highever's
    // article slot 0 plus the attribution slot 3).
    if (!combined.empty()) {
      data.description = std::move(combined);
    }
    data.discovered = discovered;
    data.locked = !discovered;
    data.updated = updated || unread;
    data.unread = unread;
    const std::int32_t type_id = definition.entry_type;
    type_titles[type_id] = codex_group_label(type_id, type_it->second.name, texts);
    by_type[type_id].push_back(std::move(data));
  }

  // Protected V2.2 DLC addin plots stay opaque (never decrypted), but their
  // codex roster slots are public metadata from the resource names and the
  // shipped DLC talk tables.  The original Origins campaign counts them in the
  // category totals and global index numbers (e.g. The History of Soldier's
  // Peak chapters in Culture & History, Shale in Characters, the four
  // Warden's Keep / Stone Prisoner / Return to Ostagar / Feastday entries).
  // Insert locked placeholders when this is the real campaign table so totals
  // and the numbers shown on unlocked tiles match the original game.
  if (table.find_resref("cod_hst_highever") != nullptr) {
    struct DlcCodexPlaceholder {
      std::int32_t type_id;
      const char* resref;
    };
    // Resource names extracted from the shipped DLC designerplots entries
    // (Offers/dao_prc_ocp_2, Offers/dao_prc_onrx_1, Offers/dao_prc_cp_1, ...).
    // The payloads are V2.2-protected and stay opaque, so these carry resRef
    // placeholders for the index and category counters; the original game
    // counts them in its global numbering (verified against the user's
    // original new-game numbers: Highever 126, Duncan 169, Howe 176,
    // Controls 284/290/297, Notes credits 250/251).
    static constexpr std::array<DlcCodexPlaceholder, 18> kDlcCodex = {{
        {6, "cod_gwb_history"},
        {6, "cod_gwb_history2"},
        {6, "cod_gwb_history3"},
        {6, "cod_gwb_history4"},
        {7, "cod_cha_shale"},
        {8, "cod_bks_festivalshale"},
        {8, "cod_bks_wilhelm_journal"},
        {8, "cod_bks_wilhelmletter"},
        {8, "cod_gwb_sophia_journal"},
        {9, "celeneletter"},
        {9, "cod_gwb_arland_reign"},
        {9, "cod_gwb_avernus_journal"},
        {9, "cod_gwb_soldier_letter"},
        {9, "cp3_credits"},
        {9, "cp7_credits"},
        {9, "eamonletter"},
        {9, "empressletter"},
        {9, "kcc_credits"},
    }};
    for (const auto& placeholder : kDlcCodex) {
      const std::string key = lower_ascii(placeholder.resref);
      if (mapped_resrefs.contains(key)) {
        continue;
      }
      const auto type_it = table.plot_types.find(placeholder.type_id);
      if (type_it == table.plot_types.end() || !type_it->second.is_codex) {
        continue;
      }
      mapped_resrefs.insert(key);
      EntryData data;
      data.resref = placeholder.resref;
      data.title = placeholder.resref;
      data.discovered = false;
      data.locked = true;
      if (const auto* runtime = runtime_entry_for(placeholder.resref); runtime != nullptr) {
        data.discovered = true;
        data.locked = false;
        data.updated = runtime->updated || runtime->unread;
        data.unread = runtime->unread;
        data.description = resolve_text(texts, runtime->text_strref, runtime->text);
      }
      type_titles[placeholder.type_id] =
          codex_group_label(placeholder.type_id, type_it->second.name, texts);
      by_type[placeholder.type_id].push_back(std::move(data));
    }
  }

  // Runtime codex entries whose plot definition is not present in the table
  // still belong in the index.
  std::vector<EntryData> other;
  for (const auto& entry : plot.journal.codex) {
    const std::string key = lower_ascii(entry.resref);
    if (mapped_resrefs.contains(key)) {
      continue;
    }
    EntryData data;
    data.resref = entry.resref;
    data.title = entry.resref;
    data.description = resolve_text(texts, entry.text_strref, entry.text);
    data.discovered = true;
    data.locked = false;
    data.updated = entry.updated || entry.unread;
    data.unread = entry.unread;
    other.push_back(std::move(data));
  }
  if (!other.empty()) {
    by_type[0x7fffffff] = std::move(other);
    type_titles[0x7fffffff] = "Codex";
  }

  // Journal::SortCodexEntries walks the enabled codex groups in plottypes.gda
  // order, sorts each group by resRef (CodexEntryNameLess) and assigns one
  // global 1-based index across every group (never a per-group number).
  int global_index = 1;
  for (auto& [type_id, entries] : by_type) {
    if (entries.empty()) {
      continue;
    }
    std::sort(entries.begin(), entries.end(), [](const EntryData& left, const EntryData& right) {
      return std::tie(left.resref, left.title) < std::tie(right.resref, right.title);
    });
    const std::string key =
        type_id == 0x7fffffff ? std::string("__other") : std::to_string(type_id);
    const int total = static_cast<int>(entries.size());
    int found = 0;
    for (const auto& entry : entries) {
      if (entry.discovered) {
        ++found;
      }
    }
    dao::ui::JournalListRow header;
    header.kind = dao::ui::JournalListRow::Kind::CodexGroup;
    header.key = key;
    header.label = clean_text(type_titles[type_id]);
    if (header.label.empty()) {
      header.label = "Codex";
    }
    header.progress = std::to_string(found) + "/" + std::to_string(total);
    // Journal codex categories with no known entries start minimized (the
    // original new-game Codex shows unpopulated categories collapsed and the
    // ones containing unlocked entries expanded); clicking a banner toggles it.
    header.expanded = found > 0;
    rows.push_back(std::move(header));
    for (auto& entry : entries) {
      dao::ui::JournalListRow row;
      row.kind = dao::ui::JournalListRow::Kind::CodexEntry;
      row.key = key;
      row.resref = entry.resref;
      row.label = entry.title;
      row.title = entry.title;
      row.description = entry.description;
      row.index_label = std::to_string(global_index++);
      row.locked = entry.locked;
      row.unread = entry.unread;
      row.updated = entry.updated;
      rows.push_back(std::move(row));
    }
  }
}

void build_content_tab(dao::ui::JournalMenuState& state,
                       const dao::content::ContentCatalog& catalog, const TalkTexts* texts) {
  auto& rows = state.lists[static_cast<std::size_t>(dao::ui::JournalTab::Content)];
  rows.clear();
  std::vector<const dao::content::ContentItem*> content;
  for (const auto& item : catalog.items) {
    if (item.kind == "addin") {
      content.push_back(&item);
    }
  }
  if (content.empty()) {
    return;
  }
  // The journal Content tab lists active AddIn items (not OfferItems) in
  // ascending priority order, then UID. With the shipped manifests this is
  // the exact retail order seen in the reference screenshot: Warden's Keep,
  // Blood Dragon Armor, The Stone Prisoner, Golem's Might (for Origins),
  // Witch Hunt, Dragon Age: Awakening, Return to Ostagar, Feastday Gifts,
  // ... and Leliana's Song at the bottom of the installed set.
  std::sort(content.begin(), content.end(),
            [](const dao::content::ContentItem* left, const dao::content::ContentItem* right) {
              const bool left_missing = !left->priority.has_value();
              const bool right_missing = !right->priority.has_value();
              if (left_missing != right_missing) {
                return !left_missing;
              }
              const auto left_priority = left->priority.value_or(0);
              const auto right_priority = right->priority.value_or(0);
              if (left_priority != right_priority) {
                return left_priority < right_priority;
              }
              return lower_ascii(left->effective_id()) < lower_ascii(right->effective_id());
            });

  dao::ui::JournalListRow header;
  header.kind = dao::ui::JournalListRow::Kind::ContentGroup;
  header.key = "content";
  header.label = resolve_text(texts, 386267, "Active Content");
  header.expanded = true;
  rows.push_back(std::move(header));

  for (const auto* item : content) {
    std::string title = item->title.value_or(item->effective_id());
    if (title.empty()) {
      title = item->manifest;
    }
    dao::ui::JournalListRow row;
    row.kind = dao::ui::JournalListRow::Kind::ContentEntry;
    row.key = "content";
    row.resref = item->effective_id();
    row.label = title;
    row.title = std::move(title);
    row.description = item->description.value_or("");
    row.image = item->image.value_or("");
    row.publisher = item->publisher.value_or("");
    row.release_date = item->release_date.value_or("");
    rows.push_back(std::move(row));
  }
}

void build_conversations(dao::ui::JournalMenuState& state,
                         const dao::content::JournalState& journal, const TalkTexts* texts,
                         const std::string& player_name) {
  auto& rows = state.lists[static_cast<std::size_t>(dao::ui::JournalTab::ConversationHistory)];
  rows.clear();
  // FontFace decodes UTF-8 and rasterises Latin-1/Extended, Greek, Cyrillic
  // and common punctuation so non-ASCII hero names render in the transcript.
  const std::string display_player = display_player_name(player_name);
  for (const auto& conversation : journal.conversations) {
    std::string transcript;
    std::string label;
    for (const auto& line : conversation.lines) {
      const bool is_player = line.is_player;
      std::string speaker;
      if (is_player) {
        speaker = display_player.empty() ? std::string("Player") : display_player;
      } else {
        speaker = resolve_text(texts, line.speaker, "");
      }
      const std::string line_text = resolve_text(texts, line.line, "");
      if (label.empty()) {
        label = speaker;
      }
      if (!transcript.empty()) {
        transcript.push_back('\n');
      }
      if (!speaker.empty()) {
        transcript += speaker;
        transcript += ": ";
      }
      transcript += line_text;
    }
    if (label.empty()) {
      label = conversation.lines.empty() ? std::string("Conversation") : std::string("Player");
    }
    dao::ui::JournalListRow row;
    row.kind = dao::ui::JournalListRow::Kind::ConversationEntry;
    row.label = label;
    row.title.clear();
    row.description = transcript;
    rows.push_back(std::move(row));
  }
}

}  // namespace

void build_journal_menu_state(dao::ui::JournalMenuState& state,
                              const JournalMenuModelInput& input) {
  state.clear();
  if (input.plot_state != nullptr && input.plot_table != nullptr) {
    build_quest_tab(state, dao::ui::JournalTab::CurrentQuests, input.plot_state->journal.active,
                    *input.plot_table, *input.plot_state, input.texts);
    build_quest_tab(state, dao::ui::JournalTab::CompletedQuests,
                    input.plot_state->journal.completed, *input.plot_table, *input.plot_state,
                    input.texts);
    build_codex_tab(state, *input.plot_state, *input.plot_table, input.texts);
    build_conversations(state, input.plot_state->journal, input.texts, input.player_name);
  }
  state.lists[static_cast<std::size_t>(dao::ui::JournalTab::Content)].clear();
  if (input.content_catalog != nullptr) {
    build_content_tab(state, *input.content_catalog, input.texts);
  }
  // Talk-table name tokens (<FirstName/>, <CurrentCharacterName/>, <DogName/>)
  // are substituted in every journal list label/title/description. <DogName/>
  // uses the scripted party dog name (CCParty::dogName), falling back to "Dog"
  // before the naming popup; an empty hero name falls back to "Player".
  for (std::size_t tab = 0; tab < dao::ui::kJournalTabCount; ++tab) {
    for (auto& row : state.lists[tab]) {
      row.label =
          resolve_journal_tokens(std::move(row.label), input.player_name, input.dog_name);
      row.title =
          resolve_journal_tokens(std::move(row.title), input.player_name, input.dog_name);
      row.description =
          resolve_journal_tokens(std::move(row.description), input.player_name, input.dog_name);
    }
  }
  state.tab = dao::ui::JournalTab::CurrentQuests;
  for (std::size_t tab = 0; tab < dao::ui::kJournalTabCount; ++tab) {
    state.select_default(static_cast<dao::ui::JournalTab>(tab));
  }
  state.tab = dao::ui::JournalTab::CurrentQuests;
}

void journal_open(JournalMenuOpsState& ops) {
  JournalMenuModelInput input;
  input.plot_state = &ops.plot_state;
  input.plot_table = &ops.plot_table;
  input.loaded_save = &ops.loaded_save;
  input.content_catalog = ops.content_catalog;
  input.player_name = ops.player_name;
  input.dog_name = ops.dog_name;
  const TalkTexts* texts = nullptr;
  if (ops.load_texts) {
    texts = &ops.load_texts();
  }
  input.texts = texts;
  ops.state.reset_navigation();
  build_journal_menu_state(ops.state, input);
  std::printf("menu: opened journal\n");
  std::fflush(stdout);
}

void journal_make_active(JournalMenuOpsState& ops) {
  auto* row = ops.state.selected_row();
  if (ops.state.tab != dao::ui::JournalTab::CurrentQuests || row == nullptr ||
      row->kind != dao::ui::JournalListRow::Kind::QuestEntry || row->resref.empty()) {
    return;
  }
  const std::string resref = row->resref;
  ops.plot_state.journal.set_active_plot(resref);
  ops.state.set_active_resref(resref);
  std::printf("menu: make active %s\n", resref.c_str());
  std::fflush(stdout);
}

void journal_mark_all_quests_read(JournalMenuOpsState& ops) {
  ops.plot_state.journal.mark_all_quests_read();
  ops.state.mark_all_quests_read();
  std::printf("menu: marked all quests as read\n");
  std::fflush(stdout);
}

void journal_mark_all_codex_read(JournalMenuOpsState& ops) {
  ops.plot_state.journal.mark_all_codex_read();
  ops.state.mark_all_codex_read();
  std::printf("menu: marked all codex entries as read\n");
  std::fflush(stdout);
}

void journal_mark_selected_codex_read(JournalMenuOpsState& ops) {
  if (ops.state.tab != dao::ui::JournalTab::Codex) {
    return;
  }
  const std::size_t selected =
      ops.state.selected[static_cast<std::size_t>(dao::ui::JournalTab::Codex)];
  auto* row = ops.state.row_at_index(selected);
  if (row == nullptr || row->kind != dao::ui::JournalListRow::Kind::CodexEntry || row->locked ||
      row->resref.empty()) {
    return;
  }
  if (!row->unread && !row->updated) {
    return;
  }
  const std::string resref = row->resref;
  ops.plot_state.journal.mark_codex_read(resref);
  ops.state.mark_codex_entry_read(selected);
}

}  // namespace dao::viewer
