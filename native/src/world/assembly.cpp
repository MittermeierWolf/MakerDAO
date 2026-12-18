#include "dao/world/assembly.hpp"

#include <optional>
#include <utility>

#include "dao/content/container.hpp"
#include "dao/content/resource_manager.hpp"
#include "dao/hash/fnv1a.hpp"

namespace dao::world {

namespace {

using dao::content::ResourceManager;
using dao::content::ResourceManagerOptions;
using dao::content::read_entry_payload;

[[nodiscard]] std::optional<std::vector<std::byte>> load_payload(const ResourceManager& manager,
                                                                 std::string_view name) {
  const auto resolution = manager.resolve(name);
  if (!resolution.winner) {
    return std::nullopt;
  }
  const auto& candidate = *resolution.winner;
  if (candidate.version && *candidate.version == "V2.2") {
    return std::nullopt;
  }
  return read_entry_payload(manager.root() / candidate.container, candidate.name);
}

void digest_plan_bytes(hash::Fnv1a64& digest, const CutScenePlan& plan) {
  const auto put_int = [&digest](int value) { digest.u32(static_cast<std::uint32_t>(value)); };
  digest.str(plan.tag);
  digest.f64(plan.duration);
  digest.str(plan.cub_file);
  digest.str(plan.cub_name);
  put_int(static_cast<int>(plan.nodes.size()));
  for (const auto& node : plan.nodes) {
    digest.str(node.name);
    digest.str(node.clip);
    digest.f64(node.weight);
    for (const int link : node.links) {
      put_int(link);
    }
    if (!node.has_summary) {
      put_int(0);
      put_int(0);
      digest.f64(0.0);
    } else {
      put_int(1);
      digest.f64(node.summary.length);
      put_int(static_cast<int>(node.summary.channels));
    }
  }
  put_int(static_cast<int>(plan.missing.size()));
  for (const auto& clip : plan.missing) {
    digest.str(clip);
  }
  put_int(static_cast<int>(plan.actors.size()));
  for (const auto& actor : plan.actors) {
    digest.str(actor.tag);
    digest.str(actor.template_name);
    put_int(actor.index);
  }
}

}  // namespace

std::uint64_t digest_plan(const CutScenePlan& plan) {
  hash::Fnv1a64 digest;
  digest_plan_bytes(digest, plan);
  return digest.value();
}

std::uint64_t digest_samples(const CutScenePlan& plan, double t) {
  hash::Fnv1a64 digest;
  std::size_t count = 0;
  for (const auto& node : plan.nodes) {
    if (node.has_animation) {
      count += node.animation.channels.size();
    }
  }
  digest.u32(static_cast<std::uint32_t>(count));
  for (std::size_t index = 0; index < plan.nodes.size(); ++index) {
    const auto& node = plan.nodes[index];
    if (!node.has_animation) {
      continue;
    }
    for (const auto& channel : node.animation.channels) {
      const auto value = sample_channel(channel, t);
      digest.u32(static_cast<std::uint32_t>(index));
      digest.str(channel.name);
      digest.str(channel.rotation ? "rotation" : "translation");
      digest.u32(channel.rotation ? 4U : 3U);
      const std::size_t components = channel.rotation ? 4U : 3U;
      for (std::size_t component = 0; component < components; ++component) {
        digest.f64(value[component]);
      }
    }
  }
  return digest.value();
}

CutScenePlan assemble_cutscene(const std::filesystem::path& root, std::string_view cut_name) {
  ResourceManager manager(root, ResourceManagerOptions{});
  const auto cut_payload = load_payload(manager, cut_name);
  if (!cut_payload) {
    throw AssemblyError("cutscene not found: " + std::string(cut_name));
  }
  const auto scene = parse_cut(std::span<const std::byte>(*cut_payload), std::string(cut_name));

  const auto cub_payload = load_payload(manager, scene.cub);
  if (!cub_payload) {
    throw AssemblyError("blend tree not found: " + scene.cub);
  }
  const auto tree = parse_cub(std::span<const std::byte>(*cub_payload), scene.cub);

  CutScenePlan plan;
  plan.tag = scene.end_script;
  plan.duration = scene.duration;
  plan.cub_file = scene.cub;
  plan.cub_name = tree.name;
  plan.actors = scene.actors;

  plan.nodes.reserve(tree.nodes.size());
  for (const auto& node : tree.nodes) {
    AssembledNode assembled;
    assembled.name = node.name;
    assembled.clip = node.clip;
    assembled.weight = node.weight;
    assembled.links = node.links;
    if (!node.clip.empty()) {
      const auto clip_payload = load_payload(manager, node.clip);
      if (!clip_payload) {
        plan.missing.push_back(node.clip);
      } else {
        try {
          assembled.animation = parse_ani(std::span<const std::byte>(*clip_payload), node.clip);
          assembled.has_animation = true;
          assembled.has_summary = true;
          assembled.summary.file = node.clip;
          assembled.summary.length = assembled.animation.length;
          assembled.summary.channels = assembled.animation.channels.size();
          assembled.summary.digest = assembled.animation.digest;
        } catch (const std::exception&) {
          plan.missing.push_back(node.clip);
        }
      }
    }
    plan.nodes.push_back(std::move(assembled));
  }

  plan.digest = digest_plan(plan);
  return plan;
}

}  // namespace dao::world
