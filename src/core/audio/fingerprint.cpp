#include <core/audio/fingerprint.hpp>
#include <core/crypto/crypto.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <numbers>
#include <string_view>

namespace b_music_base_ncm::audio {

namespace {

constexpr int kFrameLength = 2048;
constexpr int kHopLength = 160;
constexpr int kLowBin = 25;
constexpr int kHighBin = 1024;
constexpr int kBandBins = kHighBin - kLowBin;
constexpr int kMinFrames = 10;
constexpr float kMagnitudeFloor = 0.000001f;
constexpr int kMaskBins = 10;
constexpr int kMaskFrames = 5;
constexpr float kMaskLevel = 2.0f;
constexpr float kMaskContrast = 1.0f;
constexpr int kSpreadBins = 30;
constexpr int kSpreadFrames = 8;
constexpr std::string_view kClientVersion = "hyai_1.2.0_client_1.0.0";
constexpr std::string_view kVersionTag = "FPVER";
constexpr std::string_view kPeakTag = "Peak";
constexpr std::string_view kCipherKey = "4B97221F27F02907";

struct Complex {
  float r = 0.0f;
  float i = 0.0f;
};

Complex multiply(Complex a, Complex b) {
  return {a.r * b.r - a.i * b.i, a.r * b.i + a.i * b.r};
}

class Fft {
public:
  Fft() {
    for (int k = 0; k < kFrameLength; ++k) {
      const double phase = -2.0 * std::numbers::pi * k / kFrameLength;
      twiddles_[k] = {static_cast<float>(std::cos(phase)),
                      static_cast<float>(std::sin(phase))};
    }
    int remaining = kFrameLength;
    while (remaining > 1) {
      const int radix = remaining % 4 == 0 ? 4 : 2;
      remaining /= radix;
      stages_.push_back({radix, remaining});
    }
  }

  void transform(const Complex *in, Complex *out) const { work(out, in, 1, 0); }

private:
  struct Stage {
    int radix = 0;
    int span = 0;
  };

  void work(Complex *out, const Complex *in, std::size_t stride,
            std::size_t stage) const {
    const Stage step = stages_[stage];
    Complex *const end = out + step.radix * step.span;
    if (step.span == 1) {
      for (Complex *slot = out; slot != end; ++slot) {
        *slot = *in;
        in += stride;
      }
    } else {
      for (Complex *slot = out; slot != end; slot += step.span) {
        work(slot, in, stride * step.radix, stage + 1);
        in += stride;
      }
    }
    if (step.radix == 2) {
      butterfly2(out, stride, step.span);
    } else {
      butterfly4(out, stride, step.span);
    }
  }

  void butterfly2(Complex *out, std::size_t stride, int span) const {
    const Complex *twiddle = twiddles_.data();
    Complex *other = out + span;
    for (int k = 0; k < span; ++k) {
      const Complex t = multiply(other[k], *twiddle);
      twiddle += stride;
      other[k] = {out[k].r - t.r, out[k].i - t.i};
      out[k].r += t.r;
      out[k].i += t.i;
    }
  }

  void butterfly4(Complex *out, std::size_t stride, int span) const {
    const Complex *tw1 = twiddles_.data();
    const Complex *tw2 = tw1;
    const Complex *tw3 = tw1;
    for (int k = 0; k < span; ++k) {
      Complex *slot = out + k;
      const Complex s0 = multiply(slot[span], *tw1);
      const Complex s1 = multiply(slot[2 * span], *tw2);
      const Complex s2 = multiply(slot[3 * span], *tw3);
      const Complex s5 = {slot->r - s1.r, slot->i - s1.i};
      slot->r += s1.r;
      slot->i += s1.i;
      const Complex s3 = {s0.r + s2.r, s0.i + s2.i};
      const Complex s4 = {s0.r - s2.r, s0.i - s2.i};
      slot[2 * span] = {slot->r - s3.r, slot->i - s3.i};
      tw1 += stride;
      tw2 += stride * 2;
      tw3 += stride * 3;
      slot->r += s3.r;
      slot->i += s3.i;
      slot[span] = {s5.r + s4.i, s5.i - s4.r};
      slot[3 * span] = {s5.r - s4.i, s5.i + s4.r};
    }
  }

