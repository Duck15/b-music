#include <core/audio/automix.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace b_music_base_ncm::audio {

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kMaxLen = 15000.0;
constexpr double kEqValid = 2000.0;
constexpr double kTempoLead = 5000.0;

constexpr std::array<std::int64_t, 6> kUnsupportedGenreIds = {1044, 1022, 1221,
                                                              1243, 1026, 1138};
constexpr std::array<std::string_view, 4> kUnsupportedGenres = {
    "宗教", "古典", "儿歌", "红色经典"};
constexpr std::array<std::string_view, 3> kDoubledGenres = {"电子", "嘻哈说唱",
                                                            "金属"};
constexpr std::array<std::string_view, 7> kSteadyGenres = {
    "电子", "嘻哈说唱", "金属", "古典", "轻音乐", "民谣", "国风"};
constexpr std::array<std::string_view, 1> kOctaveGenres = {"电子"};

struct ModeAlias {
  std::string_view raw;
  std::string_view name;
};

constexpr std::array<ModeAlias, 24> kModeAliases = {{
    {"B:Major", "B:Major"},   {"bG:Major", "F#:Major"},
    {"bD:Major", "Db:Major"}, {"bA:Major", "Ab:Major"},
    {"bE:Major", "Eb:Major"}, {"bB:Major", "Bb:Major"},
    {"F:Major", "F:Major"},   {"C:Major", "C:Major"},
    {"G:Major", "G:Major"},   {"D:Major", "D:Major"},
    {"A:Major", "A:Major"},   {"E:Major", "E:Major"},
    {"#G:Minor", "Ab:Minor"}, {"bE:Minor", "Eb:Minor"},
    {"bB:Minor", "Bb:Minor"}, {"F:Minor", "F:Minor"},
    {"C:Minor", "C:Minor"},   {"G:Minor", "G:Minor"},
    {"D:Minor", "D:Minor"},   {"A:Minor", "A:Minor"},
    {"E:Minor", "E:Minor"},   {"B:Minor", "B:Minor"},
    {"#F:Minor", "F#:Minor"}, {"#C:Minor", "Db:Minor"},
}};

struct ModeKey {
  std::string_view name;
  int number;
  char letter;
};

constexpr std::array<ModeKey, 24> kModeKeys = {{
    {"B:Major", 1, 'B'},  {"F#:Major", 2, 'B'},  {"Db:Major", 3, 'B'},
    {"Ab:Major", 4, 'B'}, {"Eb:Major", 5, 'B'},  {"Bb:Major", 6, 'B'},
    {"F:Major", 7, 'B'},  {"C:Major", 8, 'B'},   {"G:Major", 9, 'B'},
    {"D:Major", 10, 'B'}, {"A:Major", 11, 'B'},  {"E:Major", 12, 'B'},
    {"Ab:Minor", 1, 'A'}, {"Eb:Minor", 2, 'A'},  {"Bb:Minor", 3, 'A'},
    {"F:Minor", 4, 'A'},  {"C:Minor", 5, 'A'},   {"G:Minor", 6, 'A'},
    {"D:Minor", 7, 'A'},  {"A:Minor", 8, 'A'},   {"E:Minor", 9, 'A'},
    {"B:Minor", 10, 'A'}, {"F#:Minor", 11, 'A'}, {"Db:Minor", 12, 'A'},
}};

struct Cues {
  double vocal_start = -1.0;
  double drum_start = -1.0;
  double struct_start = -1.0;
  double music_start = -1.0;
  double vocal_end = -1.0;
  double drum_end = -1.0;
  double struct_end = -1.0;
  double music_end = -1.0;
};

struct Beats {
  std::vector<double> times;
  std::vector<int> marks;
  bool empty() const { return times.empty(); }
};

struct BpmMatch {
  bool ok = false;
  bool used_octave = false;
  char side = 0;
  double scaled = kNaN;
};

struct TempoShift {
  bool tempo_change = false;
  bool quick_cut = false;
};

bool finite(double v) { return std::isfinite(v); }

bool truthy(double v) { return !std::isnan(v) && v != 0.0; }

double js_max(double a, double b) {
  if (std::isnan(a) || std::isnan(b)) {
    return kNaN;
  }
  return a > b ? a : b;
}

double js_min(double a, double b) {
  if (std::isnan(a) || std::isnan(b)) {
    return kNaN;
  }
  return a < b ? a : b;
}

double non_negative(double v) { return finite(v) ? js_max(0.0, v) : 0.0; }

double element(const std::vector<double> &values, std::size_t index) {
  return index < values.size() ? values[index] : kNaN;
}

double element_or(const std::vector<double> &values, std::size_t index,
                  double fallback) {
  return index < values.size() && !std::isnan(values[index]) ? values[index]
                                                             : fallback;
}

double js_round_tenth(double v) { return std::floor(v * 10.0 + 0.5) / 10.0; }

double span_start(const std::optional<FeatureSpan> &span) {
  return span && !std::isnan(span->start) ? span->start : -1.0;
}

double span_end(const std::optional<FeatureSpan> &span) {
  return span && !std::isnan(span->end) ? span->end : -1.0;
}

double silence_start(const SongFeature &t) {
  return t.silence_time ? t.silence_time->start : kNaN;
}

double silence_end(const SongFeature &t) {
  return t.silence_time ? t.silence_time->end : kNaN;
}

bool has_length(const SongFeature &t) {
  return finite(t.length_ms) && t.length_ms > 0.0;
}

std::string_view trim(std::string_view s) {
  const auto space = [](char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' ||
           c == '\v';
  };
  while (!s.empty() && space(s.front())) {
    s.remove_prefix(1);
  }
  while (!s.empty() && space(s.back())) {
    s.remove_suffix(1);
  }
  return s;
}

std::vector<std::string> split_list(const std::optional<std::string> &text,
                                    bool lower) {
  std::vector<std::string> out;
  if (!text) {
    return out;
  }
  std::string_view rest = *text;
  while (true) {
    const std::size_t comma = rest.find(',');
    std::string_view piece =
        trim(comma == std::string_view::npos ? rest : rest.substr(0, comma));
    if (!piece.empty()) {
      std::string item(piece);
      if (lower) {
        for (char &c : item) {
          if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
          }
        }
      }
      out.push_back(std::move(item));
    }
    if (comma == std::string_view::npos) {
      break;
    }
    rest.remove_prefix(comma + 1);
  }
  return out;
}

template <std::size_t N>
bool any_listed(const std::vector<std::string> &items,
                const std::array<std::string_view, N> &list) {
  for (const auto &entry : list) {
    for (const auto &item : items) {
      if (item == entry) {
        return true;
      }
    }
  }
  return false;
}

std::optional<std::string_view> normalize_mode(std::string_view raw) {
  std::string_view name = raw;
  for (const auto &alias : kModeAliases) {
    if (alias.raw == raw) {
      name = alias.name;
      break;
    }
  }
  for (const auto &key : kModeKeys) {
    if (key.name == name) {
      return key.name;
    }
  }
  return std::nullopt;
}

bool known_mode(const std::optional<std::string> &mode) {
  if (!mode) {
    return true;
  }
  for (const auto &key : kModeKeys) {
    if (key.name == *mode) {
      return true;
    }
  }
  return false;
}

