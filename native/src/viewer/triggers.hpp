#pragma once
// triggers viewer module.
#include "viewer/support.hpp"
#include "viewer/common.hpp"

namespace dao::viewer {
/// Direct evaluation of the shipped ``gen00tr_talk`` talk-trigger template. The
/// compiled script reads its local variables (TRIG_TALK_*), checks the plot
/// flag pair, and asks EngineServices to talk; the runtime reads the same
/// variables and hands the request to the viewer's conversation host. Non-talk
/// scripts still go through the VM.
struct TriggerTalkPlan {
  bool talk_script = false;
  bool active = false;
  std::string reason;
  std::string speaker;
  std::string conversation_override;
  bool repeat = true;
  std::vector<std::pair<std::string, int>> set_plots;
};

std::string talk_variable(const dao::world::TriggerState& state, const char* name);

int talk_variable_int(const dao::world::TriggerState& state, const char* name, int fallback);

bool talk_variable_none(const std::string& text);

TriggerTalkPlan plan_trigger_talk(const dao::content::ResourceManager& manager,
                                  const dao::world::AreaObjects& area,
                                  const dao::world::TriggerVolume& volume,
                                  const std::shared_ptr<dao::content::PlotState>& plots);

/// Outcome of running a non-talk trigger's EventScript: area transitions the
/// host should apply and conversations the script asked BeginConversation for.
struct TriggerFireResult {
  std::vector<dao::content::AreaTransitionRequest> transitions;
  std::vector<dao::content::ConversationRequest> conversations;
};

/// The host's reaction to the player entering a trigger volume: join the ARE
/// row to its ``.utt`` template, run its ``EventScript`` with the VM's
/// ``EVENT_TYPE_ENTER`` (8) event and report what the script did. Returns the
/// ``DoAreaTransition`` and ``BeginConversation`` requests so the interactive
/// host can apply them.
TriggerFireResult fire_trigger_volume(
    const ResourceManager& manager, const dao::world::AreaObjects& area,
    const dao::world::TriggerVolume& volume, std::string_view area_name,
    const std::string& hero_tag, const std::shared_ptr<dao::content::PlotState>& plots,
    std::map<std::string, dao::content::VariableValue>* module_variables = nullptr,
    std::vector<dao::content::ObjectState>* script_objects = nullptr,
    dao::content::GameState* script_state = nullptr,
    dao::content::ScriptRequestQueue* script_requests = nullptr);

/// Run a placeable's ``EventScript`` with EVENT_TYPE_USE when the player uses it.
/// Returns that script's ``DoAreaTransition`` requests (empty when it did not ask);
/// conversations (BeginConversation / CommandStartConversation) go to ``conversations``.
std::vector<dao::content::AreaTransitionRequest> fire_placeable_use(
    const ResourceManager& manager, const dao::world::AreaObjects& area, std::size_t object_index,
    std::string_view area_name, const std::string& hero_tag,
    const std::shared_ptr<dao::content::PlotState>& plots,
    std::map<std::string, dao::content::VariableValue>* module_variables = nullptr,
    std::vector<dao::content::ConversationRequest>* conversations = nullptr,
    std::vector<dao::content::ObjectState>* script_objects = nullptr,
    dao::content::GameState* script_state = nullptr);

}  // namespace dao::viewer
