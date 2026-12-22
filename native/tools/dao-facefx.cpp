// Probe one FaceFX actor blueprint and one animation set and print canonical
// digests plus the evaluated bone poses at selected times.
#include <cstdint>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>

#include "dao/content/resource_manager.hpp"
#include "dao/world/facefx.hpp"

namespace fs = std::filesystem;
using dao::content::ResourceManager;
using namespace dao::world;

namespace {

std::string hex64(std::uint64_t value) {
  std::ostringstream text;
  text << std::hex << std::setw(16) << std::setfill('0') << value;
  return text.str();
}

std::vector<unsigned char> read_named(const ResourceManager& manager,
                                      const std::string& name) {
  const auto resolution = manager.resolve(name);
  if (!resolution.winner) {
    throw std::runtime_error("resource not found: " + name);
  }
  const auto bytes = manager.read_resolution(resolution);
  std::vector<unsigned char> out;
  out.reserve(bytes.size());
  for (const auto byte : bytes) {
    out.push_back(static_cast<unsigned char>(byte));
  }
  return out;
}

std::span<const std::byte> as_bytes(const std::vector<unsigned char>& data) {
  return std::span<const std::byte>(reinterpret_cast<const std::byte*>(data.data()),
                                    data.size());
}

}  // namespace

int main(int argc, char** argv) {
  try {
    fs::path root;
    std::string fxa_name = "humanfemale.fxa";
    std::string fxe_name = "113410_m.fxe";
    std::vector<double> times;
    for (int index = 1; index < argc; ++index) {
      const std::string_view argument = argv[index];
      if (argument == "--fxa" && index + 1 < argc) {
        fxa_name = argv[++index];
      } else if (argument == "--fxe" && index + 1 < argc) {
        fxe_name = argv[++index];
      } else if (argument == "--time" && index + 1 < argc) {
        times.push_back(std::stod(argv[++index]));
      } else if (argument.starts_with('-')) {
        throw std::runtime_error("unknown option: " + std::string(argument));
      } else if (root.empty()) {
        root = argument;
      }
    }
    if (root.empty()) {
      throw std::runtime_error("usage: dao-facefx <root> [--fxa file] [--fxe file] "
                               "[--time T]...");
    }
    if (times.empty()) {
      times.push_back(0.0);
    }
    ResourceManager manager(root);
    const auto fxa_bytes_vec = read_named(manager, fxa_name);
    const auto fxe_bytes_vec = read_named(manager, fxe_name);
    const FxActorBlueprint blueprint = read_fxa(as_bytes(fxa_bytes_vec));
    const FxAnimSet set = read_fxe(as_bytes(fxe_bytes_vec));
    const auto fxa_canonical = canonical_fxa_bytes(blueprint);
    const auto fxe_canonical = canonical_fxe_bytes(set);
    std::cout << "fxa\t" << blueprint.name << "\t" << digest_bytes(fxa_canonical)
              << "\tbones\t" << blueprint.bones.size() << "\tgraph\t" << blueprint.graph.size()
              << '\n';
    std::cout << "fxe\t" << set.name << "\t" << digest_bytes(fxe_canonical)
              << "\tagroup\t" << set.group_name << "\towner\t" << set.owning_actor << '\n';
    for (const auto& anim : set.anims) {
      std::cout << "anim\t" << anim.name << "\tcurves\t" << anim.curves.size()
                << "\tstart\t" << anim.start_time << "\tend\t" << anim.end_time << '\n';
    }
    if (!set.anims.empty()) {
      for (const double time : times) {
        const auto poses = evaluate_bone_poses(blueprint, &set.anims[0], time);
        const auto canonical = canonical_pose_bytes(poses);
        std::cout << "pose\t" << std::setprecision(6) << time << "\t"
                  << digest_bytes(canonical) << '\n';
      }
    }
    return 0;
  } catch (const std::exception& error) {
    std::cerr << "dao-facefx: " << error.what() << '\n';
    return 1;
  }
}