std::optional<std::pair<int, char>>
camelot(const std::optional<std::string> &mode) {
  if (!mode || mode->empty()) {
    return std::nullopt;
  }
  std::string code = *mode;
  for (const auto &key : kModeKeys) {
    if (key.name == *mode) {
      code = std::to_string(key.number) + key.letter;
      break;
    }
  }
  const std::string_view text = trim(code);
  if (text.size() < 2 || text.size() > 3) {
    return std::nullopt;
  }
  char letter = text.back();
  if (letter == 'a') {
    letter = 'A';
  } else if (letter == 'b') {
    letter = 'B';
  }
  if (letter != 'A' && letter != 'B') {
    return std::nullopt;
  }
  const std::string_view digits = text.substr(0, text.size() - 1);
  if (digits.front() == '0') {
    return std::nullopt;
  }
  int number = 0;
  for (char c : digits) {
    if (c < '0' || c > '9') {
      return std::nullopt;
    }
    number = number * 10 + (c - '0');
  }
  if (number < 1 || number > 12) {
    return std::nullopt;
  }
  return std::make_pair(number, letter);
}

bool modes_compatible(const std::optional<std::string> &a,
                      const std::optional<std::string> &b) {
  const auto x = camelot(a);
  const auto y = camelot(b);
  if (!x || !y) {
    return false;
  }
  if (x->first == y->first) {
    return true;
  }
  const int u = std::abs(x->first - y->first);
  const int c = std::min(u, 12 - u);
  return (x->second == y->second && c <= 2) ||
         (x->second != y->second && c <= 1);
}

double bar_ms(double bpm, double beats_per_bar, double bars) {
  if (!finite(bpm) || bpm <= 0.0 || !finite(beats_per_bar) ||
      beats_per_bar <= 0.0 || !finite(bars) || bars <= 0.0) {
    return 0.0;
  }
  return std::trunc(60.0 / bpm * beats_per_bar * bars * 1e3);
}

double beats_per_bar_or(const SongFeature &t, double fallback) {
  return t.beat && !std::isnan(t.beat->beats_per_bar) ? t.beat->beats_per_bar
                                                      : fallback;
}

double merge_bpm(double bpm, double rep) {
  const bool i = finite(bpm) && bpm > 0.0;
  const bool o = finite(rep) && rep > 0.0;
  if (!i && !o) {
    return -1.0;
  }
  if (i && !o) {
    return bpm;
  }
  if (!i && o) {
    return rep;
  }
  if (bpm == rep) {
    return bpm;
  }
  const double a = std::min(bpm, rep);
  const double s = std::max(bpm, rep);
  const double u = 2.0 * a;
  const double c = std::min(u, s);
  return c > 0.0 && std::fabs(u - s) / c <= 0.02 ? s : bpm;
}

double lift_bpm(double bpm, const std::optional<std::string> &genre, double cue,
                double spectrum) {
  if (!finite(bpm) || bpm <= 0.0 || bpm >= 60.0) {
    return bpm;
  }
  const auto genres = split_list(genre, true);
  if (any_listed(genres, kDoubledGenres)) {
    return 2.0 * bpm;
  }
  const bool steady = any_listed(genres, kSteadyGenres);
  const bool drums = finite(cue) && cue >= 0.0;
  const bool loud = finite(spectrum) && spectrum > -30.0;
  return !steady && drums && loud ? 2.0 * bpm : bpm;
}

BpmMatch match_bpm(double o, double a, double limit,
                   const std::optional<std::string> *a_genre,
                   const std::optional<std::string> *b_genre,
                   bool force_octave) {
  BpmMatch out{};
  if (!finite(o) || !finite(a)) {
    return out;
  }
  const double s = std::min(o, a);
  const double u = std::max(o, a);
  const char c = o <= a ? 'A' : 'B';
  if (s <= 0.0) {
    return out;
  }
  if (std::fabs(o - a) / a <= limit) {
    out.ok = true;
    return out;
  }
  bool allowed = false;
  if (a_genre != nullptr && b_genre != nullptr) {
    allowed = any_listed(split_list(*a_genre, true), kOctaveGenres) &&
              any_listed(split_list(*b_genre, true), kOctaveGenres);
  }
  if (!force_octave && !allowed) {
    return out;
  }
  const double p = 2.0 * s;
  const double m = std::fabs(u - p);
  const double b = c == 'B' ? p : a;
  out.used_octave = true;
  out.side = c;
  out.scaled = 2.0 * (c == 'A' ? o : a);
  out.ok = m / b <= limit;
  return out;
}

TempoShift tempo_shift(double t, double e) {
  TempoShift out{};
  if (!(finite(t) && finite(e) && t > 0.0 && e > 0.0) || e < 75.0) {
    return out;
  }
  const double o = std::fabs(t - e);
  if (o < 3.0) {
    return out;
  }
  if (o <= 7.0) {
    out.tempo_change = true;
  } else {
    out.quick_cut = true;
  }
  return out;
}

double drum_start_cue(const SongFeature &t) {
  const double i = t.drum_time && !std::isnan(t.drum_time->start)
                       ? t.drum_time->start
                       : -1.0;
  if (i == -1.0 || std::trunc(i) > kMaxLen) {
    return -1.0;
  }
  const double o = element(t.start_spectrum, 1);
  return std::isnan(o) || o <= -40.0 ? -1.0 : i;
}

double drum_end_cue(const SongFeature &t) {
  const double i = span_end(t.drum_time);
  if (i == -1.0 || std::trunc(t.length_ms) - std::trunc(i) > kMaxLen) {
    return -1.0;
  }
  const double o = element(t.end_spectrum, 1);
  return std::isnan(o) || o <= -100.0 ? -1.0 : i;
}

Cues cue_points(const SongFeature &t) {
  Cues c{};
  {
    const double i = span_start(t.voice_time);
    const double o = element(t.start_spectrum, 0);
    c.vocal_start =
        i == -1.0 || std::trunc(i) > kMaxLen || std::isnan(o) || o <= -40.0
            ? -1.0
            : i;
  }
  c.drum_start = drum_start_cue(t);
  c.struct_start = -1.0;
  if (!t.paragraphs.empty()) {
    const double i = std::trunc(t.paragraphs.front().end);
    if (i <= kMaxLen && (c.vocal_start == -1.0 || i < c.vocal_start)) {
      c.struct_start = i;
    }
  }
  {
    const double per_bar = beats_per_bar_or(t, 4.0);
    double found = c.vocal_start > 0.0 ? c.vocal_start : kMaxLen;
    for (double bars = 8.0; bars >= 1.0; bars -= 1.0) {
      const double u = bar_ms(t.bpm, per_bar, bars);
      if (!(u <= 0.0) && !(u > kMaxLen) &&
          !(c.vocal_start != -1.0 && u > c.vocal_start)) {
        found = u;
        break;
      }
    }
    c.music_start = found;
  }
  {
    const double i = span_end(t.voice_time);
    const double o = element(t.end_spectrum, 0);
    c.vocal_end = i == -1.0 ||
                          std::trunc(t.length_ms) - std::trunc(i) > kMaxLen ||
                          std::isnan(o) || o <= -40.0
                      ? -1.0
                      : i;
  }
  c.drum_end = drum_end_cue(t);
  c.struct_end = -1.0;
  if (!t.paragraphs.empty()) {
    const double o = std::trunc(t.length_ms);
    const double s = std::trunc(t.paragraphs.back().start);
    const double u = o - s;
    if (!(u > kMaxLen || (c.vocal_end != -1.0 && s < c.vocal_end) ||
          (c.drum_end != -1.0 && s < c.drum_end))) {
      c.struct_end = s;
    }
  }
  {
    const double per_bar = beats_per_bar_or(t, 4.0);
    double found = c.vocal_end > 0.0 ? c.vocal_end : t.length_ms - kMaxLen;
    for (double bars = 8.0; bars >= 1.0; bars -= 1.0) {
      const double u = bar_ms(t.bpm, per_bar, bars);
      if (!(u <= 0.0) && !(u > kMaxLen)) {
        const double f = std::trunc(t.length_ms) - u;
        if (!(c.vocal_end != -1.0 && f < c.vocal_end)) {
          found = f;
          break;
        }
      }
    }
    c.music_end = found;
  }
  return c;
}