  std::array<Complex, kFrameLength> twiddles_{};
  std::vector<Stage> stages_;
};

std::array<float, kFrameLength> hamming_window() {
  std::array<float, kFrameLength> window{};
  for (int n = 0; n < kFrameLength; ++n) {
    window[n] =
        static_cast<float>(0.54 - 0.46 * std::cos(2.0 * std::numbers::pi * n /
                                                  (kFrameLength - 1)));
  }
  return window;
}

float log_magnitude(float x) {
  constexpr float ln2_hi = 0x1.62e3p-1f;
  constexpr float ln2_lo = 0x1.2fefa2p-17f;
  constexpr float lg1 = 0x1.555554p-1f;
  constexpr float lg2 = 0x1.999c26p-2f;
  constexpr float lg3 = 0x1.23d3dcp-2f;
  constexpr float lg4 = 0x1.f13c4cp-3f;
  auto bits = std::bit_cast<std::uint32_t>(x);
  if (bits >= 0x7f800000U) {
    return x;
  }
  if (bits == 0x3f800000U) {
    return 0.0f;
  }
  bits += 0x3f800000U - 0x3f3504f3U;
  const int k = static_cast<int>(bits >> 23) - 0x7f;
  bits = (bits & 0x007fffffU) + 0x3f3504f3U;
  const float f = std::bit_cast<float>(bits) - 1.0f;
  const float s = f / (2.0f + f);
  const float z = s * s;
  const float w = z * z;
  const float t1 = w * (lg2 + w * lg4);
  const float t2 = z * (lg1 + w * lg3);
  const float r = t2 + t1;
  const float hfsq = 0.5f * f * f;
  const float dk = static_cast<float>(k);
  return s * (hfsq + r) + dk * ln2_lo - hfsq + f + dk * ln2_hi;
}

class Grid {
public:
  explicit Grid(int frames)
      : frames_(frames), cells_(static_cast<std::size_t>(kBandBins) * frames) {}

  int frames() const { return frames_; }
  std::vector<float> &cells() { return cells_; }

  float &at(int bin, int frame) {
    return cells_[static_cast<std::size_t>(bin) * frames_ + frame];
  }
  float at(int bin, int frame) const {
    return cells_[static_cast<std::size_t>(bin) * frames_ + frame];
  }

  bool exceeded(int bin, int frame, int bin_span, int frame_span) const {
    const float value = at(bin, frame);
    const int bin_end = std::min(bin + bin_span + 1, kBandBins);
    const int frame_begin = std::max(frame - frame_span, 0);
    const int frame_end = std::min(frame + frame_span + 1, frames_);
    for (int b = std::max(bin - bin_span, 0); b < bin_end; ++b) {
      for (int f = frame_begin; f < frame_end; ++f) {
        if (at(b, f) > value) {
          return true;
        }
      }
    }
    return false;
  }

