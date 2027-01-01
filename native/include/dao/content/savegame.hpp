#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace dao::content {

class SaveGameError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

struct SaveMetadata {
  std::string description;
  std::string area_name;
  std::int64_t time_played = 0;
  std::int32_t level = 0;
  std::int32_t class_id = 0;
  std::int32_t gender = 0;
  std::int32_t race = 0;
  std::int32_t background = 0;
  std::string name;
  std::string save_name;
  std::string module_list;
  std::string module_override_list;

  [[nodiscard]] static SaveMetadata parse_bytes(std::span<const std::byte> data,
                                                std::string source = {});
};

/// One entry of the player's SavegameCreatureStats property list (16209 ->
/// 16350), keyed by properties.gda id (16353). Attribute totals are base;
/// health 7 may carry a current value.
struct SavedStatProperty {
  std::int32_t index = 0;
  double base = 0.0;
  double modifier = 0.0;
  bool has_current = false;
  double current = 0.0;

  bool operator==(const SavedStatProperty&) const = default;
};

/// Player portrait framing/backdrop properties (labels 16332..16338).
struct SavedPortrait {
  float pitch = -7.5F;
  float yaw = 23.5F;
  float background = 1.0F;
  float expression = 0.0F;
  float distance = 0.675F;
  float horizontal = 0.007F;
  float vertical = 0.038F;

  [[nodiscard]] bool is_default() const noexcept {
    return pitch == -7.5F && yaw == 23.5F && background == 1.0F && expression == 0.0F &&
           distance == 0.675F && horizontal == 0.007F && vertical == 0.038F;
  }
  bool operator==(const SavedPortrait&) const = default;
};

struct SavedPlayer {
  std::string template_resref;
  std::array<double, 3> position = {0.0, 0.0, 0.0};
  std::array<double, 4> orientation = {0.0, 0.0, 0.0, 1.0};
  std::int32_t object_id = 0;
  std::string name;
  std::uint32_t name_strref = 0;
  bool active = false;
  std::int32_t appearance_type = 0;
  std::int32_t appearance_gender = 0;
  std::string appearance_morph_name;
  std::string sound_set;
  double map_zoom = 0.0;
  std::int32_t map_legend = 0;
  std::int32_t time_played = 0;
  /// Creature stats property list (field 16209 -> 16350).
  std::vector<SavedStatProperty> stats;
  /// SavegameSpellList / SavegameTalentList / SavegameSkillList (16305/16306/16307).
  std::vector<std::int32_t> spells;
  std::vector<std::int32_t> talents;
  std::vector<std::int32_t> skills;
  /// Portrait pitch/yaw/background/expression/distance/offsets (16332..16338).
  SavedPortrait portrait;
  /// SavegamePlayerMorph (16950, uint8 blob): embedded generated MORP in retail
  /// saves, or the port's "DMORPH1|preset|spec" envelope for chargen saves.
  std::vector<std::uint8_t> morph_blob;
};

struct SavedPlotFlag {
  std::string guid;
  std::array<std::uint32_t, 4> words = {0, 0, 0, 0};

  [[nodiscard]] bool any_set() const noexcept {
    return (words[0] | words[1] | words[2] | words[3]) != 0;
  }
};

struct SavedPlaceable {
  std::string template_resref;
  std::array<double, 3> position = {0.0, 0.0, 0.0};
  std::array<double, 4> orientation = {0.0, 0.0, 0.0, 1.0};
  std::int32_t object_id = 0;
  std::int32_t state = 0;
  bool usable = false;
  bool active = false;
  std::string tag;
  bool plot = false;
};

struct SavedCreature {
  std::string template_resref;
  std::array<double, 3> position = {0.0, 0.0, 0.0};
  std::array<double, 4> orientation = {0.0, 0.0, 0.0, 1.0};
  std::int32_t object_id = 0;
  bool active = false;
  std::string tag;
  bool plot = false;
  std::int32_t health = 0;
  std::int32_t max_health = 0;
  std::int32_t rank = 0;
  std::int32_t group_id = 0;
  std::int32_t team_id = 0;

  bool operator==(const SavedCreature&) const = default;
};

