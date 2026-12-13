#pragma once

#include <cstdint>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace dao::content {

/// Raised when the definition file cannot be read.
class ScriptLdfError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/// One ``script.ldf`` declaration: ``<type> <name>( <params> ) = <id>;``.
struct ScriptAction {
  std::uint32_t action_id = 0;
  std::string name;
  std::string return_type;
  std::vector<std::string> parameters;

  [[nodiscard]] std::string signature() const;
};

using ActionTable = std::map<std::uint32_t, ScriptAction>;

/// Map action id to its declaration; later declarations win.
[[nodiscard]] ActionTable parse_script_ldf(std::string_view text);

/// Union of several ``script.ldf`` copies: ``primary`` wins on a shared id.
[[nodiscard]] ActionTable merge_definitions(const ActionTable& primary,
                                            const ActionTable& secondary);

/// FNV-1a 64 over the declarations in id order. Byte-identical to the Python
/// oracle's ``ldf_digest``: count, then per action id, name, return type, parameter
/// count and each parameter, each text as length + bytes.
[[nodiscard]] std::uint64_t ldf_digest(const ActionTable& actions);

}  // namespace dao::content
