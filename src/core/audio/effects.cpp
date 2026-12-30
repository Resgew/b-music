#include <core/audio/effects.hpp>
#include <core/audio/head_response.hpp>
#include <core/client/json_helpers.hpp>

#include <zlib.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <complex>
#include <cstring>
#include <numbers>
#include <numeric>
#include <string>

namespace b_music_base_ncm::audio {

using namespace b_music_base_ncm::detail;

namespace {

constexpr double kPi = std::numbers::pi;
constexpr double kButterworth = 0.70710678118654752;

double from_db(double value) { return std::pow(10.0, value / 20.0); }

std::uint32_t read_u32(const std::uint8_t *p) {
  return static_cast<std::uint32_t>(p[0]) |
         static_cast<std::uint32_t>(p[1]) << 8 |
         static_cast<std::uint32_t>(p[2]) << 16 |
         static_cast<std::uint32_t>(p[3]) << 24;
}

std::uint16_t read_u16(const std::uint8_t *p) {
  return static_cast<std::uint16_t>(p[0] | p[1] << 8);
}

Result<std::vector<std::uint8_t>>
raw_inflate(std::span<const std::uint8_t> data) {
  constexpr std::size_t kLimit = 64u << 20;
  z_stream zs{};
  if (inflateInit2(&zs, -15) != Z_OK) {
    return make_error(Errc::CompressionFailure, "inflateInit2 failed");
  }
  zs.next_in =
      const_cast<Bytef *>(reinterpret_cast<const Bytef *>(data.data()));
  zs.avail_in = static_cast<uInt>(data.size());
  std::vector<std::uint8_t> out;
  std::array<std::uint8_t, 16384> chunk{};
  int ret = Z_OK;
  while (ret != Z_STREAM_END) {
    zs.next_out = reinterpret_cast<Bytef *>(chunk.data());
    zs.avail_out = static_cast<uInt>(chunk.size());
    ret = inflate(&zs, Z_NO_FLUSH);
    if ((ret != Z_OK && ret != Z_STREAM_END) || out.size() > kLimit) {
      inflateEnd(&zs);
      return make_error(Errc::CompressionFailure, "inflate failed");
    }
    out.insert(out.end(), chunk.begin(), chunk.end() - zs.avail_out);
  }
  inflateEnd(&zs);
  return out;
}

struct Biquad {
  double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
  std::array<double, 2> s1{}, s2{};

  float run(float x, int c) {
    const double y = b0 * x + s1[c];
    s1[c] = b1 * x - a1 * y + s2[c];
    s2[c] = b2 * x - a2 * y;
    return static_cast<float>(y);
  }

