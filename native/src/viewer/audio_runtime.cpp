// Real-time mixer, sound catalog and area soundscape for the viewer.
#include "viewer/audio.hpp"
#include "viewer/common.hpp"

#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <mutex>
#include <random>
#include <unordered_map>
#include <utility>

#include "dao/audio/adpcm.hpp"
#include "dao/audio/fev.hpp"
#include "dao/ui/options_menu.hpp"
#include "viewer/collision.hpp"

namespace dao::viewer {
namespace {

constexpr int kMixRate = 48000;
constexpr std::size_t kMaxVoices = 192;
constexpr std::size_t kMaxLayers = 8;

[[nodiscard]] bool ends_with(const std::string& text, const std::string& suffix) {
  return text.size() >= suffix.size() &&
         text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

[[nodiscard]] bool contains(const std::string& text, const char* needle) {
  return text.find(needle) != std::string::npos;
}

[[nodiscard]] std::string normalize_path(std::string text) {
  for (char& character : text) {
    if (character == '\\') {
      character = '/';
    }
  }
  while (!text.empty() && text.front() == '/') {
    text.erase(text.begin());
  }
  return text;
}

[[nodiscard]] std::string path_leaf(const std::string& path) {
  const auto slash = path.find_last_of('/');
  return slash == std::string::npos ? path : path.substr(slash + 1);
}

[[nodiscard]] std::string path_dir(const std::string& path) {
  const auto slash = path.find_last_of('/');
  return slash == std::string::npos ? std::string() : path.substr(0, slash);
}

[[nodiscard]] std::string family_key(std::string text) {
  text = lower_text(path_leaf(text));
  if (ends_with(text, ".wav")) {
    text.resize(text.size() - 4);
  }
  std::string out;
  out.reserve(text.size());
  for (std::size_t index = 0; index < text.size();) {
    const unsigned char character = static_cast<unsigned char>(text[index]);
    if (std::isalpha(character) != 0 && index + 1 < text.size() &&
        std::isdigit(static_cast<unsigned char>(text[index + 1])) != 0) {
      std::size_t cursor = index + 1;
      while (cursor < text.size() &&
             std::isdigit(static_cast<unsigned char>(text[cursor])) != 0) {
        ++cursor;
      }
      if (cursor == text.size() || text[cursor] == '_') {
        out.push_back(static_cast<char>(character));
        index = cursor;
        continue;
      }
    }
    out.push_back(static_cast<char>(character));
    ++index;
  }
  return out;
}

[[nodiscard]] bool looks_like_one_shot(const std::string& leaf) {
  const std::string lowered = lower_text(leaf);
  return contains(lowered, "_sgl") || contains(lowered, "_urg") ||
         contains(lowered, "_one") || contains(lowered, "one_shot") ||
         contains(lowered, "_sting") || contains(lowered, "_hit");
}

[[nodiscard]] bool looks_like_loop(const std::string& leaf) {
  return contains(lower_text(leaf), "_lp");
}

[[nodiscard]] std::string family_base_key(const std::string& text) {
  std::string key = family_key(text);
  static const std::array<std::string_view, 8> kModes{
      "_lp", "_sgl", "_urg", "_em", "_scr", "_lan", "_n", "_d"};
  bool stripped = true;
  while (stripped) {
    stripped = false;
    for (const auto mode : kModes) {
      if (ends_with(key, std::string(mode)) && key.size() > mode.size()) {
        key.resize(key.size() - mode.size());
        stripped = true;
      }
    }
  }
  return key;
}

[[nodiscard]] std::set<std::string> leaf_tokens(const std::string& text) {
  std::string lowered = lower_text(path_leaf(text));
  if (ends_with(lowered, ".wav")) {
    lowered.resize(lowered.size() - 4);
  }
  std::set<std::string> tokens;
  std::string token;
  for (char character : lowered) {
    if (std::isalnum(static_cast<unsigned char>(character)) == 0) {
      if (!token.empty()) {
        tokens.insert(token);
        token.clear();
      }
    } else {
      token.push_back(character);
    }
  }
  if (!token.empty()) {
    tokens.insert(token);
  }
  for (const auto& token_name : {std::string("sgl"), std::string("lp"), std::string("urg"),
                                 std::string("em"), std::string("scr"), std::string("lan")}) {
    tokens.erase(token_name);
  }
  return tokens;
}

[[nodiscard]] float db_to_gain(double db) {
  return static_cast<float>(std::pow(10.0, db / 20.0));
}

[[nodiscard]] std::vector<std::string> music_tokens(const std::string& text) {
  static const std::set<std::string> kStop{
      "da", "m", "music", "ingame", "a", "b", "c", "d", "e", "f",
      "new", "the", "of", "lp", "strm", "conv", "in", "out", "1", "2",
      "3", "4", "5", "6", "7", "8", "9", "10", "11", "12"};
  std::string lowered = lower_text(text);
  for (char& character : lowered) {
    if (std::isalnum(static_cast<unsigned char>(character)) == 0) {
      character = '_';
    }
  }
  std::vector<std::string> tokens;
  std::string token;
  for (char character : lowered) {
    if (character == '_') {
      if (!token.empty() && kStop.count(token) == 0) {
        tokens.push_back(token);
      }
      token.clear();
    } else {
      token.push_back(character);
    }
  }
  if (!token.empty() && kStop.count(token) == 0) {
    tokens.push_back(token);
  }
  return tokens;
}

[[nodiscard]] bool is_combat_music_leaf(const std::string& leaf) {
  const std::string lowered = lower_text(leaf);
  if (contains(lowered, "death") || contains(lowered, "blank") ||
      contains(lowered, "slides") || contains(lowered, "sting") ||
      contains(lowered, "tran") || contains(lowered, "_hit")) {
    return false;
  }
  if (contains(lowered, "combat") || contains(lowered, "battle") ||
      contains(lowered, "boss") || contains(lowered, "miniboss") ||
      contains(lowered, "fight")) {
    return true;
  }
  std::string token;
  for (std::size_t index = 0; index <= lowered.size(); ++index) {
    const char character = index < lowered.size() ? lowered[index] : '_';
    if (std::isalnum(static_cast<unsigned char>(character)) != 0) {
      token.push_back(character);
      continue;
    }
    if (token == "c") {
      return true;
    }
    if (token.size() >= 2 && token.front() == 'c' &&
        std::all_of(token.begin() + 1, token.end(), [](char value) {
          return std::isdigit(static_cast<unsigned char>(value)) != 0;
        })) {
      return true;
    }
    token.clear();
  }
  return false;
}

[[nodiscard]] bool music_token_matches(const std::string& wanted,
                                       const std::string& candidate) {
  if (wanted == candidate) {
    return true;
  }
  const std::size_t shorter = std::min(wanted.size(), candidate.size());
  return shorter >= 3 && (wanted.compare(0, shorter, candidate, 0, shorter) == 0);
}

[[nodiscard]] std::string strip_sample_extension(const std::string& name) {
  const std::string lowered = lower_text(path_leaf(name));
  if (ends_with(lowered, ".wav")) {
    return lowered.substr(0, lowered.size() - 4);
  }
  if (ends_with(lowered, ".wa")) {
    return lowered.substr(0, lowered.size() - 3);
  }
  return lowered;
}

struct PcmClip {
  std::vector<std::int16_t> data;
  int channels = 2;
  [[nodiscard]] std::size_t frames() const {
    return channels > 0 ? data.size() / static_cast<std::size_t>(channels) : 0;
  }
};
using ClipPtr = std::shared_ptr<const PcmClip>;

[[nodiscard]] ClipPtr make_clip(std::vector<std::int16_t> samples, int channels) {
  auto clip = std::make_shared<PcmClip>();
  clip->data = std::move(samples);
  clip->channels = channels;
  return clip;
}

[[nodiscard]] std::vector<std::byte> read_file_range(const std::filesystem::path& path,
                                                     std::uint64_t offset, std::uint64_t size) {
  std::vector<std::byte> bytes;
  std::ifstream stream(path, std::ios::binary);
  if (!stream) {
    return bytes;
  }
  stream.seekg(0, std::ios::end);
  const auto end = stream.tellg();
  if (end <= 0 || static_cast<std::uint64_t>(end) <= offset) {
    return bytes;
  }
  const std::uint64_t available = static_cast<std::uint64_t>(end) - offset;
  const std::uint64_t wanted = std::min(size, available);
  if (wanted == 0) {
    return bytes;
  }
  bytes.resize(static_cast<std::size_t>(wanted));
  stream.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
  stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(wanted));
  bytes.resize(static_cast<std::size_t>(std::max<std::streamsize>(0, stream.gcount())));
  return bytes;
}

[[nodiscard]] std::uint32_t read_u32_le(std::span<const std::byte> data, std::size_t offset) {
  if (offset + 4 > data.size()) {
    return 0;
  }
  return static_cast<std::uint32_t>(
      std::to_integer<unsigned char>(data[offset]) |
      (std::to_integer<unsigned char>(data[offset + 1]) << 8) |
      (std::to_integer<unsigned char>(data[offset + 2]) << 16) |
      (static_cast<std::uint32_t>(std::to_integer<unsigned char>(data[offset + 3])) << 24));
}

[[nodiscard]] ClipPtr resample_adpcm(const std::vector<std::int16_t>& decoded, int channels,
                                     int in_rate) {
  const int source_channels = channels >= 2 ? 2 : 1;
  const std::size_t source_frames =
      decoded.size() / static_cast<std::size_t>(std::max(1, channels));
  if (source_frames == 0) {
    return nullptr;
  }
  const double ratio = in_rate > 0 ? static_cast<double>(in_rate) / kMixRate : 1.0;
  const std::size_t out_frames = std::max<std::size_t>(
      1, static_cast<std::size_t>(static_cast<double>(source_frames) / ratio));
  std::vector<std::int16_t> pcm(out_frames * static_cast<std::size_t>(source_channels));
  for (std::size_t frame = 0; frame < out_frames; ++frame) {
    const double source = static_cast<double>(frame) * ratio;
    const std::size_t index = std::min(source_frames - 1,
                                       static_cast<std::size_t>(source));
    const std::size_t next = std::min(source_frames - 1, index + 1);
    const double fraction = source - static_cast<double>(index);
    for (int channel = 0; channel < source_channels; ++channel) {
      const int source_channel = std::min(channel, std::max(0, channels - 1));
      const double a = decoded[index * static_cast<std::size_t>(channels) + source_channel];
      const double b = decoded[next * static_cast<std::size_t>(channels) + source_channel];
      pcm[frame * static_cast<std::size_t>(source_channels) +
          static_cast<std::size_t>(channel)] =
          static_cast<std::int16_t>(a + (b - a) * fraction);
    }
  }
  return make_clip(std::move(pcm), source_channels);
}

struct SoundSampleRef {
  std::string bank;
  std::uint32_t sample_index = 0;
  std::string wave;
  std::uint32_t duration_ms = 0;
};

struct ResolvedEvent {
  std::vector<SoundSampleRef> refs;
  bool loop = false;
  bool layered = false;
  std::string matched_event;