double first_cue(std::initializer_list<double> values) {
  for (double v : values) {
    if (finite(v) && v >= 0.0) {
      return v;
    }
  }
  return -1.0;
}

bool parse_number(std::string_view text, double &out) {
  const std::string copy(text);
  char *end = nullptr;
  const double v = std::strtod(copy.c_str(), &end);
  if (end != copy.c_str() + copy.size()) {
    return false;
  }
  out = v;
  return true;
}

Beats beats_of(const SongFeature &t) {
  Beats out{};
  if (!t.beat || !t.beat->downbeats || t.beat->downbeats->empty()) {
    return out;
  }
  const double limit = non_negative(t.length_ms);
  std::string_view rest = *t.beat->downbeats;
  while (true) {
    const std::size_t comma = rest.find(',');
    const std::string_view piece =
        trim(comma == std::string_view::npos ? rest : rest.substr(0, comma));
    double v = 0.0;
    if (!piece.empty() && parse_number(piece, v) && finite(v) && v >= 0.0 &&
        v <= limit) {
      out.times.push_back(v);
    }
    if (comma == std::string_view::npos) {
      break;
    }
    rest.remove_prefix(comma + 1);
  }
  if (out.times.empty()) {
    return out;
  }
  const double per_bar = t.beat->beats_per_bar;
  const double a = finite(per_bar) && per_bar >= 1.0 ? per_bar : 4.0;
  const std::int64_t s =
      std::max<std::int64_t>(1, static_cast<std::int64_t>(std::trunc(a)));
  const double first = std::trunc(t.beat->beat_first);
  std::int64_t c =
      !finite(first) || first < 1.0 ? 1 : static_cast<std::int64_t>(first);
  if (c > s) {
    c = s;
  }
  out.marks.resize(out.times.size());
  for (std::size_t l = 0; l < out.times.size(); ++l) {
    out.marks[l] =
        static_cast<int>((c - 1 + static_cast<std::int64_t>(l)) % s + 1);
  }
  return out;
}

double snap(const Beats &beats, double n, bool forward, double max_dev,
            bool fallback = true) {
  if (!finite(n) || n < 0.0) {
    return n;
  }
  if (beats.times.empty() || beats.times.size() != beats.marks.size()) {
    return n;
  }
  const auto &t = beats.times;
  const auto &e = beats.marks;
  const auto before = [&]() {
    std::ptrdiff_t r = -1;
    for (std::ptrdiff_t i = static_cast<std::ptrdiff_t>(t.size()) - 1; i >= 0;
         --i) {
      if (t[static_cast<std::size_t>(i)] <= n) {
        r = i;
        break;
      }
    }
    if (r == -1) {
      return -1.0;
    }
    for (std::ptrdiff_t o = r; o >= 0; --o) {
      if (e[static_cast<std::size_t>(o)] == 1) {
        return t[static_cast<std::size_t>(o)];
      }
    }
    return -1.0;
  };
  const auto after = [&]() {
    std::ptrdiff_t r = -1;
    for (std::size_t i = 0; i < t.size(); ++i) {
      if (t[i] >= n) {
        r = static_cast<std::ptrdiff_t>(i);
        break;
      }
    }
    if (r == -1) {
      return -1.0;
    }
    for (std::size_t o = static_cast<std::size_t>(r); o < e.size(); ++o) {
      if (e[o] == 1) {
        return t[o];
      }
    }
    return -1.0;
  };
  double l = n;
  if (forward) {
    const double h = before();
    if (h != -1.0) {
      l = h;
    } else if (fallback) {
      const double d = after();
      l = d != -1.0 ? d : n;
    }
  } else {
    const double v = after();
    if (v != -1.0) {
      l = v;
    } else if (fallback) {
      const double p = before();
      l = p != -1.0 ? p : n;
    }
  }
  return l != n && finite(max_dev) && max_dev > 0.0 &&
                 std::fabs(l - n) > max_dev
             ? n
             : l;
}

double snap_floor(const Beats &beats, double n, double max_dev,
                  bool fallback = true) {
  return snap(beats, n, true, max_dev, fallback);
}

double snap_ceil(const Beats &beats, double n, double max_dev,
                 bool fallback = true) {
  return snap(beats, n, false, max_dev, fallback);
}

double lower_of(double t, double e) {
  if (t == -1.0 && e == -1.0) {
    return -1.0;
  }
  if (t == -1.0) {
    return e;
  }
  if (e == -1.0) {
    return t;
  }
  return js_min(t, e);
}

double upper_of(double t, double e) {
  if (t == -1.0 && e == -1.0) {
    return -1.0;
  }
  if (t == -1.0) {
    return e;
  }
  if (e == -1.0) {
    return t;
  }
  return js_max(t, e);
}

MixPlan blank_plan(const SongFeature *a, const SongFeature *b) {
  MixPlan p{};
  p.from.bpm = a != nullptr && truthy(a->bpm) ? a->bpm : -1.0;
  p.to.bpm = b != nullptr && truthy(b->bpm) ? b->bpm : -1.0;
  return p;
}

double limit_bars(const SongFeature &t, double value, double bars) {
  if (t.beat && truthy(t.beat->beats_per_bar) && truthy(t.bpm)) {
    return js_min(value,
                  std::trunc(bars * t.beat->beats_per_bar * (6e4 / t.bpm)));
  }
  return value;
}

