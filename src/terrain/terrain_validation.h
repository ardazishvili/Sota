#pragma once

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "terrain/terrain_descriptors.h"
#include "terrain/terrain_settings.h"
#include "terrain/terrain_state.h"

namespace sota {

struct TerrainFinding {
  std::vector<TileId> tiles;
  std::vector<TerrainRiverSegment> segments;
  std::optional<geometry::Point> location;
  std::optional<double> measured;
  std::optional<double> threshold;
  std::string explanation;
};

enum class TerrainRuleStatus { Pending, Unavailable, Unbound, Checked };

// Each finding inherits the rule ID, severity and producer pass of its result.
struct TerrainRuleResult {
  TerrainRule rule;
  TerrainPassId after;
  std::span<const TerrainDataId> requires_data;
  TerrainRuleStatus status = TerrainRuleStatus::Pending;
  std::vector<TerrainDataId> missing;
  std::vector<TerrainFinding> findings;
};

class TerrainValidation {
 public:
  using Handler = std::function<std::vector<TerrainFinding>(const TerrainRule&, const TerrainState&,
                                                           const TerrainSettings&)>;

  explicit TerrainValidation(TerrainExecutionProfileId profile);
  explicit TerrainValidation(TerrainTopology topology);

  void bind(TerrainRuleId id, Handler handler);
  // Override an existing one-sided warning threshold in the rule's native units.
  bool set_warning_threshold(TerrainRuleId id, double value);
  bool set_relative_tolerance(TerrainRuleId id, double value);
  TerrainExecutionProfileId profile() const { return _profile; }
  // Recheck a snapshot independently of the executor. Empty, published
  // containers are valid inputs. Results are owned by this validator.
  const std::vector<TerrainRuleResult>& validate(const TerrainState& state, const TerrainSettings& settings);
  const std::vector<TerrainRuleResult>& results() const { return _results; }

 private:
  friend class TerrainExecutor;

  void update_inputs(const TerrainState& state, const TerrainPass* pass);
  bool check_after(const TerrainPass& pass, const TerrainState& state, const TerrainSettings& settings);
  void check(TerrainRuleResult& result, const TerrainState& state, const TerrainSettings& settings) const;

  TerrainExecutionProfileId _profile;
  std::vector<TerrainRuleResult> _results;
  std::map<TerrainRuleId, Handler> _handlers;
};

}  // namespace sota