  [[nodiscard]] bool ok() const { return !refs.empty(); }
};

struct LoadedFev {
  std::vector<dao::audio::FevEventRecord> events;
};

struct FsbTable {
  std::string relative_path;
  dao::audio::FsbBank bank;
  bool ok = false;
};

struct AmbientEmitterState {
  std::string tag;
  std::string path;
  std::array<double, 3> position{0.0, 0.0, 0.0};
  double gain_db = 0.0;
  double max_distance_mult = 1.0;
  double fade_in_seconds = 0.1;
  int room_id = -1;
  ResolvedEvent resolved;
  std::vector<std::uint64_t> loop_voices;
  double timer = 0.0;
  double interval = 6.0;
  bool linked_to_rats = false;
  bool linked_to_dogs = false;
  bool suppressed = false;
};

struct CreatureVocalState {
  std::string tag;
  std::string soundset;
  std::array<double, 3> position{0.0, 0.0, 0.0};
  int room_id = -1;
  std::vector<SoundSampleRef> refs;
  double timer = 5.0;
  double interval_min = 5.0;
  double interval_max = 12.0;
  double max_distance_mult = 1.0;
  const dao::world::AreaObject* object = nullptr;
  bool explicit_pending = false;
  bool was_alive = true;
};

struct MixVoice {
  ClipPtr clip;
  std::size_t cursor = 0;
  bool loop = false;
  double gain = 1.0;
  double target_gain = 1.0;
  double fade_step = 1.0;
  double base_gain = 1.0;
  double spatial_left = 1.0;
  double spatial_right = 1.0;
  bool positional = false;
  std::array<double, 3> position{0.0, 0.0, 0.0};
  double max_distance_mult = 1.0;
  int room_id = -1;
  int category = 0;
  bool cut_sound = false;
  bool cut_bed = false;
  std::string source_tag;
  bool finished = false;
  std::uint64_t id = 0;
};

[[nodiscard]] bool area_object_alive(const dao::world::AreaObject& object) {
  if (!object.active.value_or(true)) {
    return false;
  }
  if (object.max_health.has_value() && *object.max_health > 0 &&
      object.health.has_value() && *object.health <= 0) {
    return false;
  }
  return true;
}

}  // namespace

struct VoiceAudioOutput::Impl {
  mutable std::mutex mutex;
  SDL_AudioDeviceID device = 0;
  int rate = kMixRate;
  std::vector<MixVoice> voices;
  std::array<std::atomic<float>, 6> category_gain;
  std::atomic<float> master_gain{1.0F};
  std::atomic<float> scene_gain{1.0F};
  double scene_gain_value = 1.0;
  std::vector<std::int32_t> mix_buffer;
  std::uint64_t next_id = 1;
  std::mt19937 rng{0x51A7U};
  FILE* dump_file = nullptr;
  std::filesystem::path root;
  ResourceManager* manager = nullptr;
  std::map<std::string, std::string> fsb_files;
  std::map<std::string, std::string> fev_files;
  bool files_indexed = false;
  std::map<std::string, std::shared_ptr<LoadedFev>> fev_cache;
  std::map<std::string, std::shared_ptr<FsbTable>> fsb_cache;
  std::unordered_map<std::string, ClipPtr> clip_cache;
  std::set<std::string> decode_failures;
  std::vector<AmbientEmitterState> ambient;
  std::vector<CreatureVocalState> creatures;
  std::vector<const dao::world::AreaObject*> rat_objects;
  std::vector<const dao::world::AreaObject*> dog_objects;
  std::uint64_t music_voice = 0;
  std::string music_theme_event;
  ResolvedEvent music_main_event;
  ResolvedEvent music_combat_event;
  bool music_combat_active = false;
  double music_combat_hold = 0.0;
  double listener_x = 0.0;
  double listener_y = 0.0;
  double listener_z = 0.0;
  double listener_right_x = 1.0;
  double listener_right_y = 0.0;
  double listener_right_z = 0.0;
  int listener_room = -1;
  double room_check_x = 1e9;
  double room_check_y = 1e9;
  double room_check_z = 1e9;

  Impl() {
    category_gain[0].store(1.0F);
    category_gain[1].store(0.65F);
    category_gain[2].store(0.90F);
    category_gain[3].store(1.0F);
    category_gain[4].store(0.90F);
    category_gain[5].store(1.0F);
  }

  ~Impl() {
    if (device != 0) {
      SDL_PauseAudioDevice(device, 1);
      SDL_CloseAudioDevice(device);
      device = 0;
    }
    if (dump_file != nullptr) {
      std::fclose(dump_file);
      dump_file = nullptr;
    }
  }

  [[nodiscard]] bool debug_enabled() const {
    return std::getenv("DAO_AUDIO_DEBUG") != nullptr;
  }

  static void sdl_callback(void* userdata, Uint8* stream, int len) {
    auto* self = static_cast<Impl*>(userdata);
    self->mix(reinterpret_cast<std::int16_t*>(stream),
              static_cast<int>(len / static_cast<int>(sizeof(std::int16_t) * 2)));
  }

  void mix(std::int16_t* out, int frames) {
    std::lock_guard<std::mutex> lock(mutex);
    if (frames <= 0) {
      return;
    }
    const std::size_t capacity = static_cast<std::size_t>(frames) * 2;
    if (mix_buffer.size() < capacity) {
      mix_buffer.resize(capacity);
    }
    std::fill(mix_buffer.begin(), mix_buffer.begin() + static_cast<std::ptrdiff_t>(capacity), 0);
    const float master = master_gain.load();
    const float scene_gain_now = scene_gain.load();
    const std::array<float, 6> gains = {
        category_gain[0].load(), category_gain[1].load(), category_gain[2].load(),
        category_gain[3].load(), category_gain[4].load(), category_gain[5].load()};
    for (auto& voice : voices) {
      if (voice.finished || !voice.clip) {
        continue;
      }
      const PcmClip& clip = *voice.clip;
      const std::size_t clip_frames = clip.frames();
      if (clip_frames == 0) {
        voice.finished = true;
        continue;
      }
      // Area sound bed (ambient/music/creature vocals) fades out while a
      // cutscene is running; cut sounds keep their own Sfx slot.
      const bool area_voice = voice.category == 1 || voice.category == 2 ||
                              (voice.category == 0 && !voice.cut_sound);
      const float scene = area_voice ? scene_gain_now : 1.0F;
      const float category = gains[static_cast<std::size_t>(
          std::clamp(voice.category, 0, 5))] *
                             master * scene;
      const double left = voice.base_gain * voice.spatial_left * category;
      const double right = voice.base_gain * voice.spatial_right * category;
      for (int frame = 0; frame < frames; ++frame) {
        if (voice.cursor >= clip_frames) {
          if (voice.loop) {
            voice.cursor = 0;
          } else {
            if (voice.cut_sound && debug_enabled()) {
              std::printf("audio: cut sound voice finished after %zu frames\n",
                          clip_frames);
              std::fflush(stdout);
            }
            voice.finished = true;
            break;
          }
        }
        if (voice.gain < voice.target_gain) {
          voice.gain = std::min(voice.target_gain, voice.gain + voice.fade_step);
        } else if (voice.gain > voice.target_gain) {
          voice.gain = std::max(voice.target_gain, voice.gain - voice.fade_step);
        }
        if (voice.target_gain <= 0.0 && voice.gain <= 0.0) {
          voice.finished = true;
          break;
        }
        const double fade = voice.gain;
        if (clip.channels == 1) {
          const double sample = clip.data[voice.cursor];
          mix_buffer[static_cast<std::size_t>(frame) * 2] +=
              static_cast<std::int32_t>(sample * left * fade);
          mix_buffer[static_cast<std::size_t>(frame) * 2 + 1] +=
              static_cast<std::int32_t>(sample * right * fade);
        } else {
          const double sample_left = clip.data[voice.cursor * 2];
          const double sample_right = clip.data[voice.cursor * 2 + 1];
          mix_buffer[static_cast<std::size_t>(frame) * 2] +=
              static_cast<std::int32_t>(sample_left * left * fade);
          mix_buffer[static_cast<std::size_t>(frame) * 2 + 1] +=
              static_cast<std::int32_t>(sample_right * right * fade);
        }
        ++voice.cursor;
      }
    }
    voices.erase(std::remove_if(voices.begin(), voices.end(),
                                [](const MixVoice& voice) { return voice.finished; }),
                 voices.end());
    for (int frame = 0; frame < frames; ++frame) {
      const std::int32_t left_value = std::clamp<std::int32_t>(
          mix_buffer[static_cast<std::size_t>(frame) * 2], -32768, 32767);
      const std::int32_t right_value = std::clamp<std::int32_t>(
          mix_buffer[static_cast<std::size_t>(frame) * 2 + 1], -32768, 32767);
      out[static_cast<std::size_t>(frame) * 2] = static_cast<std::int16_t>(left_value);
      out[static_cast<std::size_t>(frame) * 2 + 1] = static_cast<std::int16_t>(right_value);
    }
    if (dump_file != nullptr) {
      std::fwrite(out, sizeof(std::int16_t), static_cast<std::size_t>(frames) * 2, dump_file);
    }
  }