MixPlan apply_rhythm(const SongFeature &t, const SongFeature &e, const Cues &n,
                     const Cues &r) {
  MixPlan l = blank_plan(&t, &e);
  l.strategy = MixStrategy::Rhythm;
  const Beats ab = beats_of(t);
  const Beats bb = beats_of(e);
  const bool h = !ab.empty() && !bb.empty();
  const double d =
      n.vocal_end != -1.0 ? n.vocal_end : non_negative(t.length_ms - kMaxLen);
  const double v = r.vocal_start != -1.0 ? r.vocal_start : kMaxLen;
  const double p = non_negative(js_min(n.drum_end, silence_end(t)) - d);
  const double m = non_negative(v - js_max(r.drum_start, silence_start(e)));
  const TempoShift shift = tempo_shift(l.from.bpm, l.to.bpm);
  const bool g = shift.tempo_change;
  const bool w = shift.quick_cut;
  double I = js_max(p, m);
  if (w) {
    const double C = bar_ms(l.to.bpm, e.beat->beats_per_bar, 1.0);
    I = js_min(I, C);
  }
  const auto snap_a = [&](double x) {
    return w ? snap_ceil(ab, x, 0.0) : snap_floor(ab, x, 0.0);
  };
  const auto snap_b = [&](double x) {
    return w ? snap_floor(bb, x, 0.0) : snap_ceil(bb, x, 0.0);
  };
  if (p >= m) {
    const double F = d;
    double A = r.vocal_start == -1.0
                   ? non_negative(r.drum_start)
                   : js_min(non_negative(r.vocal_start - 0.5 * I),
                            non_negative(r.drum_start));
    A = js_max(A, silence_start(e));
    l.from.curve = MixCurve::ReverseExp;
    l.from.fade_start_ms = std::trunc(F);
    if (h) {
      const double S = snap_a(l.from.fade_start_ms);
      if (finite(S)) {
        l.from.fade_start_ms = std::trunc(S);
      }
    }
    l.from.fade_end_ms = std::trunc(l.from.fade_start_ms + I);
    l.to.curve = MixCurve::Log;
    l.to.fade_start_ms = std::trunc(A);
    if (h) {
      const double Q = snap_b(l.to.fade_start_ms);
      if (finite(Q)) {
        l.to.fade_start_ms = std::trunc(Q);
      }
    }
    l.to.fade_end_ms = std::trunc(l.to.fade_start_ms + I);
  } else {
    l.to.curve = MixCurve::Log;
    l.to.fade_start_ms = std::trunc(non_negative(r.drum_start));
    if (h) {
      const double O = snap_b(l.to.fade_start_ms);
      if (finite(O)) {
        l.to.fade_start_ms = std::trunc(O);
      }
    }
    l.to.fade_end_ms = std::trunc(l.to.fade_start_ms + I);
    l.from.curve = MixCurve::ReverseExp;
    double j = n.vocal_end != -1.0 ? js_max(n.drum_end, n.vocal_end + 0.5 * I)
                                   : n.drum_end;
    j = js_min(j, silence_end(t));
    l.from.fade_start_ms = std::trunc(non_negative(j - I));
    if (h) {
      const double N = snap_a(l.from.fade_start_ms);
      if (finite(N)) {
        l.from.fade_start_ms = std::trunc(N);
      }
    }
    l.from.fade_end_ms = std::trunc(l.from.fade_start_ms + I);
  }
  l.from.filter = MixFilter::HighPass;
  l.from.filter_start_ms = l.from.fade_start_ms;
  l.from.filter_end_ms = std::trunc(l.from.fade_end_ms);
  l.from.filter_from_hz = 20.0;
  l.from.filter_to_hz = 2e4;
  l.to.filter = MixFilter::LowPass;
  l.to.filter_start_ms = l.to.fade_start_ms;
  l.to.filter_end_ms = l.to.fade_end_ms;
  l.to.filter_from_hz = 500.0;
  l.to.filter_to_hz = 2e4;
  const double T = lower_of(l.from.fade_start_ms, l.from.filter_start_ms);
  const double G = g ? kTempoLead : 0.0;
  l.from.mix_start_ms = T != -1.0 ? non_negative(std::trunc(T - G)) : -1.0;
  l.from.mix_end_ms =
      std::trunc(upper_of(l.from.fade_end_ms, l.from.filter_end_ms));
  const double L = lower_of(l.to.fade_start_ms, l.to.filter_start_ms);
  l.to.mix_start_ms = L != -1.0 ? non_negative(std::trunc(L)) : -1.0;
  l.to.mix_end_ms = std::trunc(upper_of(l.to.fade_end_ms, l.to.filter_end_ms));
  l.to_start_ms = T != -1.0 ? std::trunc(T) : -1.0;
  l.switch_ms = std::trunc(non_negative(l.to_start_ms + 0.5 * I));
  if (h) {
    const double V = snap_a(l.switch_ms);
    if (finite(V) && l.from.fade_end_ms > V) {
      l.switch_ms = std::trunc(V);
    }
  }
  l.prepare_ms = l.from.mix_start_ms != -1.0
                     ? non_negative(std::trunc(l.from.mix_start_ms - 5e3))
                     : -1.0;
  l.beat_sync = true;
  l.tempo_sync = true;
  return l;
}

MixPlan apply_vocal(const SongFeature &t, const SongFeature &e, const Cues &n,
                    const Cues &r) {
  MixPlan y = blank_plan(&t, &e);
  y.strategy = MixStrategy::Vocal;
  const Beats ab = beats_of(t);
  const Beats bb = beats_of(e);
  const bool I = !ab.empty() && !bb.empty();
  const BpmMatch C = match_bpm(t.bpm, e.bpm, 0.12, nullptr, nullptr, false);
  const bool k = modes_compatible(t.mode, e.mode);
  double B = first_cue({n.vocal_end});
  double F = first_cue({r.vocal_start});
  B = B != -1.0 ? B : t.length_ms - kMaxLen;
  F = F != -1.0 ? F : kMaxLen;
  if (I) {
    B = std::trunc(snap_ceil(ab, B, 4e3, false));
    F = std::trunc(snap_floor(bb, F, 4e3, false));
  }
  const double S =
      n.vocal_end != -1.0 ? n.vocal_end : non_negative(t.length_ms - kMaxLen);
  const double E = r.vocal_start != -1.0 ? r.vocal_start : kMaxLen;
  const double Q = non_negative(js_min(n.drum_end, silence_end(t)) - S);
  const double x = non_negative(E - js_max(r.drum_start, silence_start(e)));
  const double O = n.vocal_end != -1.0
                       ? non_negative(silence_end(t) - n.vocal_end)
                       : non_negative(kMaxLen - (t.length_ms - silence_end(t)));
  const double j = r.vocal_start != -1.0
                       ? non_negative(r.vocal_start - silence_start(e))
                       : non_negative(kMaxLen - silence_start(e));
  const double M = js_max(O, j);
  double R = M;
  double N = 0.5;
  double T = M;
  double G = 0.5;
  const double a_end0 = element(t.end_accompaniment_energy, 0);
  const double b_start0 = element(e.start_accompaniment_energy, 0);
  if (k && C.ok) {
    R = limit_bars(t, R, 4.0);
    y.from.curve = MixCurve::ReverseExp;
    N = 0.4;
    T = limit_bars(e, T, 4.0);
    y.to.curve = MixCurve::Exp;
    G = 0.6;
  } else if (k) {
    if (Q > 2e3 || x > 2e3) {
      R = limit_bars(t, R, 4.0);
      T = limit_bars(e, T, 4.0);
      y.from.curve =
          n.vocal_end != -1.0 ? MixCurve::ReverseExp : MixCurve::ReverseLinear;
      N = n.vocal_end != -1.0 ? 0.4 : 0.5;
      y.to.curve = r.vocal_start != -1.0 ? MixCurve::Log : MixCurve::Linear;
      G = r.vocal_start != -1.0 ? 0.6 : 0.5;
    } else if (truthy(a_end0) && truthy(b_start0) && a_end0 - b_start0 > 5.0) {
      R = limit_bars(t, R, 4.0);
      T = limit_bars(e, T, 4.0);
      y.from.curve = MixCurve::ReverseExp;
      N = 0.4;
      y.to.curve = MixCurve::Exp;
      G = 0.6;
    } else if (truthy(a_end0) && truthy(b_start0) && b_start0 - a_end0 > 5.0) {
      R = limit_bars(t, R, 2.0);
      T = limit_bars(e, T, 2.0);
      y.from.curve = MixCurve::ReverseLinear;
      N = 0.2;
      y.to.curve = MixCurve::Linear;
      G = 0.8;
    } else {
      R = limit_bars(t, R, 2.0);
      T = limit_bars(e, T, 2.0);
      y.from.curve = MixCurve::ReverseExp;
      y.to.curve = MixCurve::Exp;
      N = 0.4;
      G = 0.6;
    }
  } else {
    R = limit_bars(t, R, 1.0);
    T = limit_bars(e, T, 1.0);
    y.from.curve = MixCurve::ReverseExp;
    N = 0.2;
    y.to.curve = MixCurve::Exp;
    G = 0.8;
  }
  const double end_guess = std::trunc(B + R * (1.0 - N));
  y.from.fade_end_ms = end_guess > t.length_ms ? t.length_ms : end_guess;
  if (y.from.fade_end_ms - B < 1e3) {
    y.from.fade_end_ms = js_min(t.length_ms, B + 1e3);
  }
  R = js_max((y.from.fade_end_ms - B) / (1.0 - N), 1e3);
  y.from.fade_start_ms = std::trunc(B - R * N);
  const double start_guess = std::trunc(F - T * G);
  y.to.fade_start_ms = start_guess >= 0.0 ? start_guess : 0.0;
  if (F - y.to.fade_start_ms < 1e3) {
    y.to.fade_start_ms = js_max(0.0, F - 1e3);
  }
  T = js_max((F - y.to.fade_start_ms) / G, 1e3);
  y.to.fade_end_ms = std::trunc(F + T * (1.0 - G));
  if (k) {
    if (truthy(a_end0) && truthy(b_start0)) {
      double et = -1.0;
      if (element(t.end_accompaniment_energy, 1) > -20.0 &&
          element(e.start_accompaniment_energy, 1) > -20.0) {
        et = 1e3;
      }
      if (element(t.end_accompaniment_energy, 2) > -20.0 &&
          element(e.start_accompaniment_energy, 2) > -20.0) {
        et = 2e3;
      }
      if (et != -1.0 && y.from.fade_end_ms - B > 2e3) {
        y.from.filter = MixFilter::HighPass;
        y.from.filter_start_ms = B;
        y.from.filter_end_ms = y.from.fade_end_ms;
        y.from.filter_from_hz = 20.0;
        y.from.filter_to_hz = et;
      }
      if (et != -1.0 && F - y.to.fade_start_ms > 2e3) {
        y.to.filter = MixFilter::HighPass;
        y.to.filter_start_ms = y.to.fade_start_ms;
        y.to.filter_end_ms = F;
        y.to.filter_from_hz = et;
        y.to.filter_to_hz = 20.0;
      }
    }
  } else {
    y.from.filter = MixFilter::LowPass;
    y.from.filter_start_ms = B;
    y.from.filter_end_ms = y.from.fade_end_ms;
    y.from.filter_from_hz = 4e3;
    y.from.filter_to_hz = 100.0;
    y.to.filter = MixFilter::HighPass;
    y.to.filter_start_ms = y.to.fade_start_ms;
    y.to.filter_end_ms = F;
    y.to.filter_from_hz = 4e3;
    y.to.filter_to_hz = 100.0;
  }
  const double nt = lower_of(y.from.fade_start_ms, y.from.filter_start_ms);
  y.from.mix_start_ms = nt != -1.0 ? non_negative(std::trunc(nt)) : -1.0;
  y.from.mix_end_ms =
      std::trunc(upper_of(y.from.fade_end_ms, y.from.filter_end_ms));
  const double rt = lower_of(y.to.fade_start_ms, y.to.filter_start_ms);
  y.to.mix_start_ms = rt != -1.0 ? non_negative(std::trunc(rt)) : -1.0;
  y.to.mix_end_ms = std::trunc(upper_of(y.to.fade_end_ms, y.to.filter_end_ms));
  y.to_start_ms = non_negative(B - (F - rt));
  y.from.mix_start_ms = js_min(y.from.mix_start_ms, y.to_start_ms);
  y.switch_ms = B;
  y.prepare_ms = y.from.mix_start_ms != -1.0
                     ? non_negative(std::trunc(y.from.mix_start_ms - 5e3))
                     : -1.0;
  return y;
}

