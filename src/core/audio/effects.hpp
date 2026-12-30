#pragma once

#include <core/base/error.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace b_music_base_ncm::audio {

enum class EffectFileKind { Parameters = 1, ImpulseResponse = 2 };

struct EffectFile {
  EffectFileKind kind = EffectFileKind::Parameters;
  std::vector<std::uint8_t> data;
};

struct ToneBand {
  int curve = 1;
  double gain = 0.0;
  double frequency = 1000.0;
  double q = 1.0;
};

struct ParametricBand {
  int type = 1;
  double gain = 0.0;
  double frequency = 80.0;
  double q = 1.0;
};

struct ShelfSettings {
  double bass = 0.0;
  double treble = 0.0;
};

struct StereoSettings {
  double presence = 0.0;
  double width = 0.0;
  bool phase_shaper = false;
  int ambience = 0;
};

struct ReverbSettings {
  bool early = false;
  int pattern = 0;
  double room_size = 0.0;
  double stereo_delay = 0.0;
  double pre_delay = 25.0;
  double decay = 1.5;
  double hf_damping = 2.0;
  double density = 60.0;
  double room_shape = 50.0;
  double diffusion = 60.0;
  double width = 150.0;
  double dry_level = 0.0;
  double early_level = -23.0;
  double late_level = -20.0;
  std::vector<ToneBand> tone;
};

struct ParametricSettings {
  double gain = 0.0;
  std::vector<ParametricBand> bands;
};

struct CompressorSettings {
  double threshold = -18.0;
  double ratio = 4.0;
  double attack = 0.05;
  double release = 0.1;
  double range = -5.0;
  double pre_gain = 0.0;
  double post_gain = 0.0;
};

struct LimiterSettings {
  double threshold = -18.0;
  double attack = 0.05;
  double release = 0.1;
  double output_gain = 0.0;
};

struct DelaySettings {
  double milliseconds = 0.0;
  double feedback = 0.0;
  double dry = 0.0;
  double wet = 0.0;
};

struct ImpulseSettings {
  int sample_rate = 44100;
  std::vector<float> left;
  std::vector<float> right;
};

struct EffectPreset {
  std::optional<std::array<double, 10>> equalizer;
  std::optional<ShelfSettings> shelves;
  std::optional<ParametricSettings> parametric;
  std::optional<StereoSettings> stereo;
  std::optional<ReverbSettings> reverb;
  std::optional<CompressorSettings> compressor;
  std::optional<LimiterSettings> limiter;
  std::optional<DelaySettings> delay;
  std::optional<ImpulseSettings> impulse;
  std::optional<double> rotation_seconds;
};

enum class MasterPreference { Bass, Treble, Vocal, Vibe, Live };

struct EmotionEffect {
  int emotion = 0;
  std::string parameters;
};

Result<std::string>
compose_master_effect(std::string_view song_json, std::string_view base_json,
                      std::string_view options_json,
                      std::span<const MasterPreference> preferences,
                      bool spatial);
Result<std::string> extract_emotion_presets(std::string_view script);
Result<EmotionEffect> compose_emotion_effect(std::string_view song_json,
                                             std::string_view presets_json,
                                             bool spatial);
Result<EffectFile> decode_effect_file(std::span<const std::uint8_t> data);
Result<EffectPreset> parse_effect_parameters(std::string_view json,
                                             std::string_view style = {});
Result<EffectPreset> parse_effect_impulse(std::span<const std::uint8_t> wav);
Result<EffectPreset> load_effect_preset(std::span<const std::uint8_t> data,
                                        std::string_view style = {});

class EffectStage {
public:
  virtual ~EffectStage() = default;
  virtual void process(std::span<float> stereo) = 0;
  virtual std::size_t latency() const { return 0; }
};

class EffectChain {
public:
  void configure(const EffectPreset &preset, int sample_rate);
  void process(std::span<float> stereo);
  std::size_t latency() const;
  bool active() const { return !stages_.empty(); }

private:
  std::vector<std::unique_ptr<EffectStage>> stages_;
};

}
