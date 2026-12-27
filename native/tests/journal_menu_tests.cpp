// Journal UI state, model builder, actions and hit-test geometry (hermetic).

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "dao/content/plot_table.hpp"
#include "dao/content/savegame.hpp"
#include "dao/ui/journal_menu.hpp"
#include "dao/ui/rich_text.hpp"
#include "test_support.hpp"
#include "viewer/journal_menu_ops.hpp"

namespace dao::viewer {
void seed_area_starter_journal(const dao::content::PlotTable& plot_table,
                               dao::content::PlotState& plot_state, const std::string& area_name);
void seed_dlc_offer_startup(const dao::content::PlotTable& plot_table,
                            dao::content::PlotState& plot_state);
}  // namespace dao::viewer

namespace {

using dao::content::CodexEntry;
using dao::content::JournalEntry;
using dao::content::PlotDefinition;
using dao::content::PlotFlagDefinition;
using dao::content::PlotState;
using dao::content::PlotTable;
using dao::content::PlotTypeDefinition;
using dao::content::SaveGame;
using dao::ui::JournalListRow;
using dao::ui::JournalMenuState;
using dao::ui::JournalTab;
using dao::viewer::build_journal_menu_state;
using dao::viewer::journal_make_active;
using dao::viewer::journal_mark_all_codex_read;
using dao::viewer::journal_mark_all_quests_read;
using dao::viewer::journal_mark_selected_codex_read;
using dao::viewer::journal_open;
using dao::viewer::JournalMenuOpsState;
using dao::viewer::TalkTexts;

std::shared_ptr<PlotTable> make_table() {
  auto table = std::make_shared<PlotTable>();
  table->plot_types[5] = PlotTypeDefinition{5, "Codex - Creatures", true, false};
  table->plot_types[9] = PlotTypeDefinition{9, "Quests", false, false};

  auto add = [&table](std::string guid, std::string resref, std::int32_t type,
                      std::uint32_t name_strref, std::string name_text,
                      std::vector<PlotFlagDefinition> flags) {
    PlotDefinition plot;
    plot.guid = std::move(guid);
    plot.resref = std::move(resref);
    plot.entry_type = type;
    plot.name_strref = name_strref;
    plot.name_text = std::move(name_text);
    plot.flags = std::move(flags);
    const std::string key = plot.guid;
    const std::string resref_key = plot.resref;
    table->by_resref[resref_key] = key;
    table->entries[key] = std::move(plot);
  };

  add("groupguid", "group_a", 9, 123, "Main Group", {});
  PlotFlagDefinition codex_flag;
  codex_flag.flag_id = 0;
  codex_flag.name = "SHOW_CODEX";
  codex_flag.journal_strref = 201;
  codex_flag.journal_text = "Wolf text";
  add("codexguid1", "codex_a", 5, 200, "Wolf", {codex_flag});
  add("codexguid2", "codex_b", 5, 202, "Bear", {});
  return table;
}

struct Fixture {
  std::shared_ptr<PlotTable> table = make_table();
  PlotState plot{std::shared_ptr<const PlotTable>(table)};
  std::optional<SaveGame> save;
  TalkTexts texts{{123, "Main Group"}, {200, "Wolf"},  {201, "Wolf text"}, {202, "Bear"},
                  {300, "Loghain"},    {301, "Hello"}, {302, "Hi"}};
};

void populate(Fixture& fixture) {
  fixture.plot.journal.set_active_plot("quest_a");
  JournalEntry first;
  first.resref = "quest_a";
  first.title = "Quest A";
  first.text = "Do A";
  first.group_name = "group_a";
  first.parent_plot = "group_a";
  first.updated = true;
  JournalEntry second;
  second.resref = "quest_b";
  second.title = "Quest B";
  second.text = "Do B";
  second.group_name = "group_a";
  fixture.plot.journal.active = {first, second};
  JournalEntry done;
  done.resref = "quest_done";
  done.title = "Done Quest";
  done.text = "Finished";
  done.group_name = "group_a";
  done.completed = true;
  fixture.plot.journal.completed = {done};
  CHECK(fixture.plot.set_flag("CODEXGUID1", 0, true));
  fixture.plot.journal.begin_conversation_record();
  fixture.plot.journal.add_conversation_line(300, 301);
  fixture.plot.journal.add_player_conversation_line(302);

  SaveGame save;
  dao::content::SavedConversation conversation;
  conversation.lines.push_back(dao::content::SavedConversationLine{300, 301, 0});
  conversation.lines.push_back(dao::content::SavedConversationLine{0, 302, 1});
  save.journal_conversations.push_back(std::move(conversation));
  fixture.save = std::move(save);
}

void test_builder_populates_tabs_and_selection(const Fixture& fixture) {
  JournalMenuState state;
  dao::viewer::JournalMenuModelInput input;
  input.plot_state = const_cast<PlotState*>(&fixture.plot);
  input.plot_table = fixture.table.get();
  input.loaded_save = &fixture.save;
  input.texts = &fixture.texts;
  input.player_name = "Hero";
  build_journal_menu_state(state, input);

  CHECK(state.tab == JournalTab::CurrentQuests);
  const auto& quests = state.lists[static_cast<std::size_t>(JournalTab::CurrentQuests)];
  CHECK(quests.size() == 3);
  CHECK(quests[0].kind == JournalListRow::Kind::QuestGroup);
  CHECK(quests[0].label == "Main Group");
  CHECK(quests[1].kind == JournalListRow::Kind::QuestEntry);
  CHECK(quests[1].parent_plot == "group_a");
  CHECK(quests[1].updated);
  CHECK(quests[1].active);
  CHECK(state.selected[0] == 1);  // active quest is the default selection

  const auto& completed = state.lists[static_cast<std::size_t>(JournalTab::CompletedQuests)];
  CHECK(completed.size() == 2);
  CHECK(completed[1].completed);

  const auto& codex = state.lists[static_cast<std::size_t>(JournalTab::Codex)];
  CHECK(codex.size() == 3);
  CHECK(codex[0].kind == JournalListRow::Kind::CodexGroup);
  CHECK(codex[0].progress == "1/2");
  // Codex entries are sorted by resRef (Journal::SortCodexEntries), so codex_a
  // (the discovered Wolf) is 1 and codex_b (locked Bear) is 2.
  CHECK(codex[1].kind == JournalListRow::Kind::CodexEntry);
  CHECK(codex[1].label == "Wolf");
  CHECK(!codex[1].locked);
  CHECK(codex[1].description == "Wolf text");
  CHECK(codex[1].unread);
  CHECK(codex[1].index_label == "1");
  CHECK(codex[2].label == "Bear");
  CHECK(codex[2].locked);
  CHECK(codex[2].index_label == "2");

  const auto& conversations =
      state.lists[static_cast<std::size_t>(JournalTab::ConversationHistory)];
  CHECK(conversations.size() == 1);
  CHECK(conversations[0].label == "Loghain");
  CHECK(conversations[0].description == "Loghain: Hello\nHero: Hi");
  CHECK(state.lists[static_cast<std::size_t>(JournalTab::Content)].empty());
}

void test_state_navigation_and_group_toggle() {
  JournalMenuState state;
  JournalListRow header;
  header.kind = JournalListRow::Kind::QuestGroup;
  header.key = "g";
  header.label = "Group";
  header.expanded = true;
  JournalListRow first;
  first.kind = JournalListRow::Kind::QuestEntry;
  first.key = "g";
  first.title = "One";
  JournalListRow second = first;
  second.title = "Two";
  state.lists[0] = {header, first, second};
  state.selected[0] = 1;
  CHECK(state.selected_row()->title == "One");
  state.move_selection(1);
  CHECK(state.selected_row()->title == "Two");
  state.move_selection(1);
  CHECK(state.selected_row()->title == "Two");
  state.move_selection(-1);
  CHECK(state.selected_row()->title == "One");
  state.toggle_group(0);
  CHECK(!state.group_expanded("g"));
  CHECK(state.visible_rows().size() == 1);
  CHECK(state.selected[0] == 0);
  state.toggle_group(0);
  CHECK(state.group_expanded("g"));
  CHECK(state.visible_rows().size() == 3);

  // Codex locked rows are skipped by keyboard navigation.
  state.set_tab(JournalTab::Codex);
  state.lists[static_cast<std::size_t>(JournalTab::Codex)] = {
      JournalListRow{JournalListRow::Kind::CodexGroup,
                     "c",
                     {},
                     "Group",
                     {},
                     {},
                     {},
                     {},
                     true,
                     false,
                     false,
                     false,
                     false,
                     false,
                     {},
                     {},
                     {}},
      JournalListRow{JournalListRow::Kind::CodexEntry,
                     "c",
                     "a",
                     "A",
                     "A",
                     {},
                     {},
                     "1",
                     true,
                     false,
                     false,
                     false,
                     true,
                     false,
                     {},
                     {},
                     {}},
      JournalListRow{JournalListRow::Kind::CodexEntry,
                     "c",
                     "b",
                     "B",
                     "B",
                     {},
                     {},
                     "2",
                     true,
                     false,
                     false,
                     false,
                     false,
                     false,
                     {},
                     {},
                     {}}};
  state.selected[static_cast<std::size_t>(JournalTab::Codex)] = dao::ui::kNoJournalRow;
  state.move_selection(1);
  CHECK(state.selected_row()->label == "Group");
  state.move_selection(1);
  CHECK(state.selected_row()->label == "B");
  state.move_selection(1);
  CHECK(state.selected_row()->label == "B");
  state.move_selection(-1);
  CHECK(state.selected_row()->label == "Group");
}

void test_ops_actions_update_runtime_and_view(Fixture& fixture) {
  JournalMenuState state;
  JournalMenuOpsState ops{state,
                          fixture.plot,
                          *fixture.table,
                          fixture.save,
                          [&fixture]() -> const TalkTexts& { return fixture.texts; },
                          "Hero"};
  journal_open(ops);
  CHECK(state.lists[0].size() == 3);
  CHECK(state.selected[0] == 1);

  journal_mark_all_quests_read(ops);
  CHECK(!fixture.plot.journal.active[0].updated);
  CHECK(!state.lists[0][1].updated);

  state.select_row(2);
  journal_make_active(ops);
  CHECK(fixture.plot.journal.active_plot == "quest_b");
  CHECK(!state.lists[0][1].active);
  CHECK(state.lists[0][2].active);

  state.set_tab(JournalTab::Codex);
  CHECK(state.selected_row() != nullptr);
  CHECK(state.selected_row()->resref == "codex_a");
  const std::size_t codex_index = state.selected[static_cast<std::size_t>(JournalTab::Codex)];
  journal_mark_selected_codex_read(ops);
  CHECK(!fixture.plot.journal.codex[0].unread);
  CHECK(!state.lists[static_cast<std::size_t>(JournalTab::Codex)][codex_index].unread);

  // Put the unread flag back and check the bulk action.
  state.lists[static_cast<std::size_t>(JournalTab::Codex)][codex_index].unread = true;
  fixture.plot.journal.codex[0].unread = true;
  journal_mark_all_codex_read(ops);
  CHECK(!state.lists[static_cast<std::size_t>(JournalTab::Codex)][codex_index].unread);
  CHECK(fixture.plot.journal.codex[0].unread == false);
}

void test_content_tab_builds_active_content_rows() {
  auto make_item = [](std::string kind, std::string uid, std::string title, std::string description,
                      std::int64_t priority, std::string release_date, std::string image) {
    dao::content::ContentItem item;
    item.kind = std::move(kind);
    item.manifest = "/" + item.kind + "s/" + uid + "/manifest.xml";
    item.uid = std::move(uid);
    item.name = item.uid;
    item.priority = priority;
    item.title = std::move(title);
    item.description = std::move(description);
    item.publisher = "Electronic Arts";
    item.release_date = std::move(release_date);
    item.file_size = "330";
    item.game_version = "1.03";
    item.image = std::move(image);
    return item;
  };
  dao::content::ContentCatalog catalog;
  catalog.items.push_back(
      make_item("addin", "DLC_A", "Alpha", "Alpha description", 200, "01/02/2010", "alpha_image"));
  catalog.items.push_back(
      make_item("addin", "DLC_B", "Beta", "Beta description", 100, "03/11/2009", "beta_image"));
  catalog.items.push_back(
      make_item("offer", "OFFER_A", "Offer Title", "Offer description", 1, "1/1/2010", "img"));
  JournalMenuState state;
  dao::viewer::JournalMenuModelInput input;
  input.content_catalog = &catalog;
  build_journal_menu_state(state, input);
  const auto& rows = state.lists[static_cast<std::size_t>(JournalTab::Content)];
  CHECK(rows.size() == 3);
  CHECK(rows[0].kind == JournalListRow::Kind::ContentGroup);
  CHECK(rows[0].label == "Active Content");
  CHECK(rows[0].expanded);
  CHECK(rows[1].kind == JournalListRow::Kind::ContentEntry);
  CHECK(rows[1].label == "Beta");
  CHECK(rows[1].title == "Beta");
  CHECK(rows[1].description == "Beta description");
  CHECK(rows[1].publisher == "Electronic Arts");
  CHECK(rows[1].release_date == "03/11/2009");
  CHECK(rows[1].image == "beta_image");
  CHECK(rows[2].label == "Alpha");
  CHECK(rows[2].image == "alpha_image");
  CHECK(state.selected[static_cast<std::size_t>(JournalTab::Content)] == 1);
}

void test_seed_dlc_offer_startup() {
  auto table = std::make_shared<PlotTable>();
  table->plot_types[1] = PlotTypeDefinition{1, "Quests", false, false};
  table->plot_types[14] = PlotTypeDefinition{14, "Plot Group", false, false};

  PlotDefinition group;
  group.guid = "gwbgroupguid";
  group.resref = "gwb_plot_group";
  group.entry_type = 14;
  group.name_strref = 395092;
  table->by_resref[group.resref] = group.guid;
  table->entries[group.guid] = group;

  PlotDefinition offer;
  offer.guid = "shlmainguid";
  offer.resref = "shl000pt_main";
  offer.name_strref = 402878;
  offer.entry_type = 1;
  offer.parent_plot = "gwb_plot_group";
  offer.script = "shl000pt_main";
  PlotFlagDefinition installed;
  installed.flag_id = 8;
  installed.name = "SHL_INSTALLED";
  installed.journal_strref = 404370;
  installed.journal_text = "Travel to Sulcher's Pass";
  offer.flags = {installed};
  table->by_resref[offer.resref] = offer.guid;
  table->entries[offer.guid] = offer;

  PlotState plot{std::shared_ptr<const PlotTable>(table)};
  dao::viewer::seed_dlc_offer_startup(*table, plot);
  CHECK(plot.journal.active.size() == 1);
  CHECK(plot.journal.active[0].resref == "shl000pt_main");
  CHECK(plot.journal.active[0].title_strref == 402878);
  CHECK(plot.journal.active[0].text_strref == 404370);
  CHECK(plot.journal.active[0].group_name == "gwb_plot_group");
  CHECK(plot.journal.active[0].updated);
  CHECK(plot.journal.active_plot == "shl000pt_main");
  CHECK(plot.get_flag("shlmainguid", 8));

  // Startup is idempotent and does nothing without the offer resource.
  dao::viewer::seed_dlc_offer_startup(*table, plot);
  CHECK(plot.journal.active.size() == 1);

  auto empty_table = std::make_shared<PlotTable>();
  PlotState empty_plot{std::shared_ptr<const PlotTable>(empty_table)};
  dao::viewer::seed_dlc_offer_startup(empty_plot.table(), empty_plot);
  CHECK(empty_plot.journal.active.empty());
  CHECK(empty_plot.journal.active_plot.empty());
}

void test_seed_area_starter_journal() {
  auto table = std::make_shared<PlotTable>();
  table->plot_types[6] = PlotTypeDefinition{6, "Codex - Culture", true, false};
  table->plot_types[7] = PlotTypeDefinition{7, "Codex - Characters", true, false};
  auto add = [&table](std::string guid, std::string resref, std::int32_t type,
                      std::uint32_t name_strref, std::string parent,
                      std::vector<PlotFlagDefinition> flags) {
    PlotDefinition plot;
    plot.guid = std::move(guid);
    plot.resref = std::move(resref);
    plot.entry_type = type;
    plot.name_strref = name_strref;
    plot.parent_plot = std::move(parent);
    plot.flags = std::move(flags);
    table->by_resref[plot.resref] = plot.guid;
    table->entries[plot.guid] = std::move(plot);
  };
  auto codex_flag = [](std::int32_t id, std::uint32_t strref) {
    PlotFlagDefinition flag;
    flag.flag_id = id;
    flag.journal_strref = strref;
    flag.journal_text = "codex text";
    return flag;
  };
  PlotFlagDefinition father_flag;
  father_flag.flag_id = 0;
  father_flag.journal_strref = 301;
  father_flag.journal_text = "Find Fergus";
  add("fatherguid", "bhn100pt_father", 1, 300, "bhn_plot_group", {father_flag});
  add("higheverguid", "cod_hst_highever", 6, 400, "", {codex_flag(0, 401), codex_flag(3, 403)});
  add("howeguid", "cod_cha_howe", 7, 410, "", {codex_flag(0, 411), codex_flag(2, 412)});
  add("duncanguid", "cod_cha_duncan", 7, 420, "", {codex_flag(0, 421)});

  PlotState plot{std::shared_ptr<const PlotTable>(table)};
  dao::viewer::seed_area_starter_journal(*table, plot, "other_area");
  CHECK(plot.journal.active.empty());
  CHECK(!plot.get_flag("fatherguid", 0));
  CHECK(!plot.get_flag("duncanguid", 0));

  dao::viewer::seed_area_starter_journal(*table, plot, "bhn100ar_castle_cousland");
  CHECK(plot.journal.active.size() == 1);
  CHECK(plot.journal.active[0].resref == "bhn100pt_father");
  CHECK(plot.journal.active[0].title_strref == 300);
  CHECK(plot.journal.active[0].text_strref == 301);
  CHECK(plot.journal.active[0].group_name == "bhn_plot_group");
  CHECK(!plot.get_flag("fatherguid", 0));
  CHECK(plot.get_flag("higheverguid", 0));
  CHECK(plot.get_flag("higheverguid", 3));
  CHECK(plot.get_flag("howeguid", 0));
  CHECK(plot.get_flag("howeguid", 2));
  CHECK(plot.get_flag("duncanguid", 0));
  CHECK(plot.journal.codex.size() == 3);

  // Repeating at the area entry must not duplicate the starter quest.
  dao::viewer::seed_area_starter_journal(*table, plot, "BHN100AR_CASTLE_COUSLAND");
  CHECK(plot.journal.active.size() == 1);
  CHECK(plot.journal.codex.size() == 3);
}

void test_journal_token_substitution() {
  dao::content::ContentItem item;
  item.kind = "addin";
  item.manifest = "/Addins/token/manifest.xml";
  item.uid = "TOKEN";
  item.name = item.uid;
  item.priority = 1;
  item.title = "Meet <FirstName/>";
  item.description = "Talk to <FirstName/> and <DogName/> about <CurrentCharacterName/>.";
  dao::content::ContentCatalog catalog;
  catalog.items.push_back(std::move(item));

  JournalMenuState state;
  dao::viewer::JournalMenuModelInput input;
  input.content_catalog = &catalog;
  input.player_name = "Hero";
  build_journal_menu_state(state, input);
  const auto& rows = state.lists[static_cast<std::size_t>(JournalTab::Content)];
  CHECK(rows.size() == 2);
  CHECK(rows[1].label == "Meet Hero");
  CHECK(rows[1].title == "Meet Hero");
  CHECK(rows[1].description == "Talk to Hero and Dog about Hero.");

  JournalMenuState cyrillic;
  input.player_name = "\xd0\x98\xd0\xb2\xd0\xb0\xd0\xbd";
  build_journal_menu_state(cyrillic, input);
  const auto& cyrillic_rows = cyrillic.lists[static_cast<std::size_t>(JournalTab::Content)];
  CHECK(cyrillic_rows[1].label == "Meet \xd0\x98\xd0\xb2\xd0\xb0\xd0\xbd");
  CHECK(cyrillic_rows[1].description ==
        "Talk to \xd0\x98\xd0\xb2\xd0\xb0\xd0\xbd and Dog about "
        "\xd0\x98\xd0\xb2\xd0\xb0\xd0\xbd.");

  JournalMenuState empty_name;
  input.player_name.clear();
  build_journal_menu_state(empty_name, input);
  const auto& empty_rows = empty_name.lists[static_cast<std::size_t>(JournalTab::Content)];
  CHECK(empty_rows[1].label == "Meet Player");
}

void test_rich_text_parsing_and_wrapping() {
  const auto parsed = dao::ui::parse_rich_text(
      "<summary>List summary</summary>Body <emp>bold</emp> and <desc>stage</desc> "
      "<attrib>attr</attrib> <title>title</title> <bodytitle>bt</bodytitle> "
      "<u>link</u> <center>mid</center> &lt;3\r\nline2");
  CHECK(parsed.plain == "Body bold and stage attr title bt link mid <3\nline2");
  const auto style_of = [&](std::string_view needle) {
    const std::size_t at = parsed.plain.find(needle);
    CHECK(at != std::string::npos);
    return parsed.styles[at];
  };
  CHECK(style_of("bold").bold);
  CHECK(!style_of("bold").italic);
  CHECK(!style_of("Body").bold);
  CHECK(style_of("stage").italic);
  CHECK(!style_of("stage").bold);
  CHECK(style_of("attr").italic);
  CHECK(style_of("title").bold);
  CHECK(style_of("link").underline);
  CHECK(style_of("mid").center);
  CHECK(!style_of("<3").bold);

  const auto face = dao::ui::FontFace::load_default(14);
  CHECK(face != nullptr);
  if (face) {
    const auto wrapped = dao::ui::wrap_rich_text(
        *face, dao::ui::parse_rich_text("<emp>alpha beta</emp> gamma\n\n<center>centered</center>"),
        60);
    CHECK(wrapped.size() >= 3);
    bool saw_bold = false;
    for (const auto& line : wrapped) {
      for (const auto& span : line.spans) {
        if (span.text.find("alpha") != std::string::npos && span.style.bold) {
          saw_bold = true;
        }
      }
    }
    CHECK(saw_bold);
    bool saw_centered = false;
    for (const auto& line : wrapped) {
      if (line.center) {
        saw_centered = true;
      }
    }
    CHECK(saw_centered);
  }
}

void test_font_face_unicode_range() {
  std::size_t index = 0;
  CHECK(dao::ui::next_utf8_codepoint("\xd0\x98", index) == 0x0418);
  CHECK(index == 2);
  index = 0;
  const std::string malformed = "\xff";
  CHECK(dao::ui::next_utf8_codepoint(malformed, index) == 0xFFFD);
  const auto face = dao::ui::FontFace::load_default(14);
  CHECK(face != nullptr);
  if (face) {
    CHECK(face->text_width("A") == face->advance('A'));
    const auto& cyrillic_i = face->glyph(0x0418);
    CHECK(cyrillic_i.width > 0);
    CHECK(cyrillic_i.advance > 0);
    CHECK(face->text_width("\xd0\x98\xd0\xb2\xd0\xb0\xd0\xbd") > 0);
    // The face has no CJK coverage; those codepoints use the '?' fallback
    // instead of indexing outside the atlas table.
    CHECK(face->glyph(0x4E2D).advance == face->advance('?'));
  }
}

void test_renderer_geometry_without_art() {
  dao::ui::JournalMenuRenderer renderer("/nonexistent-journal-art", nullptr);
  CHECK(!renderer.ready());
  CHECK(renderer.tab_at(202.0, 150.0) == 0);
  CHECK(renderer.tab_at(375.0, 150.0) == 4);
  CHECK(renderer.tab_at(500.0, 150.0) == -1);
  CHECK(renderer.close_at(910.0, 70.0));
  CHECK(!renderer.close_at(800.0, 200.0));
  CHECK(renderer.description_at(600.0, 300.0));
  CHECK(!renderer.description_at(100.0, 100.0));

  JournalMenuState state;
  JournalListRow header;
  header.kind = JournalListRow::Kind::QuestGroup;
  header.key = "g";
  header.label = "Group";
  JournalListRow first;
  first.kind = JournalListRow::Kind::QuestEntry;
  first.key = "g";
  first.title = "Quest A";
  state.lists[0] = {header, first};
  state.selected[0] = 1;
  CHECK(renderer.button_at(state, 100.0, 650.0) == 0);
  CHECK(renderer.button_at(state, 300.0, 650.0) == 1);
  CHECK(renderer.button_at(state, 300.0, 300.0) == -1);
  CHECK(renderer.row_at(state, 200.0, 240.0) == 0);
  CHECK(renderer.row_at(state, 200.0, 282.0) == 1);
  CHECK(renderer.row_at(state, 600.0, 300.0) == -1);
  state.set_tab(JournalTab::Codex);
  CHECK(renderer.button_at(state, 150.0, 650.0) == 0);
}

}  // namespace

int main() {
  return dao::test::run("journal_menu", [] {
    Fixture fixture;
    populate(fixture);
    test_builder_populates_tabs_and_selection(fixture);
    test_state_navigation_and_group_toggle();
    test_ops_actions_update_runtime_and_view(fixture);
    test_content_tab_builds_active_content_rows();
    test_seed_dlc_offer_startup();
    test_seed_area_starter_journal();
    test_journal_token_substitution();
    test_rich_text_parsing_and_wrapping();
    test_font_face_unicode_range();
    test_renderer_geometry_without_art();
  });
}
