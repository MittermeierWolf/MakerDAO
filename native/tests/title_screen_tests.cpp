#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "dao/ui/title_screen.hpp"
#include "test_support.hpp"

namespace {

void write_bytes(const std::filesystem::path& path, const std::vector<std::uint8_t>& bytes) {
  std::ofstream file(path, std::ios::binary);
  file.write(reinterpret_cast<const char*>(bytes.data()),
             static_cast<std::streamsize>(bytes.size()));
}

struct Pack {
  std::filesystem::path directory;

  Pack() {
    directory = std::filesystem::temp_directory_path() /
                ("dao_title_test_" + std::to_string(std::rand()));
    std::filesystem::create_directories(directory / "curves");
    write_bytes(directory / "black.rgba", {0, 0, 0, 255});
    write_bytes(directory / "cloud2f.rgba", {255, 255, 255, 255});
    write_bytes(directory / "grad_overlayf.rgba", {255, 255, 255, 255});
    write_bytes(directory / "grad_edge.rgba", {0, 0, 0, 0});
    write_bytes(directory / "ui_logo.rgba",
                {255, 255, 255, 255, 255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255,
                 255, 255, 255, 255, 255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255});
    write_bytes(directory / "ui_logo_mask.rgba",
                {255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255,
                 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255});
    std::ofstream meta(directory / "title.meta");
    meta << "tex black 1 1 black.rgba\n"
            "tex cloud2f 1 1 cloud2f.rgba\n"
            "tex grad_overlayf 1 1 grad_overlayf.rgba\n"
            "tex grad_edge 1 1 grad_edge.rgba\n"
            "tex ui_logo 4 2 ui_logo.rgba\n"
            "tex ui_logo_mask 4 2 ui_logo_mask.rgba\n"
            "ui logo ui_logo 400 50 200 100 top-right\n"
            "rowblock 604 334\n"
            "rowo ResumeButton 0 20\n"
            "rowo LoadGameButton 0 88\n"
            "rowo NewGameButton 0 54\n";
    std::ofstream rows(directory / "title.rows");
    rows << "stage|1024|768\n"
            "ResumeButton|Resume|604.0|354.0|386.0|26.0\n"
            "LoadGameButton|Load Game|604.0|422.0|386.0|26.0\n"
            "NewGameButton|New Game|604.0|388.0|386.0|26.0\n";
  }

  ~Pack() {
    std::error_code error;
    std::filesystem::remove_all(directory, error);
  }
};

}  // namespace

int main() {
  return dao::test::run("title_screen", [] {
    Pack pack;
    dao::ui::TitleScreen title;
    CHECK_MSG(title.load(pack.directory), "minimal title pack loads");
    CHECK_MSG(title.rows().size() == 3, "three rows loaded");
    CHECK_MSG(title.rows()[0].clip == "ResumeButton", "rows sorted top to bottom");
    CHECK_MSG(title.row_index("NewGameButton") == 1, "row index by clip");

    title.set_saved_games(false);
    CHECK_MSG(!title.row_visible(0), "Resume hidden without saves");
    CHECK_MSG(!title.row_enabled(2), "Load Game disabled without saves");
    title.set_saved_games(true);
    CHECK_MSG(title.row_visible(0) && title.row_enabled(2), "saves enable Resume/Load");

    title.settle_intro();
    const auto& quads = title.build_frame(0.0, 1920, 1080);
    int multiply_quads = 0;
    const dao::render::Texture* logo = nullptr;
    for (const auto& quad : quads) {
      if (quad.multiply) ++multiply_quads;
      if (quad.texture != nullptr && quad.texture->width == 4 && quad.texture->height == 2) {
        logo = quad.texture;
      }
    }
    CHECK_MSG(multiply_quads >= 3, "cloud2 panels + overlay use Multiply quads");
    CHECK_MSG(logo != nullptr, "logo quad present after settle");
    // Logo_mc ScaleToScreen MaxScale 1.3 anchored right with 3 px margin.
    bool logo_checked = false;
    for (const auto& quad : quads) {
      if (quad.texture == logo) {
        CHECK_NEAR(static_cast<double>(quad.corners[0][0]), 1657.0, 0.2);
        CHECK_NEAR(static_cast<double>(quad.corners[0][1]), 50.0, 0.2);
        CHECK_NEAR(static_cast<double>(quad.corners[1][0] - quad.corners[0][0]), 260.0, 0.2);
        logo_checked = true;
      }
    }
    CHECK_MSG(logo_checked, "logo geometry checked");

    CHECK_MSG(title.row_at(1550.0F, 700.0F, 1920, 1080) == 1, "hit row New Game");
    CHECK_MSG(title.row_at(900.0F, 700.0F, 1920, 1080) == -1, "outside hit region");
    title.set_active_row(1);
    CHECK_MSG(title.active_row() == 1, "active row set");
    title.reset_intro();
  });
}
