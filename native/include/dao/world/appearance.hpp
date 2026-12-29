#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace dao::world {

class AppearanceError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/// One ``apr_base.gda`` row: display name plus the model base (``C_DOGa``).
struct Appearance {
  std::uint32_t type_id = 0;
  std::string name;
  std::string model;
  std::string head;  ///< ``HED_DCPa`` (field ``10050``), empty for non-humanoids
  /// Movement and animation speeds from ``apr_base.gda``. ``game_*`` is the
  /// character's movement speed (m/s); ``anim_*`` is the speed the animation
  /// set was authored for. The playback rate is ``game_speed / anim_speed``.
  double anim_walk_speed = 0.0;
  double anim_run_speed = 0.0;
  double anim_combat_strafe_speed = 0.0;
  double anim_combat_speed = 0.0;
  double game_walk_speed = 0.0;
  double game_run_speed = 0.0;
  double game_combat_strafe_speed = 0.0;
  double game_combat_speed = 0.0;
  /// ``10038`` / ``10039``: male/female model heights read by
  /// ``CAppearance::SizeFromAprBase``.
  double height_male = 0.0;
  double height_female = 0.0;
  /// ``10066``: personal-space radius read by ``CAppearance::SetRadius``.
  double radius = 0.0;
  /// ``10019``: exploration animation tree (``humanoid.anb``,
  /// ``c_RODENTa_exp.anb``). Also carries the default ``die``/``dieloop``
  /// nodes when the combat tree has none.
  std::string anim_set;
  /// ``10020``: combat animation tree (``combat_humanoid.anb``,
  /// ``c_RODENTa_cbt.anb``).
  std::string combat_tree;
  /// ``10021`` / ``10022``: exploration and combat movement trees.
  std::string movement_tree;
  std::string combat_movement_tree;
  /// ``10023``: overlay animation tree (``humanoid_overlay.anb``), carrying
  /// the ``bdmg`` upper-body damage reaction clip.
  std::string overlay_tree;
  std::string overlay_override;

  /// Meshes for this appearance (``<model>_<n>.mmh``); resolved by the caller.
  [[nodiscard]] std::vector<std::string> mesh_names() const;
};

/// Parsed ``apr_base.gda`` (GFF4: ``10003`` rows, ``10005`` id, ``10006`` name,
/// ``10010`` model), indexed by ``Appearance_Type``.
class AppearanceTable {
 public:
  AppearanceTable() = default;
  explicit AppearanceTable(std::vector<Appearance> rows);

  [[nodiscard]] static AppearanceTable parse(std::span<const std::byte> data,
                                            std::string_view source = {});

  [[nodiscard]] const Appearance* lookup(std::uint32_t type_id) const noexcept;
  [[nodiscard]] std::size_t size() const noexcept { return rows_.size(); }
  [[nodiscard]] const std::vector<Appearance>& rows() const noexcept { return rows_; }

 private:
  std::vector<Appearance> rows_;
};

}  // namespace dao::world
