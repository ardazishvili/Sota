#include "terrain/terrain_validation_bridge.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "polyhedron/hex_polyhedron.h"
#include "ridge_impl/ridge_hex_grid.h"
#include "terrain/terrain_snapshot_data.h"
#include "terrain_catalog.generated.h"

namespace sota {
namespace {

Dictionary describe_finding(const TerrainFinding& finding) {
  Dictionary item;
  item["explanation"] = String(finding.explanation.c_str());
  Array tiles;
  for (const auto id : finding.tiles) {
    tiles.push_back(id);
  }
  item["tiles"] = tiles;
  Array segments;
  for (const auto& segment : finding.segments) {
    Array link;
    link.push_back(segment.upstream);
    link.push_back(segment.downstream);
    segments.push_back(link);
  }
  item["segments"] = segments;
  if (finding.location) {
    Array point;
    point.push_back(finding.location->x);
    point.push_back(finding.location->y);
    point.push_back(finding.location->z);
    item["location"] = point;
  }
  if (finding.measured && std::isfinite(*finding.measured)) {
    item["measured"] = *finding.measured;
  }
  if (finding.threshold) {
    item["threshold"] = *finding.threshold;
  }
  return item;
}

Dictionary describe_result(const TerrainRuleResult& result) {
  Dictionary item;
  item["rule"] = String(result.rule.identifier.data());
  item["severity"] = result.rule.severity == TerrainSeverity::Error ? "error" : "warning";
  const auto pass = std::ranges::find(terrain_passes, result.after, &TerrainPass::id);
  item["pass"] = String(pass->identifier.data());
  switch (result.status) {
    case TerrainRuleStatus::Pending: item["status"] = "pending"; break;
    case TerrainRuleStatus::Unavailable: item["status"] = "unavailable"; break;
    case TerrainRuleStatus::Unbound: item["status"] = "unbound"; break;
    case TerrainRuleStatus::Checked: item["status"] = "checked"; break;
  }
  Array missing;
  for (const auto input : result.missing) {
    const auto descriptor = std::ranges::find(terrain_data, input, &TerrainDataDescriptor::id);
    missing.push_back(String(descriptor->name.data()));
  }
  item["missing"] = missing;
  Array findings;
  for (const auto& finding : result.findings) {
    findings.push_back(describe_finding(finding));
  }
  item["findings"] = findings;
  return item;
}

void report_progress(const TerrainPass& pass, bool completed) {
  print(completed ? "SOTA_PASS_COMPLETED " : "SOTA_PASS_STARTED ", String(pass.identifier.data()));
}

}  // namespace

void TerrainValidationBridge::_bind_methods() {
  ClassDB::bind_method(D_METHOD("snapshot", "terrain"), &TerrainValidationBridge::snapshot);
  ClassDB::bind_method(D_METHOD("track_passes", "terrain"), &TerrainValidationBridge::track_passes);
  ClassDB::bind_method(D_METHOD("run", "terrain", "maximum_stage", "limits"), &TerrainValidationBridge::run);
}

Dictionary TerrainValidationBridge::snapshot(Node* terrain) const {
  if (auto* grid = Object::cast_to<RidgeHexGrid>(terrain)) {
    return make_terrain_snapshot_data(grid->_executor.state());
  }
  if (auto* globe = Object::cast_to<Polyhedron>(terrain)) {
    return make_terrain_snapshot_data(globe->_executor.state());
  }
  return {};
}

void TerrainValidationBridge::track_passes(Node* terrain) {
  if (auto* grid = Object::cast_to<RidgeHexGrid>(terrain)) {
    grid->_executor.set_progress_handler(report_progress);
  } else if (auto* globe = Object::cast_to<Polyhedron>(terrain)) {
    globe->_executor.set_progress_handler(report_progress);
  }
}

Dictionary TerrainValidationBridge::run(Node* terrain, int maximum_stage, const Dictionary& limits) {
  auto* grid = Object::cast_to<RidgeHexGrid>(terrain);
  auto* globe = Object::cast_to<Polyhedron>(terrain);
  if ((!grid && !globe) || maximum_stage < 1 || maximum_stage > static_cast<int>(terrain_passes.size())) {
    return {};
  }
  auto& executor = grid ? grid->_executor : globe->_executor;
  const auto profile = grid ? TerrainExecutionProfileId::RidgeGrid : TerrainExecutionProfileId::Polyhedron;
  TerrainValidation validation(profile);
  for (const auto& rule : terrain_rules) {
    const String name(rule.identifier.data());
    if (!limits.has(name)) {
      continue;
    }
    const double limit = limits[name];
    const bool accepted = rule.relative_tolerance ? validation.set_relative_tolerance(rule.id, limit)
                                                  : validation.set_warning_threshold(rule.id, limit);
    if (!accepted) {
      return {};
    }
  }
  if (!executor.set_validation(std::move(validation), TerrainValidationMode::StopOnError)) {
    return {};
  }
  bool success;
  if (grid) {
    grid->_generation_stage = maximum_stage;
    success = grid->execute_terrain(false);
  } else {
    success = globe->execute_terrain(maximum_stage);
  }
  Dictionary output;
  output["trace"] = make_terrain_execution_trace(executor, profile);
  output["summary"] = make_terrain_snapshot_summary(executor.state());
  Array results;
  bool has_error = false;
  for (const auto& result : executor.validation()->results()) {
    results.push_back(describe_result(result));
    has_error |= result.rule.severity == TerrainSeverity::Error && !result.findings.empty();
  }
  output["rules"] = results;
  output["status"] = has_error ? "invalid" : success ? "completed" : "failed";
  executor.set_validation(std::nullopt);
  return output;
}

}  // namespace sota
