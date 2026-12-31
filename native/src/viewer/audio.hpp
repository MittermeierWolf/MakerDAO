#pragma once
// audio viewer module.
#include "viewer/support.hpp"
#include "viewer/common.hpp"

namespace dao::ui {
struct OptionsSettings;
}

#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
namespace dao::viewer {

[[nodiscard]] std::filesystem::path find_voice_bank_path(const std::filesystem::path& root,
                                                        std::string_view project);

/// Decode the raw MP3 frames of one FSB sample into interleaved stereo S16 at
/// ``out_rate`` (FFmpeg libavcodec MP3 decoder + libswresample).
[[nodiscard]] std::vector<std::int16_t> decode_mp3_payload(std::span<const std::byte> payload,
                                                           int out_rate);

/// The samples of one loose voice bank, by lower-case name.
[[nodiscard]] std::optional<dao::audio::FsbBank> read_voice_bank(
    const std::filesystem::path& root, std::string_view project);

/// Real-time SDL mixer and soundscape owner for the viewer.
///
/// One 48 kHz stereo S16 SDL audio device mixes pre-decoded voices in a
/// callback: cutscene dialogue lines and movie tracks, ARE ambient sound
/// emitters, the area music theme and creature sound-set vocals. Voices are
/// grouped into categories whose gains follow the Options menu; positional
/// voices are attenuated and panned against the listener pose. The older
/// single-queue `play`/`enqueue`/`stop` methods are kept as the conversation
/// and movie slots so existing cutscene code stays unchanged.
class VoiceAudioOutput {
 public:
  enum class Category : int {
    Sfx = 0,
    Ambient = 1,
    Music = 2,
    Voice = 3,
    Movie = 4,
    Ui = 5,
  };

  VoiceAudioOutput();
  ~VoiceAudioOutput();
  VoiceAudioOutput(const VoiceAudioOutput&) = delete;
  VoiceAudioOutput& operator=(const VoiceAudioOutput&) = delete;

  bool open(int rate = 48000);
  [[nodiscard]] bool opened() const;

  /// Replace the current conversation/movie slot with a raw S16 stereo clip.
  void play(const std::vector<std::int16_t>& pcm);
  /// Queue one movie audio track on the movie slot (non-exclusive with voices).
  void enqueue(const std::vector<std::int16_t>& pcm);
  /// Stop the voice/movie/cut-sound slots; ambient emitters and music continue.
  void stop();
  void stop_movie();
  void play_movie(const std::vector<std::int16_t>& pcm);
  void stop_cut_sounds();

  /// Bind the loaded area's ambient sound objects, music preset and creature
  /// sound sets. Called once per interactive area pass after the area loads.
  void bind_area(const std::filesystem::path& root, ResourceManager& manager,
                 const dao::world::AreaObjects& area,
                 double listener_x, double listener_y, double listener_z,
                 double right_x, double right_y, double right_z);
  /// Advance ambient one-shots / creature vocals and update listener pose.
  /// ``cut_active`` fades the area music/ambience/creature bed out while a
  /// cutscene owns the audio (the original pauses area sounds during cuts).
  void update_soundscape(double dt, double listener_x, double listener_y, double listener_z,
                         double right_x, double right_y, double right_z,
                         bool cut_active = false, bool combat_active = false);
  void play_cut_sound(const std::string& event_path, bool loop = false,
                      bool bed = false);
  void play_creature_soundset(const std::string& soundset_name, const std::string& tag,
                              int entry);
  /// Stop idle vocals and active one-shot voices for a creature that died.
  void notify_creature_dead(const std::string& tag);
  void apply_audio_options(const dao::ui::OptionsSettings& settings);

  /// Play the shipped main-menu theme (`music.fev` event ``/main_theme`` as a
  /// looping Music voice) after the startup movies hand over to the title.
  void play_menu_theme(const std::filesystem::path& root);
  /// Fade out menu music (leaving the title screen for an area/cutscene).
  void stop_menu_theme();
  /// One-shot GUI sound event (e.g. ``glo_gui/gui_rollover``) at menu time.
  void play_ui_event(const std::filesystem::path& root, const std::string& event_path,
                     double gain_db = 0.0);
  /// One-shot already-decoded preview PCM on the UI channel (chargen voice).
  void play_ui_preview(const std::vector<std::int16_t>& pcm);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};


[[nodiscard]] std::vector<std::int16_t> decode_voice_sample(
    const std::filesystem::path& root, const std::string& project, const std::string& group,
    int out_rate = 48000);

/// Decode a preview line from one character-creator voice sound set FSB bank
/// (e.g. ``ss_pc_mhuman_cocky``): the first decodable sample in bank order.
[[nodiscard]] std::vector<std::int16_t> decode_soundset_preview(
    const std::filesystem::path& root, const std::string& soundset, int out_rate = 48000);

// Bink movies referenced by cutscene action type 42 (ActionPlayMovie, field
// 0x166C).  FFmpeg decodes the .bik payload; the cutscene timeline supplies
// the local playback time (playback start = the track's Start time).
[[nodiscard]] std::filesystem::path bink_movie_path(const std::filesystem::path& root,
                                                    std::string name);

class BikMovie {
 public:
  BikMovie() = default;
  BikMovie(const BikMovie&) = delete;
  BikMovie& operator=(const BikMovie&) = delete;