MixPlan apply_atmosphere(const SongFeature &t, const SongFeature &e,
                         const Cues &n, const Cues &r) {
  MixPlan l = blank_plan(&t, &e);
  l.strategy = MixStrategy::Atmosphere;
  const Beats ab = beats_of(t);
  const Beats bb = beats_of(e);
  const bool d = !ab.empty() && !bb.empty();
  const double v = n.vocal_end != -1.0
                       ? non_negative(silence_end(t) - n.vocal_end)
                       : non_negative(kMaxLen - (t.length_ms - silence_end(t)));
  const double p = r.vocal_start != -1.0
                       ? non_negative(r.vocal_start - silence_start(e))
                       : non_negative(kMaxLen - silence_start(e));
  const double m = non_negative(js_min(v, p));
  l.from.curve = MixCurve::ReverseSLine;
  l.from.fade_start_ms = std::trunc(
      n.vocal_end != -1.0 ? n.vocal_end : non_negative(t.length_ms - kMaxLen));
  if (d) {
    const double g = snap_floor(ab, l.from.fade_start_ms, 2e3);
    if (finite(g)) {
      l.from.fade_start_ms = std::trunc(g);
    }
  }
  l.from.fade_end_ms = std::trunc(l.from.fade_start_ms + m);
  l.from.filter = MixFilter::LowPass;
  l.from.filter_start_ms = l.from.fade_start_ms;
  l.from.filter_end_ms = l.from.fade_end_ms;
  l.from.filter_from_hz = 2e4;
  l.from.filter_to_hz = 20.0;
  l.to.curve = MixCurve::SLine;
  l.to.fade_start_ms =
      r.vocal_start != -1.0 ? std::trunc(non_negative(r.vocal_start - m)) : 0.0;
  l.to.fade_start_ms = js_max(l.to.fade_start_ms, silence_start(e));
  if (d) {
    const double w = snap_ceil(bb, l.to.fade_start_ms, 2e3);
    if (finite(w)) {
      l.to.fade_start_ms = std::trunc(w);
    }
  }
  l.to.fade_end_ms = std::trunc(l.to.fade_start_ms + m);
  l.to.filter = MixFilter::HighPass;
  l.to.filter_start_ms = l.to.fade_start_ms;
  l.to.filter_end_ms = l.to.fade_end_ms;
  l.to.filter_from_hz = 2e4;
  l.to.filter_to_hz = 20.0;
  const double I = lower_of(l.from.fade_start_ms, l.from.filter_start_ms);
  l.to_start_ms = I != -1.0 ? std::trunc(non_negative(I)) : -1.0;
  l.from.mix_start_ms = I != -1.0 ? non_negative(std::trunc(I)) : -1.0;
  l.from.mix_end_ms =
      std::trunc(upper_of(l.from.fade_end_ms, l.from.filter_end_ms));
  const double C = lower_of(l.to.fade_start_ms, l.to.filter_start_ms);
  l.to.mix_start_ms = C != -1.0 ? non_negative(std::trunc(C)) : -1.0;
  l.to.mix_end_ms = std::trunc(upper_of(l.to.fade_end_ms, l.to.filter_end_ms));
  l.switch_ms = std::trunc(non_negative(l.to_start_ms + 0.5 * m));
  l.prepare_ms = l.from.mix_start_ms != -1.0
                     ? std::trunc(l.from.mix_start_ms - 5e3)
                     : -1.0;
  return l;
}

