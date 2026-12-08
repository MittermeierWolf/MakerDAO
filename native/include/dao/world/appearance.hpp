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
