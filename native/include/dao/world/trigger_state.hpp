#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>

#include "dao/content/resource_manager.hpp"
#include "dao/content/script_vm.hpp"
#include "dao/world/area_objects.hpp"

namespace dao::world {

/// Raised when a trigger cannot be joined to its template or script.
class TriggerStateError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/// A trigger joined across the three resources that define it: the ARE row (which
/// places it and may override its variables), the ``.utt`` template (which supplies
/// the defaults and names the script), and the compiled script itself.
struct TriggerState {
  std::string tag;
  std::string template_resref;
  std::string event_script;
  std::map<std::string, content::VariableValue> variables;
};

/// Find one placed trigger by tag, or ``nullptr``.
[[nodiscard]] const AreaObject* find_trigger(const AreaObjects& area, std::string_view tag);

/// Join an ARE trigger row with its template payload.
///
/// The template's ``VarTable`` supplies the defaults; the placed object's own
/// ``VarTable`` overrides them, which is how one ``.utt`` serves differently
/// configured triggers.
[[nodiscard]] TriggerState build_trigger_state(const AreaObject& object,
                                               std::span<const std::byte> template_payload);

/// Join any placed object (placeable/trigger) with its template payload; the
/// template name (with extension) tells the reader which GFF3 type to expect.
[[nodiscard]] TriggerState build_object_script_state(const AreaObject& object,
                                                     std::span<const std::byte> template_payload,
                                                     std::string_view template_name);

/// Outcome of running a trigger's event script in the VM.
struct TriggerRunResult {
  content::ExecutionResult result;
  std::string error;                     ///< empty when the script ended normally
  std::optional<std::uint16_t> routine;  ///< unimplemented routine that stopped it
};

/// Execute the trigger's ``EventScript`` in the game's trigger event context
/// (``EVENT_TYPE_ENTER`` = 8 by default). Throws :class:`TriggerStateError` when
/// the trigger names no script or the script resource is missing.
[[nodiscard]] TriggerRunResult run_trigger_event(const TriggerState& state,
                                                 const AreaObject& object,
                                                 const content::ResourceManager& manager,
                                                 content::GameState& game_state,
                                                 std::int32_t event_type = 8);

/// Execute a placeable's ``EventScript`` in the game's USE event context
/// (``EVENT_TYPE_USE`` = 14 by default): the hero is the event creator and the
/// placeable is OBJECT_SELF, with its template/ARE variables in the VM table.
[[nodiscard]] TriggerRunResult run_placeable_use_script(const TriggerState& state,
                                                        const AreaObject& object,
                                                        const content::ResourceManager& manager,
                                                        content::GameState& game_state,
                                                        std::int32_t event_type = 14);

}  // namespace dao::world