MixPlan apply_accompaniment(const SongFeature &t, const SongFeature &e,
                            const Cues &n, const Cues &r) {
  MixPlan p = blank_plan(&t, &e);
  p.strategy = MixStrategy::Accompaniment;
  const Beats ab = beats_of(t);
  const Beats bb = beats_of(e);
  const bool b = !ab.empty() && !bb.empty();
  const double g = first_cue({n.vocal_end, n.struct_end, n.music_end});
  const double y = first_cue({r.vocal_start, r.struct_start, r.music_start});
  const double w = non_negative(silence_end(t) - g);
  const double I = non_negative(y - silence_start(e));
  const double C = non_negative(js_min(w, I));
  const bool drums =
      (n.drum_end != -1.0 && r.drum_start != -1.0) ||
      (element_or(t.end_accompaniment_energy, 1, -999.0) > -30.0 &&
       element_or(e.start_accompaniment_energy, 1, -999.0) > -30.0);
  const double s = element_or(t.end_accompaniment_energy, 0, -999.0);
  const double u = element_or(e.start_accompaniment_energy, 0, -999.0);
  const bool c = s >= -20.0;
  const bool f = u >= -20.0;
  const MixCurve b_curve = c && f    ? MixCurve::Exp
                           : c && !f ? MixCurve::Log
                           : !c && f ? MixCurve::Exp
                                     : MixCurve::Log;
  p.from.curve = MixCurve::ReverseExp;
  p.from.fade_start_ms = std::trunc(non_negative(g));
  if (b) {
    const double A = snap_floor(ab, p.from.fade_start_ms, 2e3);
    if (finite(A)) {
      p.from.fade_start_ms = std::trunc(A);
    }
  }
  p.from.fade_end_ms = std::trunc(p.from.fade_start_ms + C);
  if (drums) {
    p.from.filter = MixFilter::HighPass;
    p.from.filter_start_ms = p.from.fade_start_ms;
    p.from.filter_end_ms = std::trunc(p.from.filter_start_ms + 0.5 * C);
    p.from.filter_from_hz = 20.0;
    p.from.filter_to_hz = 4e3;
  }
  p.to.curve = b_curve;
  p.to.fade_start_ms = std::trunc(non_negative(y - C));
  p.to.fade_start_ms = js_max(p.to.fade_start_ms, silence_start(e));
  if (b) {
    const double S = snap_ceil(bb, p.to.fade_start_ms, 2e3);
    if (finite(S)) {
      p.to.fade_start_ms = std::trunc(S);
    }
  }
  p.to.fade_end_ms = std::trunc(p.to.fade_start_ms + C);
  const double E = lower_of(p.from.fade_start_ms, p.from.filter_start_ms);
  p.from.mix_start_ms = E != -1.0 ? non_negative(std::trunc(E)) : -1.0;
  p.from.mix_end_ms =
      std::trunc(upper_of(p.from.fade_end_ms, p.from.filter_end_ms));
  const double Q = lower_of(p.to.fade_start_ms, p.to.filter_start_ms);
  p.to.mix_start_ms = Q != -1.0 ? non_negative(std::trunc(Q)) : -1.0;
  p.to.mix_end_ms = std::trunc(upper_of(p.to.fade_end_ms, p.to.filter_end_ms));
  p.to_start_ms = E != -1.0 ? std::trunc(non_negative(E)) : -1.0;
  p.switch_ms = std::trunc(non_negative(p.to_start_ms + 0.5 * C));
  p.prepare_ms = p.from.mix_start_ms != -1.0
                     ? non_negative(std::trunc(p.from.mix_start_ms - 5e3))
                     : -1.0;
  return p;
}

MixPlan apply_silence(const SongFeature &t, const SongFeature &e) {
  MixPlan s = blank_plan(&t, &e);
  s.strategy = MixStrategy::Silence;
  s.from.silence_ms = std::trunc(silence_end(t));
  s.to.silence_ms = std::trunc(silence_start(e));
  const double u = s.from.silence_ms;
  const double c = s.to.silence_ms;
  s.from.fade_start_ms = non_negative(std::trunc(u - 2e3));
  s.from.curve = MixCurve::ReverseSLine;
  s.from.fade_end_ms = s.from.fade_start_ms + 2e3;
  s.to.fade_start_ms = c;
  s.to.curve = MixCurve::SLine;
  s.to.fade_end_ms = s.to.fade_start_ms + 2e3;
  s.prepare_ms = non_negative(std::trunc(u - 5e3));
  s.to_start_ms = s.from.fade_start_ms;
  s.switch_ms = js_min(s.from.fade_start_ms + 1e3, t.length_ms);
  s.from.mix_start_ms = s.from.fade_start_ms;
  s.from.mix_end_ms = s.from.fade_end_ms;
  s.to.mix_start_ms = s.to.fade_start_ms;
  s.to.mix_end_ms = s.to.fade_end_ms;
  return s;
}

MixPlan apply_crossfade(const SongFeature &t, const SongFeature &e) {
  MixPlan s = blank_plan(&t, &e);
  s.strategy = MixStrategy::Crossfade;
  s.from.curve = MixCurve::ReverseSLine;
  s.to.curve = MixCurve::SLine;
  s.from.fade_start_ms = std::trunc(non_negative(t.length_ms - 5e3));
  s.to.fade_start_ms = 0.0;
  s.from.fade_end_ms = t.length_ms;
  s.to.fade_end_ms = 5e3;
  s.from.mix_start_ms = s.from.fade_start_ms;
  s.to.mix_start_ms = 0.0;
  s.from.mix_end_ms = t.length_ms;
  s.to.mix_end_ms = 5e3;
  s.prepare_ms = non_negative(s.from.fade_start_ms - 5e3);
  s.to_start_ms = s.from.fade_start_ms;
  s.switch_ms = std::trunc(s.from.fade_start_ms + 2500.0);
  return s;
}

double clamp_unit(double v) {
  if (std::isnan(v) || v < 0.0) {
    return 0.0;
  }
  return v > 1.0 ? 1.0 : v;
}

double progress(double t, double duration) {
  return clamp_unit(duration > 0.0 ? t / duration : t);
}

double curve_value(MixCurve curve, double t, double n) {
  const double r = progress(t, n);
  const auto ease_in = [&]() { return clamp_unit(std::pow(r, 2.0)); };
  const auto ease_out = [&]() {
    return clamp_unit(1.0 - std::pow(1.0 - r, 2.0));
  };
  const auto s_line = [&]() {
    const double i = 10.0;
    const double a = 1.0 / (1.0 + std::exp(-i * (r - 0.5)));
    const double s = 1.0 / (1.0 + std::exp(0.5 * i));
    const double u = 1.0 / (1.0 + std::exp(0.5 * -i));
    return clamp_unit((a - s) / (u - s));
  };
  switch (curve) {
  case MixCurve::Linear:
    return clamp_unit(r);
  case MixCurve::Log:
    return ease_out();
  case MixCurve::Exp:
    return ease_in();
  case MixCurve::SLine:
    return s_line();
  case MixCurve::ReverseLinear:
    return 1.0 - clamp_unit(r);
  case MixCurve::ReverseLog:
    return 1.0 - ease_out();
  case MixCurve::ReverseExp:
    return 1.0 - ease_in();
  case MixCurve::ReverseSLine:
    return 1.0 - s_line();
  case MixCurve::None:
    break;
  }
  return 0.0;
}

bool ordered(double start, double end) {
  return finite(start) && finite(end) && end > start && start >= 0.0;
}

void fill_volume(MixTrack &side, double start, double end) {
  if (side.curve == MixCurve::None || !ordered(start, end)) {
    return;
  }
  const double a = std::trunc(start);
  const double s = std::trunc(end);
  const double u = s - a;
  side.volume_times_ms.clear();
  side.volume_values.clear();
  if (!finite(u) || u <= 0.0) {
    return;
  }
  for (double d = 0.0; d <= u; d += 50.0) {
    side.volume_times_ms.push_back(a + d);
    side.volume_values.push_back(curve_value(side.curve, d, u));
  }
  if (side.volume_times_ms.back() != s) {
    side.volume_times_ms.push_back(s);
    side.volume_values.push_back(curve_value(side.curve, u, u));
  }
}

