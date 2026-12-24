#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace dao::gff4 {
struct Struct4;
}

namespace dao::content {

/// Raised when a conversation payload is not a well-formed ``.dlg``.
class DialogError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/// GFF4 labels of the dialogue payload.
inline constexpr std::uint32_t kDialogRoots = 12000;
inline constexpr std::uint32_t kDialogNodes = 12002;
/// 12100 is the line's own label (``"2p_100"``), not a speaker.
inline constexpr std::uint32_t kDialogLabel = 12100;
inline constexpr std::uint32_t kDialogSpeaker = 12202;
inline constexpr std::uint32_t kDialogListener = 12203;
inline constexpr std::uint32_t kDialogTalk = 12201;
inline constexpr std::uint32_t kDialogLinks = 12400;
inline constexpr std::uint32_t kDialogCut = 12211;
inline constexpr std::uint32_t kDialogCutResref = 12210;
inline constexpr std::uint32_t kDialogStageName = 12100;
inline constexpr std::uint32_t kDialogStageAtCurrentLocation = 12104;
inline constexpr std::uint32_t kDialogCondition = 12208;
inline constexpr std::uint32_t kDialogAction = 12209;
inline constexpr std::uint32_t kDialogEnd = 12003;
inline constexpr std::uint32_t kDialogCondPlotGuid = 12300;
inline constexpr std::uint32_t kDialogCondPlotFlag = 12301;
inline constexpr std::uint32_t kDialogCondPlotTest = 12302;
inline constexpr std::uint32_t kDialogCondScript = 12303;
inline constexpr std::uint32_t kDialogScriptParameter = 12304;
inline constexpr std::uint32_t kDialogNoVOInGame = 12216;
inline constexpr std::uint32_t kDialogSkip = 12214;

/// One node of the conversation graph.
///
/// ``speaker`` holds the node's **role** — ``OWNER`` (the creature that owns the
/// conversation) or ``PLAYER`` — not a tag. ``strref`` indexes the module talk table.
struct DialogLine {
  std::string speaker;
  std::string listener;
  std::uint32_t strref = 0;
  std::string text;
  std::vector<std::uint32_t> links;
  /// The line's attached cut scene: an embedded ``CUT `` struct (fields read
  /// directly by ``parse_cut_structure``) or a ``CUTR`` resref naming <x>.cut.
  std::string cut_kind;
  std::string cut_resref;
  std::shared_ptr<gff4::Struct4> cut_struct;
  std::string stage_name;
  bool stage_at_current_location = false;
  std::string condition_plot_guid;
  int condition_plot_flag = 0;
  bool condition_plot_test = true;
  std::string condition_script;
  bool no_vo_in_game = false;
  bool skip = false;
  std::string action_plot_guid;
  int action_plot_flag = -1;
  bool action_plot_test = true;
  std::string action_script;
  int action_script_parameter = 0;
  std::string kind = "NTRY";
};

struct DialogFile {
  std::string source;
  std::vector<std::uint32_t> roots;
  std::vector<DialogLine> lines;
  std::string end_plot_guid;
  int end_plot_flag = -1;
  bool end_plot_test = true;
  std::string end_script;
  int end_script_parameter = 0;
};

/// Decode one already-inflated ``.dlg`` payload.
[[nodiscard]] DialogFile read_dlg_bytes(std::span<const std::byte> data,
                                        std::string source = {});

/// One line of a conversation as it would be played.
struct DialogStep {
  std::uint32_t index = 0;
  std::size_t depth = 0;
  std::string speaker;
  std::string text;
  std::size_t choices = 0;
};

/// Walk the conversation graph from one node, following its links.
///
/// A node with more than one link is a point where the player picks a reply; nodes
/// are visited once, so a graph with loops terminates. ``texts`` is the merged talk
/// table, and ``owner_tag`` replaces the ``OWNER`` role with the creature's tag.
[[nodiscard]] std::vector<DialogStep> walk_dialog(
    const DialogFile& dialog, const std::map<std::uint32_t, std::string>& texts,
    std::uint32_t start = 0, std::string_view owner_tag = {}, std::size_t max_depth = 6,
    std::size_t max_steps = 60);

}  // namespace dao::content
