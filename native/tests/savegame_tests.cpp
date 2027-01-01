// Hermetic save-game model tests (the real save corpus is checked by
// native/tools/compare_savegame.py).

#include <array>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "dao/content/savegame.hpp"
#include "test_support.hpp"

namespace {

dao::content::SaveGame manual_save() {
  dao::content::SaveGame save;
  save.version_build = 13263;
  save.version_internal = 1;
  save.campaign_resource = "single player";
  save.party_leader_id = 42;
  save.selected_character_id = 42;
  save.money = 17;
  save.player.template_resref = "default_player";
  save.player.position = {1.0, 2.0, 3.0};
  save.player.orientation = {0.0, 0.0, 0.0, 1.0};
  save.player.object_id = 42;
  save.player.name = "Tester";
  save.player.name_strref = 7;
  save.player.active = true;
  save.player.appearance_type = 3;
  save.player.appearance_gender = 2;
  save.player.sound_set = "ss_pc_fdwarf_sultry";
  save.player.map_zoom = 1.0;
  save.player.time_played = 9;
  dao::content::SavedArea area;
  area.resref = "test_area";
  area.object_id = 5;
  area.placeables.push_back(
      {"test_door", {4.0, 5.0, 6.0}, {0.0, 0.0, 0.0, 1.0}, 10, 2, true, true, "", false});
  area.area_map = {1, 0, 1};
  area.rooms_viewed = {3};
  save.areas.push_back(area);
  save.plot_flags.push_back({"BBBB", {2, 0, 0, 0}});
  save.plot_flags.push_back({"AAAA", {1, 0, 0, 0}});
  save.unread_codex = {"codex_b", "codex_a"};
  dao::content::SaveMetadata meta;
  meta.name = "Tester";
  meta.area_name = "Test Area";
  save.metadata = meta;
  return save;
}

void test_player_morph_blob_round_trip() {
  auto save = manual_save();
  const std::string blob = "DMORPH1|HM_CPS_P01.mop|-|none|-|-|-2|-2|";
  save.player.morph_blob.assign(blob.begin(), blob.end());
  const auto payload = dao::content::build_save_bytes(save);
  const auto parsed = dao::content::parse_save_bytes(payload);
  CHECK(parsed.player.morph_blob == save.player.morph_blob);
  bool saw = false;
  for (const auto& line : parsed.canonical_lines()) {
    if (line == "PLAYERMORPH\t40:59cd7ae4053a56c7") {
      saw = true;
    }
  }
  CHECK(saw);
  CHECK(dao::content::patch_save_bytes(payload, parsed) == payload);
}

void test_player_portrait_round_trip() {
  auto save = manual_save();
  save.player.portrait = {10.0F, -20.0F, 18.0F, 0.25F, 0.5F, -0.25F, 0.5F};
  const auto payload = dao::content::build_save_bytes(save);
  const auto parsed = dao::content::parse_save_bytes(payload);
  CHECK(parsed.player.portrait == save.player.portrait);
  bool saw = false;
  for (const auto& line : parsed.canonical_lines()) {
    if (line == "PLAYERPORTRAIT\t10.000000\t-20.000000\t18.000000\t0.250000\t0.500000\t"
                "-0.250000\t0.500000") {
      saw = true;
    }
  }
  CHECK(saw);
  CHECK(dao::content::patch_save_bytes(payload, parsed) == payload);
  auto changed = parsed;
  changed.player.portrait = {-5.0F, 0.03799999877810478F, 9.0F, 0.0F, 0.675F, 0.007F, 0.038F};
  const auto patched = dao::content::patch_save_bytes(payload, changed);
  CHECK(dao::content::parse_save_bytes(patched).player.portrait == changed.player.portrait);
}

void test_canonical_lines() {
  const auto lines = manual_save().canonical_lines();
  CHECK(lines.size() == 11);
  CHECK(lines[0] == "VERSION\t13263\t1\t0");
  CHECK(lines[1] == "CAMPAIGN\tsingle player");
  CHECK(lines[2] == "PARTY\t42\t42\t17\t2\t2\t0");
  CHECK(lines[3].rfind("PLAYER\tdefault_player\t1.000000,2.000000,3.000000\t", 0) == 0);
  CHECK(lines[4] == "META\t\tTest Area\t0\t0\t0\t0\t0\t0\tTester\t\t\t");
  CHECK(lines[5] == "PLOT\tAAAA\t1\t0\t0\t0");
  CHECK(lines[6] == "PLOT\tBBBB\t2\t0\t0\t0");
  CHECK(lines[7] == "CODEX\tcodex_a");
  CHECK(lines[8] == "CODEX\tcodex_b");
  CHECK(lines[9] == "AREA\ttest_area\t5\t1\t0\t0\t0\t0\t0\t1,0,1\t3");
  CHECK(lines[10] ==
        "PLACEABLE\ttest_door\t4.000000,5.000000,6.000000\t"
        "0.000000,0.000000,0.000000,1.000000\t10\t2\t1\t1\t\t0");
}

void test_plot_words_and_missing_area() {
  auto save = manual_save();
  CHECK(save.plot_words("aaaa") == (std::array<std::uint32_t, 4>{1, 0, 0, 0}));
  CHECK(save.plot_words("missing") == (std::array<std::uint32_t, 4>{0, 0, 0, 0}));
  dao::content::SaveGame empty;
  bool threw = false;
  try {
    static_cast<void>(empty.area());
  } catch (const dao::content::SaveGameError&) {
    threw = true;
  }
  CHECK(threw);
}

void test_fresh_save_writer_roundtrip_and_cross_language_digest() {
  auto save = manual_save();
  save.unread_codex.clear();
  save.areas[0].area_map.clear();
  save.areas[0].rooms_viewed.clear();
  save.player.template_resref = "default_player";
  save.player.position = {1.0, 2.0, 3.0};
  save.player.orientation = {0.0, 0.0, 0.0, 1.0};
  save.player.object_id = 42;
  save.player.name = "Tester";
  save.player.name_strref = 7;
  save.player.active = true;
  save.player.appearance_type = 3;
  save.player.appearance_gender = 2;
  save.player.appearance_morph_name.clear();
  save.player.sound_set = "ss_pc_fdwarf_sultry";
  save.player.map_zoom = 1.0;
  save.player.map_legend = 0;
  save.player.time_played = 9;
  save.areas[0].placeables = {
      {"test_door", {4.0, 5.0, 6.0}, {0.0, 0.0, 0.0, 1.0}, 10, 2, true, true, "", false}};
  save.plot_flags = {{"BBBB", {2, 0, 0, 0}}, {"AAAA", {1, 0, 0, 0}}};
  dao::content::SaveMetadata metadata;
  metadata.description = "Story";
  metadata.area_name = "Test Area";
  metadata.time_played = 42;
  metadata.level = 2;
  metadata.class_id = 1;
  metadata.gender = 2;
  metadata.race = 1;
  metadata.background = 5;
  metadata.name = "Tester";
  metadata.save_name = "Name";
  metadata.module_list = "single player;";
  metadata.module_override_list = "SP;";
  const auto payload = dao::content::build_save_bytes(save);
  const auto meta_bytes = dao::content::build_metadata_bytes(metadata);
  const auto fnv64 = [](const std::vector<std::byte>& data) {
    std::uint64_t value = 0xCBF29CE484222325ULL;
    for (const auto item : data) {
      value ^= static_cast<std::uint8_t>(item);
      value *= 0x100000001B3ULL;
    }
    return value;
  };
  CHECK(payload.size() == 2548);
  CHECK(fnv64(payload) == 0x2367F462425C821EULL);
  CHECK(meta_bytes.size() == 346);
  CHECK(fnv64(meta_bytes) == 0xC1EECDD1BACF2F5BULL);
  const auto parsed = dao::content::parse_save_bytes(payload, metadata);
  CHECK(parsed.version_build == 13263 && parsed.version_internal == 1);
  CHECK(parsed.campaign_resource == "single player");
  CHECK(parsed.player.name == "Tester" && parsed.player.object_id == 42);
  CHECK(parsed.area().resref == "test_area" && parsed.area().placeables.size() == 1);
  CHECK(parsed.plot_flags.size() == 2 && parsed.plot_flags[0].guid == "AAAA");
  const auto parsed_meta = dao::content::SaveMetadata::parse_bytes(meta_bytes, "memory");
  CHECK(parsed_meta.save_name == "Name" && parsed_meta.level == 2 && parsed_meta.background == 5 &&
        parsed_meta.description == "Story");
}

void test_from_scratch_journal_related_lists_round_trip() {
  auto save = manual_save();
  dao::content::SavedJournalDestination destination;
  destination.tag = "dest_tag";
  destination.plots = {"GUID1", "GUID2"};
  dao::content::SavedConversationLine first_line;
  first_line.first = 101;
  first_line.second = 202;
  first_line.flag = 0;
  dao::content::SavedConversationLine second_line;
  second_line.first = 303;
  second_line.second = 404;
  second_line.flag = 1;
  dao::content::SavedConversation conversation;
  conversation.lines = {first_line, second_line};
  dao::content::SavedJournalEntry orphan;
  orphan.resref = "orphan_one";
  orphan.title = "Orphan";
  orphan.title_strref = 7001;
  orphan.text = "Lost";
  orphan.text_strref = 9001;
  orphan.parent_plot = "parent";
  orphan.area_tag = "area";
  orphan.offer_id = "offer";
  orphan.group_name = "group";
  orphan.updated = true;
  dao::content::SavedPlotGroup group;
  group.name = "plot_group";
  group.flag1 = 1;
  group.flag2 = 0;
  group.group_type = 5;
  save.journal_destinations = {destination};
  save.journal_conversations = {conversation};
  save.journal_orphans = {orphan};
  save.plot_groups = {group};
  const auto payload = dao::content::build_save_bytes(save);
  const auto fnv64 = [](const std::vector<std::byte>& data) {
    std::uint64_t hash = 0xCBF29CE484222325ULL;
    for (const std::byte byte : data) {
      hash ^= std::to_integer<std::uint8_t>(byte);
      hash *= 0x100000001B3ULL;
    }
    return hash;
  };
  CHECK(payload.size() == 2906);
  const auto parsed = dao::content::parse_save_bytes(payload);
  CHECK(parsed.journal_destinations ==
        std::vector<dao::content::SavedJournalDestination>{destination});
  CHECK(parsed.journal_conversations == std::vector<dao::content::SavedConversation>{conversation});
  CHECK(parsed.journal_orphans == std::vector<dao::content::SavedJournalEntry>{orphan});
  CHECK(parsed.plot_groups == std::vector<dao::content::SavedPlotGroup>{group});
  const auto lines = parsed.canonical_lines();
  bool saw_dest = false;
  bool saw_conv = false;
  bool saw_orphan = false;
  bool saw_group = false;
  for (const auto& line : lines) {
    if (line == "DEST\tdest_tag\tGUID1,GUID2") {
      saw_dest = true;
    }
    if (line == "CONV\t0\t101\t202\t0") {
      saw_conv = true;
    }
    if (line == "ORPHAN\torphan_one\t7001\tOrphan\t9001\tLost\tparent\tarea\toffer\tgroup\t1") {
      saw_orphan = true;
    }
    if (line == "GROUP\tplot_group\t1\t0\t5") {
      saw_group = true;
    }
  }
  CHECK(saw_dest);
  CHECK(saw_conv);
  CHECK(saw_orphan);
  CHECK(saw_group);
}

void test_patch_resizes_journal_and_unread_codex_on_fresh_save() {
  auto initial = manual_save();
  initial.unread_codex.clear();
  dao::content::SavedJournalEntry first;
  first.resref = "quest_one";
  first.title = "Test Quest";
  first.title_strref = 7001;
  first.text = "Find the thing";
  first.text_strref = 9002;
  first.area_tag = "area1";
  first.offer_id = "offer1";
  first.updated = true;
  initial.journal_active = {first};
  const auto base = dao::content::build_save_bytes(initial);
  CHECK(dao::content::patch_save_bytes(base, initial) == base);

  dao::content::SavedJournalEntry second;
  second.resref = "quest_two";
  second.title = "Second Quest";
  second.title_strref = 7003;
  second.text = "More work";
  second.text_strref = 9004;
  second.parent_plot = "group";
  second.area_tag = "area2";
  second.offer_id = "offer2";
  second.group_name = "group";
  dao::content::SavedJournalEntry completed;
  completed.resref = "quest_zero";
  completed.title = "Old Quest";
  completed.title_strref = 7002;
  completed.text = "Done";
  completed.text_strref = 9003;
  completed.parent_plot = "group";
  completed.completed = true;
  completed.group_name = "group";
  dao::content::SavedJournalDestination destination;
  destination.tag = "dest_tag";
  destination.plots = {"GUID1", "GUID2"};
  dao::content::SavedConversationLine first_line;
  first_line.first = 101;
  first_line.second = 202;
  first_line.flag = 0;
  dao::content::SavedConversationLine second_line;
  second_line.first = 303;
  second_line.second = 404;
  second_line.flag = 1;
  dao::content::SavedConversation conversation;
  conversation.lines = {first_line, second_line};
  dao::content::SavedJournalEntry orphan;
  orphan.resref = "orphan_one";
  orphan.title = "Orphan";
  orphan.title_strref = 7001;
  orphan.text = "Lost";
  orphan.text_strref = 9001;
  orphan.parent_plot = "parent";
  orphan.area_tag = "area";
  orphan.offer_id = "offer";
  orphan.group_name = "group";
  orphan.updated = true;
  dao::content::SavedPlotGroup group;
  group.name = "plot_group";
  group.flag1 = 1;
  group.flag2 = 0;
  group.group_type = 5;
  auto target = initial;
  target.journal_active = {first, second};
  target.journal_completed = {completed};
  target.journal_story_plot = "story_plot";
  target.journal_story_text = "Chapter One";
  target.journal_story_text_strref = 9001;
  target.unread_codex = {"codex_a", "codex_b"};
  target.journal_destinations = {destination};
  target.journal_conversations = {conversation};
  target.journal_orphans = {orphan};
  target.plot_groups = {group};
  const auto patched = dao::content::patch_save_bytes(base, target);
  const auto fnv64 = [](const std::vector<std::byte>& data) {
    std::uint64_t hash = 0xCBF29CE484222325ULL;
    for (const std::byte byte : data) {
      hash ^= std::to_integer<std::uint8_t>(byte);
      hash *= 0x100000001B3ULL;
    }
    return hash;
  };
  CHECK(patched.size() == 3570);
  CHECK(fnv64(patched) == 0x6E03185A5D21B2AFULL);
  const auto reparsed = dao::content::parse_save_bytes(patched);
  CHECK(reparsed.journal_active.size() == 2);
  CHECK(reparsed.journal_active[0] == first);
  CHECK(reparsed.journal_active[1] == second);
  CHECK(reparsed.journal_completed.size() == 1);
  CHECK(reparsed.journal_completed[0] == completed);
  CHECK(reparsed.journal_story_plot == "story_plot");
  CHECK(reparsed.journal_story_text == "Chapter One");
  CHECK(reparsed.journal_story_text_strref == 9001);
  const std::vector<std::string> expected_codex = {"codex_a", "codex_b"};
  CHECK(reparsed.unread_codex == expected_codex);
  CHECK(reparsed.journal_destinations ==
        std::vector<dao::content::SavedJournalDestination>{destination});
  CHECK(reparsed.journal_conversations ==
        std::vector<dao::content::SavedConversation>{conversation});
  CHECK(reparsed.journal_orphans == std::vector<dao::content::SavedJournalEntry>{orphan});
  CHECK(reparsed.plot_groups == std::vector<dao::content::SavedPlotGroup>{group});
  CHECK(dao::content::patch_save_bytes(patched, reparsed) == patched);
}

void test_from_scratch_creature_health_uses_crs1_stats() {
  auto save = manual_save();
  dao::content::SavedCreature creature;
  creature.template_resref = "test_creature";
  creature.position = {7.0, 8.0, 9.0};
  creature.orientation = {0.0, 0.0, 0.0, 1.0};
  creature.object_id = 11;
  creature.active = true;
  creature.tag = "test_creature";
  creature.health = 77;
  creature.max_health = 120;
  creature.rank = 1;
  creature.group_id = 3;
  creature.team_id = -1;
  save.areas.front().creatures = {creature};
  const auto payload = dao::content::build_save_bytes(save);
  const auto parsed = dao::content::parse_save_bytes(payload);
  CHECK(parsed.area().creatures.size() == 1);
  CHECK(parsed.area().creatures.front().health == 77);
  CHECK(parsed.area().creatures.front().max_health == 120);
  CHECK(dao::content::patch_save_bytes(payload, parsed) == payload);
}

void test_journal_entries_round_trip_from_scratch() {
  auto save = manual_save();
  dao::content::SavedJournalEntry active;
  active.resref = "quest_one";
  active.title = "Test Quest";
  active.title_strref = 7001;
  active.text = "Find the thing";
  active.text_strref = 9002;
  active.area_tag = "area1";
  active.offer_id = "offer1";
  active.updated = true;
  dao::content::SavedJournalEntry completed;
  completed.resref = "quest_zero";
  completed.title = "Old Quest";
  completed.title_strref = 7002;
  completed.text = "Done";
  completed.text_strref = 9003;
  completed.parent_plot = "group";
  completed.completed = true;
  completed.group_name = "group";
  save.journal_active = {active};
  save.journal_completed = {completed};
  save.journal_story_plot = "story_plot";
  save.journal_story_text = "Chapter One";
  save.journal_story_text_strref = 9001;
  const auto payload = dao::content::build_save_bytes(save);
  const auto parsed = dao::content::parse_save_bytes(payload);
  CHECK(parsed.journal_active.size() == 1);
  CHECK(parsed.journal_active.front().resref == "quest_one");
  CHECK(parsed.journal_active.front().title == "Test Quest");
  CHECK(parsed.journal_active.front().title_strref == 7001);
  CHECK(parsed.journal_active.front().text == "Find the thing");
  CHECK(parsed.journal_active.front().text_strref == 9002);
  CHECK(parsed.journal_active.front().area_tag == "area1");
  CHECK(parsed.journal_active.front().offer_id == "offer1");
  CHECK(parsed.journal_active.front().updated);
  CHECK(parsed.journal_completed.size() == 1);
  CHECK(parsed.journal_completed.front().resref == "quest_zero");
  CHECK(parsed.journal_completed.front().completed);
  CHECK(parsed.journal_completed.front().group_name == "group");
  CHECK(parsed.journal_story_plot == "story_plot");
  CHECK(parsed.journal_story_text == "Chapter One");
  CHECK(parsed.journal_story_text_strref == 9001);
  CHECK(parsed.unread_codex == save.unread_codex);
  const auto lines = parsed.canonical_lines();
  bool saw_active = false;
  bool saw_completed = false;
  bool saw_story = false;
  for (const auto& line : lines) {
    if (line ==
        "JOURNAL\t0\tquest_one\t7001\tTest Quest\t9002\tFind the thing\t\tarea1\t"
        "offer1\t\t1") {
      saw_active = true;
    }
    if (line == "JOURNAL\t1\tquest_zero\t7002\tOld Quest\t9003\tDone\tgroup\t\t\tgroup\t0") {
      saw_completed = true;
    }
    if (line == "STORY\tstory_plot\t9001\tChapter One") {
      saw_story = true;
    }
  }
  CHECK(saw_active);
  CHECK(saw_completed);
  CHECK(saw_story);
}

void test_party_followers_round_trip_and_patch() {
  auto save = manual_save();
  dao::content::SavedCreature follower;
  follower.template_resref = "bhn100cr_gilmore";
  follower.object_id = 1020;
  follower.active = true;
  follower.tag = "bhn100cr_gilmore";
  save.party_followers = {follower};
  const auto payload = dao::content::build_save_bytes(save);
  {
    std::uint64_t hash = 0xCBF29CE484222325ULL;
    for (const std::byte byte : payload) {
      hash ^= std::to_integer<std::uint8_t>(byte);
      hash *= 0x100000001B3ULL;
    }
    CHECK(payload.size() == 2750);
  CHECK(hash == 0x0D7CC79CC764B717ULL);
  }
  const auto parsed = dao::content::parse_save_bytes(payload);
  CHECK(parsed.party_followers.size() == 1);
  CHECK(parsed.party_followers.front() == follower);
  bool saw_follower = false;
  for (const auto& line : parsed.canonical_lines()) {
    if (line.rfind("FOLLOWER\tbhn100cr_gilmore\t", 0) == 0) {
      saw_follower = true;
    }
  }
  CHECK(saw_follower);
  CHECK(dao::content::patch_save_bytes(payload, parsed) == payload);

  const auto base = dao::content::build_save_bytes(manual_save());
  const auto patched = dao::content::patch_save_bytes(base, save);
  const auto reparsed = dao::content::parse_save_bytes(patched);
  CHECK(reparsed.party_followers.size() == 1);
  CHECK(reparsed.party_followers.front() == follower);
}

void test_party_approvals_round_trip_and_patch() {
  auto save = manual_save();
  dao::content::SavedApproval approval;
  approval.object_id = 77;
  approval.approval = -20;
  approval.description_strref = 7001;
  approval.description = "Ser Gilmore approves";
  save.party_approvals = {approval};
  const auto payload = dao::content::build_save_bytes(save);
  const auto parsed = dao::content::parse_save_bytes(payload);
  CHECK(parsed.party_approvals.size() == 1);
  CHECK(parsed.party_approvals.front() == approval);
  bool saw_approval = false;
  for (const auto& line : parsed.canonical_lines()) {
    if (line == "APPROVAL\t77\t-20\t7001\tSer Gilmore approves") {
      saw_approval = true;
    }
  }
  CHECK(saw_approval);
  CHECK(dao::content::patch_save_bytes(payload, parsed) == payload);

  const auto base = dao::content::build_save_bytes(manual_save());
  const auto patched = dao::content::patch_save_bytes(base, save);
  const auto reparsed = dao::content::parse_save_bytes(patched);
  CHECK(reparsed.party_approvals == std::vector<dao::content::SavedApproval>{approval});

  auto cleared = reparsed;
  cleared.party_approvals.clear();
  const auto cleared_bytes = dao::content::patch_save_bytes(patched, cleared);
  CHECK(dao::content::parse_save_bytes(cleared_bytes).party_approvals.empty());
}

void test_group_hostility_round_trip_and_patch() {
  auto save = manual_save();
  save.group_hostilities = {{1, {0}}, {2, {1}}};
  const auto payload = dao::content::build_save_bytes(save);
  const auto fnv64 = [](const std::vector<std::byte>& data) {
    std::uint64_t hash = 0xCBF29CE484222325ULL;
    for (const std::byte byte : data) {
      hash ^= std::to_integer<std::uint8_t>(byte);
      hash *= 0x100000001B3ULL;
    }
    return hash;
  };
  CHECK(payload.size() == 2634);
  CHECK(fnv64(payload) == 0xA6EECCD751F47202ULL);
  const auto parsed = dao::content::parse_save_bytes(payload);
  CHECK((parsed.group_hostilities ==
         std::vector<dao::content::SavedGroupHostility>{{1, {0}}, {2, {1}}}));
  bool saw_first = false;
  bool saw_second = false;
  for (const auto& line : parsed.canonical_lines()) {
    if (line == "HOSTILITY\t1\t0") {
      saw_first = true;
    }
    if (line == "HOSTILITY\t2\t1") {
      saw_second = true;
    }
  }
  CHECK(saw_first);
  CHECK(saw_second);
  CHECK(dao::content::patch_save_bytes(payload, parsed) == payload);
  const auto base = dao::content::build_save_bytes(manual_save());
  const auto patched = dao::content::patch_save_bytes(base, save);
  CHECK(patched.size() == 2634);
  CHECK(fnv64(patched) == 0xE67E932D8D19D659ULL);
  CHECK(dao::content::parse_save_bytes(patched).group_hostilities == save.group_hostilities);
}

void test_triggers_round_trip_and_patch() {
  auto save = manual_save();
  dao::content::SavedTrigger trigger;
  trigger.tag = "bhn100tr_cook_init";
  trigger.template_resref = "bhn100tr_cook_init";
  trigger.position = {0.0, 0.0, 0.0};
  trigger.orientation = {0.0, 0.0, 0.0, 1.0};
  trigger.object_id = 500;
  trigger.active = false;
  trigger.event_script = "gen00tr_talk";
  trigger.trigger_type = 0;
  save.areas.front().triggers = {trigger};
  save.areas.front().trigger_count = 1;
  const auto payload = dao::content::build_save_bytes(save);
  const auto parsed = dao::content::parse_save_bytes(payload);
  CHECK(parsed.areas.size() == 1);
  CHECK(parsed.areas.front().triggers.size() == 1);
  CHECK(parsed.areas.front().triggers.front() == trigger);
  CHECK(parsed.areas.front().trigger_count == 1);
  bool saw_trigger = false;
  for (const auto& line : parsed.canonical_lines()) {
    if (line.rfind("TRIGGER\tbhn100tr_cook_init\tbhn100tr_cook_init\t", 0) == 0) {
      saw_trigger = true;
    }
  }
  CHECK(saw_trigger);
  CHECK(dao::content::patch_save_bytes(payload, parsed) == payload);

  auto active_save = save;
  active_save.areas.front().triggers.front().active = true;
  const auto active_payload = dao::content::build_save_bytes(active_save);
  const auto patched = dao::content::patch_save_bytes(active_payload, save);
  const auto reparsed = dao::content::parse_save_bytes(patched);
  CHECK(reparsed.areas.front().triggers == std::vector<dao::content::SavedTrigger>{trigger});
}

void test_player_stats_and_abilities_patch_update() {
  auto save = manual_save();
  save.player.stats = {{1, 20.0, 0.0, true, 25.0}, {7, 100.0, 0.0, true, 100.0}};
  save.player.spells = {20};
  save.player.talents = {4022};
  save.player.skills = {4001, 4002};
  const auto base = dao::content::build_save_bytes(save);
  CHECK(dao::content::patch_save_bytes(base, save) == base);
  auto changed = save;
  changed.player.stats = {{1, 30.0, 5.0, true, 35.0}, {7, 100.0, 10.0, true, 110.0},
                          {8, 100.0, 0.0, true, 100.0}};
  changed.player.spells = {20, 21};
  changed.player.talents = {4022, 14};
  changed.player.skills = {4001, 4002, 100100};
  const auto patched = dao::content::patch_save_bytes(base, changed);
  const auto parsed = dao::content::parse_save_bytes(patched);
  CHECK(parsed.player.stats == changed.player.stats);
  CHECK(parsed.player.spells == changed.player.spells);
  CHECK(parsed.player.talents == changed.player.talents);
  CHECK(parsed.player.skills == changed.player.skills);
  CHECK(dao::content::patch_save_bytes(patched, parsed) == patched);
}

void test_player_stats_and_abilities_round_trip() {
  auto save = manual_save();
  save.player.stats = {{1, 20.0, 0.0, false, 0.0}, {7, 100.0, 0.0, true, 100.0}};
  save.player.spells = {20};
  save.player.talents = {4022, 14};
  save.player.skills = {4001, 4002, 100100};
  const auto payload = dao::content::build_save_bytes(save);
  const auto parsed = dao::content::parse_save_bytes(payload);
  const std::vector<dao::content::SavedStatProperty> expected_stats{
      {1, 20.0, 0.0, true, 20.0}, {7, 100.0, 0.0, true, 100.0}};
  CHECK(parsed.player.stats == expected_stats);
  CHECK(parsed.player.spells == save.player.spells);
  CHECK(parsed.player.talents == save.player.talents);
  CHECK(parsed.player.skills == save.player.skills);
  bool saw_stat = false;
  bool saw_ability = false;
  for (const auto& line : parsed.canonical_lines()) {
    if (line == "PLAYERSTAT\t1=20.000000/0.000000/20.000000;7=100.000000/0.000000/100.000000") {
      saw_stat = true;
    }
    if (line == "PLAYERABILITY\t20\t4022,14\t4001,4002,100100") {
      saw_ability = true;
    }
  }
  CHECK(saw_stat);
  CHECK(saw_ability);
  CHECK(dao::content::patch_save_bytes(payload, parsed) == payload);
}

}  // namespace

int main() {
  return dao::test::run("savegame", [] {
    test_canonical_lines();
    test_player_morph_blob_round_trip();
    test_player_portrait_round_trip();
    test_from_scratch_journal_related_lists_round_trip();
    test_patch_resizes_journal_and_unread_codex_on_fresh_save();
    test_from_scratch_creature_health_uses_crs1_stats();
    test_journal_entries_round_trip_from_scratch();
    test_plot_words_and_missing_area();
    test_fresh_save_writer_roundtrip_and_cross_language_digest();
    test_party_followers_round_trip_and_patch();
    test_party_approvals_round_trip_and_patch();
    test_group_hostility_round_trip_and_patch();
    test_triggers_round_trip_and_patch();
    test_player_stats_and_abilities_round_trip();
    test_player_stats_and_abilities_patch_update();
  });
}