void fill_filter(MixTrack &side) {
  if (side.filter == MixFilter::None || !finite(side.filter_start_ms) ||
      !finite(side.filter_end_ms) ||
      !(side.filter_end_ms > side.filter_start_ms)) {
    return;
  }
  side.filter_times_ms.clear();
  side.filter_values_hz.clear();
  if (side.filter_end_ms - side.filter_start_ms < kEqValid) {
    return;
  }
  const double a = std::trunc(side.filter_start_ms);
  const double s = std::trunc(side.filter_end_ms);
  const double u = s - a;
  if (!finite(u) || u <= 0.0) {
    return;
  }
  const double step = u >= kEqValid && u <= 4e3 ? 300.0 : 500.0;
  std::vector<double> times;
  for (double l = 0.0; l <= u; l += step) {
    times.push_back(a + l);
  }
  if (times.back() != s) {
    times.push_back(s);
  }
  if (times.size() >= 2) {
    const std::size_t h = times.size();
    if (times[h - 1] - times[h - 2] < 200.0) {
      times.erase(times.begin() + static_cast<std::ptrdiff_t>(h - 2));
    }
  }
  const std::size_t count = times.size();
  double r = finite(side.filter_from_hz) && side.filter_from_hz > 0.0
                 ? side.filter_from_hz
                 : 20.0;
  double i = finite(side.filter_to_hz) && side.filter_to_hz > 0.0
                 ? side.filter_to_hz
                 : 2e4;
  bool reversed = false;
  if (r > i) {
    std::swap(r, i);
    reversed = true;
  }
  std::vector<double> values;
  if (count == 1) {
    values.push_back(js_round_tenth(r));
  } else {
    const double ratio = std::pow(i / r, 1.0 / static_cast<double>(count - 1));
    double c = r;
    for (std::size_t f = 0; f < count; ++f) {
      values.push_back(js_round_tenth(c));
      c *= ratio;
    }
    values.back() = js_round_tenth(i);
  }
  if (reversed) {
    std::reverse(values.begin(), values.end());
  }
  side.filter_times_ms = std::move(times);
  side.filter_values_hz = std::move(values);
}

void fill_tempo(MixPlan &plan) {
  MixTrack &e = plan.from;
  const MixTrack &n = plan.to;
  if (!(finite(e.mix_start_ms) && e.mix_start_ms >= 0.0 && finite(e.bpm) &&
        e.bpm > 0.0 && finite(n.bpm) && n.bpm > 0.0)) {
    return;
  }
  e.tempo_times_ms.clear();
  e.tempo_values.clear();
  if (!tempo_shift(e.bpm, n.bpm).tempo_change) {
    return;
  }
  const double t = e.mix_start_ms;
  const double ratio = n.bpm / e.bpm;
  if (!finite(t) || t < 0.0 || !finite(ratio) || ratio <= 0.0) {
    return;
  }
  const double base = std::trunc(t);
  const double count = 10.0;
  const double o = (ratio - 1.0) / count;
  for (int k = 0; k < 10; ++k) {
    e.tempo_times_ms.push_back(base + 500.0 * k);
    e.tempo_values.push_back(1.0 + o * static_cast<double>(k + 1));
  }
  e.tempo_values.back() = ratio;
}

MixPlan finalize(MixPlan plan, const SongFeature &a, const SongFeature &b) {
  if (plan.strategy != MixStrategy::None &&
      plan.strategy != MixStrategy::Crossfade && has_length(a) &&
      finite(plan.switch_ms) && !(plan.switch_ms >= a.length_ms - 6e4)) {
    return blank_plan(&a, nullptr);
  }
  const auto fades = [&]() {
    if (ordered(plan.from.fade_start_ms, plan.from.fade_end_ms)) {
      fill_volume(plan.from, plan.from.fade_start_ms, plan.from.fade_end_ms);
    }
    if (ordered(plan.to.fade_start_ms, plan.to.fade_end_ms)) {
      fill_volume(plan.to, plan.to.fade_start_ms, plan.to.fade_end_ms);
    }
  };
  switch (plan.strategy) {
  case MixStrategy::Rhythm:
    fades();
    fill_filter(plan.from);
    fill_filter(plan.to);
    fill_tempo(plan);
    break;
  case MixStrategy::Vocal:
  case MixStrategy::Atmosphere:
  case MixStrategy::Accompaniment:
    fades();
    fill_filter(plan.from);
    fill_filter(plan.to);
    break;
  case MixStrategy::Silence:
    fades();
    break;
  case MixStrategy::Crossfade: {
    if (has_length(a)) {
      const double o = std::trunc(a.length_ms);
      fill_volume(plan.from, non_negative(o - 5e3), o);
    }
    if (has_length(b)) {
      fill_volume(plan.to, 0.0, js_min(5e3, std::trunc(b.length_ms)));
    } else {
      fill_volume(plan.to, 0.0, 5e3);
    }
    break;
  }
  case MixStrategy::None:
    break;
  }
  return plan;
}

bool number(double v) { return finite(v); }

bool cues_ready(const Cues &c) {
  return number(c.vocal_start) && number(c.drum_start) &&
         number(c.struct_start) && number(c.music_start) &&
         number(c.vocal_end) && number(c.drum_end) && number(c.struct_end) &&
         number(c.music_end);
}

bool bpm_in_range(double bpm) {
  return !number(bpm) || (bpm >= 30.0 && bpm <= 240.0);
}

bool silence_edges(const SongFeature &a, const SongFeature &b) {
  return number(silence_end(a)) && number(silence_start(b));
}

bool beat_ready(const SongFeature &t) {
  return t.beat && number(t.beat->beats_per_bar) &&
         number(t.beat->beat_first) && t.beat->downbeats &&
         !t.beat->downbeats->empty();
}

bool genre_blocked(const SongFeature &t) {
  if (any_listed(split_list(t.genre, false), kUnsupportedGenres)) {
    return true;
  }
  for (std::int64_t id : t.genre_ids) {
    for (std::int64_t blocked : kUnsupportedGenreIds) {
      if (id == blocked) {
        return true;
      }
    }
  }
  return false;
}

bool rhythm_ready(const SongFeature &a, const SongFeature &b, const Cues &ca,
                  const Cues &cb) {
  return number(ca.drum_end) && number(ca.vocal_end) && number(cb.drum_start) &&
         number(cb.vocal_start) && number(a.length_ms) && number(a.bpm) &&
         number(b.bpm) && bpm_in_range(a.bpm) && bpm_in_range(b.bpm) &&
         beat_ready(a) && beat_ready(b);
}

bool rhythm_fits(const SongFeature &a, const SongFeature &b, const Cues &ca,
                 const Cues &cb) {
  if (ca.drum_end == -1.0 || cb.drum_start == -1.0) {
    return false;
  }
  const BpmMatch s = match_bpm(a.bpm, b.bpm, 0.12, nullptr, nullptr, false);
  if (!s.ok) {
    return false;
  }
  const double u = s.used_octave && s.side == 'A' ? s.scaled : a.bpm;
  const double c = s.used_octave && s.side == 'B' ? s.scaled : b.bpm;
  if (u < 75.0 || c < 75.0) {
    return false;
  }
  const double f = ca.vocal_end != -1.0 ? ca.vocal_end : a.length_ms - kMaxLen;
  const double l = cb.vocal_start != -1.0 ? cb.vocal_start : kMaxLen;
  const double h = ca.drum_end - f;
  const double d = non_negative(l - cb.drum_start);
  return h > 1e3 || d > 1e3;
}

