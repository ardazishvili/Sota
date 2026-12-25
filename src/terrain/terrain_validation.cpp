#include "terrain/terrain_validation.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <set>
#include <utility>

#include "terrain/terrain_hydrology.h"
#include "terrain/terrain_snapshot_conversion.h"
#include "terrain_catalog.generated.h"

namespace sota {

namespace {

TerrainFinding tile_issue(std::vector<TileId> tiles, std::string explanation) {
  TerrainFinding finding;
  finding.tiles = std::move(tiles);
  finding.explanation = std::move(explanation);
  return finding;
}

bool finite_point(const geometry::Point& point) {
  return snapshot_point(point).has_value();
}

std::vector<TerrainFinding> check_terrain_state(const TerrainRule&, const TerrainState& state,
                                                const TerrainSettings&) {
  std::vector<TerrainFinding> findings;
  const auto& geometry = *state.base_geometry;
  const auto& biomes = *state.base_biomes;
  const auto& hydrology = *state.base_hydrology;
  for (const auto& [id, tile] : geometry) {
    if (!biomes.contains(id)) {
      findings.push_back(tile_issue({id}, "Missing base biome"));
    }
    if (!hydrology.contains(id)) {
      findings.push_back(tile_issue({id}, "Missing base hydrology"));
    }
    if (!finite_point(tile.center) || !std::isfinite(tile.summit) ||
        !std::ranges::all_of(tile.corners, finite_point) ||
        !std::ranges::all_of(tile.triangles, [](const auto& triangle) {
          return std::ranges::all_of(triangle, finite_point);
        })) {
      findings.push_back(tile_issue({id}, "Nonfinite base geometry"));
    }
    if (tile.corners.empty() || tile.triangles.empty()) {
      findings.push_back(tile_issue({id}, "Missing base polygon or triangles"));
    }
  }
  for (const auto& [id, biome] : biomes) {
    if (!geometry.contains(id)) {
      findings.push_back(tile_issue({id}, "Biome references a tile without base geometry"));
    }
  }
  for (const auto& [id, tile] : hydrology) {
    if (!geometry.contains(id)) {
      findings.push_back(tile_issue({id}, "Hydrology references a tile without base geometry"));
    }
    if (!std::isfinite(tile.elevation)) {
      findings.push_back(tile_issue({id}, "Nonfinite drainage elevation"));
    }
  }
  return findings;
}

std::vector<TerrainFinding> check_terrain_topology(const TerrainRule&, const TerrainState& state,
                                                   const TerrainSettings&) {
  std::vector<TerrainFinding> findings;
  const auto& terrain = *state.base_hydrology;
  for (const auto& [id, tile] : terrain) {
    if (*state.topology == TerrainTopology::Closed && tile.boundary) {
      findings.push_back(tile_issue({id}, "Boundary tile on closed terrain"));
    }
    std::set<TileId> seen;
    for (const auto neighbor : tile.neighbours) {
      const auto adjacent = terrain.find(neighbor);
      if (neighbor == id) {
        findings.push_back(tile_issue({id}, "Tile is its own neighbor"));
      } else if (!seen.insert(neighbor).second) {
        findings.push_back(tile_issue({id, neighbor}, "Duplicate neighbor"));
      } else if (adjacent == terrain.end()) {
        findings.push_back(tile_issue({id, neighbor}, "Unknown neighbor"));
      } else if (std::ranges::find(adjacent->second.neighbours, id) == adjacent->second.neighbours.end()) {
        findings.push_back(tile_issue({id, neighbor}, "Neighbor link is not reciprocal"));
      }
    }
  }
  return findings;
}

TerrainFinding segment_issue(TileId from, TileId to, std::string explanation) {
  auto finding = tile_issue({from, to}, std::move(explanation));
  finding.segments.push_back({from, to});
  return finding;
}

bool adjacent(const HydrologyTerrain& terrain, TileId from, TileId to) {
  const auto tile = terrain.find(from);
  return tile != terrain.end() && terrain.contains(to) &&
         std::ranges::find(tile->second.neighbours, to) != tile->second.neighbours.end();
}

double local_diameter(const TerrainState& state, const TerrainSettings& settings, TileId id) {
  if (*state.topology == TerrainTopology::Bounded) {
    return settings.tile_diameter;
  }
  const auto tile = state.base_geometry->find(id);
  if (tile == state.base_geometry->end()) {
    return 0.0;
  }
  const auto& corners = tile->second.corners;
  double diameter = 0.0;
  for (const auto& a : corners) {
    for (const auto& b : corners) {
      diameter = std::max(diameter, std::hypot(a.x - b.x, a.y - b.y, a.z - b.z));
    }
  }
  return diameter;
}

double tolerance(const TerrainRule& rule, double diameter) {
  return std::max(1e-6, rule.relative_tolerance.value() * diameter);
}

std::vector<TerrainFinding> check_uphill_flow(const TerrainRule& rule, const TerrainState& state,
                                              const TerrainSettings& settings) {
  const auto& terrain = *state.final_hydrology;
  std::map<TileId, double> levels;
  std::set<std::pair<TileId, TileId>> overflow;
  for (const auto& basin : *state.terminal_basins) {
    if (basin.type != TerminalBasinType::Lake) {
      continue;
    }
    for (const auto id : basin.tiles) {
      levels.emplace(id, basin.surface_elevation);
    }
    for (std::size_t i = 1; i < basin.overflow.size(); ++i) {
      overflow.emplace(basin.overflow[i - 1], basin.overflow[i]);
    }
  }
  const auto elevation = [&](TileId id) -> double {
    const auto& tile = terrain.at(id);
    if (!tile.water) {
      return tile.elevation;
    }
    const auto lake = levels.find(id);
    return lake == levels.end() ? 0.0 : lake->second;
  };
  std::vector<TerrainFinding> findings;
  for (const auto& [id, flow] : *state.basin_routing) {
    if (!flow.downstream || !terrain.contains(id) || !terrain.contains(*flow.downstream)) {
      continue;
    }
    const auto next = *flow.downstream;
    if (overflow.contains({id, next})) {
      continue;
    }
    const double rise = elevation(next) - elevation(id);
    const double limit = tolerance(rule, local_diameter(state, settings, id));
    if (rise > limit) {
      const auto channel = state.selected_channels->find(id);
      const bool selected = channel != state.selected_channels->end() && channel->second.river;
      auto finding = segment_issue(id, next, selected ? "Uphill river channel" : "Uphill drainage");
      finding.measured = rise;
      finding.threshold = limit;
      findings.push_back(std::move(finding));
    }
  }
  return findings;
}

std::vector<TerrainFinding> check_routing_cycles(const TerrainRule&, const TerrainState& state,
                                                 const TerrainSettings&) {
  const auto& routing = *state.basin_routing;
  std::vector<TerrainFinding> findings;
  TileIdSet visited;
  for (const auto& [id, flow] : routing) {
    std::vector<TileId> path;
    auto current = routing.find(id);
    while (current != routing.end() && visited.insert(current->first).second) {
      path.push_back(current->first);
      if (!current->second.downstream) {
        break;
      }
      current = routing.find(*current->second.downstream);
    }
    if (current == routing.end() || !current->second.downstream) {
      continue;
    }
    const auto first = std::ranges::find(path, current->first);
    if (first != path.end()) {
      auto finding = tile_issue({first, path.end()}, "Drainage cycle");
      for (auto tile = first; tile != path.end(); ++tile) {
        finding.segments.push_back({*tile, *routing.at(*tile).downstream});
      }
      findings.push_back(std::move(finding));
    }
  }
  return findings;
}

std::vector<TerrainFinding> check_basin_outlets(const TerrainRule&, const TerrainState& state,
                                                const TerrainSettings&) {
  std::vector<TerrainFinding> findings;
  const auto& terrain = *state.final_hydrology;
  const auto& routing = *state.basin_routing;
  for (const auto& basin : *state.terminal_basins) {
    if (!terrain.contains(basin.sink) || !routing.contains(basin.sink) ||
        std::ranges::find(basin.tiles, basin.sink) == basin.tiles.end()) {
      findings.push_back(tile_issue({basin.sink}, "Invalid basin sink"));
    }
    if (!std::isfinite(basin.surface_elevation)) {
      findings.push_back(tile_issue({basin.sink}, "Nonfinite basin elevation"));
    }
    for (const auto id : basin.tiles) {
      if (!terrain.contains(id) || (basin.type == TerminalBasinType::Lake && !terrain.at(id).water)) {
        findings.push_back(tile_issue({id}, "Invalid basin member"));
      }
    }
    const auto& path = basin.overflow;
    if (path.empty()) {
      continue;
    }
    if (basin.type != TerminalBasinType::Lake || path.size() < 2 || path.front() != basin.sink ||
        std::ranges::find(basin.tiles, path.back()) != basin.tiles.end()) {
      findings.push_back(tile_issue(path, "Invalid basin overflow endpoints"));
    }
    for (std::size_t i = 1; i < path.size(); ++i) {
      const auto from = path[i - 1];
      const auto to = path[i];
      const auto flow = routing.find(from);
      if (!adjacent(terrain, from, to) || flow == routing.end() || flow->second.downstream != to) {
        findings.push_back(segment_issue(from, to, "Overflow does not follow adjacent drainage links"));
      }
    }
  }
  return findings;
}

std::vector<TerrainFinding> check_channels(const TerrainRule&, const TerrainState& state,
                                          const TerrainSettings& settings) {
  std::vector<TerrainFinding> findings;
  const auto& terrain = *state.final_hydrology;
  const auto& drainage = *state.basin_routing;
  const auto& selected = *state.selected_channels;
  for (const auto& [id, flow] : drainage) {
    if (!terrain.contains(id) || !selected.contains(id)) {
      findings.push_back(tile_issue({id}, "Missing terrain or channel record for drainage tile"));
    }
    if (flow.downstream && !adjacent(terrain, id, *flow.downstream)) {
      findings.push_back(segment_issue(id, *flow.downstream, "Drainage link misses an adjacent tile"));
    }
  }
  for (const auto& [id, tile] : terrain) {
    if (!tile.water && !drainage.contains(id)) {
      findings.push_back(tile_issue({id}, "Land tile lacks a drainage record"));
    }
  }
  for (const auto& [id, flow] : selected) {
    const auto source = drainage.find(id);
    if (source == drainage.end() || source->second.downstream != flow.downstream ||
        (flow.river && !flow.downstream)) {
      findings.push_back(tile_issue({id}, "Selected channel differs from drainage"));
    }
    if (!flow.river || !flow.downstream || !terrain.contains(*flow.downstream)) {
      continue;
    }
    const auto to = *flow.downstream;
    const auto next = selected.find(to);
    // Grid selection terminates at marshes as well as lakes. A marsh keeps
    // its original downstream link in the published drainage record.
    const bool wet_outlet = settings.layout != TerrainLayout::Polyhedron && state.wet_tiles &&
                            state.wet_tiles->contains(to);
    if (!terrain.at(to).water && !wet_outlet && next != selected.end() && next->second.downstream &&
        !next->second.river) {
      findings.push_back(segment_issue(id, to, "Channel stops before its downstream outlet"));
    }
  }
  return findings;
}

std::vector<TerrainFinding> check_river_geometry(const TerrainRule&, const TerrainState& state,
                                                 const TerrainSettings& settings) {
  std::vector<TerrainFinding> findings;
  if (!settings.render_rivers) {
    return findings;
  }
  const auto& mesh = *state.river_surface_geometry;
  const auto& channels = *state.selected_channels;
  const auto& terrain = *state.final_hydrology;
  std::set<std::pair<TileId, TileId>> overflow;
  for (const auto& basin : *state.terminal_basins) {
    for (std::size_t i = 1; i < basin.overflow.size(); ++i) {
      overflow.emplace(basin.overflow[i - 1], basin.overflow[i]);
    }
  }
  std::set<std::pair<TileId, TileId>> crossings;
  const auto& diagnostics = *state.river_geometry_diagnostics;
  for (const auto& segment : diagnostics.crossings) {
    const auto from = segment.upstream;
    const auto to = segment.downstream;
    const auto flow = channels.find(from);
    if (!crossings.emplace(from, to).second || flow == channels.end() || flow->second.downstream != to ||
        (!flow->second.river && !overflow.contains({from, to}))) {
      findings.push_back(segment_issue(from, to, "Unexpected or duplicate ribbon crossing"));
    }
  }
  for (const auto& [id, flow] : channels) {
    if (!flow.river || !flow.downstream || !terrain.contains(id) || !terrain.contains(*flow.downstream)) {
      continue;
    }
    const auto next = *flow.downstream;
    // Grid ribbons omit crossings between two submerged tiles.
    if (diagnostics.submerged_tiles.contains(id) && diagnostics.submerged_tiles.contains(next)) {
      continue;
    }
    if (mesh.empty() || !crossings.contains({id, next})) {
      findings.push_back(segment_issue(id, next, "Selected river has no rendered crossing"));
    }
  }
  for (const auto& triangle : mesh) {
    if (!std::ranges::all_of(triangle, finite_point)) {
      findings.push_back(tile_issue({}, "Nonfinite river ribbon vertex"));
      break;
    }
  }
  return findings;
}

std::vector<TerrainFinding> check_river_angles(const TerrainRule& rule, const TerrainState& state,
                                              const TerrainSettings& settings) {
  std::vector<TerrainFinding> findings;
  if (!settings.render_rivers || state.river_surface_geometry->empty()) {
    return findings;
  }
  const bool confluence = rule.id == TerrainRuleId::RiverConfluence;
  const double limit = confluence ? *rule.threshold.minimum : *rule.threshold.maximum;
  for (const auto& junction : state.river_geometry_diagnostics->junctions) {
    const auto& arms = junction.arms;
    for (std::size_t i = 0; i < arms.size(); ++i) {
      for (std::size_t j = i + 1; j < arms.size(); ++j) {
        const auto& first = arms[i];
        const auto& second = arms[j];
        if (confluence ? (first.outgoing || second.outgoing) : first.outgoing == second.outgoing) {
          continue;
        }
        const auto& a = first.outward;
        const auto& b = second.outward;
        const double lengths = std::hypot(a.x, a.y, a.z) * std::hypot(b.x, b.y, b.z);
        if (!(lengths > 0.0) || !std::isfinite(lengths)) {
          continue;
        }
        const double dot = (a.x * b.x + a.y * b.y + a.z * b.z) / lengths;
        const double separation = std::acos(std::clamp(dot, -1.0, 1.0)) * 180.0 / std::numbers::pi;
        // Incoming directions point away from the node, so a straight reach turns by zero.
        const double angle = confluence ? separation : 180.0 - separation;
        if (confluence ? angle < limit : angle > limit) {
          auto finding = tile_issue(junction.tiles, confluence ? "Narrow river confluence" : "Sharp river bend");
          finding.location = junction.position;
          finding.measured = angle;
          finding.threshold = limit;
          for (const auto* arm : {&first, &second}) {
            if (arm->segment) {
              finding.segments.push_back(*arm->segment);
            }
          }
          findings.push_back(std::move(finding));
        }
      }
    }
  }
  return findings;
}

std::vector<TerrainFinding> check_climate(const TerrainRule& rule, const TerrainState& state,
                                          const TerrainSettings&) {
  std::vector<TerrainFinding> findings;
  const bool temperature = rule.id == TerrainRuleId::TemperatureDifference;
  const auto& terrain = *state.base_hydrology;
  for (const auto& [id, tile] : terrain) {
    if (temperature && !state.temperature->contains(id)) {
      continue;
    }
    if (!temperature && !state.land_cover->contains(id)) {
      continue;
    }
    for (const auto neighbor : tile.neighbours) {
      if (neighbor <= id || !terrain.contains(neighbor)) {
        continue;
      }
      if (temperature) {
        const auto other = state.temperature->find(neighbor);
        if (other == state.temperature->end()) {
          continue;
        }
        const double difference = std::abs(static_cast<double>(state.temperature->at(id)) - other->second);
        if (difference > *rule.threshold.maximum) {
          auto finding = tile_issue({id, neighbor}, "Excessive neighboring temperature difference");
          finding.measured = difference;
          finding.threshold = rule.threshold.maximum;
          findings.push_back(std::move(finding));
        }
      } else {
        const auto other = state.land_cover->find(neighbor);
        if (other == state.land_cover->end()) {
          continue;
        }
        const auto cover = state.land_cover->at(id);
        if ((cover == LandCover::COLD_DESERT && other->second == LandCover::HOT_DESERT) ||
            (cover == LandCover::HOT_DESERT && other->second == LandCover::COLD_DESERT)) {
          findings.push_back(tile_issue({id, neighbor}, "Hot and cold deserts share an edge"));
        }
      }
    }
  }
  return findings;
}

using geometry::Point;

Point difference(Point a, Point b) {
  return {a.x - b.x, a.y - b.y, a.z - b.z};
}

double dot(Point a, Point b) {
  return a.x * b.x + a.y * b.y + a.z * b.z;
}

double length(Point p) {
  return std::hypot(p.x, p.y, p.z);
}

Point cross(Point a, Point b) {
  return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

std::vector<TerrainFinding> check_triangles(const TerrainRule& rule, const TerrainState& state,
                                           const TerrainSettings& settings) {
  std::vector<TerrainFinding> findings;
  for (const auto& [id, base] : *state.base_geometry) {
    if (!state.final_geometry->contains(id) || state.final_geometry->at(id).empty()) {
      findings.push_back(tile_issue({id}, "Missing final tile triangles"));
    }
  }
  for (const auto& [id, mesh] : *state.final_geometry) {
    const double limit = tolerance(rule, local_diameter(state, settings, id));
    for (const auto& triangle : mesh) {
      if (!std::ranges::all_of(triangle, finite_point)) {
        findings.push_back(tile_issue({id}, "Nonfinite final vertex"));
        continue;
      }
      const auto a = difference(triangle[1], triangle[0]);
      const auto b = difference(triangle[2], triangle[0]);
      const auto longest = std::max({length(a), length(b), length(difference(a, b))});
      const double altitude = longest > 0.0 ? length(cross(a, b)) / longest : 0.0;
      if (altitude <= limit) {
        auto finding = tile_issue({id}, "Degenerate terrain triangle");
        finding.location = triangle[0];
        finding.measured = altitude;
        finding.threshold = limit;
        findings.push_back(std::move(finding));
      }
    }
  }
  return findings;
}

using EdgeProfile = std::map<double, double>;

// Project radial samples onto the common chord along rays from the origin.
// The chord parameter is shared by both tiles even when their radii differ.
EdgeProfile edge_profile(const TerrainTriangleMesh& mesh, Point first, Point last, double limit, bool radial,
                         double lift = 0.0) {
  const Point axis = difference(last, first);
  const double span = length(axis);
  const Point normal{first.x + last.x, first.y + last.y, first.z + last.z};
  EdgeProfile samples;
  for (const auto& triangle : mesh) {
    for (auto point : triangle) {
      if (!finite_point(point)) {
        continue;
      }
      const double height = radial ? length(point) - lift : point.y;
      if (radial) {
        const double projection = dot(point, normal);
        if (projection <= 0.0) {
          continue;
        }
        const double factor = dot(first, normal) / projection;
        point = {point.x * factor, point.y * factor, point.z * factor};
      } else {
        point.y = 0.0;
      }
      const Point offset = difference(point, first);
      const double position = dot(offset, axis) / span;
      if (position < -limit || position > span + limit || length(cross(offset, axis)) > limit * span) {
        continue;
      }
      const double distance = std::clamp(position, 0.0, span);
      auto [it, inserted] = samples.try_emplace(distance, height);
      if (!inserted) {
        // The lower rim connects adjacent prisms with intentionally different tops.
        it->second = std::min(it->second, height);
      }
    }
  }
  return samples;
}

double interpolate(const EdgeProfile& samples, double distance) {
  auto upper = samples.lower_bound(distance);
  if (upper == samples.begin()) {
    return upper->second;
  }
  const auto lower = std::prev(upper);
  if (upper == samples.end()) {
    return lower->second;
  }
  const double fraction = (distance - lower->first) / (upper->first - lower->first);
  return std::lerp(lower->second, upper->second, fraction);
}

double edge_gap(const EdgeProfile& left, const EdgeProfile& right) {
  double gap = std::max(std::abs(left.begin()->first - right.begin()->first),
                        std::abs(left.rbegin()->first - right.rbegin()->first));
  for (const auto& [position, height] : left) {
    gap = std::max(gap, std::abs(height - interpolate(right, position)));
  }
  for (const auto& [position, height] : right) {
    gap = std::max(gap, std::abs(height - interpolate(left, position)));
  }
  return gap;
}

std::optional<std::pair<Point, Point>> shared_edge(const BaseTerrainTile& a, const BaseTerrainTile& b,
                                                  double limit, bool radial) {
  const auto corner = [radial](Point p) {
    if (!radial) {
      p.y = 0.0;
    }
    return p;
  };
  for (std::size_t i = 0; i < a.corners.size(); ++i) {
    const auto first = corner(a.corners[i]);
    const auto last = corner(a.corners[(i + 1) % a.corners.size()]);
    if (!(length(difference(first, last)) > limit)) {
      continue;
    }
    for (std::size_t j = 0; j < b.corners.size(); ++j) {
      const auto start = corner(b.corners[j]);
      const auto end = corner(b.corners[(j + 1) % b.corners.size()]);
      const auto close = [limit](Point p, Point q) { return length(difference(p, q)) <= limit; };
      if ((close(first, start) && close(last, end)) || (close(first, end) && close(last, start))) {
        return std::pair{first, last};
      }
    }
  }
  return std::nullopt;
}

std::vector<TerrainFinding> check_edges(const TerrainRule& rule, const TerrainState& state,
                                       const TerrainSettings& settings) {
  std::vector<TerrainFinding> findings;
  const auto& base = *state.base_geometry;
  const auto& final = *state.final_geometry;
  const bool radial = *state.topology == TerrainTopology::Closed;
  for (const auto& [id, tile] : *state.base_hydrology) {
    if (!base.contains(id) || !final.contains(id)) {
      continue;
    }
    const double limit = tolerance(rule, local_diameter(state, settings, id));
    for (const auto neighbor : tile.neighbours) {
      if (neighbor <= id || !base.contains(neighbor) || !final.contains(neighbor)) {
        continue;
      }
      const auto edge = shared_edge(base.at(id), base.at(neighbor), limit, radial);
      if (!edge) {
        findings.push_back(tile_issue({id, neighbor}, "Adjacent tiles have no matching base edge"));
        continue;
      }
      const auto [first, last] = *edge;
      const auto left = edge_profile(final.at(id), first, last, limit, radial);
      const auto right = edge_profile(final.at(neighbor), first, last, limit, radial);
      if (left.empty() || right.empty()) {
        findings.push_back(tile_issue({id, neighbor}, "Missing shared edge geometry"));
        continue;
      }
      const double gap = edge_gap(left, right);
      if (gap > limit) {
        auto finding = tile_issue({id, neighbor}, "Discontinuous shared terrain edge");
        finding.measured = gap;
        finding.threshold = limit;
        findings.push_back(std::move(finding));
      }
    }
  }
  return findings;
}

double basin_surface_lift(const BaseTerrainTile& tile) {
  return length(difference(tile.center, tile.corners.front())) * basin_surface_lift_factor;
}

std::vector<TerrainFinding> check_lake_levels(const TerrainRule& rule, const TerrainState& state,
                                              const TerrainSettings& settings) {
  std::vector<TerrainFinding> findings;
  const bool radial = *state.topology == TerrainTopology::Closed;
  const auto& surfaces = state.water_surface_geometry->water;
  const auto check_level = [&](TileId id, double target, double lift) {
    const auto mesh = surfaces.find(id);
    if (mesh == surfaces.end()) {
      return;
    }
    const double limit = tolerance(rule, local_diameter(state, settings, id));
    double deviation = 0.0;
    Point location{};
    for (const auto& triangle : mesh->second) {
      for (const auto& point : triangle) {
        const double height = radial ? length(point) - 1.0 - lift : point.y;
        if (!std::isfinite(height)) {
          findings.push_back(tile_issue({id}, "Nonfinite lake surface vertex"));
          return;
        }
        const double delta = std::abs(height - target);
        if (delta > deviation) {
          deviation = delta;
          location = point;
        }
      }
    }
    if (deviation > limit) {
      auto finding = tile_issue({id}, "Lake surface differs from its water level");
      finding.location = location;
      finding.measured = deviation;
      finding.threshold = limit;
      findings.push_back(std::move(finding));
    }
  };
  if (radial) {
    if (!settings.render_rivers) {
      return findings;
    }
    for (const auto& basin : *state.terminal_basins) {
      if (basin.type != TerminalBasinType::Lake) {
        continue;
      }
      for (const auto id : basin.tiles) {
        const auto tile = state.base_geometry->find(id);
        if (tile != state.base_geometry->end() && !tile->second.corners.empty()) {
          check_level(id, basin.surface_elevation, basin_surface_lift(tile->second));
        }
      }
    }
    return findings;
  }
  if (!state.base_hydrology || !state.water_levels) {
    return findings;
  }
  WaterFeatures lakes;
  for (const auto& body : state.final_water_classification->bodies) {
    if (body.type == WaterBodyType::Lake && std::ranges::all_of(body.tiles, [&](TileId id) {
          return state.base_hydrology->contains(id);
        })) {
      lakes.bodies.push_back(body);
    }
  }
  const auto expected = calculate_water_levels(*state.base_hydrology, lakes, *state.terminal_basins);
  for (const auto& [id, level] : expected) {
    const auto actual = state.water_levels->find(id);
    if (actual == state.water_levels->end() || !std::isfinite(actual->second)) {
      findings.push_back(tile_issue({id}, "Missing or nonfinite lake level"));
      continue;
    }
    const double limit = tolerance(rule, local_diameter(state, settings, id));
    const double delta = std::abs(static_cast<double>(actual->second) - level);
    if (delta > limit) {
      auto finding = tile_issue({id}, "Inconsistent level within connected lake");
      finding.measured = delta;
      finding.threshold = limit;
      findings.push_back(std::move(finding));
    }
    check_level(id, level, 0.0);
  }
  return findings;
}

std::vector<TerrainFinding> check_water_surfaces(const TerrainRule& rule, const TerrainState& state,
                                                 const TerrainSettings& settings) {
  std::vector<TerrainFinding> findings;
  const auto& water = state.water_surface_geometry->water;
  const bool radial = *state.topology == TerrainTopology::Closed;
  TileIdSet expected;
  if (radial) {
    if (!settings.render_rivers) {
      return findings;
    }
    for (const auto& basin : *state.terminal_basins) {
      if (basin.type != TerminalBasinType::Lake) {
        continue;
      }
      for (const auto id : basin.tiles) {
        const auto mesh = state.final_geometry->find(id);
        if (mesh != state.final_geometry->end() && std::ranges::any_of(mesh->second, [&](const auto& triangle) {
              return std::ranges::any_of(triangle, [&](const auto& p) {
                return length(p) <= 1.0 + basin.surface_elevation;
              });
            })) {
          expected.insert(id);
        }
      }
    }
  } else {
    for (const auto& body : state.final_water_classification->bodies) {
      expected.insert(body.tiles.begin(), body.tiles.end());
    }
  }
  for (const auto id : expected) {
    if (!water.contains(id) || water.at(id).empty()) {
      findings.push_back(tile_issue({id}, "Missing water surface"));
    }
  }
  for (const auto& [id, mesh] : water) {
    if (!expected.contains(id)) {
      findings.push_back(tile_issue({id}, "Water surface outside its basin"));
    }
    const double limit = tolerance(rule, local_diameter(state, settings, id));
    for (const auto& triangle : mesh) {
      if (!std::ranges::all_of(triangle, finite_point)) {
        findings.push_back(tile_issue({id}, "Nonfinite water surface"));
        break;
      }
    }
    const auto tile = state.base_hydrology->find(id);
    if (tile == state.base_hydrology->end() || !state.base_geometry->contains(id)) {
      continue;
    }
    for (const auto neighbor : tile->second.neighbours) {
      if (neighbor <= id || !water.contains(neighbor) || !state.base_geometry->contains(neighbor)) {
        continue;
      }
      const auto& left = state.base_geometry->at(id);
      const auto& right = state.base_geometry->at(neighbor);
      const auto edge = shared_edge(left, right, limit, radial);
      if (!edge) {
        continue;
      }
      const auto [first, last] = *edge;
      const auto a = edge_profile(mesh, first, last, limit, radial, radial ? basin_surface_lift(left) : 0.0);
      const auto b = edge_profile(water.at(neighbor), first, last, limit, radial,
                                  radial ? basin_surface_lift(right) : 0.0);
      // Clipping can leave a dry edge between two partially submerged tiles.
      if (radial && a.empty() && b.empty()) {
        continue;
      }
      if (a.empty() || b.empty()) {
        findings.push_back(tile_issue({id, neighbor}, "Disconnected water surfaces at shared edge"));
        continue;
      }
      const double gap = edge_gap(a, b);
      if (gap > limit) {
        auto finding = tile_issue({id, neighbor}, "Disconnected water surfaces at shared edge");
        finding.measured = gap;
        finding.threshold = limit;
        findings.push_back(std::move(finding));
      }
    }
  }
  return findings;
}

void reset_result(TerrainRuleResult& result, const TerrainState& state) {
  result.findings.clear();
  result.missing.clear();
  visit_terrain_data(state, [&](const auto& descriptor, const auto& field) {
    const auto inputs = result.requires_data;
    if (!field && std::ranges::find(inputs, descriptor.id) != inputs.end()) {
      result.missing.push_back(descriptor.id);
    }
  });
  result.status = result.missing.empty() ? TerrainRuleStatus::Pending : TerrainRuleStatus::Unavailable;
}

}  // namespace

TerrainValidation::TerrainValidation(TerrainTopology topology)
    : TerrainValidation(topology == TerrainTopology::Closed ? TerrainExecutionProfileId::Polyhedron
                                                            : TerrainExecutionProfileId::RidgeGrid) {}

TerrainValidation::TerrainValidation(TerrainExecutionProfileId profile) : _profile(profile) {
  for (const auto& rule : terrain_rules) {
    const auto entry = std::ranges::find(rule.schedule, profile, &TerrainRuleSchedule::profile);
    if (entry != rule.schedule.end()) {
      _results.push_back({rule, entry->after, entry->requires_data});
    }
  }
  bind(TerrainRuleId::TerrainState, check_terrain_state);
  bind(TerrainRuleId::TerrainTopology, check_terrain_topology);
  bind(TerrainRuleId::UphillFlow, check_uphill_flow);
  bind(TerrainRuleId::RoutingCycle, check_routing_cycles);
  bind(TerrainRuleId::BasinOutlet, check_basin_outlets);
  bind(TerrainRuleId::ChannelConnectivity, check_channels);
  bind(TerrainRuleId::RiverGeometryConnectivity, check_river_geometry);
  bind(TerrainRuleId::RiverBend, check_river_angles);
  bind(TerrainRuleId::RiverConfluence, check_river_angles);
  bind(TerrainRuleId::TemperatureDifference, check_climate);
  bind(TerrainRuleId::DesertAdjacency, check_climate);
  bind(TerrainRuleId::TerrainTriangles, check_triangles);
  bind(TerrainRuleId::SharedTerrainEdges, check_edges);
  bind(TerrainRuleId::LakeLevels, check_lake_levels);
  bind(TerrainRuleId::WaterSurfaceConnectivity, check_water_surfaces);
}

bool TerrainValidation::set_warning_threshold(TerrainRuleId id, double value) {
  const auto entry = std::ranges::find(_results, id, [](const auto& result) { return result.rule.id; });
  if (entry == _results.end() || entry->rule.severity != TerrainSeverity::Warning ||
      !std::isfinite(value) || value < 0.0) {
    return false;
  }
  auto& range = entry->rule.threshold;
  if (range.minimum.has_value() == range.maximum.has_value() ||
      value > (id == TerrainRuleId::TemperatureDifference ? 1.0 : 180.0)) {
    return false;
  }
  (range.minimum ? range.minimum : range.maximum) = value;
  entry->findings.clear();
  entry->status = entry->missing.empty() ? TerrainRuleStatus::Pending : TerrainRuleStatus::Unavailable;
  return true;
}

bool TerrainValidation::set_relative_tolerance(TerrainRuleId id, double value) {
  const auto entry = std::ranges::find(_results, id, [](const auto& result) { return result.rule.id; });
  if (entry == _results.end() || !entry->rule.relative_tolerance || !std::isfinite(value) || value < 0.0) {
    return false;
  }
  entry->rule.relative_tolerance = value;
  entry->findings.clear();
  entry->status = entry->missing.empty() ? TerrainRuleStatus::Pending : TerrainRuleStatus::Unavailable;
  return true;
}

void TerrainValidation::bind(TerrainRuleId id, Handler handler) {
  _handlers.insert_or_assign(id, std::move(handler));
  for (auto& result : _results) {
    if (result.rule.id == id) {
      result.status = result.missing.empty() ? TerrainRuleStatus::Pending : TerrainRuleStatus::Unavailable;
      result.findings.clear();
    }
  }
}

void TerrainValidation::update_inputs(const TerrainState& state, const TerrainPass* pass) {
  for (auto& result : _results) {
    if (!pass || std::ranges::any_of(result.requires_data, [&](auto input) {
          return std::ranges::find(pass->produces, input) != pass->produces.end();
        })) {
      reset_result(result, state);
    }
  }
}

bool TerrainValidation::check_after(const TerrainPass& pass, const TerrainState& state,
                                    const TerrainSettings& settings) {
  bool has_error = false;
  for (auto& result : _results) {
    if (result.after != pass.id) {
      continue;
    }
    if (result.status == TerrainRuleStatus::Pending) {
      check(result, state, settings);
    }
    has_error |= result.rule.severity == TerrainSeverity::Error && !result.findings.empty();
  }
  return has_error;
}

void TerrainValidation::check(TerrainRuleResult& result, const TerrainState& state,
                              const TerrainSettings& settings) const {
  const auto handler = _handlers.find(result.rule.id);
  if (handler == _handlers.end() || !handler->second) {
    result.status = TerrainRuleStatus::Unbound;
    return;
  }
  result.findings = handler->second(result.rule, state, settings);
  result.status = TerrainRuleStatus::Checked;
}

const std::vector<TerrainRuleResult>& TerrainValidation::validate(const TerrainState& state,
                                                                  const TerrainSettings& settings) {
  update_inputs(state, nullptr);
  for (auto& result : _results) {
    if (result.status == TerrainRuleStatus::Pending) {
      check(result, state, settings);
    }
  }
  return _results;
}

}  // namespace sota