  void index_files_locked() {
    if (files_indexed) {
      return;
    }
    files_indexed = true;
    std::error_code error;
    std::filesystem::recursive_directory_iterator iterator(
        root, std::filesystem::directory_options::skip_permission_denied, error);
    const std::filesystem::recursive_directory_iterator end;
    const auto rank_of = [](const std::string& relative) {
      const std::string lowered = lower_text(relative);
      if (lowered.rfind("packages/core/audio/sound/", 0) == 0) {
        return 0;
      }
      if (lowered.rfind("modules/single player/audio/sound/", 0) == 0) {
        return 1;
      }
      if (lowered.find("/audio/vo/en-us/") != std::string::npos ||
          lowered.rfind("modules/single player/audio/vo/", 0) == 0) {
        return 2;
      }
      if (lowered.rfind("packages/core/audio/", 0) == 0) {
        return 4;
      }
      if (lowered.find("addins/") != std::string::npos) {
        return 6;
      }
      return 5;
    };
    const auto better = [&rank_of](const std::string& candidate, const std::string& existing) {
      const int candidate_rank = rank_of(candidate);
      const int existing_rank = rank_of(existing);
      if (candidate_rank != existing_rank) {
        return candidate_rank < existing_rank;
      }
      if (candidate.size() != existing.size()) {
        return candidate.size() < existing.size();
      }
      return candidate < existing;
    };
    while (iterator != end) {
      if (error) {
        error.clear();
      }
      const std::filesystem::directory_entry& entry = *iterator;
      if (entry.is_regular_file(error)) {
        const std::string filename = lower_text(entry.path().filename().string());
        const bool is_fsb = ends_with(filename, ".fsb");
        const bool is_fev = ends_with(filename, ".fev");
        if (is_fsb || is_fev) {
          const std::filesystem::path relative_path =
              std::filesystem::relative(entry.path(), root, error);
          if (!error) {
            const std::string relative = relative_path.generic_string();
            auto& target = is_fsb ? fsb_files : fev_files;
            const auto found = target.find(filename);
            if (found == target.end() || better(relative, found->second)) {
              target[filename] = relative;
            }
          }
        }
      }
      iterator.increment(error);
    }
  }

  [[nodiscard]] std::string find_audio_file(const std::string& bank_or_project,
                                            bool fev) const {
    const std::string key = lower_text(bank_or_project) + (fev ? ".fev" : ".fsb");
    const auto& files = fev ? fev_files : fsb_files;
    const auto found = files.find(key);
    return found == files.end() ? std::string() : found->second;
  }

  std::shared_ptr<FsbTable> load_fsb_table_locked(const std::string& bank) {
    const std::string key = lower_text(bank);
    const auto cached = fsb_cache.find(key);
    if (cached != fsb_cache.end()) {
      return cached->second;
    }
    auto table = std::make_shared<FsbTable>();
    const std::string relative = find_audio_file(key, false);
    if (relative.empty()) {
      fsb_cache[key] = table;
      return table;
    }
    table->relative_path = relative;
    const auto header = read_file_range(root / relative, 0, 48);
    if (header.size() >= 48) {
      const std::uint32_t info_size = read_u32_le(header, 8);
      if (info_size < (1U << 24)) {
        const auto bytes = read_file_range(root / relative, 0, 48ULL + info_size);
        try {
          table->bank = dao::audio::read_fsb(bytes);
          table->ok = true;
        } catch (const std::exception&) {
          table->ok = false;
        }
      }
    }
    fsb_cache[key] = table;
    return table;
  }

  ClipPtr decode_clip_locked(const std::string& bank, std::uint32_t sample_index) {
    const std::string key = lower_text(bank) + "#" + std::to_string(sample_index);
    const auto cached = clip_cache.find(key);
    if (cached != clip_cache.end()) {
      return cached->second;
    }
    const auto table = load_fsb_table_locked(bank);
    if (!table->ok || sample_index >= table->bank.samples.size()) {
      clip_cache[key] = nullptr;
      return nullptr;
    }
    const dao::audio::FsbSample& sample = table->bank.samples[sample_index];
    if (sample.size == 0) {
      clip_cache[key] = nullptr;
      return nullptr;
    }
    const auto payload =
        read_file_range(root / table->relative_path, sample.offset, sample.size);
    if (payload.empty()) {
      clip_cache[key] = nullptr;
      return nullptr;
    }
    ClipPtr result;
    const std::string codec = dao::audio::sample_codec(sample);
    if (codec == "mp3") {
      auto pcm = decode_mp3_payload(payload, kMixRate);
      if (!pcm.empty()) {
        result = make_clip(std::move(pcm), 2);
      }
    } else if (codec == "ima_adpcm") {
      try {
        const auto decoded = dao::audio::decode_ima_adpcm(payload, sample.channels);
        if (!decoded.empty()) {
          result = resample_adpcm(decoded, std::max<int>(1, sample.channels), sample.frequency);
        }
      } catch (const std::exception&) {
        result = nullptr;
      }
    }
    if ((result == nullptr || result->frames() == 0) && decode_failures.insert(key).second &&
        debug_enabled()) {
      std::printf("audio: decode failed %s #%u codec=%s\n", bank.c_str(), sample_index,
                  codec.c_str());
    }
    clip_cache[key] = result;
    return result;
  }

  std::shared_ptr<LoadedFev> load_project_events_locked(const std::string& project) {
    const std::string key = lower_text(project);
    const auto cached = fev_cache.find(key);
    if (cached != fev_cache.end()) {
      return cached->second;
    }
    auto loaded = std::make_shared<LoadedFev>();
    const std::string relative = find_audio_file(key, true);
    if (!relative.empty()) {
      const auto bytes = read_file_bytes(root / relative);
      if (bytes.has_value() && !bytes->empty()) {
        try {
          const std::span<const std::byte> span(*bytes);
          const auto file = dao::audio::read_fev(span);
          std::vector<std::pair<std::string, std::vector<std::string>>> banks;
          for (const auto& wave_bank : file.wave_banks) {
            const auto table = load_fsb_table_locked(wave_bank.name);
            if (table->ok && !table->bank.samples.empty()) {
              std::vector<std::string> samples;
              samples.reserve(table->bank.samples.size());
              for (const auto& sample : table->bank.samples) {
                samples.push_back(sample.name);
              }
              banks.emplace_back(wave_bank.name, std::move(samples));
            }
          }
          loaded->events = dao::audio::extract_event_table(span, banks);
        } catch (const std::exception&) {
          loaded->events.clear();
        }
      }
    }
    fev_cache[key] = loaded;
    return loaded;
  }

