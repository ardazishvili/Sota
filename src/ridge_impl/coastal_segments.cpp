#include "ridge_impl/coastal_segments.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "tal/random_number_generator.h"
#include "tal/tmath.h"

namespace sota {
namespace {

struct Choice {
  int beaches;
  int cliffs;
  bool rock_first;
};

// Distances along the displaced shoreline are in tile diameters.
std::vector<Choice> arrangements(double length, bool closed, Vector2 playa, Vector2 cliff) {
  constexpr double epsilon = 0.000001;
  const double minimum = static_cast<double>(playa.x) + cliff.x;
  const double maximum = static_cast<double>(playa.y) + cliff.y;
  std::vector<Choice> choices;
  const int limit = static_cast<int>(std::floor((length + epsilon) / minimum));
  for (int pairs = 0; pairs <= limit; ++pairs) {
    const double low = minimum * pairs - epsilon;
    const double high = maximum * pairs + epsilon;
    if (pairs > 0 && length >= low && length <= high) {
      choices.push_back({pairs, pairs, false});
      choices.push_back({pairs, pairs, true});
    }
    // A loop needs even counts to keep the two runs at the seam distinct.
    if (closed && pairs > 0) continue;
    if (length >= low + playa.x && length <= high + playa.y) choices.push_back({pairs + 1, pairs, false});
    if (length >= low + cliff.x && length <= high + cliff.y) choices.push_back({pairs, pairs + 1, true});
  }
  return choices;
}

}  // namespace

void CoastalSegments::generate(double length, bool p_closed, int64_t seed_value, Vector2 playa, Vector2 cliff,
                               Vector2 width, Vector2 height, double p_transition, const FloatArray& scores,
                               double midpoint) {
  ERR_FAIL_COND(!std::isfinite(length) || length <= 0 || length * 6 > std::numeric_limits<int>::max());
  ERR_FAIL_COND(!(playa.x > 0 && cliff.x > 0 && playa.y >= playa.x && cliff.y >= cliff.x));
  ERR_FAIL_COND((length + 0.000001) / (playa.x + cliff.x) >= std::numeric_limits<int>::max() / 2);
  const int samples = std::max(1, static_cast<int>(std::ceil(length * 6.0)));
  ERR_FAIL_COND(scores.size() != samples);

  total = length;
  closed = p_closed;
  transition = p_transition;
  phase = 0.0;
  runs.clear();
  Ref<RandomNumberGenerator> rng;
  rng.instantiate();
  rng->set_seed(seed_value);

  auto choices = arrangements(length, closed, playa, cliff);
  fallback = choices.empty();
  if (fallback) choices.push_back(midpoint > 0.0 ? Choice{0, 1, true} : Choice{1, 0, false});

  double best = -std::numeric_limits<double>::infinity();
  std::vector<Run> candidate;
  for (int attempt = 0; attempt < 32; ++attempt) {
    const int count = static_cast<int>(choices.size());
    const int pick = count > 32 ? rng->randi_range(0, count - 1) : attempt % count;
    const Choice choice = choices[pick];
    const int size = choice.beaches + choice.cliffs;
    double remaining_min = static_cast<double>(playa.x) * choice.beaches + static_cast<double>(cliff.x) * choice.cliffs;
    double remaining_max = static_cast<double>(playa.y) * choice.beaches + static_cast<double>(cliff.y) * choice.cliffs;
    double start = 0.0;
    candidate.clear();
    for (int i = 0; i < size; ++i) {
      const bool rock = (i + choice.rock_first) % 2 == 1;
      const Vector2 bounds = rock ? cliff : playa;
      remaining_min -= bounds.x;
      remaining_max -= bounds.y;
      // Reserve enough length for every subsequent minimum and maximum.
      const double low = std::max(static_cast<double>(bounds.x), length - start - remaining_max);
      const double high = std::min(static_cast<double>(bounds.y), length - start - remaining_min);
      const double span = i + 1 == size ? length - start : rng->randf_range(low, high);
      candidate.push_back({start, span, rock});
      start += span;
    }

    // Score each candidate at identical locations so longer runs carry more weight.
    const double rotation = closed ? rng->randf() * length : 0.0;
    const int shift = static_cast<int>(std::round(rotation * samples / length));
    double score = 0.0;
    int index = 0;
    for (int i = 0; i < samples; ++i) {
      const double offset = (i + 0.5) * length / samples;
      while (index + 1 < size && offset >= candidate[index + 1].start) ++index;
      const double exposure = scores[(i + shift) % samples];
      score += candidate[index].rock ? exposure : -exposure;
    }
    if (score > best) {
      best = score;
      runs.swap(candidate);
      phase = rotation;
    }
  }
  for (Run& run : runs) {
    run.width = rng->randf_range(width.x, width.y);
    run.height = rng->randf_range(height.x, height.y);
  }
}

Array CoastalSegments::get_runs() const {
  Array result;
  for (const Run& run : runs) {
    Dictionary data;
    data["start"] = run.start;
    data["length"] = run.length;
    data["rock"] = run.rock;
    data["width"] = run.width;
    data["height"] = run.height;
    result.push_back(data);
  }
  return result;
}

Vector3 CoastalSegments::sample(double offset) const {
  ERR_FAIL_COND_V(runs.empty(), Vector3());
  const double t = closed ? Math::fposmod(offset - phase, total) : std::clamp(offset, 0.0, total);
  const int size = static_cast<int>(runs.size());
  int index = 0;
  while (index + 1 < size && t >= runs[index + 1].start) ++index;
  const Run& run = runs[index];
  const Vector3 value = run.profile();
  if (transition <= 0.0 || size == 1) return value;

  // Center transitions on nominal boundaries and keep neighboring blends apart.
  for (int direction : {-1, 1}) {
    const int neighbor = index + direction;
    if (!closed && (neighbor < 0 || neighbor >= size)) continue;
    const Run& other = runs[(neighbor + size) % size];
    const double half = std::min({transition, run.length, other.length}) * 0.5;
    const double distance = direction < 0 ? t - run.start : run.start + run.length - t;
    if (distance < half) {
      return value.lerp(other.profile(), Math::smoothstep(-half, half, -distance));
    }
  }
  return value;
}

void CoastalSegments::_bind_methods() {
  ClassDB::bind_method(D_METHOD("generate", "length", "closed", "seed_value", "playa", "cliff", "width", "height",
                                "transition", "scores", "midpoint"),
                       &CoastalSegments::generate);
  ClassDB::bind_method(D_METHOD("sample", "offset"), &CoastalSegments::sample);
  ClassDB::bind_method(D_METHOD("get_runs"), &CoastalSegments::get_runs);
  ClassDB::bind_method(D_METHOD("get_fallback"), &CoastalSegments::get_fallback);
  ClassDB::bind_method(D_METHOD("get_phase"), &CoastalSegments::get_phase);
  ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "runs"), "", "get_runs");
  ADD_PROPERTY(PropertyInfo(Variant::BOOL, "fallback"), "", "get_fallback");
  ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "phase"), "", "get_phase");
}

}  // namespace sota
