#pragma once

#include <core/base/types.hpp>

#include <vector>

namespace b_music_base_ncm::audio {

enum class MixStrategy {
  None,
  Rhythm,
  Vocal,
  Atmosphere,
  Accompaniment,
  Silence,
  Crossfade,
};

enum class MixCurve {
  None,
  Linear,
  Log,
  Exp,
  SLine,
  ReverseLinear,
  ReverseLog,
  ReverseExp,
  ReverseSLine,
};

enum class MixFilter {
  None,
  HighPass,
  LowPass,
};

struct MixTrack {
  MixCurve curve = MixCurve::None;
  double mix_start_ms = -1.0;
  double mix_end_ms = -1.0;
  double fade_start_ms = -1.0;
  double fade_end_ms = -1.0;
  MixFilter filter = MixFilter::None;
  double filter_start_ms = -1.0;
  double filter_end_ms = -1.0;
  double filter_from_hz = -1.0;
  double filter_to_hz = -1.0;
  double silence_ms = -1.0;
  double bpm = -1.0;
  std::vector<double> volume_times_ms;
  std::vector<double> volume_values;
  std::vector<double> filter_times_ms;
  std::vector<double> filter_values_hz;
  std::vector<double> tempo_times_ms;
  std::vector<double> tempo_values;
};

struct MixPlan {
  MixStrategy strategy = MixStrategy::None;
  MixTrack from;
  MixTrack to;
  double to_start_ms = -1.0;
  double prepare_ms = -1.0;
  double switch_ms = -1.0;
  bool beat_sync = false;
  bool tempo_sync = false;
};

MixPlan plan_automix(const SongFeature &from, const SongFeature &to);

}