  [[nodiscard]] ResolvedEvent resolve_event_locked(const std::string& raw_path) {
    ResolvedEvent result;
    const std::string path = normalize_path(raw_path);
    const auto slash = path.find('/');
    if (slash == std::string::npos || slash == 0 || slash + 1 >= path.size()) {
      return result;
    }
    const std::string project = lower_text(path.substr(0, slash));
    const std::string rest = path.substr(slash + 1);
    const std::string rest_lower = lower_text(rest);
    const std::string leaf = path_leaf(rest_lower);

    const auto project_events = load_project_events_locked(project);
    const auto make_refs = [](const dao::audio::FevEventRecord& record) {
      std::vector<SoundSampleRef> refs;
      refs.reserve(record.waves.size());
      for (const auto& wave : record.waves) {
        refs.push_back(SoundSampleRef{wave.bank, wave.sample_index, wave.wave,
                                      wave.duration_ms});
      }
      return refs;
    };
    const auto waves_loop_hint = [&](const dao::audio::FevEventRecord& record) {
      if (looks_like_loop(leaf)) {
        return true;
      }
      if (looks_like_one_shot(leaf)) {
        return false;
      }
      const std::string event_leaf = lower_text(path_leaf(record.path));
      if (looks_like_one_shot(event_leaf)) {
        return false;
      }
      if (looks_like_loop(event_leaf)) {
        return true;
      }
      bool any_loop = false;
      for (const auto& wave : record.waves) {
        const std::string wave_leaf = lower_text(path_leaf(wave.wave));
        if (looks_like_one_shot(wave_leaf)) {
          return false;
        }
        if (looks_like_loop(wave_leaf)) {
          any_loop = true;
        }
      }
      return any_loop;
    };

    const dao::audio::FevEventRecord* exact = nullptr;
    for (const auto& record : project_events->events) {
      if (record.waves.empty()) {
        continue;
      }
      std::string event_path = lower_text(record.path);
      while (!event_path.empty() && event_path.front() == '/') {
        event_path.erase(event_path.begin());
      }
      if (event_path == rest_lower || ends_with(event_path, "/" + rest_lower)) {
        if (exact == nullptr || record.path.size() < exact->path.size()) {
          exact = &record;
        }
      }
    }
    const dao::audio::FevEventRecord* leaf_match = nullptr;
    if (exact == nullptr) {
      const std::string wanted_base = family_base_key(leaf);
      for (const auto& record : project_events->events) {
        if (record.waves.empty()) {
          continue;
        }
        if (family_base_key(record.path) == wanted_base) {
          if (leaf_match == nullptr || record.path.size() < leaf_match->path.size()) {
            leaf_match = &record;
          }
        }
      }
    }
    if (exact == nullptr && leaf_match == nullptr) {
      // Requested names sometimes add a qualifier the event omits (e.g.
      // amb_nan_dog_sgl -> amb_dog_sgl). Pick the event whose leaf tokens are a
      // subset of the requested tokens, preferring the largest overlap.
      const auto wanted_tokens = leaf_tokens(leaf);
      int best_overlap = 0;
      for (const auto& record : project_events->events) {
        if (record.waves.empty()) {
          continue;
        }
        const auto event_tokens = leaf_tokens(record.path);
        const auto compatible = [&wanted_tokens](const std::string& token) {
          if (wanted_tokens.count(token) != 0) {
            return true;
          }
          if (token.size() < 4) {
            return false;
          }
          for (const auto& wanted : wanted_tokens) {
            if (wanted.size() >= 4 &&
                (wanted.find(token) != std::string::npos ||
                 token.find(wanted) != std::string::npos)) {
              return true;
            }
          }
          return false;
        };
        if (event_tokens.empty() ||
            std::any_of(event_tokens.begin(), event_tokens.end(),
                        [&compatible](const std::string& token) {
                          return !compatible(token);
                        })) {
          continue;
        }
        const int overlap = static_cast<int>(event_tokens.size());
        if (overlap > best_overlap ||
            (overlap == best_overlap && leaf_match != nullptr &&
             record.path.size() < leaf_match->path.size())) {
          best_overlap = overlap;
          leaf_match = &record;
        }
      }
    }
    if (exact == nullptr && leaf_match == nullptr) {
      // Compact leaf match (e.g. music/Prelude_kingscamp/kill_dog -> killdog).
      const auto compact = [](const std::string& text) {
        std::string out;
        for (const char character : lower_text(text)) {
          if (std::isalnum(static_cast<unsigned char>(character)) != 0) {
            out.push_back(character);
          }
        }
        return out;
      };
      const std::string wanted_compact = compact(path_leaf(rest_lower));
      if (wanted_compact.size() >= 5) {
        for (const auto& record : project_events->events) {
          if (record.waves.empty()) {
            continue;
          }
          if (compact(path_leaf(record.path)) == wanted_compact &&
              (leaf_match == nullptr || record.path.size() < leaf_match->path.size())) {
            leaf_match = &record;
          }
        }
      }
    }
    if (exact == nullptr && leaf_match == nullptr && project == "glo_dog") {
      // The dog cut-scene VO bank names some sound definitions differently
      // from the event table (vo_dog_whine_sad uses the sad whimper waves).
      std::string alias_leaf;
      if (leaf.find("whine_sad") != std::string::npos) {
        alias_leaf = "dog_whimper";
      } else if (leaf.find("agree") != std::string::npos) {
        alias_leaf = "dog_yelp";
      } else if (leaf.find("bark_excited") != std::string::npos ||
                 leaf.find("bark_happy_loud") != std::string::npos) {
        alias_leaf = "new_dog_bark";
      } else if (leaf.find("growl_bare_tooth_med") != std::string::npos) {
        alias_leaf = "dog_growl_bare_tooth_short";
      }
      if (!alias_leaf.empty()) {
        for (const auto& record : project_events->events) {
          if (!record.waves.empty() &&
              lower_text(path_leaf(record.path)) == alias_leaf) {
            leaf_match = &record;
            break;
          }
        }
      }
    }
    if (exact != nullptr) {
      result.refs = make_refs(*exact);
      result.matched_event = exact->path;
      result.loop = waves_loop_hint(*exact);
      return result;
    }
    if (leaf_match != nullptr) {
      result.refs = make_refs(*leaf_match);
      result.matched_event = leaf_match->path;
      result.loop = waves_loop_hint(*leaf_match);
      return result;
    }

    // Directory fallback: events sharing the requested emitter directory are
    // the layers of the same FMOD group (e.g. waterwheel_emitter). Play one
    // random variant of every distinct layer event.
    const std::string rest_dir = path_dir(rest_lower);
    if (!rest_dir.empty()) {
      std::vector<const dao::audio::FevEventRecord*> directory_events;
      bool any_loop = false;
      bool any_shot = false;
      for (const auto& record : project_events->events) {
        if (record.waves.empty()) {
          continue;
        }
        std::string event_path = lower_text(record.path);
        while (!event_path.empty() && event_path.front() == '/') {
          event_path.erase(event_path.begin());
        }
        const std::string event_dir = path_dir(event_path);
        if (event_dir == rest_dir || ends_with(event_dir, "/" + rest_dir) ||
            ends_with(rest_dir, "/" + event_dir)) {
          directory_events.push_back(&record);
          for (const auto& wave : record.waves) {
            const std::string wave_leaf = lower_text(path_leaf(wave.wave));
            any_loop = any_loop || looks_like_loop(wave_leaf);
            any_shot = any_shot || looks_like_one_shot(wave_leaf);
          }
        }
      }
      if (!directory_events.empty()) {
        // Interior/exterior variants of the same area effect (amb_int_dog_sgl
        // vs amb_ext_dog_sgl) live in one emitter directory with many
        // unrelated events. Prefer the directory event that shares a
        // distinctive leaf token instead of layering every sibling event
        // (which turned amb_int_dog_sgl/amb_int_wardog_sgl into a random dog +
        // ratsqueak + bell mix).
        const auto distinctive = [](const std::set<std::string>& tokens_in) {
          std::set<std::string> tokens = tokens_in;
          for (const auto& generic : {std::string("amb"), std::string("ext"),
                                      std::string("int"), std::string("sgl"),
                                      std::string("lp"), std::string("urg"),
                                      std::string("em"), std::string("scr"),
                                      std::string("lan"), std::string("nan"),
                                      std::string("med"), std::string("lg"),
                                      std::string("sm"), std::string("d"),
                                      std::string("n")}) {
            tokens.erase(generic);
          }
          return tokens;
        };
        const auto wanted_tokens = distinctive(leaf_tokens(leaf));
        if (!wanted_tokens.empty()) {
          const dao::audio::FevEventRecord* best = nullptr;
          int best_overlap = 0;
          for (const auto* record : directory_events) {
            const auto tokens = distinctive(leaf_tokens(record->path));
            int overlap = 0;
            for (const auto& token : wanted_tokens) {
              if (tokens.count(token) != 0) {
                ++overlap;
              }
            }
            if (overlap > best_overlap ||
                (overlap == best_overlap && overlap > 0 && best != nullptr &&
                 record->path.size() < best->path.size())) {
              best_overlap = overlap;
              best = record;
            }
          }
          if (best != nullptr && best_overlap > 0) {
            result.refs = make_refs(*best);
            result.matched_event = best->path;
            result.loop = waves_loop_hint(*best);
            return result;
          }
        }
        const bool want_loop = looks_like_loop(leaf) ||
                               (!looks_like_one_shot(leaf) && any_loop && !any_shot);
        if (want_loop) {
          std::sort(directory_events.begin(), directory_events.end(),
                    [](const auto* left, const auto* right) {
                      return left->path.size() < right->path.size() ||
                             (left->path.size() == right->path.size() &&
                              left->path < right->path);
                    });
          std::size_t layers = 0;
          for (const auto* record : directory_events) {
            if (layers >= kMaxLayers) {
              break;
            }
            std::vector<SoundSampleRef> candidates;
            for (const auto& wave : record->waves) {
              if (looks_like_loop(path_leaf(wave.wave)) ||
                  looks_like_loop(record->path)) {
                candidates.push_back(SoundSampleRef{wave.bank, wave.sample_index, wave.wave,
                                                    wave.duration_ms});
              }
            }
            if (candidates.empty()) {
              candidates = make_refs(*record);
            }
            if (candidates.empty()) {
              continue;
            }
            const auto index = std::uniform_int_distribution<std::size_t>(
                0, candidates.size() - 1)(rng);
            result.refs.push_back(std::move(candidates[index]));
            if (result.matched_event.empty()) {
              result.matched_event = record->path;
            }
            ++layers;
          }
          result.loop = true;
          result.layered = result.refs.size() > 1;
          if (!result.refs.empty()) {
            return result;
          }
        } else {
          const auto* record = directory_events.front();
          result.refs = make_refs(*record);
          result.matched_event = record->path;
          result.loop = false;
          return result;
        }
      }
    }

    // Last resort: a sound bank carries samples named after the event family
    // (the oracle's name-family match), including the sibling global ambience
    // banks when the requested project splits one logical bank family.
    const auto match_bank = [&](const std::string& bank_name) {
      const auto bank_table = load_fsb_table_locked(bank_name);
      if (!bank_table->ok) {
        return;
      }
      const std::string wanted_base = family_base_key(leaf);
      for (std::size_t index = 0; index < bank_table->bank.samples.size(); ++index) {
        const auto& sample = bank_table->bank.samples[index];
        if (family_base_key(sample.name) == wanted_base) {
          result.refs.push_back(SoundSampleRef{bank_name, static_cast<std::uint32_t>(index),
                                               sample.name, 0});
        }
      }
    };
    match_bank(project);
    if (result.refs.empty() && project.rfind("global_amb", 0) == 0) {
      for (const char* sibling : {"global_amb_glo", "global_amb_orz", "global_amb_wal",
                                  "global_amb_fade"}) {
        if (lower_text(sibling) == project) {
          continue;
        }
        match_bank(sibling);
        if (!result.refs.empty()) {
          result.matched_event = std::string(sibling) + "/" + rest + " (bank family)";
          break;
        }
      }
    }
    if (!result.refs.empty()) {
      if (result.matched_event.empty()) {
        result.matched_event = project + "/" + rest + " (bank family)";
      }
      result.loop = looks_like_loop(leaf) ||
                    (!looks_like_one_shot(leaf) &&
                     looks_like_loop(path_leaf(result.refs.front().wave)));
      return result;
    }
    return result;
  }

  ResolvedEvent resolve_cut_sound_locked(const std::string& raw_path) {
    ResolvedEvent result = resolve_event_locked(raw_path);
    if (result.ok()) {
      return result;
    }
    const std::string path = normalize_path(raw_path);
    const auto slash = path.find('/');
    if (slash == std::string::npos || slash == 0) {
      return result;
    }
    const std::string project = lower_text(path.substr(0, slash));
    const auto project_events = load_project_events_locked(project);
    if (project_events->events.size() == 1 && !project_events->events.front().waves.empty()) {
      const auto& record = project_events->events.front();
      for (const auto& wave : record.waves) {
        result.refs.push_back(SoundSampleRef{wave.bank, wave.sample_index, wave.wave,
                                             wave.duration_ms});
      }
      result.matched_event = record.path;
      result.loop = looks_like_loop(path_leaf(record.path));
      return result;
    }
    const auto table = load_fsb_table_locked(project);
    if (table->ok && table->bank.samples.size() == 1) {
      const auto& sample = table->bank.samples.front();
      result.refs.push_back(SoundSampleRef{project, 0, sample.name, 0});
      result.matched_event = project + "/" + path_leaf(path) + " (single bank sample)";
      result.loop = false;
    }
    return result;
  }

  void recompute_spatial_locked() {
    for (auto& voice : voices) {
      if (!voice.positional) {
        voice.spatial_left = 1.0;
        voice.spatial_right = 1.0;
        continue;
      }
      const double dx = voice.position[0] - listener_x;
      const double dy = voice.position[1] - listener_y;
      const double dz = voice.position[2] - listener_z;
      const double distance = std::sqrt(dx * dx + dy * dy + dz * dz);
      const double min_distance = 2.5;
      const double max_distance = std::max(6.0, 25.0 * voice.max_distance_mult);
      double attenuation = 1.0;
      if (distance >= max_distance) {
        attenuation = 0.0;
      } else if (distance > min_distance) {
        const double falloff = (max_distance - distance) / (max_distance - min_distance);
        attenuation = falloff * falloff;
      }
      // The shipped castle places sewer/water emitters inside walls and under
      // floors; the original occludes emitters in other rooms. Without this a
      // 0 dB loop leaks through every wall at half volume.
      if (listener_room >= 0 && voice.room_id >= 0 && listener_room != voice.room_id) {
        attenuation *= 0.06;
      }
      double pan = 0.0;
      if (distance > 1e-4) {
        const double right_dot = (dx * listener_right_x + dy * listener_right_y +
                                  dz * listener_right_z) /
                                 distance;
        pan = std::clamp(right_dot, -1.0, 1.0);
      }
      const double left_angle = std::sqrt(0.5 * (1.0 - pan));
      const double right_angle = std::sqrt(0.5 * (1.0 + pan));
      voice.spatial_left = attenuation * left_angle;
      voice.spatial_right = attenuation * right_angle;
    }
  }

