#pragma once

#include <functional>
#include <map>
#include <vector>

#include "terrain/terrain_descriptors.h"
#include "terrain/terrain_settings.h"
#include "terrain/terrain_state.h"

namespace sota {

enum class TerrainPassStatus { Executed, Reused, Skipped, Failed, Blocked };

struct TerrainPassTrace {
  TerrainPassId id;
  TerrainPassStatus status;
  double milliseconds = 0.0;
};

// Owns completed results. Handlers receive immutable previous results and a
// separate output state; only the current pass's declared fields are published.
class TerrainExecutor {
 public:
  using Handler = std::function<bool(const TerrainPass&, const TerrainState&, TerrainState&, const TerrainSettings&)>;

  explicit TerrainExecutor(TerrainExecutionProfileId profile);

  void bind(TerrainExecutionId execution, Handler handler);
  void invalidate(TerrainPassId pass);
  void invalidate(TerrainParameterId parameter);
  void invalidate(TerrainDataId input);
  void set_authored_inputs(const std::optional<TileBiomeField>& biomes,
                           const std::optional<AuthoredRiverPaths>& rivers);
  bool execute(int maximum_stage, const TerrainSettings& settings, const TerrainAdapterSettings& adapter = {});

  const TerrainState& state() const { return _state; }
  const std::vector<TerrainPassTrace>& trace() const { return _trace; }
  bool running() const { return _running; }

 private:
  enum class Completion { Dirty, Complete, Skipped };

  bool has_data(TerrainDataId id) const;
  void clear_outputs(const TerrainPass& pass);
  void publish_outputs(const TerrainPass& pass, TerrainState& outputs);
  bool condition_enabled(const TerrainPass& pass, const TerrainSettings& settings) const;
  void update_settings(const TerrainSettings& settings, const TerrainAdapterSettings& adapter);

  std::span<const TerrainPass> _passes;
  TerrainState _state;
  std::map<TerrainPassId, Completion> _completion;
  std::map<TerrainExecutionId, Handler> _handlers;
  std::optional<TerrainSettings> _settings;
  TerrainAdapterSettings _adapter;
  std::vector<TerrainPassTrace> _trace;
  bool _running = false;
};

}  // namespace sota