  float neighborhood_mean(int bin, int frame) const {
    const int bin_end = std::min(bin + kMaskBins + 1, kBandBins);
    const int frame_begin = std::max(frame - kMaskFrames, 0);
    const int frame_end = std::min(frame + kMaskFrames + 1, frames_);
    float sum = 0.0f;
    std::uint32_t count = 0;
    for (int b = std::max(bin - kMaskBins, 0); b < bin_end; ++b) {
      for (int f = frame_begin; f < frame_end; ++f) {
        sum += at(b, f);
      }
      count += static_cast<std::uint32_t>(frame_end - frame_begin);
    }
    return sum / static_cast<float>(count);
  }

private:
  int frames_ = 0;
  std::vector<float> cells_;
};

Grid log_spectrogram(std::span<const float> samples, int frames) {
  const Fft fft;
  const auto window = hamming_window();
  std::vector<Complex> input(kFrameLength);
  std::vector<Complex> output(kFrameLength);
  Grid grid(frames);
  for (int frame = 0; frame < frames; ++frame) {
    const float *chunk =
        samples.data() + static_cast<std::size_t>(frame) * kHopLength;
    for (int n = 0; n < kFrameLength; ++n) {
      input[n] = {chunk[n] * window[n], 0.0f};
    }
    fft.transform(input.data(), output.data());
    for (int bin = 0; bin < kBandBins; ++bin) {
      const Complex c = output[bin + kLowBin];
      grid.at(bin, frame) = c.r * c.r + c.i * c.i;
    }
  }
  double total = 0.0;
  for (float &cell : grid.cells()) {
    const float magnitude = std::sqrt(cell);
    cell = log_magnitude(magnitude >= kMagnitudeFloor ? magnitude
                                                      : kMagnitudeFloor);
    total += static_cast<double>(cell);
  }
  const auto mean =
      static_cast<float>(total / static_cast<double>(grid.cells().size()));
  for (float &cell : grid.cells()) {
    cell = cell - mean;
  }
  return grid;
}

void put_u32(std::vector<std::uint8_t> &out, std::uint32_t value) {
  for (int shift = 0; shift < 32; shift += 8) {
    out.push_back(static_cast<std::uint8_t>(value >> shift));
  }
}

void put_f32(std::vector<std::uint8_t> &out, float value) {
  put_u32(out, std::bit_cast<std::uint32_t>(value));
}

void put_text(std::vector<std::uint8_t> &out, std::string_view text) {
  out.insert(out.end(), text.begin(), text.end());
}

void put_string(std::vector<std::uint8_t> &out, std::string_view text) {
  put_u32(out, static_cast<std::uint32_t>(text.size()));
  put_text(out, text);
}

}

std::vector<FingerprintPeak>
extract_fingerprint_peaks(std::span<const float> samples) {
  if (samples.size() < static_cast<std::size_t>(kFrameLength)) {
    return {};
  }
  const auto frames =
      static_cast<int>((samples.size() - kFrameLength) / kHopLength + 1);
  if (frames < kMinFrames) {
    return {};
  }
  const Grid grid = log_spectrogram(samples, frames);

  std::vector<FingerprintPeak> candidates;
  for (int bin = 0; bin < kBandBins; ++bin) {
    int frame = 0;
    while (frame < frames) {
      if (grid.exceeded(bin, frame, 1, 1)) {
        ++frame;
        continue;
      }
      candidates.push_back({bin, frame, grid.at(bin, frame)});
      frame += 2;
    }
  }

  std::vector<FingerprintPeak> peaks;
  for (const auto &peak : candidates) {
    const float value = grid.at(peak.bin, peak.frame);
    if (value <= 0.0f) {
      continue;
    }
    const float mean = grid.neighborhood_mean(peak.bin, peak.frame);
    if (!(mean > kMaskLevel || value - mean > kMaskContrast)) {
      continue;
    }
    if (grid.exceeded(peak.bin, peak.frame, kSpreadBins, kSpreadFrames)) {
      continue;
    }
    peaks.push_back({peak.bin + kLowBin, peak.frame, peak.value});
  }
  std::sort(peaks.begin(), peaks.end(),
            [](const FingerprintPeak &a, const FingerprintPeak &b) {
              return a.frame != b.frame ? a.frame < b.frame : a.bin < b.bin;
            });
  return peaks;
}

std::vector<std::uint8_t>
serialize_fingerprint(std::span<const FingerprintPeak> peaks,
                      std::size_t sample_count) {
  std::vector<std::uint8_t> out;
  out.reserve(96 + peaks.size() * 12);
  put_string(out, kClientVersion);
  put_u32(out, 0);
  put_f32(out, 0.0f);
  put_f32(out, static_cast<float>(static_cast<std::int32_t>(sample_count)) /
                   static_cast<float>(kFingerprintSampleRate));
  put_text(out, kVersionTag);
  put_string(out, kClientVersion);
  put_text(out, kPeakTag);
  put_u32(out, static_cast<std::uint32_t>(peaks.size()));
  for (const auto &peak : peaks) {
    put_u32(out, static_cast<std::uint32_t>(peak.bin));
    put_u32(out, static_cast<std::uint32_t>(peak.frame));
    put_f32(out, peak.value);
  }
  return out;
}

Result<std::string> encode_audio_fingerprint(std::span<const float> samples) {
  const auto peaks = extract_fingerprint_peaks(samples);
  if (peaks.empty()) {
    return make_error(Errc::InvalidArgument, "no fingerprint peaks",
                      "encode_audio_fingerprint");
  }
  const auto plain = serialize_fingerprint(peaks, samples.size());
  BMN_TRY_ASSIGN(const auto packed, crypto::zlib_compress(plain));
  const auto *key = reinterpret_cast<const std::uint8_t *>(kCipherKey.data());
  BMN_TRY_ASSIGN(
      const auto sealed,
      crypto::aes_ecb_encrypt(
          std::span<const std::uint8_t>(key, kCipherKey.size()), packed));
  return crypto::base64_encode(sealed);
}

}