  std::uint64_t add_voice_locked(ClipPtr clip, int category, double gain_db, bool loop,
                                 bool positional, std::array<double, 3> position,
                                 double fade_seconds, double max_distance_mult,
                                 std::size_t start_frame, bool cut_sound, int room_id = -1,
                                 bool cut_bed = false, std::string source_tag = {}) {
    if (!clip || clip->frames() == 0) {
      return 0;
    }
    std::size_t active = 0;
    for (const auto& voice : voices) {
      if (!voice.finished) {
        ++active;
      }
    }
    if (active >= kMaxVoices) {
      if (!loop) {
        return 0;
      }
      // Drop the first finished voice slot or skip the quietest loop.
      voices.erase(std::remove_if(voices.begin(), voices.end(),
                                  [](const MixVoice& voice) { return voice.finished; }),
                   voices.end());
      if (voices.size() >= kMaxVoices * 2) {
        return 0;
      }
    }
    MixVoice voice;
    voice.id = next_id++;
    voice.clip = std::move(clip);
    voice.loop = loop;
    voice.cursor = start_frame % voice.clip->frames();
    voice.base_gain = db_to_gain(gain_db);
    voice.category = category;
    voice.positional = positional;
    voice.position = position;
    voice.max_distance_mult = max_distance_mult;
    voice.cut_sound = cut_sound;
    voice.cut_bed = cut_bed;
    voice.source_tag = std::move(source_tag);
    voice.room_id = room_id;
    if (fade_seconds > 0.0) {
      voice.gain = 0.0;
      voice.target_gain = 1.0;
      voice.fade_step = 1.0 / (fade_seconds * static_cast<double>(rate));
    } else {
      voice.gain = 1.0;
      voice.target_gain = 1.0;
      voice.fade_step = 1.0;
    }
    const std::uint64_t id = voice.id;
    voices.push_back(std::move(voice));
    recompute_spatial_locked();
    return id;
  }

  void stop_category_locked(int category, bool only_cut = false) {
    for (auto& voice : voices) {
      if (voice.category == category && (!only_cut || voice.cut_sound)) {
        voice.finished = true;
      }
    }
    voices.erase(std::remove_if(voices.begin(), voices.end(),
                                [](const MixVoice& voice) { return voice.finished; }),
                 voices.end());
  }

  void stop_cut_voices_locked() {
    std::size_t stopped = 0;
    for (auto& voice : voices) {
      if (voice.cut_sound || voice.category == 3 || voice.category == 4) {
        voice.finished = true;
        ++stopped;
      }
    }
    voices.erase(std::remove_if(voices.begin(), voices.end(),
                                [](const MixVoice& voice) { return voice.finished; }),
                 voices.end());
    if (stopped > 0 && debug_enabled()) {
      std::printf("audio: stop cut/movie/voice slots stopped=%zu\n", stopped);
      std::fflush(stdout);
    }
  }

  void stop_voices_with_source_locked(const std::string& source_tag) {
    if (source_tag.empty()) {
      return;
    }
    for (auto& voice : voices) {
      if (!voice.finished && lower_text(voice.source_tag) == lower_text(source_tag)) {
        voice.finished = true;
      }
    }
  }

  [[nodiscard]] ClipPtr clip_from_vector(const std::vector<std::int16_t>& pcm) const {
    if (pcm.empty()) {
      return nullptr;
    }
    return make_clip(pcm, 2);
  }

  ResolvedEvent resolve_music_theme_locked(const std::string& theme) {
    ResolvedEvent result;
    const auto events = load_project_events_locked("music");
    if (events->events.empty()) {
      return result;
    }
    const auto theme_tokens = music_tokens(strip_sample_extension(theme));
    const std::string theme_lower = lower_text(theme);
    std::string theme_compact;
    for (char character : theme_lower) {
      if (std::isalnum(static_cast<unsigned char>(character)) != 0) {
        theme_compact.push_back(character);
      }
    }
    double best_score = -1e9;
    const dao::audio::FevEventRecord* best = nullptr;
    for (const auto& record : events->events) {
      if (record.waves.empty()) {
        continue;
      }
      const std::string leaf = lower_text(path_leaf(record.path));
      if (contains(leaf, "blank") || contains(leaf, "_hit") || contains(leaf, "sting") ||
          contains(leaf, "death") || contains(leaf, "slides")) {
        continue;
      }
      if (is_combat_music_leaf(leaf)) {
        continue;
      }
      const std::vector<std::string> event_tokens =
          music_tokens(strip_sample_extension(leaf));
      const std::set<std::string> unique_event(event_tokens.begin(), event_tokens.end());
      const std::set<std::string> unique_theme(theme_tokens.begin(), theme_tokens.end());
      const int overlap = static_cast<int>(std::count_if(
          unique_theme.begin(), unique_theme.end(),
          [&unique_event](const std::string& token) { return unique_event.count(token) != 0; }));
      if (overlap == 0) {
        continue;
      }
      double score = static_cast<double>(overlap) * 4.0;
      score -= 0.05 * static_cast<double>(leaf.size());
      if (leaf == theme_lower) {
        score += 100.0;
      }
      if (contains(leaf, "da_music_") || contains(leaf, "da_m_")) {
        score += 2.0;
      }
      std::string leaf_compact;
      for (char character : leaf) {
        if (std::isalnum(static_cast<unsigned char>(character)) != 0) {
          leaf_compact.push_back(character);
        }
      }
      if (!theme_compact.empty() &&
          (leaf_compact.find(theme_compact) != std::string::npos ||
           theme_compact.find(leaf_compact) != std::string::npos)) {
        score += 8.0;
      }
      if (ends_with(record.path, "/music_ingame/" + path_leaf(record.path)) ||
          record.path.find("/music_ingame/") != std::string::npos) {
        score += 1.0;
      }
      if (score > best_score) {
        best_score = score;
        best = &record;
      }
    }
    if (best == nullptr) {
      return result;
    }
    for (const auto& wave : best->waves) {
      result.refs.push_back(SoundSampleRef{wave.bank, wave.sample_index, wave.wave,
                                          wave.duration_ms});
    }
    result.matched_event = best->path;
    result.loop = true;
    return result;
  }

  ResolvedEvent resolve_combat_music_locked(const std::string& theme,
                                            const ResolvedEvent& main) {
    ResolvedEvent result;
    const auto events = load_project_events_locked("music");
    if (events->events.empty()) {
      return result;
    }
    const auto theme_tokens = music_tokens(strip_sample_extension(theme));
    const std::string theme_lower = lower_text(theme);
    std::set<std::string> wanted_theme(theme_tokens.begin(), theme_tokens.end());
    auto add_token = [&wanted_theme](const std::string& token) {
      if (!token.empty()) {
        wanted_theme.insert(token);
      }
    };
    // Theme-group aliases that the FMOD project uses for combat playlists.
    if (contains(theme_lower, "human") || contains(theme_lower, "city_elf") ||
        contains(theme_lower, "landsmeet")) {
      add_token("denerim");
    }
    if (contains(theme_lower, "dwarf_noble")) {
      add_token("pro");
    }
    if (contains(theme_lower, "dwarf_commoner")) {
      add_token("gang");
    }
    if (contains(theme_lower, "mage") || contains(theme_lower, "circle") ||
        contains(theme_lower, "broken")) {
      add_token("tower");
    }
    if (contains(theme_lower, "dalish") || contains(theme_lower, "nature")) {
      add_token("forest");
    }
    if (contains(theme_lower, "lothering")) {
      add_token("lot");
      add_token("village");
    }
    if (contains(theme_lower, "redcliffe")) {
      add_token("arl");
    }
    if (contains(theme_lower, "paragon") || contains(theme_lower, "orzammar")) {
      add_token("par");
    }
    if (contains(theme_lower, "haven")) {
      add_token("haven");
    }
    if (contains(theme_lower, "fade")) {
      add_token("fade");
    }
    if (contains(theme_lower, "tavern")) {
      add_token("tavern");
    }
    const auto main_tokens =
        main.ok() ? music_tokens(strip_sample_extension(path_leaf(main.matched_event)))
                  : std::vector<std::string>{};
    auto score_record = [&](const dao::audio::FevEventRecord& record) {
      const std::string leaf = lower_text(path_leaf(record.path));
      const auto event_tokens = music_tokens(strip_sample_extension(leaf));
      std::set<std::string> unique_event(event_tokens.begin(), event_tokens.end());
      int theme_overlap = 0;
      for (const auto& wanted : wanted_theme) {
        if (std::any_of(unique_event.begin(), unique_event.end(),
                        [&wanted](const std::string& token) {
                          return music_token_matches(wanted, token);
                        })) {
          ++theme_overlap;
        }
      }
      int main_overlap = 0;
      for (const auto& wanted : main_tokens) {
        if (std::any_of(unique_event.begin(), unique_event.end(),
                        [&wanted](const std::string& token) {
                          return music_token_matches(wanted, token);
                        })) {
          ++main_overlap;
        }
      }
      if (theme_overlap == 0 && main_overlap == 0) {
        return 0.0;
      }
      double score = static_cast<double>(theme_overlap) * 4.0 +
                     static_cast<double>(main_overlap) * 2.0;
      score -= 0.05 * static_cast<double>(leaf.size());
      if (contains(leaf, "da_m_") || contains(leaf, "da_music_")) {
        score += 1.0;
      }
      return score;
    };
    const dao::audio::FevEventRecord* best = nullptr;
    double best_score = 0.0;
    for (const auto& record : events->events) {
      if (record.waves.empty()) {
        continue;
      }
      const std::string leaf = lower_text(path_leaf(record.path));
      if (!is_combat_music_leaf(leaf)) {
        continue;
      }
      const double score = score_record(record);
      if (score > best_score) {
        best_score = score;
        best = &record;
      }
    }
    if (best == nullptr) {
      // No theme-specific combat track for this preset (origin/camp themes):
      // use the shipped mini-boss combat bed as the generic fight music.
      for (const auto& record : events->events) {
        if (record.waves.empty()) {
          continue;
        }
        const std::string leaf = lower_text(path_leaf(record.path));
        if (!is_combat_music_leaf(leaf)) {
          continue;
        }
        if (leaf == "da_m_miniboss_c" || contains(leaf, "miniboss")) {
          best = &record;
          break;
        }
      }
      if (best == nullptr) {
        for (const auto& record : events->events) {
          if (!record.waves.empty() &&
              is_combat_music_leaf(lower_text(path_leaf(record.path))) &&
              !contains(lower_text(path_leaf(record.path)), "boss")) {
            best = &record;
            break;
          }
        }
      }
    }
    if (best == nullptr) {
      return result;
    }
    for (const auto& wave : best->waves) {
      result.refs.push_back(SoundSampleRef{wave.bank, wave.sample_index, wave.wave,
                                          wave.duration_ms});
    }
    result.matched_event = best->path;
    result.loop = true;
    return result;
  }

