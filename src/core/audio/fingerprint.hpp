#pragma once

#include <core/base/error.hpp>

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace b_music_base_ncm::audio {

inline constexpr int kFingerprintSampleRate = 8000;

struct FingerprintPeak {
  std::int32_t bin = 0;
  std::int32_t frame = 0;
  float value = 0.0f;
};

std::vector<FingerprintPeak>
extract_fingerprint_peaks(std::span<const float> samples);

std::vector<std::uint8_t>
serialize_fingerprint(std::span<const FingerprintPeak> peaks,
                      std::size_t sample_count);

Result<std::string> encode_audio_fingerprint(std::span<const float> samples);

}