  ~BikMovie() { close(); }

  bool open(const std::filesystem::path& path) {
    close();
    if (path.empty()) {
      return false;
    }
    if (avformat_open_input(&format_, path.string().c_str(), nullptr, nullptr) < 0 || format_ == nullptr) {
      close();
      return false;
    }
    if (avformat_find_stream_info(format_, nullptr) < 0) {
      close();
      return false;
    }
    video_stream_ = av_find_best_stream(format_, AVMEDIA_TYPE_VIDEO, -1, -1, &codec_def_, 0);
    if (video_stream_ < 0) {
      close();
      return false;
    }
    stream_ = format_->streams[video_stream_];
    codec_ = avcodec_alloc_context3(codec_def_);
    if (codec_ == nullptr ||
        avcodec_parameters_to_context(codec_, stream_->codecpar) < 0 ||
        avcodec_open2(codec_, codec_def_, nullptr) < 0) {
      close();
      return false;
    }
    width_ = codec_->width;
    height_ = codec_->height;
    if (width_ <= 0 || height_ <= 0) {
      close();
      return false;
    }
    sws_ = sws_getContext(width_, height_, static_cast<AVPixelFormat>(codec_->pix_fmt), width_,
                          height_, AV_PIX_FMT_RGBA, SWS_BILINEAR, nullptr, nullptr, nullptr);
    frame_ = av_frame_alloc();
    packet_ = av_packet_alloc();
    if (sws_ == nullptr || frame_ == nullptr || packet_ == nullptr) {
      close();
      return false;
    }
    rgba_.resize(static_cast<std::size_t>(width_) * height_ * 4);
    if (stream_->duration > 0) {
      duration_ = static_cast<double>(stream_->duration) * av_q2d(stream_->time_base);
    } else if (format_->duration > 0) {
      duration_ = static_cast<double>(format_->duration) / AV_TIME_BASE;
    } else {
      duration_ = 0.0;
    }
    fps_numerator_ = stream_->avg_frame_rate.num;
    fps_denominator_ = stream_->avg_frame_rate.den;
    if (fps_numerator_ <= 0 || fps_denominator_ <= 0) {
      const AVRational guessed = av_guess_frame_rate(format_, stream_, nullptr);
      fps_numerator_ = guessed.num;
      fps_denominator_ = guessed.den;
    }
    if (fps_numerator_ <= 0 || fps_denominator_ <= 0) {
      fps_numerator_ = 30;
      fps_denominator_ = 1;
    }
    return true;
  }

  void close() {
    if (sws_ != nullptr) sws_freeContext(sws_);
    sws_ = nullptr;
    if (frame_ != nullptr) av_frame_free(&frame_);
    frame_ = nullptr;
    if (packet_ != nullptr) av_packet_free(&packet_);
    packet_ = nullptr;
    if (codec_ != nullptr) avcodec_free_context(&codec_);
    codec_ = nullptr;
    if (format_ != nullptr) avformat_close_input(&format_);
    format_ = nullptr;
    stream_ = nullptr;
    video_stream_ = -1;
    width_ = height_ = 0;
    duration_ = 0.0;
    frame_time_ = -1e9;
    last_query_ = -1e9;
    fallback_frames_ = 0;
    have_image_ = false;
    eof_ = false;
    draining_ = false;
  }

  [[nodiscard]] bool is_open() const { return format_ != nullptr && codec_ != nullptr; }
  [[nodiscard]] int width() const { return width_; }
  [[nodiscard]] int height() const { return height_; }
  [[nodiscard]] double duration() const { return duration_; }