  std::uint64_t start_music_locked(const ResolvedEvent& music, bool random_variant) {
    if (!music.ok()) {
      return 0;
    }
    const std::size_t count = music.refs.size();
    const std::size_t first =
        random_variant
            ? std::uniform_int_distribution<std::size_t>(0, count - 1)(rng)
            : 0;
    for (std::size_t attempt = 0; attempt < count; ++attempt) {
      const auto& ref = music.refs[(first + attempt) % count];
      const auto clip = decode_clip_locked(ref.bank, ref.sample_index);
      if (!clip) {
        continue;
      }
      return add_voice_locked(
          clip, static_cast<int>(VoiceAudioOutput::Category::Music), 0.0, true, false,
          {0.0, 0.0, 0.0}, random_variant ? 0.5 : 1.0, 1.0, 0, false);
    }
    return 0;
  }

  void switch_music_locked(const ResolvedEvent& music, const char* label) {
    for (auto& voice : voices) {
      if (!voice.finished && voice.category == static_cast<int>(VoiceAudioOutput::Category::Music)) {
        voice.target_gain = 0.0;
        voice.fade_step = 1.0 / (0.35 * static_cast<double>(rate));
      }
    }
    music_voice = start_music_locked(music, true);
    if (debug_enabled()) {
      std::printf("audio: music switch %s event '%s' wave '%s'\n", label,
                  music.matched_event.c_str(),
                  music.refs.empty() ? "" : music.refs.front().wave.c_str());
      std::fflush(stdout);
    }
  }

  void bind_area_locked(const std::filesystem::path& area_root,
                        ResourceManager& area_manager,
                        const dao::world::AreaObjects& area,
                        double lx, double ly, double lz, double rx, double ry, double rz) {
    root = area_root;
    manager = &area_manager;
    listener_x = lx;
    listener_y = ly;
    listener_z = lz;
    listener_right_x = rx;
    listener_right_y = ry;
    listener_right_z = rz;
    index_files_locked();
    ambient.clear();
    creatures.clear();
    rat_objects.clear();
    dog_objects.clear();
    {
      std::lock_guard<std::mutex> lock(mutex);
      stop_cut_voices_locked();
      voices.clear();
      for (auto& voice : voices) {
        voice.finished = true;
      }
      voices.erase(std::remove_if(voices.begin(), voices.end(),
                                  [](const MixVoice& voice) { return voice.finished; }),
                   voices.end());
      music_voice = 0;
      music_theme_event.clear();
      music_main_event = ResolvedEvent{};
      music_combat_event = ResolvedEvent{};
      music_combat_active = false;
      music_combat_hold = 0.0;
    }
    std::size_t emitters = 0;
    std::size_t resolved_count = 0;
    std::size_t loops = 0;
    std::size_t one_shots = 0;
    std::map<std::string, std::size_t> unresolved;
    {
      std::lock_guard<std::mutex> lock(mutex);
      for (const auto& object : area.objects) {
        if (object.kind != "sound" || !object.sound || object.sound->empty()) {
          continue;
        }
        if (object.active.has_value() && !*object.active) {
          continue;
        }
        ++emitters;
        AmbientEmitterState state;
        state.tag = object.tag.value_or("");
        state.path = *object.sound;
        const std::string emitter_leaf = lower_text(path_leaf(normalize_path(state.path)));
        state.linked_to_rats = emitter_leaf.find("rat") != std::string::npos;
        state.linked_to_dogs = emitter_leaf.find("dog") != std::string::npos;
        state.position = object.position;
        state.gain_db = object.sound_volume_db;
        state.max_distance_mult =
            object.sound_max_distance_mult.has_value() && *object.sound_max_distance_mult > 0.0
                ? *object.sound_max_distance_mult
                : 1.0;
        const double fade_ms = object.sound_fade_in_ms.value_or(34);
        state.fade_in_seconds = std::max(0.05, fade_ms / 1000.0);
        state.room_id = collision_room_at(state.position[0], state.position[1],
                                          state.position[2]);
        state.resolved = resolve_event_locked(state.path);
        if (!state.resolved.ok()) {
          unresolved[path_leaf(normalize_path(state.path))]++;
          ambient.push_back(std::move(state));
          continue;
        }
        ++resolved_count;
        if (state.resolved.loop) {
          ++loops;
          const double layer_gain = state.gain_db -
                                    (state.resolved.layered ? 6.0 : 0.0);
          // Non-layered events list random wave variants, not simultaneous
          // layers: a torch event with 3 variants starts ONE loop per placed
          // emitter. Playing every variant multiplied the soundtrack by
          // 4x for sewers and 3x for torches and filled the voice cap.
          if (!state.resolved.layered) {
            if (!state.resolved.refs.empty()) {
              const std::size_t first = std::uniform_int_distribution<std::size_t>(
                  0, state.resolved.refs.size() - 1)(rng);
              for (std::size_t attempt = 0; attempt < state.resolved.refs.size(); ++attempt) {
                const auto& ref = state.resolved.refs[(first + attempt) %
                                                      state.resolved.refs.size()];
                const auto clip = decode_clip_locked(ref.bank, ref.sample_index);
                if (!clip) {
                  continue;
                }
                const std::size_t start_frame =
                    clip->frames() > 0
                        ? std::uniform_int_distribution<std::size_t>(0, clip->frames() - 1)(rng)
                        : 0;
                const std::uint64_t voice_id = add_voice_locked(
                    clip, static_cast<int>(VoiceAudioOutput::Category::Ambient), layer_gain,
                    true, true, state.position, state.fade_in_seconds,
                    state.max_distance_mult, start_frame, false, state.room_id);
                if (voice_id != 0) {
                  state.loop_voices.push_back(voice_id);
                }
                break;
              }
            }
          } else {
            for (const auto& ref : state.resolved.refs) {
              const auto clip = decode_clip_locked(ref.bank, ref.sample_index);
              if (!clip) {
                continue;
              }
              const std::uint64_t voice_id = add_voice_locked(
                  clip, static_cast<int>(VoiceAudioOutput::Category::Ambient), layer_gain,
                  true, true, state.position, state.fade_in_seconds,
                  state.max_distance_mult, 0, false, state.room_id);
              if (voice_id != 0) {
                state.loop_voices.push_back(voice_id);
              }
            }
          }
        } else {
          ++one_shots;
          state.interval = std::uniform_real_distribution<double>(3.5, 12.0)(rng);
          state.timer = std::uniform_real_distribution<double>(0.25, 5.0)(rng);
        }
        ambient.push_back(std::move(state));
      }
    }

    // Music theme from the ARE MusicPreset field ("music\Theme_Name").
    const std::string preset = normalize_path(area.music_preset.value_or(""));
    const auto preset_slash = preset.find('/');
    std::string music_theme;
    if (preset_slash != std::string::npos && preset_slash + 1 < preset.size()) {
      music_theme = preset.substr(preset_slash + 1);
    }
    if (!music_theme.empty()) {
      std::lock_guard<std::mutex> lock(mutex);
      music_main_event = resolve_music_theme_locked(music_theme);
      music_combat_event = resolve_combat_music_locked(music_theme, music_main_event);
      if (music_main_event.ok()) {
        music_theme_event = music_main_event.matched_event;
        music_voice = start_music_locked(music_main_event, false);
      }
      if (debug_enabled()) {
        std::printf("audio: music preset '%s' main='%s' combat='%s'\n",
                    music_theme.c_str(), music_main_event.matched_event.c_str(),
                    music_combat_event.matched_event.c_str());
        std::fflush(stdout);
      }
    }

    // Creature vocalisations: resolve each creature template's SoundSet.
    std::set<std::string> soundset_projects;
    try {
      const auto bindings = dao::world::resolve_area_object_templates(area, area_manager);
      for (const auto& object : area.objects) {
        if (object.kind != "creature") {
          continue;
        }
        const std::string ident = lower_text(object.tag.value_or("")) + " " +
                                  lower_text(object.template_resref.value_or(""));
        if (ident.find("rat") != std::string::npos) {
          rat_objects.push_back(&object);
        }
      }
      std::map<std::string, std::tuple<std::string, std::array<double, 3>,
                                       const dao::world::AreaObject*>>
          creature_sets;
      for (const auto& binding : bindings.bindings) {
        if (binding.kind != "creature" || !binding.template_index.has_value() ||
            *binding.template_index >= bindings.templates.size()) {
          continue;
        }
        const auto& value = bindings.templates[*binding.template_index].value;
        if (!value.sound_set.has_value() || value.sound_set->empty()) {
          continue;
        }
        if (binding.object_index >= area.objects.size()) {
          continue;
        }
        const auto& object = area.objects[binding.object_index];
        const std::string soundset = *value.sound_set;
        if (lower_text(soundset).find("dog") != std::string::npos) {
          dog_objects.push_back(&object);
        }
        if (!area_object_alive(object)) {
          continue;
        }
        creature_sets.emplace(object.tag.value_or(""),
                              std::make_tuple(soundset, object.position, &object));
      }
      std::lock_guard<std::mutex> lock(mutex);
      for (const auto& [tag, entry] : creature_sets) {
        const std::string& soundset = std::get<0>(entry);
        const std::array<double, 3>& position = std::get<1>(entry);
        const dao::world::AreaObject* object_ptr = std::get<2>(entry);
        const std::string lowered = lower_text(soundset);
        std::vector<SoundSampleRef> refs;
        double interval_min = 6.0;
        double interval_max = 15.0;
        double max_distance_mult = 1.0;
        if (lowered.find("dog") != std::string::npos) {
          const auto events = load_project_events_locked("glo_dog");
          for (const auto& record : events->events) {
            const std::string leaf = lower_text(path_leaf(record.path));
            const bool bark_like =
                leaf.find("bark") != std::string::npos ||
                leaf.find("howl") != std::string::npos ||
                leaf.find("yelp") != std::string::npos ||
                leaf.find("snarl") != std::string::npos ||
                leaf.find("growl") != std::string::npos ||
                leaf.find("grunt") != std::string::npos ||
                leaf.find("whimper") != std::string::npos ||
                leaf.find("whine") != std::string::npos;
            if (!bark_like || leaf.find("constant") != std::string::npos ||
                leaf.find("bite") != std::string::npos) {
              continue;
            }
            for (const auto& wave : record.waves) {
              refs.push_back(SoundSampleRef{wave.bank, wave.sample_index, wave.wave,
                                            wave.duration_ms});
            }
          }
          interval_min = 12.0;
          interval_max = 32.0;
          max_distance_mult = 0.8;
        } else if (lowered.rfind("ss_pc_", 0) != 0) {
          std::string species = lowered;
          if (species.rfind("ss_", 0) == 0) {
            species.erase(0, 3);
          }
          for (const char* suffix : {"_generic", "_ambient"}) {
            if (ends_with(species, suffix)) {
              species.resize(species.size() - std::strlen(suffix));
            }
          }
          if (!species.empty()) {
            const auto events = load_project_events_locked("glo_amb_creat");
            for (const auto& record : events->events) {
              const std::string path = lower_text(record.path);
              if (path.find(species) == std::string::npos) {
                continue;
              }
              if (path.find("idle") == std::string::npos &&
                  path.find("howl") == std::string::npos &&
                  path.find("pant") == std::string::npos) {
                continue;
              }
              for (const auto& wave : record.waves) {
                refs.push_back(SoundSampleRef{wave.bank, wave.sample_index, wave.wave,
                                              wave.duration_ms});
              }
            }
          }
        }
        if (refs.empty()) {
          continue;
        }
        CreatureVocalState creature;
        creature.tag = tag;
        creature.soundset = soundset;
        creature.position = position;
        creature.room_id = collision_room_at(position[0], position[1], position[2]);
        creature.refs = std::move(refs);
        creature.interval_min = interval_min;
        creature.interval_max = interval_max;
        creature.max_distance_mult = max_distance_mult;
        creature.object = object_ptr;
        creature.timer = std::uniform_real_distribution<double>(
            std::min(6.0, interval_min), interval_max)(rng);
        creatures.push_back(std::move(creature));
        soundset_projects.insert(lowered);
        if (debug_enabled()) {
          std::printf("audio: creature bound tag=%s soundset=%s refs=%zu timer=%.1f\n",
                      tag.c_str(), soundset.c_str(), creatures.back().refs.size(),
                      creatures.back().timer);
          std::fflush(stdout);
        }
      }
    } catch (const std::exception&) {
    }
    std::lock_guard<std::mutex> lock(mutex);
    listener_room = collision_room_at(listener_x, listener_y, listener_z);
    recompute_spatial_locked();
    if (debug_enabled()) {
      std::printf("audio: ambience emitters %zu resolved %zu loops %zu one-shots %zu "
                  "unresolved %zu music theme '%s' event '%s' combat_event '%s' "
                  "creatures %zu listener_room=%d\n",
                  emitters, resolved_count, loops, one_shots, unresolved.size(),
                  music_theme.c_str(), music_theme_event.c_str(),
                  music_combat_event.matched_event.c_str(), creatures.size(),
                  listener_room);
      for (const auto& emitter : ambient) {
        if (emitter.path.find("dog") != std::string::npos) {
          std::printf("audio: dog emitter %s -> event='%s' waves=%zu loop=%d\n",
                      emitter.tag.c_str(), emitter.resolved.matched_event.c_str(),
                      emitter.resolved.refs.size(), emitter.resolved.loop ? 1 : 0);
        }
        if (emitter.path.find("sewer") != std::string::npos) {
          std::printf("audio: sewer emitter %s room=%d pos=(%.2f, %.2f, %.2f)\n",
                      emitter.tag.c_str(), emitter.room_id, emitter.position[0],
                      emitter.position[1], emitter.position[2]);
        }
      }
      for (const auto& [leaf, count] : unresolved) {
        if (count > 0) {
          std::printf("audio: unresolved ambient %s x%zu\n", leaf.c_str(), count);
        }
      }
      std::fflush(stdout);
    }
  }

