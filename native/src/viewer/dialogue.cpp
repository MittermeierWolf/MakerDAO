// dialogue viewer module implementation.
#include "viewer/dialogue.hpp"
#include "viewer/common.hpp"

#include "dao/world/script_runner.hpp"

namespace dao::viewer {
/// Table strings are NUL-terminated in place (and occasionally space padded); strip at
/// the UI boundary so names and lines do not carry padding.
[[nodiscard]] std::string clean_display_text(std::string text) {
  text.erase(std::remove(text.begin(), text.end(), '\0'), text.end());
  const auto first = std::find_if_not(text.begin(), text.end(), [](unsigned char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
  });
  const auto last = std::find_if_not(text.rbegin(), text.rend(), [](unsigned char c) {
                      return c == ' ' || c == '\t' || c == '\r' || c == '\n';
                    }).base();
  if (first >= last) {
    return {};
  }
  return std::string(first, last);
}

[[nodiscard]] std::string resolve_dialogue_name_tokens(
    std::string_view text, const dao::content::GameState* state) {
  std::string out(text);
  const std::string dog =
      state != nullptr && !state->dog_name.empty() ? state->dog_name : std::string("Dog");
  std::size_t position = 0;
  while ((position = out.find("<DogName/>", position)) != std::string::npos) {
    out.replace(position, std::string_view("<DogName/>").size(), dog);
    position += dog.size();
  }
  return out;
}

/// Resolves a GFF3 ``CEXOLOCSTRING`` the way the engine's talk-table lookup does:
/// a non-zero string reference wins from the merged table, otherwise the inline
/// per-language entry (English language id 0 first) supplies the text.
[[nodiscard]] std::string resolve_locstring_display(
    const std::optional<dao::gff3::LocString>& locstring, const TalkTexts& texts) {
  if (!locstring.has_value()) {
    return {};
  }
  if (locstring->string_ref != 0) {
    const auto found = texts.find(locstring->string_ref);
    if (found != texts.end()) {
      const std::string cleaned = clean_display_text(found->second);
      if (!cleaned.empty()) {
        return cleaned;
      }
    }
  }
  for (const auto& [language, value] : locstring->strings) {
    (void)language;
    const std::string cleaned = clean_display_text(value);
    if (!cleaned.empty()) {
      return cleaned;
    }
  }
  return {};
}

/// Resolves a creature template's ``LocName`` display name. Cached per template because a
/// conversation can name several speakers and the template payload is parsed once.
[[nodiscard]] std::string resolve_template_display_name(dao::content::ResourceManager& manager,
                                                        const TalkTexts& texts,
                                                        const std::string& template_name,
                                                        std::map<std::string, std::string>& cache) {
  std::string base = template_name;
  if (base.size() > 4 && base.substr(base.size() - 4) == ".utc") {
    base.resize(base.size() - 4);
  }
  if (base.empty()) {
    return {};
  }
  const std::string key = lower_text(base);
  const auto cached = cache.find(key);
  if (cached != cache.end()) {
    return cached->second;
  }
  std::string name;
  try {
    const auto resolution = manager.resolve(base + ".utc");
    if (!resolution.missing() && resolution.winner.has_value()) {
      const std::string resource = resolution.winner->name;
      const auto payload = manager.read_resolution(resolution);
      const auto area_template = dao::world::read_area_template_bytes(payload, resource, resource);
      name = resolve_locstring_display(area_template.loc_name, texts);
    }
  } catch (const std::exception&) {
    // A missing or unreadable optional template only loses its display name, never the
    // conversation.
  }
  cache.emplace(key, name);
  return name;
}

std::uint32_t resolve_template_name_strref(dao::content::ResourceManager& manager,
                                           const std::string& template_name) {
  std::string base = template_name;
  if (base.size() > 4 && base.substr(base.size() - 4) == ".utc") {
    base.resize(base.size() - 4);
  }
  if (base.empty()) {
    return 0;
  }
  try {
    const auto resolution = manager.resolve(base + ".utc");
    if (!resolution.missing() && resolution.winner.has_value()) {
      const std::string resource = resolution.winner->name;
      const auto payload = manager.read_resolution(resolution);
      const auto area_template = dao::world::read_area_template_bytes(payload, resource, resource);
      if (area_template.loc_name.has_value()) {
        return area_template.loc_name->string_ref;
      }
    }
  } catch (const std::exception&) {
  }
  return 0;
}

/// Resolves a creature template's ``Rank`` row (creatureranks.gda). Cached by template.
[[nodiscard]] int resolve_template_rank(dao::content::ResourceManager& manager,
                                        const std::string& template_name,
                                        std::map<std::string, int>& cache) {
  std::string base = template_name;
  if (base.size() > 4 && base.substr(base.size() - 4) == ".utc") {
    base.resize(base.size() - 4);
  }
  if (base.empty()) {
    return 0;
  }
  const std::string key = lower_text(base);
  if (const auto found = cache.find(key); found != cache.end()) {
    return found->second;
  }
  int rank = 0;
  try {
    const auto resolution = manager.resolve(base + ".utc");
    if (!resolution.missing() && resolution.winner.has_value()) {
      const std::string resource = resolution.winner->name;
      const auto payload = manager.read_resolution(resolution);
      const auto area_template = dao::world::read_area_template_bytes(payload, resource, resource);
      rank = area_template.rank.value_or(0);
    }
  } catch (const std::exception&) {
  }
  cache.emplace(key, rank);
  return rank;
}

void merge_talk_table(const std::filesystem::path& path, TalkTexts& texts) {
  if (!std::filesystem::exists(path)) {
    return;
  }
  const auto table = dao::content::read_talk_table(path);
  for (const auto& entry : table.entries) {
    texts[entry.string_id] = entry.text;
  }
}

/// Resolves every ``.tlk`` the install ships, the way the game layers them.
[[nodiscard]] TalkTexts load_talk_tables(const std::filesystem::path& root) {
  TalkTexts texts;
  const auto core = root / "packages" / "core" / "data" / "talktables";
  if (std::filesystem::exists(core)) {
    for (const auto& entry : std::filesystem::directory_iterator(core)) {
      if (entry.is_regular_file() && entry.path().extension() == ".tlk") {
        merge_talk_table(entry.path(), texts);
      }
    }
  }
  const auto modules = root / "modules";
  if (std::filesystem::exists(modules)) {
    for (const auto& module : std::filesystem::directory_iterator(modules)) {
      const auto tables = module.path() / "data" / "talktables";
      if (!std::filesystem::exists(tables)) {
        continue;
      }
      for (const auto& entry : std::filesystem::directory_iterator(tables)) {
        if (entry.is_regular_file() && entry.path().extension() == ".tlk") {
          merge_talk_table(entry.path(), texts);
        }
      }
    }
  }
  // DLC offer packages carry the localized names/descriptions for their
  // journal entries (e.g. Sulcher's Pass / "Premium Content" offers) and the
  // readable Warden's Keep codex titles.  Merge English tables in sorted order.
  const auto offers = root / "Offers";
  if (std::filesystem::exists(offers)) {
    std::vector<std::filesystem::path> offer_tables;
    for (const auto& offer : std::filesystem::directory_iterator(offers)) {
      for (const char* part : {"core", "module"}) {
        const auto tables = offer.path() / part / "data" / "talktables";
        if (!std::filesystem::exists(tables)) {
          continue;
        }
        for (const auto& entry : std::filesystem::directory_iterator(tables)) {
          if (!entry.is_regular_file() || entry.path().extension() != ".tlk") {
            continue;
          }
          const std::string filename = entry.path().filename().string();
          if (filename.find("_en-us.tlk") == std::string::npos) {
            continue;
          }
          offer_tables.push_back(entry.path());
        }
      }
    }
    std::sort(offer_tables.begin(), offer_tables.end());
    for (const auto& path : offer_tables) {
      merge_talk_table(path, texts);
    }
  }
  return texts;
}

/// Conversation::RunAction: apply a line/conversation-end plot action to the
/// party PlotManager state. Script actions are logged when unimplemented.
void apply_dialog_plot_action(Dialogue& dialogue, const std::string& plot_guid, int plot_flag,
                              bool plot_test, const std::string& script, const char* phase) {
  if (dialogue.plot_state == nullptr) {
    return;
  }
  if (!plot_guid.empty() && plot_flag >= 0) {
    const bool applied = dialogue.plot_state->set_flag(plot_guid, plot_flag, plot_test);
    std::printf("dialogue %s: plot %s[%d] = %d%s\n", phase, plot_guid.c_str(), plot_flag,
                plot_test ? 1 : 0, applied ? "" : " (undeclared/persisted flag not written)");
    std::fflush(stdout);
  }
  if (!script.empty()) {
    if (dialogue.script_manager == nullptr) {
      std::printf("dialogue %s: script action '%s' is not executed yet\n", phase, script.c_str());
      std::fflush(stdout);
      return;
    }
    dao::content::GameState state;
    if (dialogue.script_state != nullptr) {
      state = *dialogue.script_state;
    }
    state.module = dialogue.script_module;
    state.hero_tag = dialogue.script_hero_tag;
    state.plots = dialogue.script_plots;
    if (dialogue.module_variables != nullptr) {
      state.module_variables = *dialogue.module_variables;
    }
    std::vector<dao::content::ObjectState> area_objects;
    if (dialogue.script_objects != nullptr) {
      area_objects = *dialogue.script_objects;
    }
    dao::world::ScriptRunReport report = dao::world::run_named_script(
        *dialogue.script_manager, script, state, {}, {}, {}, std::nullopt, std::move(area_objects));
    if (dialogue.module_variables != nullptr) {
      *dialogue.module_variables = state.module_variables;
    }
    if (dialogue.script_state != nullptr) {
      *dialogue.script_state = state;
    }
    if (dialogue.script_objects != nullptr && !report.objects.empty()) {
      *dialogue.script_objects = report.objects;
    }
    std::printf("dialogue %s: script action '%s' instructions %zu halted %s writes %zu\n", phase,
                script.c_str(), report.result.instructions, report.result.halted.c_str(),
                report.result.writes.size());
    if (!report.error.empty()) {
      std::printf("dialogue %s: script error %s\n", phase, report.error.c_str());
    }
    for (const auto& write : report.result.writes) {
      std::printf("dialogue %s: script write %s %s\n", phase, write.first.c_str(),
                  write.second.c_str());
    }
    for (const auto& conversation : report.result.conversations) {
      const std::string target =
          !conversation.target.empty() ? conversation.target : conversation.initiator;
      if (!target.empty()) {
        std::printf("dialogue %s: script requests conversation -> %s%s%s\n", phase, target.c_str(),
                    conversation.dialog.empty() ? "" : " dialog=", conversation.dialog.c_str());
        dialogue.queued_conversations.push_back(conversation);
      }
    }
    std::fflush(stdout);
  }
}

void apply_dialog_line_node(Dialogue& dialogue, std::uint32_t node) {
  if (dialogue.plot_state == nullptr || node >= dialogue.file.lines.size() ||
      node == static_cast<std::uint32_t>(dialogue.last_action_node)) {
    return;
  }
  dialogue.last_action_node = static_cast<std::int32_t>(node);
  const auto& line = dialogue.file.lines[node];
  // Record the played transcript exactly like GameModeDialog: spoken entry
  // lines store their template LocName string id + line strref; chosen player
  // replies store speaker 0 + text strref + reply flag. Skipped lines and
  // silent routing nodes do not appear in the journal conversation history.
  if (!line.skip && line.strref != 0) {
    if (line.kind == "RPLY") {
      dialogue.plot_state->journal.add_player_conversation_line(line.strref);
    } else {
      std::uint32_t speaker_ref = 0;
      const std::string role = clean_display_text(line.speaker);
      if (lower_text(role) == "player") {
        speaker_ref = 0;
      } else if (lower_text(role) == "owner") {
        if (!dialogue.owner_tag.empty()) {
          const auto found = dialogue.speaker_name_strrefs.find(lower_text(dialogue.owner_tag));
          speaker_ref = found != dialogue.speaker_name_strrefs.end() ? found->second
                                                                     : dialogue.owner_name_strref;
        }
      } else {
        const auto found = dialogue.speaker_name_strrefs.find(lower_text(role));
        if (found != dialogue.speaker_name_strrefs.end()) {
          speaker_ref = found->second;
        }
      }
      dialogue.plot_state->journal.add_conversation_line(speaker_ref, line.strref);
    }
  }
  apply_dialog_plot_action(dialogue, line.action_plot_guid, line.action_plot_flag,
                           line.action_plot_test, line.action_script, "line action");
}

/// The speaker label drawn above a dialogue line: the CCObject nameAttribute equivalent
/// (template LocName), never the internal area tag or conversation resref.
[[nodiscard]] std::string dialogue_speaker_name(const Dialogue& dialogue) {
  if (dialogue.session == nullptr) {
    return {};
  }
  const std::string raw = dialogue.session->speaker();
  if (raw.empty()) {
    return {};
  }
  const auto found = dialogue.speaker_names.find(lower_text(raw));
  if (found != dialogue.speaker_names.end()) {
    return found->second;
  }
  return raw;
}

/// Loads ``<template>.utc``, follows its ``Conversation``/``DialogResRef`` resref and opens
/// the conversation at its first node. Returns false with ``reason`` set when the creature
/// simply has nothing to say.
bool begin_dialogue(dao::content::ResourceManager& manager, const TalkTexts& texts,
                    const AreaObject& object, Dialogue& dialogue, std::string& reason,
                    const dao::content::PlotFlagQuery& plot_flags,
                    const std::string& conversation_override) {
  if (!object.template_resref.has_value()) {
    reason = "creature has no template";
    return false;
  }
  dialogue.plot_state = nullptr;
  dialogue.last_action_node = -1;
  dialogue.owner_name.clear();
  dialogue.owner_name_strref = 0;
  dialogue.speaker_names.clear();
  dialogue.speaker_name_strrefs.clear();
  const std::string template_name = *object.template_resref + ".utc";
  const auto payload = manager.read(template_name);
  const auto area_template =
      dao::world::read_area_template_bytes(payload, template_name, template_name);
  dialogue.owner_name = resolve_locstring_display(area_template.loc_name, texts);
  if (area_template.loc_name.has_value()) {
    dialogue.owner_name_strref = area_template.loc_name->string_ref;
  }
  // Creatures carry ``DialogResRef``; ``Conversation`` is the placeable (UTP) field. Both
  // point at a ``.dlg``, so accept either and let the field name say which it was.
  const auto& resref = area_template.dialog_resref.has_value() ? area_template.dialog_resref
                                                               : area_template.conversation;
  std::string conversation;
  if (!conversation_override.empty()) {
    conversation = conversation_override;
  } else if (!resref.has_value() || resref->empty()) {
    reason = "creature has no dialog resref";
    return false;
  } else {
    conversation = *resref;
  }
  const auto dialog_payload = manager.read(conversation + ".dlg");
  dialogue.file = dao::content::read_dlg_bytes(dialog_payload, conversation);
  const std::string owner = object.tag.value_or(std::string{"OWNER"});
  dialogue.owner_tag = owner;
  // Conversation::FirstAvailableStart(): the first root whose plot/script
  // condition holds (roots.front() when no condition filters it).
  std::uint32_t start = dialogue.file.roots.empty() ? 0 : dialogue.file.roots.front();
  bool start_available = false;
  for (const std::uint32_t root : dialogue.file.roots) {
    if (root < dialogue.file.lines.size() &&
        dao::content::dialog_line_available(dialogue.file.lines[root], plot_flags)) {
      start = root;
      start_available = true;
      break;
    }
  }
  if (!dialogue.file.roots.empty() && !start_available) {
    reason = "conversation has no available root";
    dialogue.open = false;
    return false;
  }
  dialogue.session = std::make_unique<dao::content::DialogSession>(
      dialogue.file, texts, start, owner, plot_flags,
      [&dialogue](std::uint32_t played_node) { apply_dialog_line_node(dialogue, played_node); },
      [&dialogue](std::string_view raw) {
        return resolve_dialogue_name_tokens(raw, dialogue.script_state);
      });
  dialogue.title = conversation;
  dialogue.open = dialogue.session->active();
  if (!dialogue.open) {
    reason = "conversation has no text";
    return false;
  }
  return true;
}

/// Picks the creature closest to ``(x, y)`` that actually has something to say.
bool begin_nearest_dialogue(dao::content::ResourceManager& manager, const TalkTexts& texts,
                            const std::vector<const AreaObject*>& creatures, double x, double y,
                            Dialogue& dialogue, const AreaObject** chosen,
                            const dao::content::PlotFlagQuery& plot_flags) {
  std::vector<std::pair<double, const AreaObject*>> ordered;
  ordered.reserve(creatures.size());
  for (const auto* creature : creatures) {
    const double dx = creature->position[0] - x;
    const double dy = creature->position[1] - y;
    ordered.emplace_back(std::sqrt(dx * dx + dy * dy), creature);
  }
  std::sort(ordered.begin(), ordered.end(),
            [](const auto& left, const auto& right) { return left.first < right.first; });
  // Nearest first, but every creature is a candidate: in most areas the ones with a
  // conversation are a small minority and not necessarily the closest.
  std::string last_reason;
  for (std::size_t index = 0; index < ordered.size(); ++index) {
    if (ordered[index].second->template_resref.has_value() &&
        begin_dialogue(manager, texts, *ordered[index].second, dialogue, last_reason, plot_flags)) {
      if (chosen != nullptr) {
        *chosen = ordered[index].second;
      }
      return true;
    }
  }
  std::printf("talk: no conversation among %zu creature(s) (%s)\n", ordered.size(),
              last_reason.empty() ? "no template" : last_reason.c_str());
  std::fflush(stdout);
  return false;
}

/// Prints the current line (and the replies it offers) so a conversation is verifiable from
/// the terminal, without a keyboard.
void report_line(Dialogue& dialogue) {
  if (!dialogue.active()) {
    return;
  }
  const auto* session = dialogue.session.get();
  apply_dialog_line_node(dialogue, session->node());
  const std::string speaker = dialogue_speaker_name(dialogue);
  if (!session->text().empty()) {
    std::printf("dao: %s: %s\n", speaker.empty() ? "?" : speaker.c_str(), session->text().c_str());
  }
  if (session->choices().size() > 1) {
    const auto texts = session->choice_texts();
    for (std::size_t index = 0; index < texts.size(); ++index) {
      std::printf("     %zu) %s\n", index + 1, texts[index].c_str());
    }
  }
  std::fflush(stdout);
}

}  // namespace dao::viewer