  bool seek(double target) {
    if (!is_open()) {
      return false;
    }
    const double clamped = std::max(0.0, target);
    const std::int64_t timestamp =
        static_cast<std::int64_t>(clamped / std::max(1e-9, av_q2d(stream_->time_base)));
    if (av_seek_frame(format_, video_stream_, timestamp, AVSEEK_FLAG_BACKWARD) < 0) {
      // Some Bink variants do not seek; restart from the first packet.
      av_seek_frame(format_, video_stream_, 0, AVSEEK_FLAG_BACKWARD);
      frame_time_ = -1e9;
    }
    avcodec_flush_buffers(codec_);
    av_packet_unref(packet_);
    av_frame_unref(frame_);
    draining_ = false;
    eof_ = false;
    have_image_ = false;
    frame_time_ = -1e9;
    fallback_frames_ = 0;
    return true;
  }

  // Decode the frame at or just before ``t`` seconds into an RGBA buffer.
  bool image_at(double t, std::vector<std::uint8_t>& out_rgba, int& out_width,
                int& out_height) {
    if (!is_open() || rgba_.empty()) {
      return false;
    }
    if (!have_image_ || t < last_query_ - 0.05 || t > frame_time_ + 2.0 ||
        t + 1.0 < frame_time_) {
      seek(std::max(0.0, t - 0.001));
    }
    last_query_ = t;
    while ((!have_image_ || frame_time_ < t - 1e-4) && !eof_) {
      if (!decode_next()) {
        break;
      }
    }
    if (!have_image_) {
      return false;
    }
    out_rgba = rgba_;
    out_width = width_;
    out_height = height_;
    return true;
  }

 private:
  bool decode_next() {
    if (!is_open() || eof_) {
      return false;
    }
    for (;;) {
      if (!draining_) {
        const int read = av_read_frame(format_, packet_);
        if (read < 0) {
          draining_ = true;
          avcodec_send_packet(codec_, nullptr);
        } else if (packet_->stream_index == video_stream_) {
          const int sent = avcodec_send_packet(codec_, packet_);
          av_packet_unref(packet_);
          if (sent < 0) {
            continue;
          }
          // fall through to receive below
        } else {
          av_packet_unref(packet_);
          continue;
        }
      }
      const int received = avcodec_receive_frame(codec_, frame_);
      if (received == AVERROR(EAGAIN)) {
        if (draining_) {
          eof_ = true;
          return false;
        }
        continue;
      }
      if (received == AVERROR_EOF) {
        eof_ = true;
        return false;
      }
      if (received < 0) {
        eof_ = true;
        return false;
      }
      std::uint8_t* destination[4] = {rgba_.data(), nullptr, nullptr, nullptr};
      int strides[4] = {width_ * 4, 0, 0, 0};
      sws_scale(sws_, frame_->data, frame_->linesize, 0, height_, destination, strides);
      const std::int64_t raw_pts = frame_->best_effort_timestamp;
      if (raw_pts != AV_NOPTS_VALUE) {
        frame_time_ = static_cast<double>(raw_pts) * av_q2d(stream_->time_base);
      } else {
        frame_time_ = static_cast<double>(fallback_frames_) *
                      static_cast<double>(fps_denominator_) /
                      static_cast<double>(fps_numerator_);
      }
      ++fallback_frames_;
      have_image_ = true;
      av_frame_unref(frame_);
      return true;
    }
  }

  AVFormatContext* format_ = nullptr;
  AVCodecContext* codec_ = nullptr;
  const AVCodec* codec_def_ = nullptr;
  AVStream* stream_ = nullptr;
  SwsContext* sws_ = nullptr;
  AVFrame* frame_ = nullptr;
  AVPacket* packet_ = nullptr;
  int video_stream_ = -1;
  int width_ = 0;
  int height_ = 0;
  double duration_ = 0.0;
  double frame_time_ = -1e9;
  double last_query_ = -1e9;
  int fallback_frames_ = 0;
  int fps_numerator_ = 30;
  int fps_denominator_ = 1;
  bool have_image_ = false;
  bool eof_ = false;
  bool draining_ = false;
  std::vector<std::uint8_t> rgba_;
};

/// Decode the complete Bink audio track to interleaved stereo S16 PCM at
/// ``out_rate``.  Returns an empty buffer when the movie has no audio.
[[nodiscard]] std::vector<std::int16_t> decode_bink_audio(const std::filesystem::path& path,
                                                          int out_rate = 48000);


[[nodiscard]] double bink_movie_duration(const std::filesystem::path& root,
                                         const std::string& movie_name);

struct CutMovieSelection {
  std::string movie;
  double start = 0.0;
};

/// The last PlayMovie track whose interval covers cut time ``t`` and whose
/// movie has not finished yet (later Start overrides an earlier movie, the
/// engine reuses the same player).
[[nodiscard]] std::optional<CutMovieSelection> active_cut_movie(
    const dao::world::CutScene& scene, double t, const std::filesystem::path& root);

}  // namespace dao::viewer
#endif
