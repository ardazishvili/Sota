#include "terrain/terrain_executor.h"

#include <algorithm>
#include <chrono>
#include <set>
#include <utility>

#include "terrain_catalog.generated.h"

namespace sota {
namespace {

template <typename Values, typename Value>
bool contains(const Values& values, Value value) {
  return std::ranges::find(values, value) != values.end();
}

}  // namespace

TerrainExecutor::TerrainExecutor(TerrainExecutionProfileId profile) : _profile(profile) {
  const auto found = std::ranges::find(terrain_execution_profiles, profile, &TerrainExecutionProfile::id);
  if (found != terrain_execution_profiles.end()) {
    _passes = found->passes;
    for (const auto& pass : _passes) {
      _completion.emplace(pass.id, Completion::Dirty);
    }
  }
}

bool TerrainExecutor::set_validation(std::optional<TerrainValidation> validation, TerrainValidationMode mode) {
  if (_running || (validation && validation->profile() != _profile)) {
    return false;
  }
  _validation = std::move(validation);
  _validation_mode = mode;
  if (_validation) {
    _validation->update_inputs(_state, nullptr);
  }
  return true;
}

void TerrainExecutor::set_progress_handler(Progress handler) {
  if (!_running) {
    _progress = std::move(handler);
  }
}

void TerrainExecutor::bind(TerrainExecutionId execution, Handler handler) {
  if (_running) {
    return;
  }
  _handlers.insert_or_assign(execution, std::move(handler));
  for (const auto& pass : _passes) {
    if (pass.execution == execution) {
      invalidate(pass.id);
    }
  }
}

void TerrainExecutor::invalidate(TerrainPassId id) {
  if (_running) {
    return;
  }
  std::set<TerrainPassId> invalid{id};
  for (const auto& pass : _passes) {
    if (invalid.contains(pass.id) || std::ranges::any_of(pass.dependencies, [&](auto dependency) {
          return invalid.contains(dependency);
        })) {
      invalid.insert(pass.id);
      _completion.at(pass.id) = Completion::Dirty;
      clear_outputs(pass);
    }
  }
}

void TerrainExecutor::invalidate(TerrainParameterId parameter) {
  for (const auto& pass : _passes) {
    if (contains(pass.parameters, parameter)) {
      invalidate(pass.id);
    }
  }
}

void TerrainExecutor::invalidate(TerrainDataId input) {
  for (const auto& pass : _passes) {
    if (contains(pass.requires_data, input) || std::ranges::any_of(pass.optional_requires, [&](const auto& optional) {
          return optional.data == input;
        })) {
      invalidate(pass.id);
    }
  }
}

void TerrainExecutor::set_authored_inputs(const std::optional<TileBiomeField>& biomes,
                                          const std::optional<AuthoredRiverPaths>& rivers) {
  if (_running) {
    return;
  }
  if (_state.authored_biomes != biomes) {
    _state.authored_biomes = biomes;
    invalidate(TerrainDataId::AUTHORED_BIOMES);
  }
  if (_state.authored_rivers != rivers) {
    _state.authored_rivers = rivers;
    invalidate(TerrainDataId::AUTHORED_RIVERS);
  }
}

bool TerrainExecutor::has_data(TerrainDataId id) const {
  bool available = false;
  visit_terrain_data(_state, [&](const auto& descriptor, const auto& field) {
    if (descriptor.id == id) {
      available = field.has_value();
    }
  });
  return available;
}

void TerrainExecutor::clear_outputs(const TerrainPass& pass) {
  visit_terrain_data(_state, [&](const auto& descriptor, auto& field) {
    if (contains(pass.produces, descriptor.id)) {
      field.reset();
    }
  });
  if (_validation) {
    _validation->update_inputs(_state, &pass);
  }
}

void TerrainExecutor::publish_outputs(const TerrainPass& pass, TerrainState& outputs) {
  visit_terrain_data_members([&](const auto& descriptor, auto member) {
    if (contains(pass.produces, descriptor.id)) {
      _state.*member = std::move(outputs.*member);
    }
  });
  if (_validation) {
    _validation->update_inputs(_state, &pass);
  }
}

bool TerrainExecutor::condition_enabled(const TerrainPass& pass, const TerrainSettings& settings) const {
  if (!pass.condition) {
    return true;
  }
  bool enabled = false;
  visit_terrain_parameters([&](const auto& descriptor, auto traits) {
    using Traits = decltype(traits);
    if constexpr (std::is_same_v<typename Traits::Value, bool>) {
      if (descriptor.id == *pass.condition) {
        enabled = Traits::get(settings);
      }
    }
  });
  return enabled;
}

void TerrainExecutor::update_settings(const TerrainSettings& settings, const TerrainAdapterSettings& adapter) {
  if (_settings) {
    visit_terrain_parameters([&](const auto& descriptor, auto traits) {
      using Traits = decltype(traits);
      if constexpr (std::is_same_v<typename Traits::Settings, TerrainSettings>) {
        if (Traits::get(*_settings) != Traits::get(settings)) {
          invalidate(descriptor.id);
        }
      } else {
        if (Traits::get(_adapter) != Traits::get(adapter)) {
          invalidate(descriptor.id);
        }
      }
    });
  }
  _settings = settings;
  _adapter = adapter;
}

bool TerrainExecutor::execute_pass(const TerrainPass& pass, const TerrainSettings& settings) {
  auto& completion = _completion.at(pass.id);
  if (completion == Completion::Complete) {
    _trace.push_back({pass.id, TerrainPassStatus::Reused});
    return true;
  }
  if (!std::ranges::all_of(pass.requires_data, [&](auto input) { return has_data(input); })) {
    _trace.push_back({pass.id, TerrainPassStatus::Blocked});
    return false;
  }
  const auto handler = _handlers.find(pass.execution);
  _trace.push_back({pass.id, TerrainPassStatus::Failed});
  if (handler == _handlers.end() || !handler->second) {
    return false;
  }
  TerrainState outputs;
  const auto start = std::chrono::steady_clock::now();
  const bool success = handler->second(pass, _state, outputs, settings);
  _trace.back().milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
  bool valid = success;
  visit_terrain_data(outputs, [&](const auto& descriptor, const auto& field) {
    if (contains(pass.produces, descriptor.id)) {
      valid &= field.has_value() || contains(pass.optional_produces, descriptor.id);
    }
  });
  if (!valid) {
    return false;
  }
  publish_outputs(pass, outputs);
  completion = Completion::Complete;
  _trace.back().status = TerrainPassStatus::Executed;
  return true;
}

bool TerrainExecutor::execute(int maximum_stage, const TerrainSettings& settings, const TerrainAdapterSettings& adapter) {
  if (_running || _passes.empty()) {
    return false;
  }
  _trace.clear();
  update_settings(settings, adapter);
  for (const auto& pass : _passes) {
    if (static_cast<int>(pass.id) > maximum_stage && _completion.at(pass.id) != Completion::Dirty) {
      invalidate(pass.id);
    }
  }
  _running = true;
  struct RunningGuard {
    bool& running;
    ~RunningGuard() { running = false; }
  } guard{_running};

  for (const auto& pass : _passes) {
    if (static_cast<int>(pass.id) > maximum_stage) {
      break;
    }
    if (!condition_enabled(pass, settings)) {
      _completion.at(pass.id) = Completion::Skipped;
      _trace.push_back({pass.id, TerrainPassStatus::Skipped});
      continue;
    }
    if (_progress) {
      _progress(pass, false);
    }
    if (!execute_pass(pass, settings)) {
      return false;
    }
    if (_progress) {
      _progress(pass, true);
    }
    if (_validation && _validation->check_after(pass, _state, settings) &&
        _validation_mode == TerrainValidationMode::StopOnError) {
      return false;
    }
  }
  return true;
}

}  // namespace sota
