// The game shell: a window, the real menu, and a way into the world.
//
// The menu artwork and its button rows are baked from the shipped movie by
// ``native/tools/bake_menu.py`` — the runtime has no Scaleform interpreter yet, so the
// frame is a texture and the rows come from the movie's own button clips. Everything
// else here is real: the window is SDL, focus moves with the keyboard, and the entries
// that are wired start the existing viewers in this same display.
//
//   dao-game <root> --menu <prefix> [--area <name>] [--shot out.bmp] [--frames N]

#include <SDL2/SDL.h>

#include "dao/input/keyboard.hpp"
#include "dao/runtime/area_view.hpp"
#include "dao/ui/font5x7.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace {

struct Row {
  std::string clip;
  std::string text;
  float x = 0.0F;
  float y = 0.0F;
  float w = 0.0F;
  float h = 0.0F;
};

struct Menu {
  int stage_width = 1024;
  int stage_height = 768;
  std::vector<Row> rows;
  std::vector<std::uint8_t> pixels;  // RGBA8, stage sized
};

// The six origins, in the order the menu offers them, each with the area where its
// story opens. All six areas were opened with dao-area-view before being listed here —
// a picker that launches a missing area would just be a nicer way to fail.
struct Origin {
  const char* name;
  const char* area;
  /// ``player_placeholder_<race>_<gender>`` creature template spawned as the
  /// player's visible walking body in that origin's opening area.
  const char* player;
};

constexpr Origin kOrigins[] = {
    {"Human Noble", "bhn100ar_castle_cousland", "player_placeholder_human_m"},
    {"Dalish Elf", "bed200ar_dalish_camp", "player_placeholder_elf_m"},
    {"City Elf", "den300ar_elven_alienage", "player_placeholder_elf_m"},
    {"Mage", "bhm500ar_tower_harrowing", "player_placeholder_human_m"},
    {"Dwarf Noble", "bdn120ar_royal_palace", "player_placeholder_dwarf_m"},
    {"Dwarf Commoner", "bdc200ar_slums", "player_placeholder_dwarf_m"},
};
constexpr int kOriginCount = static_cast<int>(sizeof(kOrigins) / sizeof(kOrigins[0]));

enum class Screen { Menu, Origins };

// The viewer lives next to this binary. Resolving it from our own path beats trusting
// PATH: `dao-game "$ROOT"` from the repo root found nothing named dao-area-view.
std::filesystem::path sibling_binary(const char* argv0, const char* name) {
  std::error_code error;
  std::filesystem::path self = std::filesystem::read_symlink("/proc/self/exe", error);
  if (error) {
    self = std::filesystem::absolute(argv0, error);
  }
  const std::filesystem::path candidate = self.parent_path() / name;
  if (!error && std::filesystem::exists(candidate, error)) {
    return candidate;
  }
  return name;  // last resort: whatever PATH has
}

bool read_rows(const std::filesystem::path& path, Menu& menu) {
  std::ifstream handle(path);
  if (!handle) {
    std::fprintf(stderr, "dao-game: cannot read %s\n", path.string().c_str());
    return false;
  }
  std::string line;
  while (std::getline(handle, line)) {
    if (line.empty()) {
      continue;
    }
    std::istringstream fields(line);
    std::string kind;
    std::getline(fields, kind, '|');
    if (kind == "stage") {
      std::string width;
      std::string height;
      std::getline(fields, width, '|');
      std::getline(fields, height, '|');
      menu.stage_width = std::stoi(width);
      menu.stage_height = std::stoi(height);
      continue;
    }
    Row row;
    row.clip = kind;
    std::string value;
    std::getline(fields, row.text, '|');
    std::getline(fields, value, '|');
    row.x = std::stof(value);
    std::getline(fields, value, '|');
    row.y = std::stof(value);
    std::getline(fields, value, '|');
    row.w = std::stof(value);
    std::getline(fields, value, '|');
    row.h = std::stof(value);
    menu.rows.push_back(row);
  }
  return !menu.rows.empty();
}

