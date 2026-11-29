#pragma once

#include <functional>  // for function
#include <map>         // for map
#include <set>         // for set
#include <vector>      // for vector

#include "core/polygon_border_distance.h"
#include "misc/discretizer.h"
#include "primitives/polygon.h"
#include "ridge_impl/ridge.h"
#include "tal/arrays.h"     // for Vector3Array
#include "tal/noise.h"      // for FastNoiseLite
#include "tal/reference.h"  // for Ref
#include "tal/vector3.h"    // for Vector3
#include "tal/vector3i.h"

namespace sota {
class RegularPolygon;
class Ridge;

std::vector<PointToLineDistance_VectorMultBased::Point> to_border_points(const std::vector<Vector3>& points);

/**
 * @brief Interface for applying terrain heights to mesh vertices.
 *
 * Implementations handle elevation scaling and generate initial noise, hill, and ridge heights.
 */
class MeshProcessor {
 public:
  virtual ~MeshProcessor() = default;
  virtual Vector3Array shift_compress(Vector3Array vertices, float shift, float compress, float offset) = 0;
  virtual void calculate_initial_heights(Vector3Array& vertices, Ref<FastNoiseLite> noise, float& min_height,
                                         float& max_height, Vector3 normal) = 0;
  virtual void calculate_hill_heights(Vector3Array& vertices, float r, float R, Vector3 center) = 0;
  virtual Vector3Array calculate_ridge_based_heights(
      Vector3Array vertices, const RegularPolygon& base, const std::vector<Ridge*> ridges,
      std::vector<Vector3> neighbours_corner_points, float R, std::set<int> exclude_border_set, float diameter,
      int divisions, DiscreteVertexToDistance& distance_map, Ref<FastNoiseLite> ridge_noise, float ridge_offset,
      std::function<double(double, double, double)> interpolation_func, float& min_height, float& max_height) = 0;

 private:
};

/**
 * @brief Applies terrain heights to planar meshes.
 *
 * Uses Y as elevation and samples base noise in the XZ plane.
 */
class FlatMeshProcessor : public MeshProcessor {
 public:
  Vector3Array shift_compress(Vector3Array vertices, float shift, float compress, float offset) override;
  void calculate_initial_heights(Vector3Array& vertices, Ref<FastNoiseLite> noise, float& min_height, float& max_height,
                                 Vector3 normal) override;
  void calculate_hill_heights(Vector3Array& vertices, float r, float R, Vector3 center) override;
  Vector3Array calculate_ridge_based_heights(
      Vector3Array vertices, const RegularPolygon& base, const std::vector<Ridge*> ridges,
      std::vector<Vector3> neighbours_corner_points, float R, std::set<int> exclude_border_set, float diameter,
      int divisions, DiscreteVertexToDistance& distance_map, Ref<FastNoiseLite> ridge_noise, float ridge_offset,
      std::function<double(double, double, double)> interpolation_func, float& min_height, float& max_height) override;

 private:
};

/**
 * @brief Applies radial terrain heights to polyhedron meshes.
 *
 * Samples noise in 3D. Scaling uses the original vertices as a baseline, so each input
 * vertex must correspond to the original vertex at the same index.
 */
class VolumeMeshProcessor : public MeshProcessor {
 public:
  VolumeMeshProcessor(Vector3Array initial_vertices) : MeshProcessor(), _initial_vertices(initial_vertices) {}

  Vector3Array shift_compress(Vector3Array vertices, float shift, float compress, float offset) override;
  void calculate_initial_heights(Vector3Array& vertices, Ref<FastNoiseLite> noise, float& min_height, float& max_height,
                                 Vector3 normal) override;
  void calculate_hill_heights(Vector3Array& vertices, float r, float R, Vector3 center) override;
  Vector3Array calculate_ridge_based_heights(
      Vector3Array vertices, const RegularPolygon& base, const std::vector<Ridge*> ridges,
      std::vector<Vector3> neighbours_corner_points, float R, std::set<int> exclude_border_set, float diameter,
      int divisions, DiscreteVertexToDistance& distance_map, Ref<FastNoiseLite> ridge_noise, float ridge_offset,
      std::function<double(double, double, double)> interpolation_func, float& min_height, float& max_height) override;

 private:
  Vector3Array _initial_vertices;
};

/**
 * @brief Shared operations on mesh geometry.
 *
 * Smooths normals by merging groups with matching quantized positions and assigning
 * the normalized sum to each normal in a group.
 */
class GeneralUtility {
 public:
  static void make_smooth_normals(std::vector<DiscreteVertexToNormals>& normal_groups);
};

}  // namespace sota
