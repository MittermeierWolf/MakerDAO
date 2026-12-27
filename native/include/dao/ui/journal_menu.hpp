#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace dao::content {
class ResourceManager;
}

namespace dao::ui {

/// The five icon tabs of journal.gfx (NavIco1/2/4/5/6).
enum class JournalTab {
  CurrentQuests = 0,
  CompletedQuests = 1,
  Codex = 2,
  ConversationHistory = 3,
  Content = 4,
};

inline constexpr std::size_t kJournalTabCount = 5;
inline constexpr std::size_t kNoJournalRow = std::numeric_limits<std::size_t>::max();

/// One row in a journal list: a collapsible group header or a selectable entry.
struct JournalListRow {
  enum class Kind {
    QuestGroup,
    QuestEntry,
    CodexGroup,
    CodexEntry,
    ConversationEntry,
    ContentGroup,
    ContentEntry,
  };

  Kind kind = Kind::QuestEntry;
  std::string key;          ///< group key shared by a header and its children
  std::string resref;       ///< entry resource (quest/plot/codex resref)
  std::string label;        ///< list label (group title / quest title / conversation label)
  std::string title;        ///< right pane title (empty for conversations)
  std::string description;  ///< right pane plain text
  std::string progress;     ///< codex group found / total label
  std::string index_label;  ///< codex entry 1-based index number
  bool expanded = true;
  bool updated = false;
  bool unread = false;
  bool active = false;
  bool locked = false;
  bool completed = false;
  std::string image;          ///< content offer thumbnail resource name
  std::string publisher;      ///< content "Created by" value
  std::string release_date;   ///< content release date string
  std::string parent_plot{};  ///< parent plot resref (right-pane subplot nesting)

  [[nodiscard]] bool is_group() const {
    return kind == Kind::QuestGroup || kind == Kind::CodexGroup || kind == Kind::ContentGroup;
  }
  [[nodiscard]] bool is_selectable() const {
    return !is_group() && !(kind == Kind::CodexEntry && locked);
  }
};

struct JournalMenuState {
  std::array<std::vector<JournalListRow>, kJournalTabCount> lists;
  JournalTab tab = JournalTab::CurrentQuests;
  std::array<std::size_t, kJournalTabCount> selected{kNoJournalRow, kNoJournalRow, kNoJournalRow,
                                                     kNoJournalRow, kNoJournalRow};
  std::array<int, kJournalTabCount> list_scroll{0, 0, 0, 0, 0};
  int description_scroll = 0;

  int hover_tab = -1;
  int hover_button = -1;
  bool hover_close = false;
  int hover_row = -1;
  double time_seconds = 0.0;

  void clear();
  void reset_navigation();
  void set_tab(JournalTab value);
  [[nodiscard]] std::vector<JournalListRow>& rows();
  [[nodiscard]] const std::vector<JournalListRow>& rows() const;
  [[nodiscard]] std::vector<std::size_t> visible_rows() const;
  [[nodiscard]] std::vector<std::size_t> visible_rows(JournalTab tab_value) const;
  [[nodiscard]] bool group_expanded(std::string_view group_key) const;
  [[nodiscard]] const JournalListRow* selected_row() const;
  [[nodiscard]] JournalListRow* selected_row();
  [[nodiscard]] const JournalListRow* row_at_index(std::size_t index) const;
  [[nodiscard]] JournalListRow* row_at_index(std::size_t index);

  void select_row(std::size_t row_index);
  void select_default();
  void select_default(JournalTab tab_value);
  void move_selection(int delta);
  bool toggle_group(std::size_t row_index);

  void mark_all_quests_read();
  void mark_all_codex_read();
  void mark_codex_entry_read(std::size_t row_index);
  void set_active_resref(std::string_view resref);
  [[nodiscard]] bool has_unread_codex() const;
  [[nodiscard]] bool has_updated_quests() const;
};

struct JournalMenuImage {
  std::vector<std::uint8_t> rgba;
  int width = 0;
  int height = 0;
  [[nodiscard]] bool valid() const { return width > 0 && height > 0 && !rgba.empty(); }
};

struct JournalMenuArt {
  JournalMenuImage base;
  JournalMenuImage close_normal;
  JournalMenuImage close_hover;
  JournalMenuImage button_wide_normal;
  JournalMenuImage button_wide_hover;
  JournalMenuImage button_left_normal;
  JournalMenuImage button_left_hover;
  JournalMenuImage button_right_normal;
  JournalMenuImage button_right_hover;
  JournalMenuImage group_normal;
  JournalMenuImage group_hover;
  JournalMenuImage row_hover;
  JournalMenuImage row_selected;
  JournalMenuImage codex_entry_normal;
  JournalMenuImage codex_entry_disabled;
  JournalMenuImage codex_entry_glow;
  JournalMenuImage codex_entry_brackets;
  JournalMenuImage quest_bullet_updated;
  JournalMenuImage quest_bullet_completed;
  JournalMenuImage quest_bullet_active;
  JournalMenuImage active_ornament;
  JournalMenuImage scroll_arrow_up;
  JournalMenuImage scroll_arrow_down;
  JournalMenuImage scroll_shaft;
  JournalMenuImage scroll_thumb;
  std::array<JournalMenuImage, kJournalTabCount> nav_normal;
  std::array<JournalMenuImage, kJournalTabCount> nav_hover;
  std::array<JournalMenuImage, kJournalTabCount> nav_selected;

  void load(const std::filesystem::path& directory);
};

/// Draws the 1024x768 journal.gfx interface (quest log, codex index and
/// conversation history) at the same centred 1080p safe-area scale as the
/// pause and save/load screens.
class JournalMenuRenderer {
 public:
  explicit JournalMenuRenderer(const std::filesystem::path& art_directory,
                               const dao::content::ResourceManager* manager = nullptr);
  ~JournalMenuRenderer();
  JournalMenuRenderer(JournalMenuRenderer&&) noexcept;
  JournalMenuRenderer& operator=(JournalMenuRenderer&&) noexcept;
  JournalMenuRenderer(const JournalMenuRenderer&) = delete;
  JournalMenuRenderer& operator=(const JournalMenuRenderer&) = delete;

  [[nodiscard]] bool ready() const;

  void render(std::vector<std::uint8_t>& canvas, int width, int height,
              const JournalMenuState& state,
              const std::function<std::string(std::uint32_t, std::string_view)>& localize) const;

  [[nodiscard]] int tab_at(double sx, double sy) const;
  [[nodiscard]] bool close_at(double sx, double sy) const;
  /// 0 = left / wide button (Mark All as Read), 1 = right button (Make
  /// Active); -1 when the current tab has no button there.
  [[nodiscard]] int button_at(const JournalMenuState& state, double sx, double sy) const;
  [[nodiscard]] int row_at(const JournalMenuState& state, double sx, double sy) const;
  [[nodiscard]] bool description_at(double sx, double sy) const;
  void ensure_selection_visible(JournalMenuState& state) const;
  void scroll_list(JournalMenuState& state, int delta_rows) const;
  void scroll_description(JournalMenuState& state, int delta_lines) const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace dao::ui
