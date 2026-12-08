#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "dao/content/resource_manager.hpp"
#include "dao/gff3/gff3.hpp"
#include "dao/world/appearance.hpp"

namespace dao::world {

class BodyPartsError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/// One variation-table row: how a ``ModelVariation`` is spelled on disk.
struct Variation {
  int variation_id = 0;
  std::string label;
  std::string slot;
  std::string code;
  std::string suffix;

  [[nodiscard]] std::string mesh_base(std::string_view gender) const;
  [[nodiscard]] std::vector<std::string> mesh_names(std::string_view gender) const;
};

/// One resolved body part (equipment piece, head or nude slot).
struct Part {
  std::string item;
  std::string table;
  Variation variation;
  std::vector<std::string> meshes;

  [[nodiscard]] bool resolved() const noexcept { return !meshes.empty(); }
};

using VariationRow = std::map<int, Variation>;

/// Lazy cache over the ``*_variation.gda`` tables.
class VariationTables {
 public:
  explicit VariationTables(const content::ResourceManager& manager);

  [[nodiscard]] const VariationRow& table(std::string_view name);

 private:
  const content::ResourceManager& manager_;
  std::map<std::string, VariationRow> tables_;
};

/// Variation tables to try for an item template tag, best guess first.
[[nodiscard]] std::vector<std::string> table_candidates(std::string_view item_tag);

/// ``HED_DCPa`` -> ``hed``/``dcp``/``a``: the decapitation stump, not a head.
[[nodiscard]] std::optional<Variation> decapitation_head(const Appearance& appearance);

/// ``(base_item, model_variation)`` from an item template.
[[nodiscard]] std::optional<std::pair<int, int>> item_variation(
    const gff3::GFF3File& document);

/// Equipment parts only (no head, no nude slots).
[[nodiscard]] std::vector<Part> assemble_equipment(
    const gff3::GFF3File& document, std::string_view gender,
    const content::ResourceManager& manager, VariationTables& tables);

/// Equipment parts, plus the head and nude parts for uncovered slots.
[[nodiscard]] std::vector<Part> assemble_body(
    const gff3::GFF3File& document, const Appearance& appearance, std::string_view gender,
    const content::ResourceManager& manager, VariationTables& tables);

/// Gender code (``hm``/``hf``) for an appearance struct, defaulting to ``hm``.
[[nodiscard]] std::string_view gender_code(const gff3::Struct3& root);

}  // namespace dao::world