  void set(double nb0, double nb1, double nb2, double na0, double na1,
           double na2) {
    b0 = nb0 / na0;
    b1 = nb1 / na0;
    b2 = nb2 / na0;
    a1 = na1 / na0;
    a2 = na2 / na0;
  }
};

enum class Shape {
  LowPass,
  HighPass,
  BandPass,
  Notch,
  LowShelf,
  HighShelf,
  Peak,
};

Biquad make_biquad(Shape shape, double frequency, double gain, double q,
                   int rate) {
  Biquad f;
  const double w = 2.0 * kPi * std::clamp(frequency, 1.0, rate * 0.49) / rate;
  const double c = std::cos(w);
  const double alpha = std::sin(w) / (2.0 * std::max(q, 0.01));
  const double a = std::pow(10.0, gain / 40.0);
  const double s = 2.0 * std::sqrt(a) * alpha;
  switch (shape) {
  case Shape::LowPass:
    f.set((1 - c) / 2, 1 - c, (1 - c) / 2, 1 + alpha, -2 * c, 1 - alpha);
    break;
  case Shape::HighPass:
    f.set((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + alpha, -2 * c, 1 - alpha);
    break;
  case Shape::BandPass:
    f.set(alpha, 0, -alpha, 1 + alpha, -2 * c, 1 - alpha);
    break;
  case Shape::Notch:
    f.set(1, -2 * c, 1, 1 + alpha, -2 * c, 1 - alpha);
    break;
  case Shape::LowShelf:
    f.set(a * ((a + 1) - (a - 1) * c + s), 2 * a * ((a - 1) - (a + 1) * c),
          a * ((a + 1) - (a - 1) * c - s), (a + 1) + (a - 1) * c + s,
          -2 * ((a - 1) + (a + 1) * c), (a + 1) + (a - 1) * c - s);
    break;
  case Shape::HighShelf:
    f.set(a * ((a + 1) + (a - 1) * c + s), -2 * a * ((a - 1) + (a + 1) * c),
          a * ((a + 1) + (a - 1) * c - s), (a + 1) - (a - 1) * c + s,
          2 * ((a - 1) - (a + 1) * c), (a + 1) - (a - 1) * c - s);
    break;
  case Shape::Peak:
    f.set(1 + alpha * a, -2 * c, 1 - alpha * a, 1 + alpha / a, -2 * c,
          1 - alpha / a);
    break;
  }
  return f;
}

class FilterStage final : public EffectStage {
public:
  FilterStage(std::vector<Biquad> filters, double gain_db)
      : filters_(std::move(filters)),
        gain_(static_cast<float>(from_db(gain_db))) {}

  void process(std::span<float> stereo) override {
    for (std::size_t i = 0; i + 1 < stereo.size(); i += 2) {
      for (int c = 0; c < 2; ++c) {
        float v = stereo[i + c];
        for (auto &f : filters_) {
          v = f.run(v, c);
        }
        stereo[i + c] = v * gain_;
      }
    }
  }

private:
  std::vector<Biquad> filters_;
  float gain_;
};

class CompressorStage final : public EffectStage {
public:
  CompressorStage(const CompressorSettings &s, int rate)
      : slope_(1.0 - 1.0 / std::max(s.ratio, 1.0)), threshold_(s.threshold),
        range_(-std::abs(s.range)), pre_(from_db(s.pre_gain)),
        post_(s.post_gain), level_step_(1.0 - std::exp(-44100.0 / 1024 / rate)),
        attack_(coefficient(s.attack, rate)),
        release_(coefficient(s.release, rate)) {}

  void process(std::span<float> stereo) override {
    for (std::size_t i = 0; i + 1 < stereo.size(); i += 2) {
      const double l = stereo[i] * pre_;
      const double r = stereo[i + 1] * pre_;
      const std::array<double, 2> power{l * l, r * r};
      double peak = 0.0;
      for (int c = 0; c < 2; ++c) {
        level_[c] += (power[c] - level_[c]) * level_step_;
        peak = std::max(peak, level_[c]);
      }
      const double over = 10.0 * std::log10(peak + 1e-15) - threshold_;
      const double target = std::max(range_, -std::max(over, 0.0) * slope_);
      gain_ = target + (gain_ - target) * (target < gain_ ? attack_ : release_);
      const double g = from_db(gain_ + post_);
      stereo[i] = static_cast<float>(l * g);
      stereo[i + 1] = static_cast<float>(r * g);
    }
  }

private:
  static double coefficient(double seconds, int rate) {
    return std::exp(-std::log(9.0) / (std::max(seconds, 1e-5) * rate));
  }

  double slope_, threshold_, range_, pre_, post_, level_step_, attack_,
      release_;
  std::array<double, 2> level_{};
  double gain_ = 0.0;
};

class LimiterStage final : public EffectStage {
public:
  LimiterStage(const LimiterSettings &s, int rate)
      : threshold_(from_db(s.threshold)), output_(from_db(s.output_gain)),
        look_(std::max<std::size_t>(
            1, static_cast<std::size_t>(std::max(s.attack, 0.0) * rate))),
        release_(1.0 / std::max(1.0, s.release * rate)), audio_(look_ * 2),
        envelope_(look_, 1.0) {}

  void process(std::span<float> stereo) override {
    for (std::size_t i = 0; i + 1 < stereo.size(); i += 2) {
      const double peak =
          std::max(std::abs(stereo[i]), std::abs(stereo[i + 1]));
      const double need = peak > threshold_ ? threshold_ / peak : 1.0;
      const double next = std::min(1.0, last_ + release_ * depth_);
      const std::size_t at = position_;
      const double gain = envelope_[at];
      const float l = audio_[at * 2];
      const float r = audio_[at * 2 + 1];
      audio_[at * 2] = stereo[i];
      audio_[at * 2 + 1] = stereo[i + 1];
      last_ = std::min(need, next);
      envelope_[at] = last_;
      if (need < next) {
        depth_ = 1.0 - need;
        const double slope =
            std::max(gain - need, 0.0) / static_cast<double>(look_);
        double ramp = need;
        for (std::size_t k = 1, from = at; k < look_; ++k) {
          from = (from == 0 ? look_ : from) - 1;
          ramp += slope;
          envelope_[from] = std::min(envelope_[from], ramp);
        }
      }
      position_ = (position_ + 1) % look_;
      stereo[i] = static_cast<float>(l * gain * output_);
      stereo[i + 1] = static_cast<float>(r * gain * output_);
    }
  }

  std::size_t latency() const override { return look_; }

private:
  double threshold_, output_;
  std::size_t look_;
  double release_;
  std::vector<float> audio_;
  std::vector<double> envelope_;
  std::size_t position_ = 0;
  double last_ = 1.0;
  double depth_ = 0.0;
};

class DelayStage final : public EffectStage {
public:
  DelayStage(const DelaySettings &s, int rate)
      : line_(2 * std::max<std::size_t>(
                      1, static_cast<std::size_t>(
                             std::clamp(s.milliseconds, 0.0, 5000.0) * rate /
                             1000.0))),
        feedback_(static_cast<float>(std::clamp(s.feedback, 0.0, 0.95))),
        dry_(static_cast<float>(from_db(s.dry))),
        wet_(static_cast<float>(from_db(s.wet))) {}

  void process(std::span<float> stereo) override {
    for (float &v : stereo) {
      const float old = line_[position_];
      line_[position_] = v + old * feedback_;
      position_ = (position_ + 1) % line_.size();
      v = v * dry_ + old * wet_;
    }
  }

private:
  std::vector<float> line_;
  std::size_t position_ = 0;
  float feedback_, dry_, wet_;
};

using Complex = std::complex<float>;

class Fourier {
public:
  explicit Fourier(std::size_t size) : size_(size), twiddle_(size / 2) {
    for (std::size_t i = 0; i < size / 2; ++i) {
      const double a = -2.0 * kPi * static_cast<double>(i) / size;
      twiddle_[i] = Complex(static_cast<float>(std::cos(a)),
                            static_cast<float>(std::sin(a)));
    }
  }

  void run(std::vector<Complex> &v, bool inverse) const {
    for (std::size_t i = 1, j = 0; i < size_; ++i) {
      std::size_t bit = size_ >> 1;
      for (; j & bit; bit >>= 1) {
        j ^= bit;
      }
      j ^= bit;
      if (i < j) {
        std::swap(v[i], v[j]);
      }
    }
    for (std::size_t len = 2; len <= size_; len <<= 1) {
      const std::size_t half = len / 2;
      const std::size_t stride = size_ / len;
      for (std::size_t i = 0; i < size_; i += len) {
        for (std::size_t k = 0; k < half; ++k) {
          const Complex t = twiddle_[k * stride];
          const float ti = inverse ? -t.imag() : t.imag();
          const Complex a = v[i + k];
          const Complex b = v[i + k + half];
          const Complex m(b.real() * t.real() - b.imag() * ti,
                          b.real() * ti + b.imag() * t.real());
          v[i + k] = a + m;
          v[i + k + half] = a - m;
        }
      }
    }
  }

private:
  std::size_t size_;
  std::vector<Complex> twiddle_;
};

std::vector<float> resample(const std::vector<float> &in, int from, int to) {
  if (from == to || from <= 0 || in.empty()) {
    return in;
  }
  const double ratio = static_cast<double>(to) / from;
  const double cutoff = std::min(1.0, ratio);
  std::vector<float> out(static_cast<std::size_t>(
      std::ceil(static_cast<double>(in.size()) * ratio)));
  constexpr double kRadius = 24.0;
  for (std::size_t i = 0; i < out.size(); ++i) {
    const double at = static_cast<double>(i) / ratio;
    const double reach = kRadius / cutoff;
    const auto lo = static_cast<std::ptrdiff_t>(std::ceil(at - reach));
    const auto hi = static_cast<std::ptrdiff_t>(std::floor(at + reach));
    double sum = 0.0;
    for (std::ptrdiff_t k = std::max<std::ptrdiff_t>(lo, 0);
         k <= std::min<std::ptrdiff_t>(
                  hi, static_cast<std::ptrdiff_t>(in.size()) - 1);
         ++k) {
      const double d = at - static_cast<double>(k);
      const double x = d * cutoff * kPi;
      const double sinc = std::abs(x) < 1e-9 ? 1.0 : std::sin(x) / x;
      const double window = 0.5 + 0.5 * std::cos(kPi * d / reach);
      sum += in[static_cast<std::size_t>(k)] * sinc * window * cutoff;
    }
    out[i] = static_cast<float>(sum / ratio);
  }
  return out;
}

class ConvolutionStage final : public EffectStage {
public:
  static constexpr std::size_t kBlock = 512;

  ConvolutionStage(const ImpulseSettings &s, int rate)
      : fourier_(kBlock * 2), input_(kBlock * 2), output_(kBlock),
        sum_(kBlock * 2) {
    auto source_left = s.left;
    auto source_right = s.right;
    if (s.sample_rate != rate) {
      constexpr int kLead = 48;
      source_left.insert(source_left.begin(), kLead, 0.0f);
      source_right.insert(source_right.begin(), kLead, 0.0f);
      source_left.insert(source_left.end(), kLead, 0.0f);
      source_right.insert(source_right.end(), kLead, 0.0f);
      lead_ = static_cast<std::size_t>(
          std::lround(static_cast<double>(kLead) * rate / s.sample_rate));
    }
    const auto left = resample(source_left, s.sample_rate, rate);
    const auto right = resample(source_right, s.sample_rate, rate);
    const std::size_t length = std::max(left.size(), right.size());
    double energy = 0.0;
    for (const float v : s.left) {
      energy += static_cast<double>(v) * v;
    }
    for (const float v : s.right) {
      energy += static_cast<double>(v) * v;
    }
    const double scale =
        energy > 0.0 ? 1.0 / std::sqrt(energy / 2.0) / (kBlock * 2) : 0.0;
    parts_ = std::max<std::size_t>(1, (length + kBlock - 1) / kBlock);
    for (std::size_t p = 0; p < parts_; ++p) {
      left_.push_back(spectrum(left, p * kBlock, scale));
      right_.push_back(spectrum(right, p * kBlock, scale));
    }
    history_.assign(parts_, std::vector<Complex>(kBlock * 2));
  }

  void process(std::span<float> stereo) override {
    for (std::size_t i = 0; i + 1 < stereo.size(); i += 2) {
      input_[kBlock + position_] = Complex(stereo[i], stereo[i + 1]);
      stereo[i] = output_[position_].real();
      stereo[i + 1] = output_[position_].imag();
      if (++position_ == kBlock) {
        position_ = 0;
        advance();
      }
    }
  }

  std::size_t latency() const override { return kBlock + lead_; }

private:
  std::vector<Complex> spectrum(const std::vector<float> &h, std::size_t from,
                                double scale) const {
    std::vector<Complex> v(kBlock * 2);
    for (std::size_t i = 0; i < kBlock && from + i < h.size(); ++i) {
      v[i] = Complex(static_cast<float>(h[from + i] * scale), 0.0f);
    }
    fourier_.run(v, false);
    return v;
  }

  void advance() {
    constexpr std::size_t kSize = kBlock * 2;
    head_ = (head_ + parts_ - 1) % parts_;
    history_[head_] = input_;
    fourier_.run(history_[head_], false);
    auto &sum = sum_;
    std::fill(sum.begin(), sum.end(), Complex{});
    for (std::size_t p = 0; p < parts_; ++p) {
      const auto &x = history_[(head_ + p) % parts_];
      const auto &hl = left_[p];
      const auto &hr = right_[p];
      for (std::size_t k = 0; k < kSize; ++k) {
        const Complex a = x[k];
        const Complex b = std::conj(x[(kSize - k) % kSize]);
        const Complex l = (a + b) * 0.5f;
        const Complex d = (a - b) * 0.5f;
        sum[k] +=
            Complex(l.real() * hl[k].real() - l.imag() * hl[k].imag() +
                        d.real() * hr[k].real() - d.imag() * hr[k].imag(),
                    l.real() * hl[k].imag() + l.imag() * hl[k].real() +
                        d.real() * hr[k].imag() + d.imag() * hr[k].real());
      }
    }
    fourier_.run(sum, true);
    std::copy(sum.begin() + kBlock, sum.end(), output_.begin());
    std::copy(input_.begin() + kBlock, input_.end(), input_.begin());
  }

  Fourier fourier_;
  std::size_t parts_ = 1;
  std::size_t lead_ = 0;
  std::size_t head_ = 0;
  std::size_t position_ = 0;
  std::vector<std::vector<Complex>> left_, right_, history_;
  std::vector<Complex> input_, output_, sum_;
};

class RotationStage final : public EffectStage {
public:
  RotationStage(double seconds, int rate)
      : step_(360.0 * kBlock / (std::max(seconds, 1.0) * rate)) {
    for (int a = 0; a < kHeadAngles; ++a) {
      for (int e = 0; e < 2; ++e) {
        std::vector<float> h(kHeadTaps);
        for (int i = 0; i < kHeadTaps; ++i) {
          h[i] = static_cast<float>(kHeadResponse[(a * kHeadTaps + i) * 2 + e] /
                                    32768.0 * kLevel);
        }
        (e == 0 ? far_ : near_).push_back(resample(h, 44100, rate));
      }
    }
    taps_ = far_[0].size();
    history_.assign(4 * taps_, 0.0f);
    blend(0.0, now_left_, now_right_);
    prepare();
  }

  void process(std::span<float> stereo) override {
    const auto &side = near_[kHeadAngles / 2];
    for (std::size_t i = 0; i + 1 < stereo.size(); i += 2) {
      const float m = (stereo[i] + stereo[i + 1]) * 0.70710678f;
      const float s = (stereo[i] - stereo[i + 1]) * 0.70710678f;
      cursor_ = (cursor_ + taps_ - 1) % taps_;
      float *mid = history_.data();
      float *dif = history_.data() + 2 * taps_;
      mid[cursor_] = mid[cursor_ + taps_] = m;
      dif[cursor_] = dif[cursor_ + taps_] = s;
      float l = 0.0f, r = 0.0f, ln = 0.0f, rn = 0.0f, w = 0.0f;
      for (std::size_t k = 0; k < taps_; ++k) {
        const float v = mid[cursor_ + k];
        l += v * now_left_[k];
        r += v * now_right_[k];
        ln += v * next_left_[k];
        rn += v * next_right_[k];
        w += dif[cursor_ + k] * side[k];
      }
      const float t = static_cast<float>(count_) / kBlock;
      stereo[i] = l + (ln - l) * t + w;
      stereo[i + 1] = r + (rn - r) * t - w;
      if (++count_ == kBlock) {
        count_ = 0;
        now_left_.swap(next_left_);
        now_right_.swap(next_right_);
        prepare();
      }
    }
  }

private:
  static constexpr int kBlock = 256;
  static constexpr double kLevel = 1.0;

  void prepare() {
    angle_ = std::fmod(angle_ + step_, 360.0);
    blend(angle_, next_left_, next_right_);
  }

  void blend(double angle, std::vector<float> &left,
             std::vector<float> &right) const {
    const bool mirrored = angle >= 180.0;
    const double at = (mirrored ? 360.0 - angle : angle) / 5.0;
    const int lo = std::clamp(static_cast<int>(at), 0, kHeadAngles - 2);
    const float f = static_cast<float>(at - lo);
    const auto mix = [&](const std::vector<std::vector<float>> &table,
                         std::vector<float> &out) {
      out.resize(taps_);
      for (std::size_t k = 0; k < taps_; ++k) {
        out[k] = table[lo][k] + (table[lo + 1][k] - table[lo][k]) * f;
      }
    };
    mix(mirrored ? near_ : far_, left);
    mix(mirrored ? far_ : near_, right);
  }

  double step_;
  double angle_ = 0.0;
  std::size_t taps_ = 0;
  std::size_t cursor_ = 0;
  int count_ = 0;
  std::vector<std::vector<float>> far_, near_;
  std::vector<float> history_;
  std::vector<float> now_left_, now_right_, next_left_, next_right_;
};

double interpolate(std::span<const std::pair<double, double>> points,
                   double x) {
  if (x <= points.front().first) {
    return points.front().second;
  }
  for (std::size_t i = 1; i < points.size(); ++i) {
    if (x <= points[i].first) {
      const auto &[x0, y0] = points[i - 1];
      const auto &[x1, y1] = points[i];
      return y0 + (y1 - y0) * (x - x0) / (x1 - x0);
    }
  }
  return points.back().second;
}

class LateReverb {
public:
  static constexpr std::size_t kLines = 16;

  LateReverb(const ReverbSettings &s, int rate) : rate_(rate) {
    static constexpr std::array<double, kLines> kLengths{
        23.3, 25.9, 28.7, 31.3, 34.1, 37.3, 40.1, 43.7,
        46.1, 49.9, 53.3, 56.9, 60.1, 63.7, 67.3, 71.9};
    static constexpr std::array<std::pair<double, double>, 4> kWidth{
        {{0.0, 0.0}, {120.0, 0.355}, {150.0, 0.513}, {180.0, 1.0}}};
    static constexpr std::array<std::pair<double, double>, 4> kDensity{
        {{0.0, 5.9}, {40.0, 0.9}, {60.0, 0.0}, {100.0, -2.6}}};
    const double scale = 0.55 + 0.45 * s.density / 60.0;
    const double decay = std::max(s.decay, 0.1);
    const double excess =
        0.66 * std::pow(std::max(s.hf_damping - 1.0, 0.0), 1.58);
    double loss = 0.0;
    for (std::size_t i = 0; i < kLines; ++i) {
      const auto length = static_cast<std::size_t>(
          std::max(8.0, kLengths[i] * scale * rate / 1000.0));
      lines_[i].assign(length | 1, 0.0f);
      const double passes = 60.0 * static_cast<double>(length) / rate / decay;
      const double g = from_db(-passes);
      gain_[i] = static_cast<float>(g);
      pole_[i] = static_cast<float>(solve_pole(passes * excess));
      loss += (1.0 - g * g) / kLines;
    }
    pre_.assign(std::max<std::size_t>(
                    1, static_cast<std::size_t>(std::max(s.pre_delay, 0.0) *
                                                rate / 1000.0)),
                0.0f);
    static constexpr std::array<double, 4> kDiffusers{12.1, 8.3, 5.9, 3.7};
    for (std::size_t i = 0; i < kDiffusers.size(); ++i) {
      diffusers_[i].assign(
          static_cast<std::size_t>(kDiffusers[i] * rate / 1000.0) | 1, 0.0f);
    }
    diffusion_ = static_cast<float>(
        0.35 + 0.35 * std::clamp(s.diffusion, 0.0, 100.0) / 100.0);
    const double side = interpolate(kWidth, s.width);
    const double norm = std::sqrt(1.0 + side * side);
    mid_ = static_cast<float>(1.0 / norm);
    side_ = static_cast<float>(side / norm);
    const double target =
        10.0 * std::log10(decay) - 9.4 + interpolate(kDensity, s.density);
    level_ =
        static_cast<float>(from_db(target + kCalibration) * std::sqrt(loss));
  }

  std::array<float, 2> run(float x) {
    std::swap(x, pre_[pre_at_]);
    pre_at_ = (pre_at_ + 1) % pre_.size();
    for (std::size_t i = 0; i < diffusers_.size(); ++i) {
      auto &line = diffusers_[i];
      const float old = line[diffuser_at_[i]];
      const float in = x - old * diffusion_;
      line[diffuser_at_[i]] = in;
      diffuser_at_[i] = (diffuser_at_[i] + 1) % line.size();
      x = old + in * diffusion_;
    }
    std::array<float, kLines> v;
    float a = 0.0f, b = 0.0f;
    for (std::size_t i = 0; i < kLines; ++i) {
      const float raw = lines_[i][at_[i]] * gain_[i];
      low_[i] = raw + (low_[i] - raw) * pole_[i];
      v[i] = low_[i];
      a += (i & 1) ? -v[i] : v[i];
      b += (i & 2) ? -v[i] : v[i];
    }
    for (std::size_t h = 1; h < kLines; h *= 2) {
      for (std::size_t i = 0; i < kLines; i += h * 2) {
        for (std::size_t j = i; j < i + h; ++j) {
          const float p = v[j];
          const float q = v[j + h];
          v[j] = p + q;
          v[j + h] = p - q;
        }
      }
    }
    for (std::size_t i = 0; i < kLines; ++i) {
      lines_[i][at_[i]] = v[i] * 0.25f + ((i & 4) ? -x : x);
      at_[i] = (at_[i] + 1) % lines_[i].size();
    }
    const float m = a * mid_ * level_;
    const float s = b * side_ * level_;
    return {m + s, m - s};
  }

private:
  static constexpr double kCalibration = 0.0;

  double solve_pole(double loss) const {
    const double c =
        std::cos(2.0 * kPi * std::min(10000.0, rate_ * 0.45) / rate_);
    double lo = 0.0, hi = 0.999;
    for (int i = 0; i < 40; ++i) {
      const double p = (lo + hi) / 2.0;
      const double g =
          -10.0 * std::log10((1 - p) * (1 - p) / (1 - 2 * p * c + p * p));
      (g < loss ? lo : hi) = p;
    }
    return lo;
  }

  int rate_;
  std::array<std::vector<float>, kLines> lines_;
  std::array<std::size_t, kLines> at_{};
  std::array<float, kLines> gain_{}, pole_{}, low_{};
  std::vector<float> pre_;
  std::size_t pre_at_ = 0;
  std::array<std::vector<float>, 4> diffusers_;
  std::array<std::size_t, 4> diffuser_at_{};
  float diffusion_ = 0.5f;
  float mid_ = 1.0f, side_ = 0.0f, level_ = 1.0f;
};

class EarlyReflections {
public:
  EarlyReflections(const ReverbSettings &s, int rate) {
    constexpr int kTaps = 24;
    const double span = 90.0 + 0.6 * s.room_size;
    const double start = 24.0 + 0.09 * s.room_size + 0.1 * s.stereo_delay;
    std::uint32_t seed =
        0x9E3779B9u * static_cast<std::uint32_t>(s.pattern + 1);
    const auto next = [&seed] {
      seed ^= seed << 13;
      seed ^= seed >> 17;
      seed ^= seed << 5;
      return static_cast<double>(seed) / 4294967296.0;
    };
    for (int c = 0; c < 2; ++c) {
      double energy = 0.0;
      for (int i = 0; i < kTaps; ++i) {
        const double at = (i + next() * 0.9) / kTaps;
        const double g = from_db(-18.0 * at) * (next() < 0.5 ? -1.0 : 1.0);
        taps_[c].push_back(
            {static_cast<std::size_t>((start + at * span) * rate / 1000.0),
             static_cast<float>(g)});
        energy += g * g;
      }
      const float norm = static_cast<float>(from_db(2.0) / std::sqrt(energy));
      for (auto &t : taps_[c]) {
        t.gain *= norm;
        size_ = std::max(size_, t.delay + 1);
      }
    }
    line_.assign(size_, 0.0f);
  }

  std::array<float, 2> run(float x) {
    line_[at_] = x;
    std::array<float, 2> out{};
    for (int c = 0; c < 2; ++c) {
      for (const auto &t : taps_[c]) {
        const std::size_t k =
            at_ >= t.delay ? at_ - t.delay : at_ + size_ - t.delay;
        out[c] += line_[k] * t.gain;
      }
    }
    at_ = (at_ + 1) % size_;
    return out;
  }

private:
  struct Tap {
    std::size_t delay = 0;
    float gain = 0.0f;
  };
  std::array<std::vector<Tap>, 2> taps_;
  std::vector<float> line_;
  std::size_t size_ = 1;
  std::size_t at_ = 0;
};

class ReverbStage final : public EffectStage {
public:
  ReverbStage(const ReverbSettings &s, int rate)
      : late_(s, rate), dry_(static_cast<float>(from_db(s.dry_level))),
        early_gain_(static_cast<float>(from_db(s.early_level))),
        late_gain_(static_cast<float>(from_db(s.late_level))) {
    if (s.early) {
      early_.emplace(s, rate);
    }
    for (const auto &t : s.tone) {
      const Shape shape = t.curve == 0   ? Shape::LowShelf
                          : t.curve == 2 ? Shape::HighShelf
                                         : Shape::Peak;
      tone_.push_back(make_biquad(shape, t.frequency, t.gain, t.q, rate));
    }
  }

  void process(std::span<float> stereo) override {
    for (std::size_t i = 0; i + 1 < stereo.size(); i += 2) {
      float x = (stereo[i] + stereo[i + 1]) * 0.5f;
      for (auto &f : tone_) {
        x = f.run(x, 0);
      }
      const auto late = late_.run(x);
      std::array<float, 2> early{};
      if (early_) {
        early = early_->run(x);
      }
      for (int c = 0; c < 2; ++c) {
        stereo[i + c] = stereo[i + c] * dry_ + early[c] * early_gain_ +
                        late[c] * late_gain_;
      }
    }
  }

private:
  LateReverb late_;
  std::optional<EarlyReflections> early_;
  std::vector<Biquad> tone_;
  float dry_, early_gain_, late_gain_;
};

class StereoStage final : public EffectStage {
public:
  StereoStage(const StereoSettings &s, int rate)
      : shaper_(s.phase_shaper), width_(static_cast<float>(from_db(s.width))) {
    if (shaper_) {
      static constexpr std::array<double, 4> kPoles{0.98586, 0.95132, 0.80625,
                                                    0.25653};
      for (std::size_t i = 0; i < kPoles.size(); ++i) {
        const double w = -std::log(kPoles[i]) * 44100.0;
        poles_[i] = static_cast<float>(std::exp(-w / rate));
      }
    }
    if (s.ambience >= 1) {
      struct Room {
        double pre_delay, decay, hf_damping, gain, low, high, presence;
      };
      static constexpr std::array<Room, 7> kRooms{
          {{27.0, 0.8, 4.0, -7.8, 0.5, -5.0, 0.0},
           {45.0, 1.8, 6.5, -5.5, 1.5, -2.0, 2.0},
           {20.0, 1.3, 6.5, -0.4, 0.3, -2.0, 1.0},
           {26.0, 1.0, 5.0, -4.6, 1.5, 3.0, 1.5},
           {104.0, 1.1, 5.0, -14.0, 0.0, 3.0, 2.5},
           {16.0, 1.8, 6.5, -6.8, -1.0, -3.0, 2.0},
           {119.0, 4.3, 6.5, -13.2, -1.0, 3.5, 2.0}}};
      const auto index = static_cast<std::size_t>(
          std::min<int>(s.ambience, static_cast<int>(kRooms.size())) - 1);
      const Room &room = kRooms[index];
      if (room.presence > 0.0) {
        presence_ = make_biquad(Shape::Peak, 4000.0,
                                room.presence + 0.6 * s.presence, 1.0, rate);
      }
      room_gain_ = static_cast<float>(from_db(room.gain));
      room_tone_[0] = make_biquad(Shape::LowShelf, 300.0, room.low, 0.7, rate);
      room_tone_[1] =
          make_biquad(Shape::HighShelf, 4000.0, room.high, 0.7, rate);
      ReverbSettings r;
      r.pre_delay = room.pre_delay;
      r.decay = room.decay;
      r.hf_damping = room.hf_damping;
      r.density = 40.0;
      r.diffusion = 80.0;
      r.width = 180.0;
      ambience_.emplace(r, rate);
    }
  }

  void process(std::span<float> stereo) override {
    for (std::size_t i = 0; i + 1 < stereo.size(); i += 2) {
      float m = (stereo[i] + stereo[i + 1]) * 0.5f;
      float s = (stereo[i] - stereo[i + 1]) * 0.5f * width_;
      if (presence_) {
        m = presence_->run(m, 0);
      }
      if (shaper_) {
        m = turn(m, 0) * 1.25893f;
        s = turn(s, 1) * 1.49624f;
      }
      std::array<float, 2> tail{};
      if (ambience_) {
        tail = ambience_->run(room_tone_[1].run(room_tone_[0].run(s, 0), 0) *
                              room_gain_);
      }
      stereo[i] = m + s + tail[0];
      stereo[i + 1] = m - s + tail[1];
    }
  }

private:
  float turn(float x, int c) {
    for (std::size_t k = 0; k < poles_.size(); ++k) {
      const float y = poles_[k] * (x + state_out_[c][k]) - state_in_[c][k];
      state_in_[c][k] = x;
      state_out_[c][k] = y;
      x = y;
    }
    return x;
  }

  bool shaper_;
  float width_;
  float room_gain_ = 1.0f;
  std::array<Biquad, 2> room_tone_{};
  std::array<float, 4> poles_{};
  std::array<std::array<float, 4>, 2> state_in_{}, state_out_{};
  std::optional<Biquad> presence_;
  std::optional<LateReverb> ambience_;
};

const nlohmann::json &child(const nlohmann::json &obj, const char *key) {
  static const nlohmann::json kEmpty = nlohmann::json::object();
  if (!obj.is_object()) {
    return kEmpty;
  }
  const auto it = obj.find(key);
  return it == obj.end() ? kEmpty : *it;
}

bool enabled(const nlohmann::json &obj) { return j_bool(obj, "on", false); }

}

Result<EffectFile> decode_effect_file(std::span<const std::uint8_t> data) {
  if (data.size() < 22 || std::memcmp(data.data(), "NCAE", 4) != 0) {
    return make_error(Errc::InvalidArgument, "Not an effect file");
  }
  const std::size_t payload = read_u32(data.data() + 4);
  const int kind = read_u16(data.data() + 14);
  const std::size_t key_length = data[16];
  if (key_length < 5 || (key_length - 1) % 4 != 0 || payload > data.size() ||
      17 + key_length + payload != data.size()) {
    return make_error(Errc::InvalidArgument, "Broken effect file");
  }
  if (kind != 1 && kind != 2) {
    return make_error(Errc::Unsupported, "Unknown effect file kind");
  }
  const auto blob = data.subspan(17, key_length);
  std::vector<std::uint8_t> key;
  for (std::size_t i = 0; i < blob.size(); ++i) {
    if (i != 4) {
      key.push_back(static_cast<std::uint8_t>(blob[i] ^ blob[4]));
    }
  }
  std::array<std::uint8_t, 256> box{};
  std::iota(box.begin(), box.end(), std::uint8_t{0});
  for (std::size_t i = 0, j = 0; i < 256; ++i) {
    j = (j + box[i] + key[i % key.size()]) & 255;
    std::swap(box[i], box[j]);
  }
  std::vector<std::uint8_t> body(data.begin() + 17 + key_length, data.end());
  for (std::size_t i = 0; i < body.size(); ++i) {
    const std::size_t p = (i + 1) & 255;
    body[i] ^= box[(box[p] + box[(p + box[p]) & 255]) & 255];
  }
  EffectFile out;
  out.kind = static_cast<EffectFileKind>(kind);
  BMN_TRY_ASSIGN(out.data, raw_inflate(body));
  return out;
}

Result<EffectPreset> parse_effect_parameters(std::string_view json,
                                             std::string_view style) {
  const auto document = nlohmann::json::parse(json, nullptr, false);
  if (!document.is_object()) {
    return make_error(Errc::JsonParseError, "Bad effect parameters");
  }
  const std::string name(style);
  const auto &outer = style.empty() ? document : child(document, name.c_str());
  if (!style.empty() && outer.empty()) {
    return make_error(Errc::NotFound, "Effect style not found");
  }
  const bool extended =
      child(outer, "aev2").is_object() && !child(outer, "aev2").empty();
  const auto &root = extended ? child(outer, "aev2") : outer;

  EffectPreset out;
  if (const auto &eq = child(root, "eq"); enabled(eq)) {
    std::array<double, 10> gains{};
    const auto &values = child(eq, "eqs");
    for (std::size_t i = 0;
         values.is_array() && i < gains.size() && i < values.size(); ++i) {
      if (values[i].is_number()) {
        gains[i] = values[i].get<double>();
      }
    }
    out.equalizer = gains;
  }
  if (const auto &bt = child(root, "bt"); enabled(bt)) {
    out.shelves = ShelfSettings{j_double(bt, "bass"), j_double(bt, "treble")};
  }
  if (const auto &se = child(root, "se"); enabled(se)) {
    StereoSettings s;
    s.presence = j_double(se, "presence");
    s.width = j_double(se, "stereoizer");
    s.phase_shaper = j_bool(se, "sshaper");
    s.ambience = j_int(se, "ambience");
    out.stereo = s;
  }
  if (const auto &rotate = child(root, "rotate"); enabled(rotate)) {
    out.rotation_seconds = j_double(rotate, "velocity", 20.0);
  }
  if (const auto &rvb = child(root, "rvb"); enabled(rvb)) {
    ReverbSettings r;
    const auto &er = child(rvb, "er");
    r.early = enabled(er);
    r.pattern = j_int(er, "pattern");
    r.room_size = j_double(er, "rsize");
    r.stereo_delay = j_double(er, "sdelay");
    const auto &late = child(rvb, "rvb");
    r.pre_delay = j_double(late, "pdelay", r.pre_delay);
    r.decay = j_double(late, "dtime", r.decay);
    r.hf_damping = j_double(late, "hfdamping", r.hf_damping);
    r.density = j_double(late, "density", r.density);
    r.room_shape = j_double(late, "rshape", r.room_shape);
    r.diffusion = j_double(late, "diffusion", r.diffusion);
    r.width = j_double(late, "swidth", r.width);
    const auto &levels = child(rvb, "ol");
    r.dry_level = j_double(levels, "dry", r.dry_level);
    r.early_level = j_double(levels, "er", r.early_level);
    r.late_level = j_double(levels, "rvb", r.late_level);
    if (const auto &tc = child(rvb, "tc"); enabled(tc)) {
      for (const auto &f : child(tc, "f")) {
        if (j_int(f, "insert") != 0) {
          r.tone.push_back({j_int(f, "curve", 1), j_double(f, "gain"),
                            j_double(f, "freq", 1000.0),
                            j_double(f, "q", 1.0)});
        }
      }
    }
    out.reverb = std::move(r);
  }
  if (!extended) {
    return out;
  }
  if (const auto &peq = child(root, "peq"); enabled(peq)) {
    ParametricSettings p;
    p.gain = j_double(peq, "gain");
    for (const auto &f : child(peq, "f")) {
      if (enabled(f) && p.bands.size() < 9) {
        p.bands.push_back({j_int(f, "type", 1), j_double(f, "gain"),
                           j_double(f, "freq", 80.0), j_double(f, "q", 1.0)});
      }
    }
    out.parametric = std::move(p);
  }
  if (const auto &cmp = child(root, "cmp"); enabled(cmp)) {
    CompressorSettings c;
    c.threshold = j_double(cmp, "threshold", c.threshold);
    c.ratio = j_double(cmp, "ratio", c.ratio);
    c.attack = j_double(cmp, "attack", c.attack);
    c.release = j_double(cmp, "release", c.release);
    c.range = j_double(cmp, "range", c.range);
    c.pre_gain = j_double(cmp, "pregain");
    c.post_gain = j_double(cmp, "postgain");
    out.compressor = c;
  }
  if (const auto &lim = child(root, "limiter"); enabled(lim)) {
    LimiterSettings l;
    l.threshold = j_double(lim, "threshold", l.threshold);
    l.attack = j_double(lim, "attack", l.attack);
    l.release = j_double(lim, "release", l.release);
    l.output_gain = j_double(lim, "outputgain");
    out.limiter = l;
  }
  if (const auto &dly = child(root, "dly"); enabled(dly)) {
    out.delay = DelaySettings{j_double(dly, "delay"), j_double(dly, "feedback"),
                              j_double(dly, "dry"), j_double(dly, "wet")};
  }
  return out;
}

Result<EffectPreset> parse_effect_impulse(std::span<const std::uint8_t> wav) {
  if (wav.size() < 12 || std::memcmp(wav.data(), "RIFF", 4) != 0 ||
      std::memcmp(wav.data() + 8, "WAVE", 4) != 0) {
    return make_error(Errc::InvalidArgument, "Bad impulse response");
  }
  int format = 0;
  int channels = 0;
  int bits = 0;
  ImpulseSettings out;
  std::span<const std::uint8_t> samples;
  for (std::size_t at = 12; at + 8 <= wav.size();) {
    const std::size_t size = std::min<std::size_t>(
        read_u32(wav.data() + at + 4), wav.size() - at - 8);
    const auto body = wav.subspan(at + 8, size);
    if (std::memcmp(wav.data() + at, "fmt ", 4) == 0 && size >= 16) {
      format = read_u16(body.data());
      channels = read_u16(body.data() + 2);
      out.sample_rate = static_cast<int>(read_u32(body.data() + 4));
      bits = read_u16(body.data() + 14);
    } else if (std::memcmp(wav.data() + at, "data", 4) == 0) {
      samples = body;
    }
    at += 8 + size + (size & 1);
  }
  const bool real = format == 3 && bits == 32;
  const bool integer = format == 1 && bits == 16;
  if ((!real && !integer) || channels < 1 || channels > 2 || samples.empty() ||
      out.sample_rate < 8000 || out.sample_rate > 384000) {
    return make_error(Errc::Unsupported, "Unsupported impulse response");
  }
  const std::size_t width = static_cast<std::size_t>(bits) / 8;
  const std::size_t frames = samples.size() / width / channels;
  for (std::size_t i = 0; i < frames; ++i) {
    for (int c = 0; c < 2; ++c) {
      const auto *p =
          samples.data() +
          (i * channels + static_cast<std::size_t>(std::min(c, channels - 1))) *
              width;
      const float v =
          real ? std::bit_cast<float>(read_u32(p))
               : static_cast<float>(static_cast<std::int16_t>(read_u16(p))) /
                     32768.0f;
      (c == 0 ? out.left : out.right).push_back(std::isfinite(v) ? v : 0.0f);
    }
  }
  EffectPreset preset;
  preset.impulse = std::move(out);
  return preset;
}

Result<EffectPreset> load_effect_preset(std::span<const std::uint8_t> data,
                                        std::string_view style) {
  BMN_TRY_ASSIGN(const auto file, decode_effect_file(data));
  if (file.kind == EffectFileKind::ImpulseResponse) {
    return parse_effect_impulse(file.data);
  }
  return parse_effect_parameters(
      std::string_view(reinterpret_cast<const char *>(file.data.data()),
                       file.data.size()),
      style);
}

void EffectChain::configure(const EffectPreset &preset, int sample_rate) {
  stages_.clear();
  if (preset.compressor) {
    stages_.push_back(
        std::make_unique<CompressorStage>(*preset.compressor, sample_rate));
  }
  std::vector<Biquad> filters;
  double gain = 0.0;
  if (preset.equalizer) {
    static constexpr std::array<double, 10> kCenters{
        44.5,   62.5,   125.0,  250.0,  500.0,
        1000.0, 2000.0, 4000.0, 8000.0, 11250.0};
    for (std::size_t i = 0; i < kCenters.size(); ++i) {
      const Shape shape = i == 0   ? Shape::LowShelf
                          : i == 9 ? Shape::HighShelf
                                   : Shape::Peak;
      filters.push_back(make_biquad(shape, kCenters[i], (*preset.equalizer)[i],
                                    shape == Shape::Peak ? 1.4 : 0.7,
                                    sample_rate));
    }
  }
  if (preset.shelves) {
    filters.push_back(make_biquad(Shape::LowShelf, 120.0, preset.shelves->bass,
                                  0.5, sample_rate));
    filters.push_back(make_biquad(Shape::HighShelf, 6000.0,
                                  preset.shelves->treble, 0.5, sample_rate));
  }
  if (preset.parametric) {
    gain = preset.parametric->gain;
    static constexpr std::array<std::pair<Shape, bool>, 11> kTypes{
        {{Shape::LowPass, false},
         {Shape::HighPass, false},
         {Shape::BandPass, true},
         {Shape::Notch, true},
         {Shape::LowShelf, false},
         {Shape::HighShelf, false},
         {Shape::Peak, true},
         {Shape::LowShelf, true},
         {Shape::HighShelf, true},
         {Shape::LowPass, true},
         {Shape::HighPass, true}}};
    for (const auto &b : preset.parametric->bands) {
      if (b.type < 0 || b.type >= static_cast<int>(kTypes.size())) {
        continue;
      }
      const auto [shape, uses_q] = kTypes[static_cast<std::size_t>(b.type)];
      filters.push_back(make_biquad(shape, b.frequency, b.gain,
                                    uses_q ? b.q : kButterworth, sample_rate));
    }
  }
  if (!filters.empty() || gain != 0.0) {
    stages_.push_back(std::make_unique<FilterStage>(std::move(filters), gain));
  }
  if (preset.impulse) {
    stages_.push_back(
        std::make_unique<ConvolutionStage>(*preset.impulse, sample_rate));
  }
  if (preset.stereo) {
    stages_.push_back(
        std::make_unique<StereoStage>(*preset.stereo, sample_rate));
  }
  if (preset.reverb) {
    stages_.push_back(
        std::make_unique<ReverbStage>(*preset.reverb, sample_rate));
  }
  if (preset.delay) {
    stages_.push_back(std::make_unique<DelayStage>(*preset.delay, sample_rate));
  }
  if (preset.rotation_seconds) {
    stages_.push_back(
        std::make_unique<RotationStage>(*preset.rotation_seconds, sample_rate));
  }
  if (preset.limiter) {
    stages_.push_back(
        std::make_unique<LimiterStage>(*preset.limiter, sample_rate));
  }
}

void EffectChain::process(std::span<float> stereo) {
  for (auto &stage : stages_) {
    stage->process(stereo);
  }
}

std::size_t EffectChain::latency() const {
  std::size_t total = 0;
  for (const auto &stage : stages_) {
    total += stage->latency();
  }
  return total;
}

}