/// Party approval table entry (SavegamePartyApprovalList 16275):
/// {SavegamePartyApprovalID 16276, SavegamePartyApprovalLevel 16277,
/// SavegamePartyApprovalDesc 16297 TlkString}. Presence == approval enabled.
struct SavedApproval {
  std::uint32_t object_id = 0;
  std::int32_t approval = 0;
  std::uint32_t description_strref = 0;
  std::string description;

  bool operator==(const SavedApproval&) const = default;
};

struct SavedWaypoint {
  std::string tag;
  std::array<double, 3> position = {0.0, 0.0, 0.0};
  std::array<double, 4> orientation = {0.0, 0.0, 0.0, 1.0};
  std::int32_t object_id = 0;
  bool active = false;
  bool map_note = false;
  bool map_note_enabled = false;
  std::int32_t map_note_type = 0;
};

struct SavedTrigger {
  std::string tag;
  std::string template_resref;
  std::array<double, 3> position = {0.0, 0.0, 0.0};
  std::array<double, 4> orientation = {0.0, 0.0, 0.0, 1.0};
  std::int32_t object_id = 0;
  bool active = false;
  std::string event_script;
  std::int32_t trigger_type = 0;

  bool operator==(const SavedTrigger&) const = default;
};

struct SavedArea {
  std::string resref;
  std::int32_t object_id = 0;
  std::vector<SavedPlaceable> placeables;
  std::vector<SavedCreature> creatures;
  std::vector<SavedWaypoint> waypoints;
  std::vector<SavedTrigger> triggers;
  std::size_t trigger_count = 0;
  std::size_t sound_count = 0;
  std::vector<std::int32_t> area_map;
  std::vector<std::int32_t> rooms_viewed;
  std::int32_t min_creature_importance = 0;
};

struct SavedJournalEntry {
  std::string resref;
  std::string title;
  std::uint32_t title_strref = 0;
  std::string text;
  std::uint32_t text_strref = 0;
  std::string parent_plot;
  std::string area_tag;
  std::string offer_id;
  bool completed = false;
  std::string group_name;
  bool updated = false;

  bool operator==(const SavedJournalEntry&) const = default;
};

struct SavedJournalDestination {
  std::string tag;
  std::vector<std::string> plots;

  bool operator==(const SavedJournalDestination&) const = default;
};

struct SavedConversationLine {
  std::int32_t first = 0;
  std::int32_t second = 0;
  std::int32_t flag = 0;

  bool operator==(const SavedConversationLine&) const = default;
};

struct SavedConversation {
  std::vector<SavedConversationLine> lines;

  bool operator==(const SavedConversation&) const = default;
};

struct SavedPlotGroup {
  std::string name;
  std::int32_t flag1 = 0;
  std::int32_t flag2 = 0;
  std::int32_t group_type = 0;

  bool operator==(const SavedPlotGroup&) const = default;
};

/// Campaign group hostility row (SavegameGroupList 16450): group 16451 is
/// hostile to each group id in 16452.
struct SavedGroupHostility {
  std::int32_t group_id = 0;
  std::vector<std::int32_t> hostiles;

  bool operator==(const SavedGroupHostility&) const = default;
};

struct SaveGame {
  std::int32_t version_build = 0;
  std::int32_t version_internal = 0;
  bool cheat_used = false;
  std::string campaign_resource;
  std::vector<SavedArea> areas;
  SavedPlayer player;
  std::int32_t party_leader_id = 0;
  std::int32_t selected_character_id = 0;
  std::int32_t money = 0;
  std::vector<SavedPlotFlag> plot_flags;
  std::vector<std::string> unread_codex;
  /// Active party followers (SavegamePartyPoolMembers, field 16204).
  std::vector<SavedCreature> party_followers;
  /// Companion approval table (SavegamePartyApprovalList, field 16275).
  std::vector<SavedApproval> party_approvals;
  std::optional<SaveMetadata> metadata;
  std::size_t extra_area_count = 0;
  std::vector<SavedJournalEntry> journal_active;
  std::vector<SavedJournalEntry> journal_completed;
  std::string journal_story_plot;
  std::string journal_story_text;
  std::uint32_t journal_story_text_strref = 0;
  std::vector<SavedJournalDestination> journal_destinations;
  std::vector<SavedConversation> journal_conversations;
  std::vector<SavedJournalEntry> journal_orphans;
  std::vector<SavedPlotGroup> plot_groups;
  std::vector<SavedGroupHostility> group_hostilities;

