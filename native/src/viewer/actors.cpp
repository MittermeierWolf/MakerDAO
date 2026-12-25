// actors viewer module implementation.
#include "viewer/actors.hpp"
#include "viewer/common.hpp"

namespace dao::viewer {
    [[nodiscard]] std::optional<dao::world::Animation> load_door_clip(
        const ResourceManager& manager, const std::string& clip_name) {
    if (clip_name.empty()) {
      return std::nullopt;
    }
    const auto resolution = manager.resolve(clip_name);
    if (resolution.missing()) {
      return std::nullopt;
    }
    try {
      return dao::world::parse_ani(manager.read_resolution(resolution), clip_name);
    } catch (const std::exception&) {
      return std::nullopt;
    }
    }

    [[nodiscard]] DoorClipSet load_door_clips(const ResourceManager& manager,
                                              const std::string& anb_name) {
    DoorClipSet clips;
    if (anb_name.empty()) {
      return clips;
    }
    const auto resolution = manager.resolve(anb_name);
    if (resolution.missing()) {
      return clips;
    }
    dao::world::CubTree tree;
    try {
      tree = dao::world::parse_cub(manager.read_resolution(resolution), anb_name);
    } catch (const std::exception&) {
      return clips;
    }
    std::string open_name;
    std::string close_name;
    std::string open_idle_name;
    std::string closed_idle_name;
    for (const auto& node : tree.nodes) {
      if (node.clip.empty()) {
        continue;
      }
      std::string lowered = node.name;
      std::transform(lowered.begin(), lowered.end(), lowered.begin(),
                     [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
      if (lowered == "door_closetoopen") {
        open_name = node.clip;
      } else if (lowered == "door_opentoclose") {
        close_name = node.clip;
      } else if (lowered == "door_open") {
        open_idle_name = node.clip;
      } else if (lowered == "door_close") {
        closed_idle_name = node.clip;
      }
    }
    if (open_name.empty()) {
      for (const auto& node : tree.nodes) {
        if (node.name.find("closetoopen") != std::string::npos) {
          open_name = node.clip;
          break;
        }
      }
    }
    if (close_name.empty()) {
      for (const auto& node : tree.nodes) {
        if (node.name.find("opentoclose") != std::string::npos) {
          close_name = node.clip;
          break;
        }
      }
    }
    clips.open = load_door_clip(manager, open_name);
    clips.close = load_door_clip(manager, close_name);
    clips.open_idle = load_door_clip(manager, open_idle_name);
    clips.closed_idle = load_door_clip(manager, closed_idle_name);
    return clips;
    }

    // FaceFX binding: Object::SetFacialAnimationPlayer traversal over the
    // skeleton tree. Level 0: neck children up to headBase; level 1: headBase
    // up to mouthBase; level 2: mouthBase and everything below.
    void bind_face_rig(ActorBody& body, const dao::world::FxActorBlueprint& blueprint) {
      body.face_blueprint = &blueprint;
      body.face_bindings.clear();
      if (body.skeleton == nullptr || body.skeleton->nodes.empty()) {
        return;
      }
      const auto& nodes = body.skeleton->nodes;
      std::map<std::string, std::string> bone_names;
      for (const auto& entry : blueprint.bones) {
        std::string name = dao::world::FxActorBlueprint::strip_bone_name(entry.bone.name);
        bone_names.emplace(name, name);
      }
      std::vector<std::vector<std::size_t>> children(nodes.size());
      for (std::size_t index = 0; index < nodes.size(); ++index) {
        const auto parent = nodes[index].parent_index;
        if (parent >= 0 && static_cast<std::size_t>(parent) < nodes.size()) {
          children[static_cast<std::size_t>(parent)].push_back(index);
        }
      }
      const auto find_node = [&](const std::string& name) -> std::size_t {
        for (std::size_t index = 0; index < nodes.size(); ++index) {
          if (nodes[index].name == name) return index;
        }
        return nodes.size();
      };
      const std::size_t neck = find_node("Neck");
      if (neck >= nodes.size()) {
        return;
      }
      const auto bind_node = [&](std::size_t index, int level) {
        const auto found = bone_names.find(nodes[index].name);
        if (found != bone_names.end()) {
          body.face_bindings.push_back({index, found->second, level});
        }
      };
      std::size_t head = nodes.size();
      std::size_t mouth = nodes.size();
      {
        std::vector<std::size_t> queue = children[neck];
        std::size_t cursor = 0;
        while (cursor < queue.size()) {
          const std::size_t node = queue[cursor++];
          bind_node(node, 0);
          for (const std::size_t child : children[node]) {
            if (head >= nodes.size() && nodes[child].name == "headBase") {
              head = child;
            } else {
              queue.push_back(child);
            }
          }
        }
      }
      if (head >= nodes.size()) {
        return;
      }
      {
        std::vector<std::size_t> queue{head};
        std::size_t cursor = 0;
        while (cursor < queue.size()) {
          const std::size_t node = queue[cursor++];
          bind_node(node, 1);
          for (const std::size_t child : children[node]) {
            if (mouth >= nodes.size() && nodes[child].name == "mouthBase") {
              mouth = child;
            } else {
              queue.push_back(child);
            }
          }
        }
      }
      if (mouth >= nodes.size()) {
        return;
      }
      {
        std::vector<std::size_t> queue{mouth};
        std::size_t cursor = 0;
        while (cursor < queue.size()) {
          const std::size_t node = queue[cursor++];
          bind_node(node, 2);
          for (const std::size_t child : children[node]) {
            queue.push_back(child);
          }
        }
      }
    }

}  // namespace dao::viewer