  void update_locked(double dt, double lx, double ly, double lz, double rx, double ry,
                     double rz, bool cut_active, bool combat_active) {
    listener_x = lx;
    listener_y = ly;
    listener_z = lz;
    listener_right_x = rx;
    listener_right_y = ry;
    listener_right_z = rz;
    // Combat music: switch to the theme's `_c` track while hostiles are in
    // combat stance / an attack order is active; hold 2.5 s to avoid flicker
    // when a target dies or combat stance briefly drops, then fade back to the
    // area main theme. Crossfades over 0.35 s in/out.
    if (combat_active) {
      music_combat_hold = 2.5;
    } else if (music_combat_hold > 0.0) {
      music_combat_hold = std::max(0.0, music_combat_hold - dt);
    }
    const bool want_combat =
        music_combat_event.ok() && (combat_active || music_combat_hold > 0.0);
    if (want_combat != music_combat_active) {
      const ResolvedEvent& desired = want_combat ? music_combat_event : music_main_event;
      if (desired.ok()) {
        switch_music_locked(desired, want_combat ? "combat" : "main");
      }
      music_combat_active = want_combat;
    }
    // Only mute the area bed when a cut actually has its own full-cut
    // soundtrack; a cut without a resolved bed (most dialogue/cutscene
    // switches) keeps the area music/ambience alive, slightly ducked under VO.
    bool cut_bed_playing = false;
    for (const auto& voice : voices) {
      if (!voice.finished && voice.cut_bed) {
        cut_bed_playing = true;
        break;
      }
    }
    const float target_scene = cut_bed_playing ? 0.0F : (cut_active ? 0.80F : 1.0F);
    if (dt > 0.0) {
      const double step = dt / 0.12;
      if (scene_gain_value < target_scene) {
        scene_gain_value = std::min<double>(target_scene, scene_gain_value + step);
      } else if (scene_gain_value > target_scene) {
        scene_gain_value = std::max<double>(target_scene, scene_gain_value - step);
      }
    }
    scene_gain.store(static_cast<float>(scene_gain_value));
    // Room ids drive wall occlusion; recomputing is a full triangle scan, so
    // only refresh the listener's room after moving more than 10 cm.
    if (listener_room < 0 || std::abs(lx - room_check_x) > 0.10 ||
        std::abs(ly - room_check_y) > 0.10 || std::abs(lz - room_check_z) > 0.10) {
      listener_room = collision_room_at(lx, ly, lz);
      room_check_x = lx;
      room_check_y = ly;
      room_check_z = lz;
    }
    const auto any_alive = [](const std::vector<const dao::world::AreaObject*>& objects) {
      for (const auto* object : objects) {
        if (object != nullptr && area_object_alive(*object)) {
          return true;
        }
      }
      return false;
    };
    const bool rats_alive = rat_objects.empty() || any_alive(rat_objects);
    const bool dogs_alive = dog_objects.empty() || any_alive(dog_objects);
    for (auto& emitter : ambient) {
      if (!emitter.resolved.ok() || emitter.resolved.loop) {
        continue;
      }
      const bool suppressed =
          (emitter.linked_to_rats && !rat_objects.empty() && !rats_alive) ||
          (emitter.linked_to_dogs && !dog_objects.empty() && !dogs_alive);
      if (suppressed != emitter.suppressed) {
        emitter.suppressed = suppressed;
        if (suppressed) {
          stop_voices_with_source_locked(emitter.tag);
        }
      }
      if (suppressed || cut_active) {
        emitter.timer = std::min(emitter.timer, 0.5);
        continue;
      }
      emitter.timer -= dt;
      if (emitter.timer > 0.0) {
        continue;
      }
      emitter.timer = emitter.interval;
      if (emitter.resolved.refs.empty()) {
        continue;
      }
      const auto index = std::uniform_int_distribution<std::size_t>(
          0, emitter.resolved.refs.size() - 1)(rng);
      const auto& ref = emitter.resolved.refs[index];
      const auto clip = decode_clip_locked(ref.bank, ref.sample_index);
      if (!clip) {
        continue;
      }
      if (debug_enabled()) {
        std::printf("audio: ambient one-shot %s wave=%s\n", emitter.path.c_str(),
                    ref.wave.c_str());
      }
      add_voice_locked(clip, static_cast<int>(VoiceAudioOutput::Category::Ambient),
                       emitter.gain_db, false, true, emitter.position, 0.0,
                       emitter.max_distance_mult, 0, false, emitter.room_id, false,
                       emitter.tag);
    }
    for (auto& creature : creatures) {
      if (creature.refs.empty()) {
        continue;
      }
      const bool alive =
          creature.object == nullptr || area_object_alive(*creature.object);
      if (!alive) {
        if (creature.was_alive) {
          creature.was_alive = false;
          creature.explicit_pending = false;
          stop_voices_with_source_locked(creature.tag);
        }
        continue;
      }
      if (!creature.was_alive) {
        creature.was_alive = true;
        creature.timer = std::uniform_real_distribution<double>(
            std::min(6.0, creature.interval_min), creature.interval_max)(rng);
      }
      const bool explicit_trigger = creature.explicit_pending;
      if (!explicit_trigger) {
        if (cut_active) {
          continue;
        }
        creature.timer -= dt;
        if (creature.timer > 0.0) {
          continue;
        }
        creature.timer = std::uniform_real_distribution<double>(creature.interval_min,
                                                                creature.interval_max)(rng);
      }
      creature.explicit_pending = false;
      const auto index = std::uniform_int_distribution<std::size_t>(
          0, creature.refs.size() - 1)(rng);
      const auto& ref = creature.refs[index];
      const auto clip = decode_clip_locked(ref.bank, ref.sample_index);
      if (!clip) {
        continue;
      }
      if (debug_enabled()) {
        std::printf("audio: creature vocal tag=%s soundset=%s wave=%s explicit=%d\n",
                    creature.tag.c_str(), creature.soundset.c_str(), ref.wave.c_str(),
                    explicit_trigger ? 1 : 0);
        std::fflush(stdout);
      }
      add_voice_locked(clip, static_cast<int>(VoiceAudioOutput::Category::Sfx), -3.5,
                       false, true, creature.position, 0.0, creature.max_distance_mult, 0,
                       explicit_trigger && cut_active, creature.room_id, false,
                       creature.tag);
    }
    recompute_spatial_locked();
  }
};

VoiceAudioOutput::VoiceAudioOutput() : impl_(std::make_unique<Impl>()) {}
VoiceAudioOutput::~VoiceAudioOutput() = default;

bool VoiceAudioOutput::open(int rate) {
  if (impl_->device != 0) {
    return true;
  }
  if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
    return false;
  }
  SDL_AudioSpec wanted{};
  wanted.freq = rate;
  wanted.format = AUDIO_S16SYS;
  wanted.channels = 2;
  wanted.samples = 1024;
  wanted.callback = &Impl::sdl_callback;
  wanted.userdata = impl_.get();
  impl_->rate = rate;
  impl_->device = SDL_OpenAudioDevice(nullptr, 0, &wanted, nullptr, 0);
  if (impl_->device == 0) {
    return false;
  }
  const char* dump = std::getenv("DAO_AUDIO_DUMP");
  if (dump != nullptr && *dump != '\0') {
    impl_->dump_file = std::fopen(dump, "wb");
  }
  SDL_PauseAudioDevice(impl_->device, 0);
  return true;
}

