// audio viewer module implementation.
#include "viewer/audio.hpp"
#include "viewer/common.hpp"

#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
namespace dao::viewer {
[[nodiscard]] std::filesystem::path find_voice_bank_path(const std::filesystem::path& root,
                                                        std::string_view project) {
  std::vector<std::filesystem::path> directories;
  directories.emplace_back(root / "modules/single player/audio/vo/en-us/vo");
  directories.emplace_back(root / "modules/single player/audio/vo/vo");
  directories.emplace_back(root / "packages/core/audio/vo/en-us/vo");
  directories.emplace_back(root / "packages/core/audio/vo/vo");
  std::error_code error;
  for (const auto& entry : std::filesystem::directory_iterator(root / "Addins", error)) {
    if (!entry.is_directory(error)) {
      continue;
    }
    directories.push_back(entry.path() / "module/audio/vo/en-us/vo");
  }
  if (error) {
    std::error_code ignored;
    for (const auto& entry : std::filesystem::directory_iterator(root / "Addins", ignored)) {
      if (!entry.is_directory(ignored)) {
        continue;
      }
      const auto addin = entry.path() / "module/audio/vo/en-us/vo" / (std::string(project) + ".fsb");
      if (std::filesystem::is_regular_file(addin, ignored)) {
        return addin;
      }
    }
  }
  std::string lower(project);
  std::transform(lower.begin(), lower.end(), lower.begin(),
                 [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
  for (const auto& directory : directories) {
    for (const std::string& candidate : {std::string(project), lower}) {
      const auto path = directory / (candidate + ".fsb");
      if (std::filesystem::is_regular_file(path, error)) {
        return path;
      }
    }
  }
  // Fallback: walk the tree for this bank name when the locale layout differs.
  const auto wanted = lower + ".fsb";
  std::error_code walk_error;
  for (const auto& entry : std::filesystem::recursive_directory_iterator(
           root, std::filesystem::directory_options::skip_permission_denied, walk_error)) {
    if (walk_error) {
      break;
    }
    if (!entry.is_regular_file(walk_error)) {
      continue;
    }
    if (lower_text(entry.path().filename().string()) == wanted) {
      return entry.path();
    }
  }
  return {};
}

/// Decode the raw MP3 frames of one FSB sample into interleaved stereo S16 at
/// ``out_rate`` (FFmpeg libavcodec MP3 decoder + libswresample).
[[nodiscard]] std::vector<std::int16_t> decode_mp3_payload(std::span<const std::byte> payload,
                                                           int out_rate) {
  std::vector<std::int16_t> pcm;
  const AVCodec* codec = avcodec_find_decoder(AV_CODEC_ID_MP3);
  if (codec == nullptr) {
    return pcm;
  }
  AVCodecContext* context = avcodec_alloc_context3(codec);
  if (context == nullptr) {
    return pcm;
  }
  AVCodecParserContext* parser = av_parser_init(codec->id);
  AVPacket* packet = av_packet_alloc();
  AVFrame* frame = av_frame_alloc();
  SwrContext* swr = nullptr;
  if (parser == nullptr || packet == nullptr || frame == nullptr ||
      avcodec_open2(context, codec, nullptr) < 0) {
    if (parser) av_parser_close(parser);
    if (packet) av_packet_free(&packet);
    if (frame) av_frame_free(&frame);
    avcodec_free_context(&context);
    return pcm;
  }
  const auto convert_frame = [&](AVFrame* decoded) {
    if (swr == nullptr && decoded->ch_layout.nb_channels > 0 && decoded->sample_rate > 0) {
      AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
      if (swr_alloc_set_opts2(&swr, &stereo, AV_SAMPLE_FMT_S16, out_rate, &decoded->ch_layout,
                              static_cast<AVSampleFormat>(decoded->format),
                              decoded->sample_rate, 0, nullptr) == 0) {
        if (swr_init(swr) < 0) {
          swr_free(&swr);
        }
      }
    }
    if (swr == nullptr) {
      return;
    }
    const int capacity =
        av_rescale_rnd(swr_get_delay(swr, decoded->sample_rate) + decoded->nb_samples, out_rate,
                       decoded->sample_rate, AV_ROUND_UP);
    if (capacity <= 0) {
      return;
    }
    const std::size_t old_size = pcm.size();
    pcm.resize(old_size + static_cast<std::size_t>(capacity) * 2);
    std::uint8_t* out = reinterpret_cast<std::uint8_t*>(pcm.data() + old_size);
    const int converted = swr_convert(swr, &out, capacity,
                                      const_cast<const std::uint8_t**>(decoded->extended_data),
                                      decoded->nb_samples);
    if (converted > 0) {
      pcm.resize(old_size + static_cast<std::size_t>(converted) * 2);
    } else {
      pcm.resize(old_size);
    }
  };
  const auto drain_decoder = [&]() {
    for (;;) {
      const int result = avcodec_receive_frame(context, frame);
      if (result == AVERROR(EAGAIN) || result == AVERROR_EOF) {
        break;
      }
      if (result < 0) {
        break;
      }
      convert_frame(frame);
      av_frame_unref(frame);
    }
  };
  const auto send_packet = [&](const std::uint8_t* data, int size) {
    av_packet_unref(packet);
    if (av_new_packet(packet, size) == 0) {
      std::memcpy(packet->data, data, static_cast<std::size_t>(size));
      avcodec_send_packet(context, packet);
      drain_decoder();
    }
  };
  const std::uint8_t* input = reinterpret_cast<const std::uint8_t*>(payload.data());
  std::size_t remaining = payload.size();
  while (remaining > 0) {
    std::uint8_t* parsed = nullptr;
    int parsed_size = 0;
    const int chunk = static_cast<int>(std::min<std::size_t>(remaining, 4096));
    const int used = av_parser_parse2(parser, context, &parsed, &parsed_size, input, chunk,
                                      AV_NOPTS_VALUE, AV_NOPTS_VALUE, 0);
    if (used < 0) {
      break;
    }
    if (parsed_size > 0) {
      send_packet(parsed, parsed_size);
    }
    input += used;
    remaining -= static_cast<std::size_t>(used);
    if (used == 0 && parsed_size == 0 && remaining > 0) {
      ++input;
      --remaining;
    }
  }
  {
    std::uint8_t* parsed = nullptr;
    int parsed_size = 0;
    av_parser_parse2(parser, context, &parsed, &parsed_size, nullptr, 0, AV_NOPTS_VALUE,
                     AV_NOPTS_VALUE, 0);
    if (parsed_size > 0) {
      send_packet(parsed, parsed_size);
    }
  }
  avcodec_send_packet(context, nullptr);
  drain_decoder();
  if (swr != nullptr) {
    const int capacity = av_rescale_rnd(swr_get_delay(swr, out_rate) + 256, out_rate, out_rate,
                                        AV_ROUND_UP);
    const std::size_t old_size = pcm.size();
    pcm.resize(old_size + static_cast<std::size_t>(capacity) * 2);
    std::uint8_t* out = reinterpret_cast<std::uint8_t*>(pcm.data() + old_size);
    const int converted = swr_convert(swr, &out, capacity, nullptr, 0);
    if (converted > 0) {
      pcm.resize(old_size + static_cast<std::size_t>(converted) * 2);
    } else {
      pcm.resize(old_size);
    }
    swr_free(&swr);
  }
  av_parser_close(parser);
  av_packet_free(&packet);
  av_frame_free(&frame);
  avcodec_free_context(&context);
  return pcm;
}

/// The samples of one loose voice bank, by lower-case name.
[[nodiscard]] std::optional<dao::audio::FsbBank> read_voice_bank(
    const std::filesystem::path& root, std::string_view project) {
  const auto path = find_voice_bank_path(root, project);
  if (path.empty()) {
    return std::nullopt;
  }
  const auto bytes = read_file_bytes(path);
  if (!bytes.has_value()) {
    return std::nullopt;
  }
  try {
    return dao::audio::read_fsb(*bytes);
  } catch (const std::exception&) {
    return std::nullopt;
  }
}

[[nodiscard]] std::vector<std::int16_t> decode_voice_sample(
    const std::filesystem::path& root, const std::string& project, const std::string& group,
    int out_rate) {
  const auto path = find_voice_bank_path(root, project);
  if (path.empty()) {
    return {};
  }
  const auto bytes = read_file_bytes(path);
  if (!bytes.has_value()) {
    return {};
  }
  dao::audio::FsbBank bank;
  try {
    bank = dao::audio::read_fsb(*bytes);
  } catch (const std::exception&) {
    return {};
  }
  const std::string wanted = lower_text(group) + ".wav";
  for (const auto& sample : bank.samples) {
    if (lower_text(sample.name) != wanted ||
        static_cast<std::size_t>(sample.offset) + sample.size > bytes->size()) {
      continue;
    }
    const std::span<const std::byte> payload(bytes->data() + sample.offset, sample.size);
    const std::string codec = dao::audio::sample_codec(sample);
    if (codec == "mp3") {
      return decode_mp3_payload(payload, out_rate);
    }
    if (codec == "ima_adpcm") {
      try {
        auto decoded = dao::audio::decode_ima_adpcm(payload, sample.channels);
        // Resample linearly to out_rate and duplicate/pick to stereo.
        const double ratio = static_cast<double>(sample.frequency) / out_rate;
        const std::size_t frames = decoded.size() / std::max<int>(1, sample.channels);
        const std::size_t out_frames = static_cast<std::size_t>(frames / ratio);
        std::vector<std::int16_t> pcm(out_frames * 2);
        for (std::size_t frame = 0; frame < out_frames; ++frame) {
          const double source = frame * ratio;
          const std::size_t index = std::min(frames - 1, static_cast<std::size_t>(source));
          const std::size_t next = std::min(frames - 1, index + 1);
          const double frac = source - static_cast<double>(index);
          for (int channel = 0; channel < 2; ++channel) {
            const int source_channel = sample.channels > 1 ? channel : 0;
            const double a = decoded[index * sample.channels + source_channel];
            const double b = decoded[next * sample.channels + source_channel];
            pcm[frame * 2 + channel] = static_cast<std::int16_t>(a + (b - a) * frac);
          }
        }
        return pcm;
      } catch (const std::exception&) {
        return {};
      }
    }
    return {};
  }
  return {};
}

[[nodiscard]] std::vector<std::int16_t> decode_soundset_preview(
    const std::filesystem::path& root, const std::string& soundset, int out_rate) {
  if (soundset.empty()) {
    return {};
  }
  const auto path = find_voice_bank_path(root, soundset);
  if (path.empty()) {
    return {};
  }
  const auto bytes = read_file_bytes(path);
  if (!bytes.has_value()) {
    return {};
  }
  dao::audio::FsbBank bank;
  try {
    bank = dao::audio::read_fsb(*bytes);
  } catch (const std::exception&) {
    return {};
  }
  for (const auto& sample : bank.samples) {
    if (sample.name.empty() ||
        static_cast<std::size_t>(sample.offset) + sample.size > bytes->size()) {
      continue;
    }
    const std::span<const std::byte> payload(bytes->data() + sample.offset, sample.size);
    const std::string codec = dao::audio::sample_codec(sample);
    if (codec == "mp3") {
      auto pcm = decode_mp3_payload(payload, out_rate);
      if (!pcm.empty()) {
        return pcm;
      }
    } else if (codec == "ima_adpcm") {
      try {
        const auto decoded = dao::audio::decode_ima_adpcm(payload, sample.channels);
        const double ratio = static_cast<double>(sample.frequency) / out_rate;
        const std::size_t frames = decoded.size() / std::max<int>(1, sample.channels);
        const std::size_t out_frames = static_cast<std::size_t>(frames / ratio);
        std::vector<std::int16_t> pcm(out_frames * 2);
        for (std::size_t frame = 0; frame < out_frames; ++frame) {
          const double source = frame * ratio;
          const std::size_t index = std::min(frames - 1, static_cast<std::size_t>(source));
          const std::size_t next = std::min(frames - 1, index + 1);
          const double frac = source - static_cast<double>(index);
          for (int channel = 0; channel < 2; ++channel) {
            const int source_channel = sample.channels > 1 ? channel : 0;
            const double a = decoded[index * sample.channels + source_channel];
            const double b = decoded[next * sample.channels + source_channel];
            pcm[frame * 2 + channel] = static_cast<std::int16_t>(a + (b - a) * frac);
          }
        }
        if (!pcm.empty()) {
          return pcm;
        }
      } catch (const std::exception&) {
      }
    }
  }
  return {};
}

// Bink movies referenced by cutscene action type 42 (ActionPlayMovie, field
// 0x166C).  FFmpeg decodes the .bik payload; the cutscene timeline supplies
// the local playback time (playback start = the track's Start time).
[[nodiscard]] std::filesystem::path bink_movie_path(const std::filesystem::path& root,
                                                    std::string name) {
  if (name.find('.') == std::string::npos) {
    name += ".bik";
  }
  const std::array<std::filesystem::path, 4> bases = {
      root / "modules" / "single player" / "data" / "movies",
      root / "packages" / "core" / "data" / "movies",
      root / "modules" / "single player" / "addins",
      root / "packages" / "core" / "data",
  };
  for (const auto& base : bases) {
    const auto candidate = base / name;
    std::error_code ec;
    if (std::filesystem::exists(candidate, ec)) {
      return candidate;
    }
  }
  std::error_code ec;
  if (std::filesystem::exists(root / name, ec)) {
    return root / name;
  }
  return {};
}

/// Decode the complete Bink audio track to interleaved stereo S16 PCM at
/// ``out_rate``.  Returns an empty buffer when the movie has no audio.
[[nodiscard]] std::vector<std::int16_t> decode_bink_audio(const std::filesystem::path& path,
                                                          int out_rate) {
  std::vector<std::int16_t> pcm;
  AVFormatContext* format = nullptr;
  if (avformat_open_input(&format, path.string().c_str(), nullptr, nullptr) < 0 ||
      format == nullptr) {
    if (format != nullptr) avformat_close_input(&format);
    return pcm;
  }
  if (avformat_find_stream_info(format, nullptr) < 0) {
    avformat_close_input(&format);
    return pcm;
  }
  const AVCodec* codec_def = nullptr;
  const int audio_stream =
      av_find_best_stream(format, AVMEDIA_TYPE_AUDIO, -1, -1, &codec_def, 0);
  if (audio_stream < 0 || codec_def == nullptr) {
    avformat_close_input(&format);
    return pcm;
  }
  AVStream* stream = format->streams[audio_stream];
  AVCodecContext* codec = avcodec_alloc_context3(codec_def);
  AVPacket* packet = av_packet_alloc();
  AVFrame* frame = av_frame_alloc();
  SwrContext* swr = nullptr;
  if (codec == nullptr || packet == nullptr || frame == nullptr ||
      avcodec_parameters_to_context(codec, stream->codecpar) < 0 ||
      avcodec_open2(codec, codec_def, nullptr) < 0) {
    if (codec) avcodec_free_context(&codec);
    if (packet) av_packet_free(&packet);
    if (frame) av_frame_free(&frame);
    avformat_close_input(&format);
    return pcm;
  }
  const auto convert_frame = [&](AVFrame* decoded) {
    if (swr == nullptr && decoded->ch_layout.nb_channels > 0 && decoded->sample_rate > 0) {
      AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
      if (swr_alloc_set_opts2(&swr, &stereo, AV_SAMPLE_FMT_S16, out_rate, &decoded->ch_layout,
                              static_cast<AVSampleFormat>(decoded->format), decoded->sample_rate,
                              0, nullptr) == 0) {
        if (swr_init(swr) < 0) {
          swr_free(&swr);
        }
      }
    }
    if (swr == nullptr) {
      return;
    }
    const int capacity = av_rescale_rnd(
        swr_get_delay(swr, decoded->sample_rate) + decoded->nb_samples, out_rate,
        decoded->sample_rate, AV_ROUND_UP);
    if (capacity <= 0) {
      return;
    }
    const std::size_t old_size = pcm.size();
    pcm.resize(old_size + static_cast<std::size_t>(capacity) * 2);
    std::uint8_t* out = reinterpret_cast<std::uint8_t*>(pcm.data() + old_size);
    const int converted = swr_convert(swr, &out, capacity,
                                      const_cast<const std::uint8_t**>(decoded->extended_data),
                                      decoded->nb_samples);
    if (converted > 0) {
      pcm.resize(old_size + static_cast<std::size_t>(converted) * 2);
    } else {
      pcm.resize(old_size);
    }
  };
  const auto drain_decoder = [&]() {
    for (;;) {
      const int result = avcodec_receive_frame(codec, frame);
      if (result == AVERROR(EAGAIN) || result == AVERROR_EOF || result < 0) {
        break;
      }
      convert_frame(frame);
      av_frame_unref(frame);
    }
  };
  while (!av_read_frame(format, packet)) {
    if (packet->stream_index == audio_stream) {
      if (avcodec_send_packet(codec, packet) >= 0) {
        drain_decoder();
      }
    }
    av_packet_unref(packet);
  }
  avcodec_send_packet(codec, nullptr);
  drain_decoder();
  if (swr != nullptr) {
    const int capacity = av_rescale_rnd(swr_get_delay(swr, out_rate) + 256, out_rate, out_rate,
                                        AV_ROUND_UP);
    const std::size_t old_size = pcm.size();
    pcm.resize(old_size + static_cast<std::size_t>(capacity) * 2);
    std::uint8_t* out = reinterpret_cast<std::uint8_t*>(pcm.data() + old_size);
    const int converted =
        swr_convert(swr, &out, capacity, nullptr, 0);
    if (converted > 0) {
      pcm.resize(old_size + static_cast<std::size_t>(converted) * 2);
    } else {
      pcm.resize(old_size);
    }
    swr_free(&swr);
  }
  av_packet_free(&packet);
  av_frame_free(&frame);
  avcodec_free_context(&codec);
  avformat_close_input(&format);
  return pcm;
}

[[nodiscard]] double bink_movie_duration(const std::filesystem::path& root,
                                         const std::string& movie_name) {
  static std::map<std::string, double> cache;
  const auto cached = cache.find(movie_name);
  if (cached != cache.end()) {
    return cached->second;
  }
  double duration = 0.0;
  const auto path = bink_movie_path(root, movie_name);
  AVFormatContext* format = nullptr;
  if (!path.empty() &&
      avformat_open_input(&format, path.string().c_str(), nullptr, nullptr) >= 0 &&
      format != nullptr) {
    if (avformat_find_stream_info(format, nullptr) >= 0) {
      if (format->duration > 0) {
        duration = static_cast<double>(format->duration) / AV_TIME_BASE;
      } else {
        const int stream = av_find_best_stream(format, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
        if (stream >= 0 && format->streams[stream]->duration > 0) {
          duration = static_cast<double>(format->streams[stream]->duration) *
                     av_q2d(format->streams[stream]->time_base);
        }
      }
    }
    avformat_close_input(&format);
  }
  cache[movie_name] = duration;
  return duration;
}

/// The last PlayMovie track whose interval covers cut time ``t`` and whose
/// movie has not finished yet (later Start overrides an earlier movie, the
/// engine reuses the same player).
[[nodiscard]] std::optional<CutMovieSelection> active_cut_movie(
    const dao::world::CutScene& scene, double t, const std::filesystem::path& root) {
  std::optional<CutMovieSelection> best;
  for (const auto& actor : scene.actors) {
    for (const auto& track : actor.tracks) {
      if (track.type_id != 42 || track.movie.empty()) {
        continue;
      }
      if (t + 1e-6 < track.start) {
        continue;
      }
      if (track.end < 1e8 && t > track.end + 1e-6) {
        continue;
      }
      const double duration = bink_movie_duration(root, track.movie);
      if (duration > 0.0 && t >= track.start + duration) {
        continue;
      }
      if (!best.has_value() || track.start > best->start) {
        best = CutMovieSelection{track.movie, track.start};
      }
    }
  }
  return best;
}

}  // namespace dao::viewer
#endif