  [[nodiscard]] const SavedArea& area() const;
  [[nodiscard]] std::array<std::uint32_t, 4> plot_words(std::string_view guid) const;
  [[nodiscard]] std::vector<std::string> canonical_lines() const;
};

[[nodiscard]] SaveGame parse_save_bytes(std::span<const std::byte> data,
                                        std::optional<SaveMetadata> metadata = std::nullopt,
                                        std::string source = {});
[[nodiscard]] SaveGame read_save(
    const std::filesystem::path& save_path,
    const std::optional<std::filesystem::path>& metadata_path = std::nullopt);

/// Patch gameplay values from ``save`` into an existing GFF4 save byte buffer.
/// Keeps the base save's templates/layout and all untouched fields; a model
/// read unchanged from the same base round-trips byte-for-byte.  Changing
/// strings and resizing journal/unread lists appends new blocks at the end of
/// the data section (phase 69); plot entries and other resizing fields are not
/// supported yet.
[[nodiscard]] std::vector<std::byte> patch_save_bytes(std::span<const std::byte> base,
                                                      const SaveGame& save);

/// Serialize a fresh SVMT `.met` metadata file (same field schema as retail).
[[nodiscard]] std::vector<std::byte> build_metadata_bytes(const SaveMetadata& metadata);

/// Serialize a complete SAVE V1.1 GFF4 from the model without a base save.
[[nodiscard]] std::vector<std::byte> build_save_bytes(const SaveGame& save);

/// Write a fresh from-scratch save plus its SVMT metadata (New Game session).
[[nodiscard]] std::size_t write_new_save(const std::filesystem::path& save_path,
                                         const std::filesystem::path& metadata_path,
                                         const SaveGame& save, const SaveMetadata& metadata);

/// Write the patched save and copy the sibling ``.met`` unchanged when present.
/// Returns the ``.das`` byte count.
[[nodiscard]] std::size_t write_save(const std::filesystem::path& base_path,
                                     const std::filesystem::path& output_path,
                                     const SaveGame& save);

struct ProfileAddin {
  std::string name;
  bool shown = false;
  bool enabled = false;
};

struct ProfileData {
  std::int32_t build_number = 0;
  std::int32_t initial_build_number = 0;
  std::string last_used_profile;
  std::size_t addin_count = 0;
  std::size_t offer_count = 0;
  std::vector<ProfileAddin> addins;
};

struct CharacterXml {
  std::string name;
  std::string folder;
  std::string portrait;
  std::string avatar;
  std::int32_t race = 0;
  std::int32_t class_id = 0;
  std::int32_t gender = 0;
  std::string area;
  std::int32_t origin = 0;
  std::string sound_set;
  std::int32_t money = 0;
  std::int32_t current_health = 0;
  std::int32_t max_health = 0;
  std::int32_t current_stamina = 0;
  std::int32_t max_stamina = 0;
  std::int32_t level = 0;
  std::int32_t xp = 0;
  std::int32_t xp_needed = 0;
  std::string platform;
  std::int32_t tint = 0;

  [[nodiscard]] static CharacterXml parse_text(std::string_view text);
};

struct SaveSlotInfo {
  std::string character_folder;
  std::string save_folder;
  std::filesystem::path save_path;
  std::optional<std::string> metadata_path;
  bool has_character_xml = false;
  std::optional<CharacterXml> character;
  std::optional<SaveMetadata> metadata;
};

[[nodiscard]] std::vector<SaveSlotInfo> discover_save_slots(const std::filesystem::path& documents);
[[nodiscard]] std::vector<std::string> discovery_canonical_lines(
    const std::vector<SaveSlotInfo>& slots);

/// Default portable Documents root stored next to the reimplementation.
/// ``DAO_SAVES`` overrides it; otherwise walks up from the executable to the
/// directory containing ``PROJECT_STATE.md`` and returns ``<root>/saves``.
[[nodiscard]] std::filesystem::path portable_documents_root();
[[nodiscard]] std::filesystem::path portable_save_path(std::string_view character,
                                                       std::string_view slot,
                                                       const std::filesystem::path& documents);
/// Copy a character XML next to a portable save when the base save has one.
[[nodiscard]] bool copy_character_xml_for(const std::filesystem::path& base_save,
                                          const std::filesystem::path& target_save);

[[nodiscard]] ProfileData read_profile(const std::filesystem::path& path);

}  // namespace dao::content