bool VoiceAudioOutput::opened() const { return impl_->device != 0; }

void VoiceAudioOutput::play(const std::vector<std::int16_t>& pcm) {
  if (impl_->device == 0) {
    return;
  }
  std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->stop_category_locked(static_cast<int>(Category::Voice));
  const ClipPtr clip = impl_->clip_from_vector(pcm);
  impl_->add_voice_locked(clip, static_cast<int>(Category::Voice), 0.0, false, false,
                          {0.0, 0.0, 0.0}, 0.0, 1.0, 0, true);
}

void VoiceAudioOutput::enqueue(const std::vector<std::int16_t>& pcm) { play_movie(pcm); }

void VoiceAudioOutput::play_movie(const std::vector<std::int16_t>& pcm) {
  if (impl_->device == 0) {
    return;
  }
  std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->stop_category_locked(static_cast<int>(Category::Movie));
  const ClipPtr clip = impl_->clip_from_vector(pcm);
  impl_->add_voice_locked(clip, static_cast<int>(Category::Movie), 0.0, false, false,
                          {0.0, 0.0, 0.0}, 0.0, 1.0, 0, true);
}

void VoiceAudioOutput::stop() {
  if (impl_->device == 0) {
    return;
  }
  std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->stop_cut_voices_locked();
}

void VoiceAudioOutput::stop_movie() {
  if (impl_->device == 0) {
    return;
  }
  std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->stop_category_locked(static_cast<int>(Category::Movie));
}

void VoiceAudioOutput::stop_cut_sounds() {
  if (impl_->device == 0) {
    return;
  }
  std::lock_guard<std::mutex> lock(impl_->mutex);
  for (auto& voice : impl_->voices) {
    if (voice.cut_sound) {
      voice.finished = true;
    }
  }
  impl_->voices.erase(
      std::remove_if(impl_->voices.begin(), impl_->voices.end(),
                     [](const MixVoice& voice) { return voice.finished; }),
      impl_->voices.end());
}

void VoiceAudioOutput::bind_area(const std::filesystem::path& root,
                                 ResourceManager& manager,
                                 const dao::world::AreaObjects& area,
                                 double listener_x, double listener_y, double listener_z,
                                 double right_x, double right_y, double right_z) {
  if (impl_->device == 0) {
    return;
  }
  impl_->bind_area_locked(root, manager, area, listener_x, listener_y, listener_z, right_x,
                          right_y, right_z);
}

void VoiceAudioOutput::update_soundscape(double dt, double listener_x, double listener_y,
                                         double listener_z, double right_x, double right_y,
                                         double right_z, bool cut_active, bool combat_active) {
  if (impl_->device == 0) {
    return;
  }
  std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->update_locked(std::max(0.0, dt), listener_x, listener_y, listener_z, right_x,
                       right_y, right_z, cut_active, combat_active);
}

void VoiceAudioOutput::play_cut_sound(const std::string& event_path, bool loop, bool bed) {
  if (impl_->device == 0 || event_path.empty()) {
    return;
  }
  std::lock_guard<std::mutex> lock(impl_->mutex);
  const ResolvedEvent resolved = impl_->resolve_cut_sound_locked(event_path);
  if (!resolved.ok()) {
    if (impl_->debug_enabled()) {
      std::printf("audio: unresolved cut sound %s\n", event_path.c_str());
      std::fflush(stdout);
    }
    return;
  }
  if (impl_->debug_enabled()) {
    std::printf("audio: cut sound '%s' -> event '%s' wave '%s' loop=%d bed=%d\n",
                event_path.c_str(), resolved.matched_event.c_str(),
                resolved.refs.front().wave.c_str(), resolved.loop ? 1 : 0, bed ? 1 : 0);
    std::fflush(stdout);
  }
  for (const auto& ref : resolved.refs) {
    const auto clip = impl_->decode_clip_locked(ref.bank, ref.sample_index);
    if (!clip) {
      continue;
    }
    if (impl_->debug_enabled()) {
      int peak = 0;
      for (const auto sample : clip->data) {
        peak = std::max(peak, std::abs(static_cast<int>(sample)));
      }
      std::printf("audio: cut sound decoded %s frames=%zu ch=%d peak=%d\n", ref.wave.c_str(),
                  clip->frames(), clip->channels, peak);
      std::fflush(stdout);
    }
    const std::uint64_t cut_id = impl_->add_voice_locked(
        clip, static_cast<int>(Category::Sfx), 0.0, loop || resolved.loop, false,
        {0.0, 0.0, 0.0}, 0.0, 1.0, 0, true, -1, bed);
    if (impl_->debug_enabled()) {
      std::printf("audio: cut sound voice id=%llu added\n",
                  static_cast<unsigned long long>(cut_id));
      std::fflush(stdout);
    }
    if (!resolved.layered) {
      break;
    }
  }
}

void VoiceAudioOutput::play_creature_soundset(const std::string& soundset_name,
                                              const std::string& tag, int /*entry*/) {
  if (impl_->device == 0) {
    return;
  }
  std::lock_guard<std::mutex> lock(impl_->mutex);
  for (auto& creature : impl_->creatures) {
    if (lower_text(creature.tag) == lower_text(tag) &&
        (soundset_name.empty() || lower_text(creature.soundset) == lower_text(soundset_name))) {
      creature.timer = 0.0;
      creature.explicit_pending = true;
      return;
    }
  }
}

void VoiceAudioOutput::notify_creature_dead(const std::string& tag) {
  if (impl_->device == 0 || tag.empty()) {
    return;
  }
  std::lock_guard<std::mutex> lock(impl_->mutex);
  for (auto& creature : impl_->creatures) {
    if (lower_text(creature.tag) == lower_text(tag)) {
      creature.was_alive = false;
      creature.explicit_pending = false;
    }
  }
  impl_->stop_voices_with_source_locked(tag);
}

void VoiceAudioOutput::play_menu_theme(const std::filesystem::path& menu_root) {
  if (impl_->device == 0) {
    return;
  }
  std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->root = menu_root;
  impl_->index_files_locked();
  impl_->stop_category_locked(static_cast<int>(Category::Music), false);
  ResolvedEvent music = impl_->resolve_event_locked("music/main_theme");
  if (!music.ok()) {
    music = impl_->resolve_music_theme_locked("main_theme");
  }
  if (!music.ok()) {
    if (impl_->debug_enabled()) {
      std::printf("audio: menu theme unresolved (music/main_theme)\n");
      std::fflush(stdout);
    }
    return;
  }
  impl_->music_main_event = music;
  impl_->music_theme_event = music.matched_event;
  impl_->music_voice = 0;
  for (const auto& ref : music.refs) {
    const auto clip = impl_->decode_clip_locked(ref.bank, ref.sample_index);
    if (!clip) {
      continue;
    }
    impl_->music_voice = impl_->add_voice_locked(
        clip, static_cast<int>(Category::Music), 0.0, true, false, {0.0, 0.0, 0.0},
        1.5, 1.0, 0, false);
    if (impl_->debug_enabled()) {
      std::printf("audio: menu theme event '%s' wave '%s' frames=%zu\n",
                  music.matched_event.c_str(), ref.wave.c_str(), clip->frames());
      std::fflush(stdout);
    }
    break;
  }
}

void VoiceAudioOutput::stop_menu_theme() {
  if (impl_->device == 0) {
    return;
  }
  std::lock_guard<std::mutex> lock(impl_->mutex);
  for (auto& voice : impl_->voices) {
    if (!voice.finished && voice.category == static_cast<int>(Category::Music)) {
      voice.target_gain = 0.0;
      voice.fade_step = 1.0 / (0.8 * static_cast<double>(impl_->rate));
    }
  }
}

void VoiceAudioOutput::play_ui_event(const std::filesystem::path& menu_root,
                                     const std::string& event_path, double gain_db) {
  if (impl_->device == 0 || event_path.empty()) {
    return;
  }
  std::lock_guard<std::mutex> lock(impl_->mutex);
  if (impl_->root != menu_root || !impl_->files_indexed) {
    impl_->root = menu_root;
    impl_->files_indexed = false;
    impl_->fsb_files.clear();
    impl_->fev_files.clear();
    impl_->index_files_locked();
  }
  ResolvedEvent resolved = impl_->resolve_event_locked(event_path);
  if (!resolved.ok()) {
    resolved = impl_->resolve_cut_sound_locked(event_path);
  }
  if (!resolved.ok() || resolved.refs.empty()) {
    if (impl_->debug_enabled()) {
      std::printf("audio: unresolved ui event %s\n", event_path.c_str());
      std::fflush(stdout);
    }
    return;
  }
  const auto clip = impl_->decode_clip_locked(resolved.refs.front().bank,
                                              resolved.refs.front().sample_index);
  if (!clip) {
    return;
  }
  impl_->add_voice_locked(clip, static_cast<int>(Category::Ui), gain_db, false, false,
                          {0.0, 0.0, 0.0}, 0.0, 1.0, 0, false);
  if (impl_->debug_enabled()) {
    std::printf("audio: ui event '%s' -> '%s' wave '%s'\n", event_path.c_str(),
                resolved.matched_event.c_str(), resolved.refs.front().wave.c_str());
    std::fflush(stdout);
  }
}

void VoiceAudioOutput::play_ui_preview(const std::vector<std::int16_t>& pcm) {
  if (impl_->device == 0 || pcm.empty()) {
    return;
  }
  std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->stop_category_locked(static_cast<int>(Category::Ui), false);
  const ClipPtr clip = impl_->clip_from_vector(pcm);
  impl_->add_voice_locked(clip, static_cast<int>(Category::Ui), 0.0, false, false,
                          {0.0, 0.0, 0.0}, 0.0, 1.0, 0, false);
}

void VoiceAudioOutput::apply_audio_options(const dao::ui::OptionsSettings& settings) {
  const auto slider_gain = [](float value) {
    return std::clamp(value, 0.0F, 10.0F) / 10.0F;
  };
  const float sfx = settings.sfx_disabled ? 0.0F : slider_gain(settings.sfx_volume);
  const float voice = settings.dialog_disabled ? 0.0F : slider_gain(settings.dialog_volume);
  const float music = settings.music_disabled ? 0.0F : slider_gain(settings.music_volume);
  impl_->category_gain[0].store(sfx);
  impl_->category_gain[1].store(sfx * 0.65F);
  impl_->category_gain[2].store(music * 0.90F);
  impl_->category_gain[3].store(voice);
  impl_->category_gain[4].store(sfx * 0.90F);
  impl_->category_gain[5].store(sfx);
}

}  // namespace dao::viewer
#endif
