#pragma once
// Shared includes and names for the extracted viewer modules.
#include <array>
#include <cctype>
#include <chrono>
#include <thread>
#include <cmath>
#include <cstdlib>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <span>
#include <iostream>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <map>
#include <set>
#include <vector>

#include "dao/content/container.hpp"
#include "dao/content/resource_manager.hpp"
#include "dao/render/dds.hpp"
#include "dao/world/material.hpp"
#include "dao/gff3/gff3.hpp"
#include "dao/hash/fnv1a.hpp"
#include "dao/input/keyboard.hpp"
#include "dao/ui/font5x7.hpp"
#include "dao/ui/save_menu_layout.hpp"
#include "dao/content/dialog.hpp"
#include "dao/content/dialog_session.hpp"
#include "dao/content/plot_table.hpp"
#include "dao/content/savegame.hpp"
#include "dao/content/talk_table.hpp"
#include "dao/ui/game_menu.hpp"
#include "dao/ui/hud.hpp"
#include "dao/ui/save_menu.hpp"
#include "dao/world/area_templates.hpp"
#include "dao/render/placement.hpp"
#include "dao/render/render.hpp"
#include "dao/world/appearance.hpp"
#include "dao/world/actor_collision.hpp"
#include "dao/world/item_defs.hpp"
#include "dao/world/area_objects.hpp"
#include "dao/world/body_parts.hpp"
#include "dao/gff4/gff4.hpp"
#include "dao/world/animation.hpp"
#include "dao/world/cub.hpp"
#include "dao/world/cutscene.hpp"
#include "dao/world/facefx.hpp"
#include "dao/world/cutscene_playback.hpp"
#include "dao/world/stage.hpp"
#include "dao/world/model.hpp"
#include "dao/world/room_layout.hpp"
#include "dao/world/nav_grid.hpp"
#include "dao/world/nav_path.hpp"
#include "dao/physics/phy_scene.hpp"
#include "dao/physics/opf_scene.hpp"
#include "dao/physics/world.hpp"
#include "dao/physics/world_builder.hpp"
#include "dao/render/vulkan.hpp"
#include "dao/runtime/area_view.hpp"
#include "dao/world/area_collision.hpp"
#include "dao/world/placeable_collision.hpp"
#include "dao/world/skinning.hpp"
#include "dao/world/trigger_state.hpp"
#include "dao/world/trigger_volume.hpp"

#ifdef DAO_HAVE_SDL
#include <SDL.h>
#include <SDL_vulkan.h>
#endif

#include "dao/audio/fsb.hpp"
#include "dao/audio/adpcm.hpp"
#ifdef DAO_HAVE_FFMPEG
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/avutil.h>
#include <libavutil/channel_layout.h>
#include <libavutil/opt.h>
#include <libswscale/swscale.h>
#include <libswresample/swresample.h>
}
#endif

namespace fs = std::filesystem;
using dao::content::ResourceManager;
using dao::render::Mat4;
using dao::world::AppearanceTable;
using dao::world::AreaObject;
using dao::world::Part;
using dao::world::RenderModel;

namespace fs = std::filesystem;
using dao::content::ResourceManager;
using dao::render::Mat4;
using dao::world::AppearanceTable;
using dao::world::AreaObject;
using dao::world::Part;
using dao::world::RenderModel;
using dao::world::VariationTables;
