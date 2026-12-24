#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "dao/content/savegame.hpp"

namespace dao::ui {

/// Load lists every discovered save for every character; Save lists the
/// current character's existing saves after the leading "New Save" row.
enum class SaveMenuMode { Load, Save };

/// One display row in the SaveLoad menu (mirrors SaveLoad.SaveFileList entry
/// fields used by SaveFile.as: Name, Area, TimePlayed, LastPlayed, Story,
/// Screenshot).
struct SaveMenuSlot {
  std::string label;
  std::string area;
  std::string story;
  std::string last_played;
  std::string character_name;
  std::uint32_t time_played = 0;
  std::filesystem::path save_path;
  std::filesystem::path screenshot_path;
  bool is_new_save = false;
};

struct SaveMenuGroup {
  std::string folder;
  std::string character_name;
  std::vector<SaveMenuSlot> slots;
};

/// Runtime state for the selected save and character.  Populated from the
/// same read-only save discovery the CLI uses; slots are sorted newest first
/// (the engine's SaveFileList order), characters keep the newest character at
/// index 0.
struct SaveMenuState {
  SaveMenuMode mode = SaveMenuMode::Load;
  std::vector<SaveMenuGroup> groups;
  std::size_t character_index = 0;
  std::size_t selected = 0;
  std::string current_character_folder;
  std::string current_character_name;

  void populate(const std::vector<dao::content::SaveSlotInfo>& slots);
  void populate_for_save(const std::vector<dao::content::SaveSlotInfo>& slots,
                         const std::string& character_folder,
                         const std::string& character_name, const std::string& area_name,
                         std::uint32_t time_played = 0);
  [[nodiscard]] const SaveMenuGroup* group() const;
  [[nodiscard]] const SaveMenuSlot* selected_slot() const;
  void move_selection(int delta);
  void next_character();
};

/// Raw baked interface art (see native/tools/bake_save_menu.py).  All images
/// are straight-alpha RGBA8 with a sibling ``.size`` file.
struct SaveMenuImage {
  std::vector<std::uint8_t> rgba;
  int width = 0;
  int height = 0;
  [[nodiscard]] bool valid() const { return width > 0 && height > 0 && !rgba.empty(); }
};

struct SaveMenuArt {
  SaveMenuImage background;
  SaveMenuImage button;
  SaveMenuImage button_hover;
  SaveMenuImage split;
  SaveMenuImage split_hover;
  SaveMenuImage highlight;
  SaveMenuImage icon;
  SaveMenuImage default_screenshot;

  void load(const std::filesystem::path& directory);
};

/// Draws the 1024x768 saveload.gfx layout centred at native 1080p scale on
/// ``canvas``.  The same layout/coordinates are used over the main-menu title
/// backdrop and over a paused in-game frame (pass ``backdrop`` for the latter).
class SaveMenuRenderer {
 public:
  explicit SaveMenuRenderer(const std::filesystem::path& art_directory);
  ~SaveMenuRenderer();
  SaveMenuRenderer(SaveMenuRenderer&&) noexcept;
  SaveMenuRenderer& operator=(SaveMenuRenderer&&) noexcept;
  SaveMenuRenderer(const SaveMenuRenderer&) = delete;
  SaveMenuRenderer& operator=(const SaveMenuRenderer&) = delete;

  [[nodiscard]] bool ready() const;
  void render(std::vector<std::uint8_t>& canvas, int width, int height,
              const SaveMenuState& state,
              const std::function<std::string(std::uint32_t, std::string_view)>& localize,
              const std::vector<std::uint8_t>* backdrop = nullptr, int backdrop_width = 0,
              int backdrop_height = 0, bool overlay = false) const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace dao::ui
