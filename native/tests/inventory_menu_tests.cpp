// Inventory UI state, sorting/filtering and hit-test geometry (hermetic).

#include <cstdio>
#include <string>

#include "dao/ui/inventory_menu.hpp"
#include "test_support.hpp"

namespace {

using dao::ui::InventoryItemView;
using dao::ui::InventoryMenuState;
using dao::ui::InventoryMenuRenderer;
using dao::ui::InventoryTab;
using dao::ui::kNoInventoryRow;

InventoryItemView make_item(std::string name, InventoryTab tab, int order, int stack = 1) {
  InventoryItemView item;
  item.resref = "test_" + name;
  item.name = std::move(name);
  item.icon = "ico_test.dds";
  item.category = tab;
  item.order = order;
  item.stack = stack;
  return item;
}

InventoryMenuState make_state() {
  InventoryMenuState state;
  state.items.push_back(make_item("Dwarven Armor", InventoryTab::Armor, 1, 2));
  state.items.push_back(make_item("Longsword", InventoryTab::Weapons, 0));
  state.items.push_back(make_item("Ceremonial Armor", InventoryTab::Armor, 2));
  return state;
}

void test_sort_and_filter() {
  auto state = make_state();

  // Sort by type: weapons bucket (1) before armor bucket (2), then by name.
  auto display = state.display_items();
  CHECK(display.size() == 3U);
  CHECK(display[0] == 1);  // Longsword (weapon)
  CHECK(display[1] == 2);  // Ceremonial Armor
  CHECK(display[2] == 0);  // Dwarven Armor

  // Sort by name.
  state.sort_mode = 1;
  display = state.display_items();
  CHECK(display[0] == 2);  // Ceremonial Armor
  CHECK(display[1] == 0);  // Dwarven Armor
  CHECK(display[2] == 1);  // Longsword

  // Sort by newest (highest acquisition order first).
  state.sort_mode = 2;
  display = state.display_items();
  CHECK(display[0] == 2);  // order 2
  CHECK(display[1] == 0);  // order 1
  CHECK(display[2] == 1);  // order 0

  // Category filter.
  state.sort_mode = 0;
  state.set_tab(InventoryTab::Armor);
  display = state.display_items();
  CHECK(display.size() == 2U);
  CHECK(display[0] == 2);
  CHECK(display[1] == 0);
  state.set_tab(InventoryTab::Plot);
  CHECK(state.display_items().empty());
}

void test_selection_and_scroll() {
  auto state = make_state();
  CHECK(state.selected_row() == kNoInventoryRow);
  state.select_item(0);
  CHECK(state.selected_row() == 2U);  // sorted by type
  state.set_tab(InventoryTab::Weapons);
  CHECK(state.selected_row() == kNoInventoryRow);

  // A full list scrolls to keep the selected row visible.
  state.items.clear();
  for (int index = 0; index < 20; ++index) {
    char label[16];
    std::snprintf(label, sizeof(label), "Item %02d", index);
    state.items.push_back(make_item(label, InventoryTab::All, index));
  }
  state.set_tab(InventoryTab::All);
  state.sort_mode = 1;
  state.select_item(0);  // "Item 0" sorts first
  InventoryMenuRenderer renderer("/nonexistent");
  renderer.ensure_selection_visible(state);
  CHECK(state.list_scroll == 0);
  state.select_item(19);
  renderer.ensure_selection_visible(state);
  CHECK(state.list_scroll == 9);  // 20 items - 11 visible rows

  state.list_scroll = 0;
  renderer.scroll_list(state, 5);
  CHECK(state.list_scroll == 5);
  renderer.scroll_list(state, -100);
  CHECK(state.list_scroll == 0);
  renderer.scroll_list(state, 100);
  CHECK(state.list_scroll == 9);

  // cycle_sort wraps through the three picker labels.
  state.sort_mode = 0;
  state.cycle_sort();
  CHECK(state.sort_mode == 1);
  state.cycle_sort();
  CHECK(state.sort_mode == 2);
  state.cycle_sort();
  CHECK(state.sort_mode == 0);
}

void test_hit_tests() {
  InventoryMenuRenderer renderer("/nonexistent");
  auto state = make_state();

  CHECK(renderer.close_at(911.0, 73.0));
  CHECK(!renderer.close_at(700.0, 73.0));

  // Seven category tabs: the icon row sits at y ~150.
  CHECK(renderer.tab_at(604.0, 150.0) == 0);
  CHECK(renderer.tab_at(690.0, 150.0) == 2);
  CHECK(renderer.tab_at(853.0, 150.0) == 6);
  CHECK(renderer.tab_at(848.0, 112.0) == -1);  // sort picker band above tabs

  CHECK(renderer.arrow_at(100.0, 120.0) == 0);
  CHECK(renderer.arrow_at(460.0, 120.0) == 1);
  CHECK(renderer.arrow_at(280.0, 120.0) == -1);

  CHECK(renderer.sort_at(848.0, 112.0) >= 0);

  // Rows: 40 px tall starting at y=172; only existing rows answer.
  CHECK(renderer.row_at(state, 700.0, 180.0) == 0);
  CHECK(renderer.row_at(state, 700.0, 220.0) == 1);
  CHECK(renderer.row_at(state, 700.0, 260.0) == 2);
  CHECK(renderer.row_at(state, 700.0, 300.0) == -1);

  CHECK(renderer.slot_at(70.0, 240.0) == static_cast<int>(dao::ui::InventorySlot::Weapon1));
  CHECK(renderer.slot_at(440.0, 170.0) == static_cast<int>(dao::ui::InventorySlot::Ammo));
  CHECK(renderer.slot_at(260.0, 240.0) == -1);

  CHECK(renderer.lock_at(385.0, 560.0));
  CHECK(!renderer.lock_at(200.0, 560.0));

  // ApprovalBar hit area = Approval_HitArea_mc shape 664: stage 150.9,596
  // 250x10 (SharedLibrary.ApprovalBar host).
  CHECK(renderer.approval_at(275.0, 600.0));
  CHECK(renderer.approval_at(150.9, 596.0));
  CHECK(!renderer.approval_at(149.0, 600.0));
  CHECK(!renderer.approval_at(275.0, 610.0));
}

}  // namespace

int main() {
  return dao::test::run("inventory_menu", [] {
    test_sort_and_filter();
    test_selection_and_scroll();
    test_hit_tests();
  });
}
