#pragma once
// dialogue viewer module.
#include "viewer/support.hpp"
#include "viewer/common.hpp"
#include "viewer/appearance.hpp"

namespace dao::viewer {
/// Talk-table text, merged once: core first, module second, because the module table owns
/// the ids a conversation actually uses.
using TalkTexts = std::map<std::uint32_t, std::string>;

/// Table strings are NUL-terminated in place (and occasionally space padded); strip at
/// the UI boundary so names and lines do not carry padding.
[[nodiscard]] std::string clean_display_text(std::string text);

/// Replaces dialogue name tokens (currently ``<DogName/>``) using the running
/// party state; an unnamed dog falls back to the engine default "Dog".
[[nodiscard]] std::string resolve_dialogue_name_tokens(
    std::string_view text, const dao::content::GameState* state);

/// Resolves a GFF3 ``CEXOLOCSTRING`` the way the engine's talk-table lookup does:
/// a non-zero string reference wins from the merged table, otherwise the inline
/// per-language entry (English language id 0 first) supplies the text.
[[nodiscard]] std::string resolve_locstring_display(
    const std::optional<dao::gff3::LocString>& locstring, const TalkTexts& texts);

/// Resolves a creature template's ``LocName`` display name. Cached per template because a
/// conversation can name several speakers and the template payload is parsed once.
[[nodiscard]] std::string resolve_template_display_name(dao::content::ResourceManager& manager,
                                                        const TalkTexts& texts,
                                                        const std::string& template_name,
                                                        std::map<std::string, std::string>& cache);

/// The template ``LocName`` talk-table string id (0 for inline-only names); the
/// conversation history stores this speaker name reference, not the display text.
[[nodiscard]] std::uint32_t resolve_template_name_strref(dao::content::ResourceManager& manager,
                                                         const std::string& template_name);

/// Resolves a creature template's ``Rank`` row (creatureranks.gda). Cached by template.
[[nodiscard]] int resolve_template_rank(dao::content::ResourceManager& manager,
                                        const std::string& template_name,
                                        std::map<std::string, int>& cache);

void merge_talk_table(const std::filesystem::path& path, TalkTexts& texts);

/// Resolves every ``.tlk`` the install ships, the way the game layers them.
[[nodiscard]] TalkTexts load_talk_tables(const std::filesystem::path& root);

/// A conversation as the player sees it: one line at a time, ``Space`` advancing.
/// A conversation as the player walks it: one node on screen, replies numbered when the
/// node offers more than one.
struct Dialogue {
  std::string title;
  std::string owner_tag;
  /// Display names resolved from each speaker object's template ``LocName`` (string ref
  /// into the merged talk table, or inline locstring text). Keyed by lower-case speaker
  /// tag; ``owner`` is stored under the owner tag and ``player`` under "player".
  std::string owner_name;
  std::uint32_t owner_name_strref = 0;
  std::map<std::string, std::string> speaker_names;
  std::map<std::string, std::uint32_t> speaker_name_strrefs;
  dao::content::DialogFile file;  ///< kept alive: the session points into it
  std::unique_ptr<dao::content::DialogSession> session;
  dao::content::PlotState* plot_state = nullptr;
  // Script-action context (line/end action scripts). ``module_variables`` is
  // the viewer's module-object local table so cutend caller locals survive.
  dao::content::ResourceManager* script_manager = nullptr;
  std::string script_module;
  std::string script_hero_tag = "PLAYER";
  std::shared_ptr<dao::content::PlotState> script_plots;
  std::map<std::string, dao::content::VariableValue>* module_variables = nullptr;
  /// Persistent viewer runtime state and placed objects for script actions.
  dao::content::GameState* script_state = nullptr;
  std::vector<dao::content::ObjectState>* script_objects = nullptr;
  /// CommandStartConversation/BeginConversation requests issued by line/end
  /// script actions, executed after this conversation closes.
  std::vector<dao::content::ConversationRequest> queued_conversations;
  std::int32_t last_action_node = -1;
  bool open = false;

  [[nodiscard]] bool active() const { return open && session != nullptr && session->active(); }
};

/// Conversation::RunAction: apply a line/conversation-end plot action to the
/// party PlotManager state. Script actions are logged when unimplemented.
void apply_dialog_plot_action(Dialogue& dialogue, const std::string& plot_guid, int plot_flag,
                              bool plot_test, const std::string& script, const char* phase);

void apply_dialog_line_node(Dialogue& dialogue, std::uint32_t node);

/// The speaker label drawn above a dialogue line: the CCObject nameAttribute equivalent
/// (template LocName), never the internal area tag or conversation resref.
[[nodiscard]] std::string dialogue_speaker_name(const Dialogue& dialogue);

/// Loads ``<template>.utc``, follows its ``Conversation``/``DialogResRef`` resref and opens
/// the conversation at its first node. Returns false with ``reason`` set when the creature
/// simply has nothing to say.
bool begin_dialogue(dao::content::ResourceManager& manager, const TalkTexts& texts,
                    const AreaObject& object, Dialogue& dialogue, std::string& reason,
                    const dao::content::PlotFlagQuery& plot_flags = {},
                    const std::string& conversation_override = {});

/// Picks the creature closest to ``(x, y)`` that actually has something to say.
bool begin_nearest_dialogue(dao::content::ResourceManager& manager, const TalkTexts& texts,
                            const std::vector<const AreaObject*>& creatures, double x, double y,
                            Dialogue& dialogue, const AreaObject** chosen = nullptr,
                            const dao::content::PlotFlagQuery& plot_flags = {});

/// Prints the current line (and the replies it offers) so a conversation is verifiable from
/// the terminal, without a keyboard.
void report_line(Dialogue& dialogue);

}  // namespace dao::viewer
