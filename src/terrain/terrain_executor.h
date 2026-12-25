#pragma once

#include <functional>
#include <map>
#include <vector>

#include "terrain/terrain_descriptors.h"
#include "terrain/terrain_settings.h"
#include "terrain/terrain_state.h"
#include "terrain/terrain_validation.h"

namespace sota {

enum class TerrainPassStatus { Executed, Reused, Skipped, Failed, Blocked };
enum class TerrainValidationMode { ReportOnly, StopOnError };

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
  using Progress = std::function<void(const TerrainPass&, bool completed)>;

  explicit TerrainExecutor(TerrainExecutionProfileId profile);

  void bind(TerrainExecutionId execution, Handler handler);
  void set_progress_handler(Progress handler);
  // Install a profile-matched validator, or pass nullopt to disable checks.
  bool set_validation(std::optional<TerrainValidation> validation,
                      TerrainValidationMode mode = TerrainValidationMode::ReportOnly);
  const std::optional<TerrainValidation>& validation() const { return _validation; }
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
  bool execute_pass(const TerrainPass& pass, const TerrainSettings& settings);
  void clear_outputs(const TerrainPass& pass);
  void publish_outputs(const TerrainPass& pass, TerrainState& outputs);
  bool condition_enabled(const TerrainPass& pass, const TerrainSettings& settings) const;
  void update_settings(const TerrainSettings& settings, const TerrainAdapterSettings& adapter);

  TerrainExecutionProfileId _profile;
  std::optional<TerrainValidation> _validation;
  TerrainValidationMode _validation_mode = TerrainValidationMode::ReportOnly;
  std::span<const TerrainPass> _passes;
  TerrainState _state;
  std::map<TerrainPassId, Completion> _completion;
  std::map<TerrainExecutionId, Handler> _handlers;
  Progress _progress;
  std::optional<TerrainSettings> _settings;
  TerrainAdapterSettings _adapter;
  std::vector<TerrainPassTrace> _trace;
  bool _running = false;
};

}  // namespace sota
