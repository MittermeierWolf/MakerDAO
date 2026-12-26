#include "viewer/journal_menu_ops.hpp"

#include <algorithm>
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
    if (data.description.empty()) {
      for (auto it = definition.flags.rbegin(); it != definition.flags.rend(); ++it) {
        if (!plot.get_flag(definition.guid, it->flag_id)) {
          continue;
        }
        if (!discovered) {
          discovered = true;
        }
        if (it->journal_strref != 0 || !it->journal_text.empty()) {
          data.description = resolve_text(texts, it->journal_strref, it->journal_text);
          break;
        }
      }
    }
    if (!discovered) {
      for (const auto& flag : definition.flags) {
        if (plot.get_flag(definition.guid, flag.flag_id)) {
          discovered = true;
          break;
        }
      }
    }
    data.discovered = discovered;
    data.locked = !discovered;
    data.updated = updated || unread;
    data.unread = unread;
    const std::int32_t type_id = definition.entry_type;
    type_titles[type_id] = type_it->second.name;
    by_type[type_id].push_back(std::move(data));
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

  for (auto& [type_id, entries] : by_type) {
    std::sort(entries.begin(), entries.end(), [](const EntryData& left, const EntryData& right) {
      const std::string a = lower_ascii(left.title);
      const std::string b = lower_ascii(right.title);
      return std::tie(a, left.resref) < std::tie(b, right.resref);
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
    header.progress = std::to_string(found) + " / " + std::to_string(total);
    header.expanded = true;
    rows.push_back(std::move(header));
    int index = 1;
    for (auto& entry : entries) {
      dao::ui::JournalListRow row;
      row.kind = dao::ui::JournalListRow::Kind::CodexEntry;
      row.key = key;
      row.resref = entry.resref;
      row.label = entry.title;
      row.title = entry.title;
      row.description = entry.description;
      row.index_label = std::to_string(index++);
      row.locked = entry.locked;
      row.unread = entry.unread;
      row.updated = entry.updated;
      rows.push_back(std::move(row));
    }
  }
}

void build_conversations(dao::ui::JournalMenuState& state,
                         const std::optional<dao::content::SaveGame>& loaded_save,
                         const TalkTexts* texts, const std::string& player_name) {
  auto& rows = state.lists[static_cast<std::size_t>(dao::ui::JournalTab::ConversationHistory)];
  rows.clear();
  if (!loaded_save.has_value()) {
    return;
  }
  // FontFace rasterises ASCII 32..126; avoid turning a non-Latin character
  // name into a row of question marks in the transcript.
  std::string display_player = player_name;
  bool ascii = !display_player.empty();
  for (const unsigned char character : display_player) {
    if (character < 32 || character >= 127) {
      ascii = false;
      break;
    }
  }
  if (!ascii) {
    display_player = "Player";
  }
  for (const auto& conversation : loaded_save->journal_conversations) {
    std::string transcript;
    std::string label;
    for (const auto& line : conversation.lines) {
      const bool is_player = line.flag != 0;
      std::string speaker;
      if (is_player) {
        speaker = display_player.empty() ? std::string("Player") : display_player;
      } else {
        speaker = resolve_text(texts, static_cast<std::uint32_t>(line.first), "");
      }
      const std::string line_text =
          resolve_text(texts, static_cast<std::uint32_t>(line.second), "");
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
  }
  if (input.loaded_save != nullptr) {
    build_conversations(state, *input.loaded_save, input.texts, input.player_name);
  }
  state.lists[static_cast<std::size_t>(dao::ui::JournalTab::Content)].clear();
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
  input.player_name = ops.player_name;
  const TalkTexts* texts = nullptr;
  if (ops.load_texts) {
    texts = &ops.load_texts();
  }
  input.texts = texts;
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
