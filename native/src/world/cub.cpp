#include "dao/world/cub.hpp"

#include <fstream>
#include <iterator>
#include <utility>

#include "dao/gff4/gff4.hpp"
#include "dao/hash/fnv1a.hpp"

namespace dao::world {

namespace {

constexpr std::uint32_t kName = 0xFB6;
constexpr std::uint32_t kNodes = 0xFB5;

constexpr std::uint32_t kNodeName = 0xFB8;
constexpr std::uint32_t kNodeClip = 0xFB9;
constexpr std::uint32_t kNodeWeight = 0xFBA;
constexpr std::uint32_t kNodeLink0 = 0xFBB;

[[nodiscard]] std::string strip_nulls(std::string text) {
  while (!text.empty() && text.back() == '\0') {
    text.pop_back();
  }
  return text;
}

[[nodiscard]] std::string text_of(const gff4::Struct4& structure, std::uint32_t label) {
  const auto* field = structure.get(label);
  if (field == nullptr || field->value.kind != gff4::ValueKind::text) {
    return {};
  }
  return strip_nulls(field->value.text);
}

[[nodiscard]] int int_of(const gff4::Struct4& structure, std::uint32_t label, int fallback) {
  const auto* field = structure.get(label);
  if (field == nullptr || field->value.kind != gff4::ValueKind::integer) {
    return fallback;
  }
  return static_cast<int>(field->value.integer);
}

[[nodiscard]] double double_of(const gff4::Struct4& structure, std::uint32_t label) {
  const auto* field = structure.get(label);
  if (field == nullptr) {
    return 0.0;
  }
  if (field->value.kind == gff4::ValueKind::number) {
    return field->value.number;
  }
  if (field->value.kind == gff4::ValueKind::integer) {
    return static_cast<double>(field->value.integer);
  }
  return 0.0;
}

}  // namespace

std::uint64_t digest_cub(const CubTree& tree) {
  hash::Fnv1a64 digest;
  const auto put_int = [&digest](int value) { digest.u32(static_cast<std::uint32_t>(value)); };
  digest.str(tree.name);
  put_int(static_cast<int>(tree.nodes.size()));
  for (const auto& node : tree.nodes) {
    digest.str(node.name);
    digest.str(node.clip);
    digest.f64(node.weight);
    for (const int link : node.links) {
      put_int(link);
    }
  }
  return digest.value();
}

CubTree parse_cub(std::span<const std::byte> data, std::string source) {
  auto document = gff4::parse_gff4(data, std::move(source));
  if (!document.top_level) {
    throw CubTreeError("missing .cub top-level struct");
  }
  const auto& top = *document.top_level;
  CubTree tree;
  tree.name = text_of(top, kName);
  const auto* nodes = top.get(kNodes);
  if (nodes != nullptr && nodes->value.kind == gff4::ValueKind::list) {
    for (const auto& node_value : nodes->value.list) {
      if (node_value.kind != gff4::ValueKind::struct_value || !node_value.structure) {
        continue;
      }
      const auto& structure = *node_value.structure;
      CubNode node;
      node.name = text_of(structure, kNodeName);
      node.clip = text_of(structure, kNodeClip);
      node.weight = double_of(structure, kNodeWeight);
      node.playback_flags = int_of(structure, kNodeLink0, 0);
      for (int index = 0; index < 4; ++index) {
        node.links[static_cast<std::size_t>(index)] =
            int_of(structure, kNodeLink0 + static_cast<std::uint32_t>(index), -1);
      }
      tree.nodes.push_back(std::move(node));
    }
  }
  tree.digest = digest_cub(tree);
  return tree;
}

CubTree read_cub(const std::filesystem::path& path) {
  std::ifstream stream(path, std::ios::binary);
  if (!stream) {
    throw CubTreeError("cannot open .cub file: " + path.string());
  }
  const std::vector<char> bytes{std::istreambuf_iterator<char>(stream),
                                std::istreambuf_iterator<char>()};
  return parse_cub(std::span<const std::byte>(reinterpret_cast<const std::byte*>(bytes.data()),
                                              bytes.size()),
                   path.string());
}

}  // namespace dao::world
