// Renders the animated title screen through the CPU compositor for offline
// checks (see native/tools/bake_title.py). The real game presents the same
// TitleScreen quads on Vulkan or the software backend.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include "dao/ui/title_screen.hpp"

namespace {

bool write_bmp(const std::string& path, const std::vector<std::uint8_t>& rgba, int width,
               int height) {
  const int stride = (width * 3 + 3) & ~3;
  const std::uint32_t image_size = static_cast<std::uint32_t>(stride * height);
  const std::uint32_t file_size = 54 + image_size;
  std::vector<std::uint8_t> buffer(54 + image_size);
  std::uint8_t* header = buffer.data();
  header[0] = 'B';
  header[1] = 'M';
  auto put32 = [&](int offset, std::uint32_t value) {
    buffer[offset] = static_cast<std::uint8_t>(value & 0xFF);
    buffer[offset + 1] = static_cast<std::uint8_t>((value >> 8) & 0xFF);
    buffer[offset + 2] = static_cast<std::uint8_t>((value >> 16) & 0xFF);
    buffer[offset + 3] = static_cast<std::uint8_t>((value >> 24) & 0xFF);
  };
  put32(2, file_size);
  put32(10, 54);
  put32(14, 40);
  put32(18, static_cast<std::uint32_t>(width));
  put32(22, static_cast<std::uint32_t>(height));
  buffer[26] = 1;
  buffer[28] = 24;
  put32(34, image_size);
  for (int y = 0; y < height; ++y) {
    std::uint8_t* row = buffer.data() + 54 + static_cast<std::size_t>(height - 1 - y) * stride;
    for (int x = 0; x < width; ++x) {
      const auto source = (static_cast<std::size_t>(y) * width + x) * 4;
      row[x * 3] = rgba[source + 2];
      row[x * 3 + 1] = rgba[source + 1];
      row[x * 3 + 2] = rgba[source];
    }
  }
  FILE* file = std::fopen(path.c_str(), "wb");
  if (file == nullptr) return false;
  std::fwrite(buffer.data(), 1, buffer.size(), file);
  std::fclose(file);
  return true;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) {
    std::fprintf(stderr,
                 "usage: dao-title-shot <title_anim_dir> <out.bmp> [width height] [frames "
                 "dt] [settle] [saves] [hover_row]\n");
    return 2;
  }
  const std::filesystem::path asset_dir = argv[1];
  const std::string output = argv[2];
  int width = argc > 3 ? std::atoi(argv[3]) : 1024;
  int height = argc > 4 ? std::atoi(argv[4]) : 768;
  int frames = argc > 5 ? std::atoi(argv[5]) : 1;
  double dt = argc > 6 ? std::atof(argv[6]) : 0.0;
  const bool settle = argc > 7 ? std::atoi(argv[7]) != 0 : true;
  const bool saves = argc > 8 ? std::atoi(argv[8]) != 0 : true;
  const int hover = argc > 9 ? std::atoi(argv[9]) : -1;
  dao::ui::TitleScreen title;
  if (!title.load(asset_dir)) {
    std::fprintf(stderr, "dao-title-shot: cannot load %s\n", asset_dir.string().c_str());
    return 1;
  }
  title.set_saved_games(saves);
  if (settle) {
    title.settle_intro();
  } else {
    title.reset_intro();
  }
  if (hover >= 0) {
    title.set_active_row(hover);
    for (int index = 0; index < 120; ++index) title.build_frame(1.0 / 60.0, width, height);
  }
  for (int index = 0; index < frames; ++index) title.build_frame(dt, width, height);
  std::vector<std::uint8_t> pixels;
  title.compose_cpu(pixels, width, height);
  if (!write_bmp(output, pixels, width, height)) {
    std::fprintf(stderr, "dao-title-shot: cannot write %s\n", output.c_str());
    return 1;
  }
  std::printf("wrote %s (%dx%d) rows=%zu quads=%zu\n", output.c_str(), width, height,
              title.rows().size(), title.build_frame(0.0, width, height).size());
  return 0;
}
