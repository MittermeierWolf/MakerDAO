// triggers viewer module implementation.
#include "viewer/triggers.hpp"
#include "viewer/common.hpp"
#include "dao/world/script_runner.hpp"

namespace dao::viewer {
std::string talk_variable(const dao::world::TriggerState& state, const char* name) {
  const auto found = state.variables.find(name);
  if (found == state.variables.end()) {
    return {};
  }
  std::string text = found->second.as_text();
  std::string clean;
  clean.reserve(text.size());
  for (const char character : text) {
    if (character != '\0') {
      clean.push_back(character);
    }
  }
  while (!clean.empty() && (clean.back() == ' ' || clean.back() == '\t' || clean.back() == '\r' ||
                            clean.back() == '\n')) {
    clean.pop_back();
  }
  return clean;
}

int talk_variable_int(const dao::world::TriggerState& state, const char* name, int fallback) {
  const std::string text = talk_variable(state, name);
  if (text.empty()) {
    return fallback;
  }
  try {
    return std::stoi(text);
  } catch (const std::exception&) {
    return fallback;
  }
}

bool talk_variable_none(const std::string& text) {
  return text.empty() || lower_text(text) == "none";
}

TriggerTalkPlan plan_trigger_talk(const dao::content::ResourceManager& manager,
                                  const dao::world::AreaObjects& area,
                                  const dao::world::TriggerVolume& volume,
                                  const std::shared_ptr<dao::content::PlotState>& plots) {
  TriggerTalkPlan plan;
  const auto& object = area.objects[volume.object_index];
  try {
    const auto template_resolution = manager.resolve(volume.template_resref + ".utt");
    if (template_resolution.missing()) {
      return plan;
    }
    const auto state =
        dao::world::build_trigger_state(object, manager.read_resolution(template_resolution));
    if (lower_text(state.event_script) != "gen00tr_talk") {
      return plan;
    }
    plan.talk_script = true;
    const auto flag_check = [&](const char* plot_name, const char* flag_name, bool want_set,
                                std::string& failure) -> bool {
      const std::string plot_guid = talk_variable(state, plot_name);
      const int flag = talk_variable_int(state, flag_name, -1);
      if (talk_variable_none(plot_guid) || flag < 0) {
        return true;
      }
      const bool set = plots != nullptr && plots->get_flag(plot_guid, flag);
      if (set != want_set) {
        failure = std::string(plot_name) + " " + plot_guid + "[" + std::to_string(flag) + "] " +
                  (set ? "active" : "inactive");
        return false;
      }
      return true;
    };
    std::string failure;
    if (!flag_check("TRIG_TALK_ACTIVE_FOR_PLOT", "TRIG_TALK_ACTIVE_FOR_FLAG", true, failure) ||
        !flag_check("TRIG_TALK_INACTIVE_FOR_PLOT", "TRIG_TALK_INACTIVE_FOR_FLAG", false, failure) ||
        !flag_check("TRIG_TALK_INACTIVE_FOR_PLOT2", "TRIG_TALK_INACTIVE_FOR_FLAG2", false,
                    failure)) {
      plan.reason = failure;
      return plan;
    }
    plan.speaker = talk_variable(state, "TRIG_TALK_SPEAKER");
    if (talk_variable_none(plan.speaker)) {
      plan.reason = "no speaker";
      return plan;
    }
    const std::string override_dialog = talk_variable(state, "TRIG_TALK_DIALOG_OVERRIDE");
    if (!talk_variable_none(override_dialog)) {
      plan.conversation_override = override_dialog;
    }
    plan.repeat = talk_variable_int(state, "TRIG_TALK_REPEAT", 1) != 0;
    for (const auto& [plot_name, flag_name] :
         {std::pair{"TRIG_TALK_SET_PLOT", "TRIG_TALK_SET_FLAG"},
          std::pair{"TRIG_TALK_SET_PLOT2", "TRIG_TALK_SET_FLAG2"}}) {
      const std::string plot_guid = talk_variable(state, plot_name);
      const int flag = talk_variable_int(state, flag_name, -1);
      if (!talk_variable_none(plot_guid) && flag >= 0) {
        plan.set_plots.emplace_back(plot_guid, flag);
      }
    }
    plan.active = true;
    return plan;
  } catch (const std::exception& error) {
    plan.talk_script = true;
    plan.reason = error.what();
    return plan;
  }
}

/// The host's reaction to the player entering a trigger volume: join the ARE
/// row to its ``.utt`` template, run its ``EventScript`` with the VM's
/// ``EVENT_TYPE_ENTER`` (8) event and report what the script did. Returns the
/// ``DoAreaTransition`` requests so the interactive host can load the destination.
TriggerFireResult fire_trigger_volume(
    const ResourceManager& manager, const dao::world::AreaObjects& area,
    const dao::world::TriggerVolume& volume, std::string_view area_name,
    const std::string& hero_tag, const std::shared_ptr<dao::content::PlotState>& plots,
    std::map<std::string, dao::content::VariableValue>* module_variables,
    std::vector<dao::content::ObjectState>* script_objects,
    dao::content::GameState* script_state,
    dao::content::ScriptRequestQueue* script_requests) {
  TriggerFireResult fired;
  const auto& object = area.objects[volume.object_index];
  try {
    const auto template_resolution = manager.resolve(volume.template_resref + ".utt");
    if (template_resolution.missing()) {
      std::printf("    template %s.utt missing\n", volume.template_resref.c_str());
      return fired;
    }
    const auto state =
        dao::world::build_trigger_state(object, manager.read_resolution(template_resolution));
    if (state.event_script.empty()) {
      std::printf("    template %s.utt names no EventScript\n", volume.template_resref.c_str());
      return fired;
    }
    dao::content::GameState game_state;
    if (script_state != nullptr) {
      game_state = *script_state;
    }
    game_state.module = std::string(area_name);
    game_state.hero_tag = hero_tag;
    game_state.plots = plots;
    if (module_variables != nullptr) {
      game_state.module_variables = *module_variables;
    }
    std::vector<dao::content::ObjectState> objects;
    if (script_objects != nullptr) {
      dao::world::refresh_area_script_objects(area, *script_objects);
      objects = *script_objects;
    } else {
      objects = dao::world::build_area_script_objects(area);
    }
    const auto run =
        dao::world::run_trigger_event(state, object, manager, game_state, 8, std::move(objects));
    if (module_variables != nullptr) {
      *module_variables = game_state.module_variables;
    }
    if (script_state != nullptr) {
      *script_state = game_state;
    }
    if (script_requests != nullptr) {
      script_requests->append(run.result);
    }
    std::printf(
        "    event trigger_enter script %s instructions %zu halted %s decisions %zu writes %zu "
        "transitions %zu conversations %zu\n",
        state.event_script.c_str(), run.result.instructions, run.result.halted.c_str(),
        run.result.decisions.size(), run.result.writes.size(), run.result.transitions.size(),
        run.result.conversations.size());
    if (!run.error.empty()) {
      std::printf("    error %s\n", run.error.c_str());
    }
    for (const auto& transition : run.result.transitions) {
      std::printf("    transition %s -> %s\n", transition.area.c_str(),
                  transition.waypoint.c_str());
    }
    for (const auto& conversation : run.result.conversations) {
      std::printf("    conversation %s -> %s%s%s\n", conversation.initiator.c_str(),
                  conversation.target.c_str(),
                  conversation.dialog.empty() ? "" : " dialog=", conversation.dialog.c_str());
    }
    fired.transitions = run.result.transitions;
    fired.conversations = run.result.conversations;
    for (const auto& dispatched : run.result.dispatched) {
      if (dispatched.event_type == "command_start_conversation") {
        std::printf("    command_start_conversation target=%s%s%s\n", dispatched.target_tag.c_str(),
                    dispatched.string1.empty() ? "" : " dialog=", dispatched.string1.c_str());
        if (!dispatched.target_tag.empty()) {
          fired.conversations.push_back(
              dao::content::ConversationRequest{"", dispatched.target_tag, dispatched.string1});
        }
      }
    }
    return fired;
  } catch (const std::exception& error) {
    std::printf("    trigger %s failed: %s\n", volume.tag.c_str(), error.what());
    return fired;
  }
}

/// Run a placeable's ``EventScript`` with EVENT_TYPE_USE when the player uses it.
/// Returns that script's ``DoAreaTransition`` requests (empty when it did not ask).
std::vector<dao::content::AreaTransitionRequest> fire_placeable_use(
    const ResourceManager& manager, const dao::world::AreaObjects& area, std::size_t object_index,
    std::string_view area_name, const std::string& hero_tag,
    const std::shared_ptr<dao::content::PlotState>& plots,
    std::map<std::string, dao::content::VariableValue>* module_variables,
    std::vector<dao::content::ConversationRequest>* conversations,
    std::vector<dao::content::ObjectState>* script_objects, dao::content::GameState* script_state) {
  if (object_index >= area.objects.size()) {
    return {};
  }
  const auto& object = area.objects[object_index];
  try {
    if (!object.template_resref.has_value() || object.template_resref->empty()) {
      return {};
    }
    const auto template_resolution = manager.resolve(*object.template_resref + ".utp");
    if (template_resolution.missing()) {
      std::printf("    template %s.utp missing\n", object.template_resref->c_str());
      return {};
    }
    const auto state = dao::world::build_object_script_state(
        object, manager.read_resolution(template_resolution), *object.template_resref + ".utp");
    if (state.event_script.empty()) {
      std::printf("    template %s.utp names no EventScript\n", object.template_resref->c_str());
      return {};
    }
    dao::content::GameState game_state;
    if (script_state != nullptr) {
      game_state = *script_state;
    }
    game_state.module = std::string(area_name);
    game_state.hero_tag = hero_tag;
    game_state.plots = plots;
    if (module_variables != nullptr) {
      game_state.module_variables = *module_variables;
    }
    std::vector<dao::content::ObjectState> objects;
    if (script_objects != nullptr) {
      dao::world::refresh_area_script_objects(area, *script_objects);
      objects = *script_objects;
    } else {
      objects = dao::world::build_area_script_objects(area);
    }
    const auto run = dao::world::run_placeable_use_script(state, object, manager, game_state, 14,
                                                          std::move(objects));
    if (module_variables != nullptr) {
      *module_variables = game_state.module_variables;
    }
    if (script_state != nullptr) {
      *script_state = game_state;
    }
    std::printf(
        "    event placeable_use script %s instructions %zu halted %s decisions %zu writes %zu "
        "transitions %zu\n",
        state.event_script.c_str(), run.result.instructions, run.result.halted.c_str(),
        run.result.decisions.size(), run.result.writes.size(), run.result.transitions.size());
    if (!run.error.empty()) {
      std::printf("    error %s\n", run.error.c_str());
    }
    for (const auto& transition : run.result.transitions) {
      std::printf("    transition %s -> %s\n", transition.area.c_str(),
                  transition.waypoint.c_str());
    }
    auto append_conversation = [conversations](const dao::content::ConversationRequest& request) {
      if (conversations != nullptr) {
        conversations->push_back(request);
      }
    };
    for (const auto& conversation : run.result.conversations) {
      std::printf("    conversation %s -> %s%s%s\n", conversation.initiator.c_str(),
                  conversation.target.c_str(),
                  conversation.dialog.empty() ? "" : " dialog=", conversation.dialog.c_str());
      append_conversation(conversation);
    }
    for (const auto& dispatched : run.result.dispatched) {
      if (dispatched.event_type == "command_start_conversation") {
        std::printf("    command_start_conversation target=%s%s%s\n", dispatched.target_tag.c_str(),
                    dispatched.string1.empty() ? "" : " dialog=", dispatched.string1.c_str());
        if (!dispatched.target_tag.empty()) {
          append_conversation(
              dao::content::ConversationRequest{"", dispatched.target_tag, dispatched.string1});
        }
      }
    }
    return run.result.transitions;
  } catch (const std::exception& error) {
    std::printf("    placeable %s failed: %s\n",
                object.tag.value_or(object.template_resref.value_or("<object>")).c_str(),
                error.what());
    return {};
  }
}

}  // namespace dao::viewer