bool vocal_fits(const SongFeature &a, const Cues &ca, const Cues &cb) {
  if (ca.vocal_end == -1.0 && cb.vocal_start == -1.0) {
    return false;
  }
  const double o = ca.vocal_end != -1.0 ? a.length_ms - ca.vocal_end : kMaxLen;
  const double s = cb.vocal_start != -1.0 ? cb.vocal_start : kMaxLen;
  return !(o < 1e3 || s < 1e3);
}

bool atmosphere_ready(const SongFeature &a, const SongFeature &b,
                      const Cues &ca, const Cues &cb) {
  return a.mode && b.mode && known_mode(a.mode) && known_mode(b.mode) &&
         number(element(a.end_spectrum, 1)) &&
         number(element(b.start_spectrum, 1)) &&
         number(element(a.end_accompaniment_energy, 0)) &&
         number(element(b.start_accompaniment_energy, 0)) &&
         number(ca.vocal_end) && number(cb.vocal_start) && number(a.length_ms);
}

bool atmosphere_fits(const SongFeature &a, const SongFeature &b, const Cues &ca,
                     const Cues &cb) {
  if (element(a.end_spectrum, 1) > -40.0 &&
      element(b.start_spectrum, 1) > -40.0) {
    return false;
  }
  if (!modes_compatible(a.mode, b.mode)) {
    return false;
  }
  const double d = std::fabs(element_or(a.end_accompaniment_energy, 0, 0.0) -
                             element_or(b.start_accompaniment_energy, 0, 0.0));
  if (d >= 10.0) {
    return false;
  }
  const double v = ca.vocal_end != -1.0 ? a.length_ms - ca.vocal_end : kMaxLen;
  const double p = cb.vocal_start != -1.0 ? cb.vocal_start : kMaxLen;
  return !(v < 1e3 || p < 1e3);
}

bool accompaniment_ready(const SongFeature &a, const SongFeature &b,
                         const Cues &ca, const Cues &cb) {
  const auto usable = [](double v) { return number(v) && v != -1.0; };
  return number(a.length_ms) &&
         (usable(ca.vocal_end) || usable(ca.struct_end) ||
          usable(ca.music_end)) &&
         (usable(cb.vocal_start) || usable(cb.struct_start) ||
          usable(cb.music_start)) &&
         a.mode && b.mode && known_mode(a.mode) && known_mode(b.mode) &&
         number(a.bpm) && number(b.bpm) && bpm_in_range(a.bpm) &&
         bpm_in_range(b.bpm);
}

bool accompaniment_fits(const SongFeature &a, const SongFeature &b,
                        const Cues &ca, const Cues &cb) {
  const double o = first_cue({ca.vocal_end, ca.struct_end, ca.music_end});
  const double s = first_cue({cb.vocal_start, cb.struct_start, cb.music_start});
  if (o == -1.0 || s == -1.0) {
    return false;
  }
  const double rest = a.length_ms - o;
  const BpmMatch c = match_bpm(a.bpm, b.bpm, 0.12, nullptr, nullptr, false);
  return (modes_compatible(a.mode, b.mode) && c.ok) ||
         (rest >= 1e3 && s >= 1e3);
}

bool silence_ready(const SongFeature &a, const SongFeature &b) {
  const double l = a.silence_time ? a.silence_time->start : kNaN;
  const double h = silence_end(a);
  const double d = silence_start(b);
  const double v = b.silence_time ? b.silence_time->end : kNaN;
  const bool p = number(l) && number(h);
  const bool m = number(d) && number(v);
  bool ok = true;
  if (!p && !m) {
    ok = false;
  }
  if (number(h) && number(a.length_ms) && !(h >= a.length_ms - kMaxLen)) {
    ok = false;
  }
  if (number(d) && !(d < kMaxLen)) {
    ok = false;
  }
  return ok;
}

bool silence_fits(const SongFeature &a, const SongFeature &b) {
  const auto valid = [](const SongFeature &t) {
    return t.silence_time && finite(t.silence_time->start) &&
           finite(t.silence_time->end);
  };
  return valid(a) || valid(b);
}

void prepare(SongFeature &t, bool outgoing) {
  if (t.mode) {
    if (const auto name = normalize_mode(*t.mode)) {
      t.mode = std::string(*name);
    }
  }
  t.bpm = merge_bpm(t.bpm, t.rep_bpm);
  if (outgoing) {
    t.bpm =
        lift_bpm(t.bpm, t.genre, drum_end_cue(t), element(t.end_spectrum, 1));
  } else {
    t.bpm = lift_bpm(t.bpm, t.genre, drum_start_cue(t),
                     element(t.start_spectrum, 1));
  }
}

}

MixPlan plan_automix(const SongFeature &from, const SongFeature &to) {
  if (!has_length(from) || !has_length(to)) {
    return MixPlan{};
  }
  SongFeature a = from;
  SongFeature b = to;
  prepare(a, true);
  prepare(b, false);
  const BpmMatch octave =
      match_bpm(a.bpm, b.bpm, 0.12, &a.genre, &b.genre, false);
  if (octave.ok && octave.used_octave && octave.side != 0) {
    if (octave.side == 'A') {
      a.bpm = octave.scaled;
    } else {
      b.bpm = octave.scaled;
    }
  }
  const Cues ca = cue_points(a);
  const Cues cb = cue_points(b);
  bool missing = false;

  if (!(a.genre && b.genre)) {
    missing = true;
  } else if (genre_blocked(a) || genre_blocked(b)) {
    return finalize(blank_plan(&a, &b), a, b);
  }

  if (!rhythm_ready(a, b, ca, cb)) {
    missing = true;
  } else if (rhythm_fits(a, b, ca, cb)) {
    if (number(ca.vocal_end) && number(ca.drum_end) && number(cb.vocal_start) &&
        number(cb.drum_start) && number(a.length_ms) && silence_edges(a, b)) {
      return finalize(apply_rhythm(a, b, ca, cb), a, b);
    }
    missing = true;
  }

  if (!(number(ca.vocal_end) && number(cb.vocal_start) &&
        number(a.length_ms))) {
    missing = true;
  } else if (vocal_fits(a, ca, cb)) {
    if (number(ca.drum_end) && number(cb.drum_start) &&
        number(element(a.end_accompaniment_energy, 1)) &&
        number(element(b.start_accompaniment_energy, 1)) &&
        silence_edges(a, b)) {
      return finalize(apply_vocal(a, b, ca, cb), a, b);
    }
    missing = true;
  }

  if (!atmosphere_ready(a, b, ca, cb)) {
    missing = true;
  } else if (atmosphere_fits(a, b, ca, cb)) {
    if (number(ca.vocal_end) && number(cb.vocal_start) && number(a.length_ms) &&
        silence_edges(a, b)) {
      return finalize(apply_atmosphere(a, b, ca, cb), a, b);
    }
    missing = true;
  }

  if (!accompaniment_ready(a, b, ca, cb)) {
    missing = true;
  } else if (accompaniment_fits(a, b, ca, cb)) {
    if (cues_ready(ca) && cues_ready(cb) && number(a.length_ms) &&
        number(element(a.end_accompaniment_energy, 1)) &&
        number(element(b.start_accompaniment_energy, 1)) &&
        silence_edges(a, b)) {
      return finalize(apply_accompaniment(a, b, ca, cb), a, b);
    }
    missing = true;
  }

  if (!silence_ready(a, b)) {
    missing = true;
  } else if (silence_fits(a, b)) {
    if (silence_edges(a, b)) {
      return finalize(apply_silence(a, b), a, b);
    }
    missing = true;
  }

  if (missing) {
    return finalize(apply_crossfade(a, b), a, b);
  }
  return finalize(blank_plan(&a, &b), a, b);
}

}
