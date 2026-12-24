#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace dao::world {

/// One node of a ``.dlg`` conversation graph.
struct DialogLine {
  std::string speaker;
  std::string listener;
  std::int64_t strref = 0;
  std::string text;  // free text; excluded from the canonical digest
  std::vector<int> links;
  std::array<int, 5> flags{};
  bool has_stage = false;
  std::string sound;  // .dlb
  std::string stage;  // .stg
  int actor_count = 0;
  int imap_count = 0;
  std::string cut_kind;    // "" | "embedded" | "resref"
  std::string cut_resref;  // CUTR 12210 when cut_kind == "resref"
  std::string stage_name;  // field 12100: ARE stage tag for the line cut
  bool stage_at_current_location = false;  // field 12104
  std::string condition_plot_guid;  // field 12208 / 12300
  int condition_plot_flag = 0;      // field 12208 / 12301
  bool condition_plot_test = true;  // field 12208 / 12302 (defaults true)
  std::string condition_script;     // field 12208 / 12303
  bool no_vo_in_game = false;       // field 12216
  bool skip = false;                // field 12214
  // Line action slot (12209); Conversation::RunLineAction applies it.
  std::string action_plot_guid;
  int action_plot_flag = -1;
  bool action_plot_test = true;
  std::string action_script;
  int action_script_parameter = 0;
  std::string kind = "NTRY";        // node template label: NTRY or RPLY
};

/// A decoded ``.dlg`` (GFF4 ``DLG``) conversation tree.
struct DialogFile {
  std::string name;
  std::vector<int> roots;
  std::vector<DialogLine> lines;
  // Conversation-end action (12003); Conversation::~Conversation runs it.
  std::string end_plot_guid;
  int end_plot_flag = -1;
  bool end_plot_test = true;
  std::string end_script;
  int end_script_parameter = 0;
  std::uint64_t digest = 0;
};

class DialogError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/// Decode a ``.dlg`` payload (structural graph only).
[[nodiscard]] DialogFile parse_dlg(std::span<const std::byte> data, std::string source = {});

[[nodiscard]] DialogFile read_dlg(const std::filesystem::path& path);

/// The byte-stable text form shared with ``dao_port.dialog.canonical``.
[[nodiscard]] std::string canonical_dialog(const DialogFile& dialog);

/// FNV-1a 64 of the canonical text (UTF-8), matching the Python oracle.
[[nodiscard]] std::uint64_t digest_dialog(const DialogFile& dialog);

}  // namespace dao::world
