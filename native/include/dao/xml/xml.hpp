#pragma once

#include <cstddef>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace dao::xml {

/// Raised when a document is not well-formed enough for the game's files.
class XmlError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/// A parsed XML element. The parser keeps only the element tree: attributes,
/// direct text and children. This is enough for NxuStream2 scenes and avoids a
/// third-party XML dependency in the runtime.
struct Node {
  std::string name;
  std::vector<std::pair<std::string, std::string>> attributes;
  std::string text;
  std::vector<Node> children;

  /// First attribute with `name`, or nullptr.
  [[nodiscard]] const std::string* attribute(std::string_view name) const noexcept;

  /// First direct child element with `name`, or nullptr.
  [[nodiscard]] const Node* child(std::string_view name) const noexcept;

  /// Text of the first direct child with `name`. ``nullopt`` when the child is
  /// missing, which mirrors ``ElementTree.findtext``.
  [[nodiscard]] std::optional<std::string_view> child_text(std::string_view name) const noexcept;

  /// First element with `name` in this subtree, in document order.
  [[nodiscard]] const Node* find(std::string_view name) const noexcept;

  /// Append every element with `name` in this subtree, in document order.
  void collect(std::string_view name, std::vector<const Node*>& out) const;
};

/// Parse one XML document. Comments, processing instructions, CDATA and the
/// predefined/numeric entities are supported; namespaces are kept verbatim.
[[nodiscard]] Node parse(std::string_view text);
[[nodiscard]] Node parse(std::span<const std::byte> data);

}  // namespace dao::xml
