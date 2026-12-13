#pragma once

#include <cstddef>
#include <map>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>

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

}  // namespace dao::world
