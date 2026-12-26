#include "ridge_impl/coastal_instances.h"

#include "ridge_impl/coastal_placement.h"
#include "tal/godot_string.h"
#include "tal/mesh.h"
#include "tal/mesh_arrays.h"
#include "tal/object.h"
#include "tal/surface_tool.h"
#include "tal/transform3d.h"

#ifdef SOTA_GDEXTENSION
#include "godot_cpp/classes/multi_mesh.hpp"
#include "godot_cpp/classes/multi_mesh_instance3d.hpp"
#include "godot_cpp/variant/node_path.hpp"

using godot::MultiMesh;
using godot::MultiMeshInstance3D;
using godot::NodePath;
#else
#include "scene/3d/multimesh_instance_3d.h"
#include "scene/resources/multimesh.h"
#endif

namespace sota {
namespace {

Ref<MultiMesh> vegetation_batch(Node3D* layer, const String& name, const Ref<Mesh>& mesh) {
  auto* group = Object::cast_to<MultiMeshInstance3D>(layer->get_node_or_null(NodePath(name)));
  if (group && group->get_multimesh().is_valid()) return group->get_multimesh();

  Ref<MultiMesh> batch;
  batch.instantiate();
  batch->set_transform_format(MultiMesh::TRANSFORM_3D);
  batch->set_mesh(mesh);
  if (group) {
    group->set_multimesh(batch);
    return batch;
  }
  group = memnew(MultiMeshInstance3D);
  group->set_name(name);
  group->set_multimesh(batch);
  layer->add_child(group);
  return batch;
}

}  // namespace

Dictionary CoastalInstances::replace_land(const Array& tiles, const Array& meshes,
                                          const Ref<Material>& material) const {
  ERR_FAIL_COND_V(tiles.size() != meshes.size(), Dictionary());
  Dictionary surfaces;
  Array previews;
  for (int i = 0; i < tiles.size(); ++i) {
    auto* tile = Object::cast_to<MeshInstance3D>(static_cast<Object*>(tiles[i]));
    ERR_FAIL_COND_V(!tile, Dictionary());
    const Array arrays = meshes[i];
    Ref<ArrayMesh> preview;
    preview.instantiate();
    preview->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
    ERR_FAIL_COND_V(preview->get_surface_count() != 1, Dictionary());
    preview->surface_set_material(0, material);
    previews.append(preview);
    surfaces[tile] = arrays;
  }
  // Publish the new meshes together after all tiles have been built.
  for (int i = 0; i < tiles.size(); ++i) {
    auto* tile = Object::cast_to<MeshInstance3D>(static_cast<Object*>(tiles[i]));
    tile->set_mesh(previews[i]);
  }
  return surfaces;
}

void CoastalInstances::palms(Node3D* layer, const Array& transforms, const Array& meshes) const {
  ERR_FAIL_COND(!layer || meshes.is_empty());
  const int existing = layer->get_child_count();
  for (int i = 0; i < transforms.size(); ++i) {
    if (i < existing) {
      auto* tree = Object::cast_to<MeshInstance3D>(layer->get_child(i));
      ERR_FAIL_COND(!tree);
      tree->set_transform(transforms[i]);
      continue;
    }
    auto* tree = memnew(MeshInstance3D);
    tree->set_mesh(meshes[i % meshes.size()]);
    tree->set_transform(transforms[i]);
    layer->add_child(tree);
  }
  for (int i = existing - 1; i >= transforms.size(); --i) {
    Node* tree = layer->get_child(i);
    layer->remove_child(tree);
    tree->queue_free();
  }
}

void CoastalInstances::scale_palms(Node3D* layer, double ratio) const {
  ERR_FAIL_COND(!layer);
  for (int i = 0; i < layer->get_child_count(); ++i) {
    auto* tree = Object::cast_to<MeshInstance3D>(layer->get_child(i));
    if (tree) tree->set_scale(tree->get_scale() * ratio);
  }
}

Dictionary CoastalInstances::vegetation(Node3D* layer, Node3D* palms, const Dictionary& surfaces, int64_t seed,
                                        double level, const Ref<CoastalProfile>& profile,
                                        const Dictionary& models) const {
  ERR_FAIL_COND_V(!layer || !palms || profile.is_null(), Dictionary());
  auto* terrain = Object::cast_to<Node3D>(layer->get_parent());
  ERR_FAIL_COND_V(!terrain, Dictionary());

  Vector3Array positions;
  for (int i = 0; i < palms->get_child_count(); ++i) {
    auto* tree = Object::cast_to<MeshInstance3D>(palms->get_child(i));
    if (tree) positions.append(tree->get_position());
  }

  Dictionary variants;
  const Array kinds = models.keys();
  for (int i = 0; i < kinds.size(); ++i) {
    const Array meshes = models[kinds[i]];
    variants[kinds[i]] = meshes.size();
  }
  Ref<CoastalPlacement> placement;
  placement.instantiate();
  const Dictionary placements =
      placement->vegetation(surfaces, seed, level, positions, terrain->get_scale(), variants, profile);
  for (int i = 0; i < kinds.size(); ++i) {
    const String kind = kinds[i];
    const Array meshes = models[kind];
    for (int j = 0; j < meshes.size(); ++j) {
      const String name = kind + String::num_int64(j);
      const Ref<MultiMesh> batch = vegetation_batch(layer, name, meshes[j]);
      const Array transforms = placements[name];
      batch->set_instance_count(transforms.size());
      for (int k = 0; k < transforms.size(); ++k) {
        batch->set_instance_transform(k, transforms[k]);
      }
    }
  }
  return placements;
}

void CoastalInstances::_bind_methods() {
  ClassDB::bind_method(D_METHOD("replace_land", "tiles", "meshes", "material"), &CoastalInstances::replace_land);
  ClassDB::bind_method(D_METHOD("palms", "layer", "transforms", "meshes"), &CoastalInstances::palms);
  ClassDB::bind_method(D_METHOD("scale_palms", "layer", "ratio"), &CoastalInstances::scale_palms);
  ClassDB::bind_method(D_METHOD("vegetation", "layer", "palms", "surfaces", "seed", "level", "profile", "models"),
                       &CoastalInstances::vegetation);
}

}  // namespace sota