bool read_pixels(const std::filesystem::path& path, Menu& menu) {
  std::ifstream handle(path, std::ios::binary);
  if (!handle) {
    std::fprintf(stderr, "dao-game: cannot read %s\n", path.string().c_str());
    return false;
  }
  std::streamsize expected =
      static_cast<std::streamsize>(menu.stage_width) * menu.stage_height * 4;
  menu.pixels.resize(static_cast<std::size_t>(expected));
  handle.read(reinterpret_cast<char*>(menu.pixels.data()), expected);
  if (handle.gcount() != expected) {
    std::fprintf(stderr, "dao-game: %s is %lld bytes, expected %lld\n",
                 path.string().c_str(), static_cast<long long>(handle.gcount()),
                 static_cast<long long>(expected));
    return false;
  }
  return true;
}

bool write_bmp(const std::uint8_t* rgba, int width, int height, const std::string& path) {
  const int row_bytes = width * 3;
  const int padded = (row_bytes + 3) & ~3;
  const int image_size = padded * height;
  std::ofstream handle(path, std::ios::binary);
  if (!handle) {
    return false;
  }
  std::uint8_t header[54] = {'B', 'M'};
  const std::uint32_t file_size = 54 + static_cast<std::uint32_t>(image_size);
  std::memcpy(header + 2, &file_size, 4);
  const std::uint32_t offset = 54;
  std::memcpy(header + 10, &offset, 4);
  const std::uint32_t dib = 40;
  std::memcpy(header + 14, &dib, 4);
  std::memcpy(header + 18, &width, 4);
  std::memcpy(header + 22, &height, 4);
  const std::uint16_t planes = 1;
  const std::uint16_t bits = 24;
  std::memcpy(header + 26, &planes, 2);
  std::memcpy(header + 28, &bits, 2);
  std::memcpy(header + 34, &image_size, 4);
  handle.write(reinterpret_cast<const char*>(header), 54);
  std::vector<std::uint8_t> line(static_cast<std::size_t>(padded), 0);
  for (int y = height - 1; y >= 0; --y) {
    for (int x = 0; x < width; ++x) {
      const std::size_t source = (static_cast<std::size_t>(y) * width + x) * 4;
      line[x * 3 + 0] = rgba[source + 2];
      line[x * 3 + 1] = rgba[source + 1];
      line[x * 3 + 2] = rgba[source + 0];
    }
    handle.write(reinterpret_cast<const char*>(line.data()), padded);
  }
  return true;
}

void fill_rect(std::vector<std::uint8_t>& canvas, int width, int height, int x, int y, int w,
               int h, const std::uint8_t colour[4]) {
  for (int row = y; row < y + h; ++row) {
    if (row < 0 || row >= height) {
      continue;
    }
    for (int column = x; column < x + w; ++column) {
      if (column < 0 || column >= width) {
        continue;
      }
      const std::size_t index = (static_cast<std::size_t>(row) * width + column) * 4;
      for (int channel = 0; channel < 4; ++channel) {
        canvas[index + channel] = colour[channel];
      }
    }
  }
}

// The focus marks are composited on the CPU rather than with SDL draw calls: the frame
// is already a CPU image, and doing it here means ``--shot`` records exactly what the
// window shows even on the dummy video driver.
void compose(std::vector<std::uint8_t>& canvas, const Menu& menu, std::size_t focus,
             Screen screen, int origin) {
  canvas = menu.pixels;
  const std::uint8_t white[4] = {235, 235, 235, 255};
  const std::uint8_t gold[4] = {214, 190, 120, 255};
  const std::uint8_t dim[4] = {150, 150, 150, 255};
  if (screen == Screen::Origins) {
    // The origin list is drawn with the runtime's own 5x7 font; the frame behind it is
    // the game's title screen, dimmed by the panel.
    const int left = 90;
    int y = 150;
    dao::ui::draw_text_blended(canvas.data(), menu.stage_width, menu.stage_height, left,
                               y, "CHOOSE YOUR ORIGIN", 3, gold);
    y += 60;
    for (int index = 0; index < kOriginCount; ++index) {
      char line[96];
      std::snprintf(line, sizeof(line), "%d  %-16s %s", index + 1, kOrigins[index].name,
                    kOrigins[index].area);
      dao::ui::draw_text_blended(canvas.data(), menu.stage_width, menu.stage_height, left,
                                 y, line, 2, index == origin ? gold : dim);
      y += 34;
    }
    dao::ui::draw_text_blended(canvas.data(), menu.stage_width, menu.stage_height, left,
                               y + 20, "1-6 OR UP-DOWN SELECT   ENTER START   ESC BACK", 1,
                               white);
    return;
  }
  if (focus >= menu.rows.size()) {
    return;
  }
  const Row& row = menu.rows[focus];
  const std::uint8_t bar[4] = {214, 190, 120, 255};
  const std::uint8_t underline[4] = {150, 130, 84, 255};
  fill_rect(canvas, menu.stage_width, menu.stage_height, static_cast<int>(row.x) - 18,
            static_cast<int>(row.y) + 2, 10, static_cast<int>(row.h) - 4, bar);
  fill_rect(canvas, menu.stage_width, menu.stage_height, static_cast<int>(row.x),
            static_cast<int>(row.y + row.h), static_cast<int>(row.w), 1, underline);
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::fprintf(stderr,
                 "usage: dao-game <root> --menu <prefix> [--width W] [--height H] "
                 "[--fullscreen] [--area <name>] [--software] [--shot out.bmp] "
                 "[--frames N]\n");
    return 2;
  }
  const std::filesystem::path root = argv[1];
  std::filesystem::path menu_prefix;
  std::string area = kOrigins[0].area;
  std::string player = kOrigins[0].player;
  bool area_override = false;
  std::string shot;
  std::filesystem::path viewer;
  int frames = 0;
  bool dry_run = false;
  bool activate = false;
  int pick = 0;
  // Window size for the menu and for the area viewer it launches. 1024x768 is the movie's
  // own size, not a sensible window on a modern display.
  int width = 1920;
  int height = 1080;
  bool fullscreen = false;
  // GPU by default: the software path rasterises on the CPU, which is the difference
  // between a quiet machine and a hot one. ``--software`` forces the CPU renderer.
  bool gpu = true;
  for (int index = 2; index < argc; ++index) {
    const std::string_view argument = argv[index];
    if (argument == "--menu" && index + 1 < argc) {
      menu_prefix = argv[++index];
    } else if (argument == "--area" && index + 1 < argc) {
      area = argv[++index];
      area_override = true;
    } else if (argument == "--shot" && index + 1 < argc) {
      shot = argv[++index];
    } else if (argument == "--frames" && index + 1 < argc) {
      frames = std::stoi(argv[++index]);
    } else if (argument == "--gpu") {
      gpu = true;
    } else if (argument == "--software") {
      gpu = false;
    } else if (argument == "--viewer" && index + 1 < argc) {
      viewer = argv[++index];  // explicit path to dao-area-view
    } else if (argument == "--dry-run") {
      dry_run = true;  // print what New Game would launch, do not start it
    } else if (argument == "--activate") {
      activate = true;  // press Enter once, so the menu path can be tested
    } else if (argument == "--pick" && index + 1 < argc) {
      pick = std::stoi(argv[++index]);  // Enter, digit, Enter: exercise the picker
    } else if (argument == "--width" && index + 1 < argc) {
      width = std::stoi(argv[++index]);
    } else if (argument == "--height" && index + 1 < argc) {
      height = std::stoi(argv[++index]);
    } else if (argument == "--fullscreen") {
      fullscreen = true;
    } else {
      std::fprintf(stderr, "dao-game: unknown argument %s\n", argv[index]);
      return 2;
    }
  }
  if (menu_prefix.empty()) {
    std::fprintf(stderr, "dao-game: --menu <prefix> is required\n");
    return 2;
  }
  // An unset shell variable expands to an empty argument, and then the menu loads from its
  // baked frames while the area fails later with "no install root given". Say it here.
  if (root.empty() || !std::filesystem::is_directory(root)) {
    std::fprintf(stderr,
                 "dao-game: no install root given; pass the Dragon Age install directory as "
                 "the first argument (fish: `set ROOT '/path/to/Dragon Age Ultimate "
                 "Edition'`, then `dao-game \"$ROOT\" ...`)\n");
    return 2;
  }
  if (viewer.empty()) {
    viewer = sibling_binary(argv[0], "dao-area-view");
  }
  std::printf("dao-game: viewer %s (in-process)\n", viewer.string().c_str());

  // The viewer takes the root and an area; quoting every part keeps paths with spaces
  // (the install path has two) intact through the shell. The origin's placeholder
  // creature template becomes the player's visible walking body.
  const auto launch_command = [&](const std::string& target, const std::string& player_template) {
    std::vector<std::string> parts = {viewer.string(), root.string(), "--area", target,
                                      "--player", player_template, "--rooms", "--props",
                                      "--interactive", "--width", std::to_string(width),
                                      "--height", std::to_string(height)};
    if (gpu) {
      // Vulkan presents straight to the swapchain and vsync paces the loop; the
      // software path has to be paced by hand (see --fps in dao-area-view).
      parts.push_back("--present");
    }
    std::string line;
    for (const std::string& part : parts) {
      line += '"';
      line += part;
      line += "\" ";
    }
    return line;
  };

  SDL_Window* window = nullptr;
  // Runs the viewer in-process and, when the GPU window cannot be created (driver,
  // compositor, no Vulkan), retries once on the software renderer instead of leaving the
  // player with nothing. ``dry_run`` only prints the equivalent standalone command.
  const auto run_viewer = [&](SDL_Window* target_window, const std::string& target,
                              const std::string& player_template) {
    std::string line = launch_command(target, player_template);
    if (dry_run) {
      std::printf("dao-game: would run %s\n", line.c_str());
      std::fflush(stdout);
      return;
    }
    const auto invoke = [&](bool use_gpu, int& status) {
      std::vector<std::string> arguments;
      arguments.push_back(viewer.string());
      arguments.push_back(root.string());
      arguments.push_back("--area");
      arguments.push_back(target);
      arguments.push_back("--player");
      arguments.push_back(player_template);
      arguments.push_back("--rooms");
      arguments.push_back("--props");
      arguments.push_back("--interactive");
      arguments.push_back("--width");
      arguments.push_back(std::to_string(width));
      arguments.push_back("--height");
      arguments.push_back(std::to_string(height));
      if (use_gpu) {
        // Vulkan presents straight to the swapchain and vsync paces the loop; the
        // software path has to be paced by hand (see --fps in dao-area-view).
        arguments.push_back("--present");
      }
      std::vector<char*> viewer_argv;
      viewer_argv.reserve(arguments.size());
      for (auto& argument : arguments) {
        viewer_argv.push_back(argument.data());
      }
      status = dao::runtime::run_area_view(static_cast<int>(viewer_argv.size()),
                                           viewer_argv.data(), target_window);
    };
    int status = 0;
    invoke(gpu, status);
    // Exit code 2 is the viewer rejecting its arguments (no root, unknown flag); retrying
    // without --present would fail the same way and hide the real reason.
    if (gpu && status != 0 && status != 2) {
      std::printf(
          "dao-game: GPU window failed (status %d); retrying with the software renderer\n",
          status);
      std::fflush(stdout);
      gpu = false;
      invoke(false, status);
    }
  };

  Menu menu;
  if (!read_rows(menu_prefix.string() + ".rows", menu) ||
      !read_pixels(menu_prefix.string() + ".rgba", menu)) {
    std::fprintf(stderr,
                 "dao-game: bake the menu first:\n"
                 "  PYTHONPATH=src .venv/bin/python native/tools/bake_menu.py <root> %s\n",
                 menu_prefix.string().c_str());
    return 1;
  }

  if (SDL_Init(SDL_INIT_VIDEO) != 0) {
    std::fprintf(stderr, "dao-game: SDL_Init: %s\n", SDL_GetError());
    return 1;
  }
  Uint32 window_flags = SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE |
                        (fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
  // The dummy video driver used by the headless menu tests has no Vulkan
  // surface; leave the flag off so SDL does not reject the test window.
  const bool headless_driver = std::strcmp(SDL_GetCurrentVideoDriver(), "dummy") == 0;
  if (gpu && !headless_driver) {
    window_flags |= SDL_WINDOW_VULKAN;
  }
  window = SDL_CreateWindow("Dragon Age: Origins — native runtime", SDL_WINDOWPOS_CENTERED,
                            SDL_WINDOWPOS_CENTERED, width, height, window_flags);
  if (window == nullptr && gpu && !headless_driver) {
    const std::string error = SDL_GetError();
    std::printf("dao-game: Vulkan window failed (%s); using the software renderer\n",
                error.c_str());
    std::fflush(stdout);
    gpu = false;
    window_flags &= ~SDL_WINDOW_VULKAN;
    window = SDL_CreateWindow("Dragon Age: Origins — native runtime", SDL_WINDOWPOS_CENTERED,
                              SDL_WINDOWPOS_CENTERED, width, height, window_flags);
  }
  SDL_Renderer* renderer = window != nullptr ? SDL_CreateRenderer(window, -1, 0) : nullptr;
  if (window == nullptr || renderer == nullptr) {
    std::fprintf(stderr, "dao-game: %s\n", SDL_GetError());
    SDL_Quit();
    return 1;
  }
  // Keep the menu's own coordinate space (the movie's 1024x768) and let SDL scale it to
  // the window: row positions come from the composed matrices and stay valid.
  SDL_RenderSetLogicalSize(renderer, menu.stage_width, menu.stage_height);
  SDL_SetWindowMinimumSize(window, menu.stage_width / 2, menu.stage_height / 2);
  std::printf("dao-game: window %dx%d, menu stage %dx%d\n", width, height, menu.stage_width,
              menu.stage_height);
  // Same as the area viewer: under Wayland the compositor can route character keys to
  // the input method while arrows and modifiers still arrive, which leaves WASD dead.
  // The shell types no text, so text input is switched off and the keys come back.
  if (std::getenv("DAO_TEXT_INPUT") == nullptr) {
    SDL_StopTextInput();
  }

  SDL_Texture* texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ABGR8888,
                                           SDL_TEXTUREACCESS_STATIC, menu.stage_width,
                                           menu.stage_height);
  if (texture == nullptr) {
    std::fprintf(stderr, "dao-game: texture: %s\n", SDL_GetError());
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 1;
  }

  bool running = true;
  std::size_t focus = 0;
  for (std::size_t index = 0; index < menu.rows.size(); ++index) {
    if (menu.rows[index].clip == "NewGameButton") {
      focus = index;  // DAO starts the menu on New Game
      break;
    }
  }
  std::printf("dao-game: menu has %zu rows, focus starts on %s\n", menu.rows.size(),
              menu.rows[focus].text.c_str());
  Screen screen = Screen::Menu;
  int origin = 0;
  std::vector<std::uint8_t> canvas;
  compose(canvas, menu, focus, screen, origin);
  SDL_UpdateTexture(texture, nullptr, canvas.data(), menu.stage_width * 4);
  bool dirty = false;

  std::string status;
  bool launch_requested = false;
  std::string launch_area;
  std::string launch_player;
  int frame_count = 0;
  if (activate) {
    SDL_Event press{};
    press.type = SDL_KEYDOWN;
    press.key.keysym.sym = SDLK_RETURN;
    SDL_PushEvent(&press);
    if (pick > 0) {
      SDL_Event digit{};
      digit.type = SDL_KEYDOWN;
      digit.key.keysym.sym = SDLK_1 + (pick - 1);
      SDL_PushEvent(&digit);
      SDL_PushEvent(&press);
    }
  }
  while (running) {
    SDL_Event event;
    while (SDL_PollEvent(&event) != 0) {
      if (event.type == SDL_QUIT) {
        running = false;
      } else if (event.type == SDL_KEYDOWN) {
        // Wayland can deliver keysym 0 for character keys; see dao/input/keyboard.hpp.
        const SDL_Keycode key = dao::input::effective_key(event.key);
        if (screen == Screen::Origins) {
          if (key >= SDLK_1 && key < SDLK_1 + kOriginCount) {
            origin = static_cast<int>(key - SDLK_1);
            dirty = true;
          } else if (key == SDLK_UP || key == SDLK_w) {
            origin = (origin + kOriginCount - 1) % kOriginCount;
            dirty = true;
          } else if (key == SDLK_DOWN || key == SDLK_s) {
            origin = (origin + 1) % kOriginCount;
            dirty = true;
          } else if (key == SDLK_ESCAPE) {
            screen = Screen::Menu;
            dirty = true;
          } else if (key == SDLK_RETURN || key == SDLK_KP_ENTER || key == SDLK_SPACE) {
            area = kOrigins[origin].area;
            player = kOrigins[origin].player;
            std::printf("dao-game: %s -> area %s\n", kOrigins[origin].name, area.c_str());
            std::fflush(stdout);
            launch_area = area;
            launch_player = player;
            launch_requested = true;
            running = false;
          }
          if (dirty) {
            std::string title = "Dragon Age: Origins — ";
            title += kOrigins[origin].name;
            title += " (";
            title += kOrigins[origin].area;
            title += ") — Enter starts, Esc goes back";
            SDL_SetWindowTitle(window, title.c_str());
            std::printf("dao-game: origin %d of %d: %s (%s)\n", origin + 1, kOriginCount,
                        kOrigins[origin].name, kOrigins[origin].area);
            std::fflush(stdout);
          }
          continue;
        }
        switch (key) {
          case SDLK_ESCAPE:
            running = false;
            break;
          case SDLK_UP:
          case SDLK_w:
            focus = focus == 0 ? menu.rows.size() - 1 : focus - 1;
            dirty = true;
            break;
          case SDLK_DOWN:
          case SDLK_s:
            focus = (focus + 1) % menu.rows.size();
            dirty = true;
            break;
          case SDLK_RETURN:
          case SDLK_KP_ENTER:
          case SDLK_SPACE: {
            const Row& row = menu.rows[focus];
            if (row.clip == "NewGameButton") {
              if (area_override) {
                // An explicit --area skips the picker: the caller already chose.
                std::printf("dao-game: New Game -> area %s\n", area.c_str());
                std::fflush(stdout);
                launch_area = area;
                launch_player = player;
                launch_requested = true;
                running = false;
                break;
              }
              // New Game is the origin choice, not a jump into a fixed area.
              screen = Screen::Origins;
              origin = 0;
              dirty = true;
              std::printf("dao-game: choose an origin (1-%d), Enter starts, Esc goes back\n",
                          kOriginCount);
              std::fflush(stdout);
            } else if (row.clip == "QuitButton") {
              running = false;
            } else if (row.clip == "LoadGameButton") {
              status = "Load Game: no save yet";
              std::printf("dao-game: %s\n", status.c_str());
              std::fflush(stdout);
            } else {
              status = row.text + ": not wired yet";
              std::printf("dao-game: %s\n", status.c_str());
              std::fflush(stdout);
            }
            break;
          }
          default:
            break;
        }
      }
    }
    if (dirty) {
      compose(canvas, menu, focus, screen, origin);
      SDL_UpdateTexture(texture, nullptr, canvas.data(), menu.stage_width * 4);
      std::printf("dao-game: focus -> %s\n", menu.rows[focus].text.c_str());
      std::fflush(stdout);
      dirty = false;
    }

    // The renderer already works in the menu's own coordinate space (logical size above),
    // so a full-rect blit is a full-frame blit. Scaling here as well applied the factor
    // twice: the menu zoomed with the window and the labels fell outside the frame.
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_RenderClear(renderer);
    SDL_Rect destination{0, 0, menu.stage_width, menu.stage_height};
    SDL_RenderCopy(renderer, texture, nullptr, &destination);
    SDL_RenderPresent(renderer);
    ++frame_count;

    if (frames > 0 && frame_count >= frames) {
      running = false;
    }
    SDL_Delay(16);
  }

  if (!shot.empty()) {
    if (write_bmp(canvas.data(), menu.stage_width, menu.stage_height, shot)) {
      std::printf("dao-game: wrote %s (focus on %s)\n", shot.c_str(),
                  menu.rows[focus].text.c_str());
    }
  }

  SDL_DestroyTexture(texture);
  SDL_DestroyRenderer(renderer);
  if (launch_requested) {
    run_viewer(window, launch_area, launch_player);
  }
  SDL_DestroyWindow(window);
  SDL_Quit();
  return 0;
}
