#include "ridge_impl/mountain_vegetation.h"

#include "tal/godot_core.h"
#include "tal/godot_string.h"
#include "tal/mesh.h"
#include "tal/object.h"
#include "tal/reference.h"
#include "tal/transform3d.h"
#include "tal/vector3.h"

#ifdef SOTA_GDEXTENSION
#include "godot_cpp/classes/multi_mesh.hpp"
#include "godot_cpp/classes/multi_mesh_instance3d.hpp"
#include "godot_cpp/classes/packed_scene.hpp"
#include "godot_cpp/variant/node_path.hpp"
using godot::Mesh;
using godot::MultiMesh;
using godot::MultiMeshInstance3D;
using godot::NodePath;
using godot::PackedScene;
#else
#include "scene/3d/multimesh_instance_3d.h"
#include "scene/resources/multimesh.h"
#include "scene/resources/packed_scene.h"
#endif

namespace sota {
namespace {

Ref<MultiMesh> create_batch(Node3D* layer, const String& name, const Ref<PackedScene>& scene) {
  if (scene.is_null()) return {};
  Node* model = scene->instantiate();
  if (!model) return {};
  const Array parts = model->find_children("*", "MeshInstance3D", true, false);
  Ref<Mesh> mesh;
  if (!parts.is_empty()) {
    auto* instance = Object::cast_to<MeshInstance3D>(static_cast<Object*>(parts[0]));
    if (instance) mesh = instance->get_mesh();
  }
  memdelete(model);
  if (mesh.is_null()) return {};

  Ref<MultiMesh> batch;
  batch.instantiate();
  batch->set_transform_format(MultiMesh::TRANSFORM_3D);
  batch->set_mesh(mesh);
  auto* group = memnew(MultiMeshInstance3D);
  group->set_name(name);
  group->set_multimesh(batch);
  layer->add_child(group);
  return batch;
}

void update_variants(Node3D* layer, const String& label, const Array& transforms, const Array& variants) {
  const int variant_count = variants.size();
  for (int variant = 0; variant < variant_count; ++variant) {
    const String name = variant_count > 1 ? label + String::num_int64(variant) : label;
    auto* group = Object::cast_to<MultiMeshInstance3D>(layer->get_node_or_null(NodePath(name)));
    if (transforms.size() <= variant) {
      if (group) group->get_multimesh()->set_visible_instance_count(0);
      continue;
    }

    Ref<MultiMesh> batch = group ? group->get_multimesh() : create_batch(layer, name, variants[variant]);
    if (batch.is_null()) continue;
    // Distribute transforms round-robin and retain capacity when a batch shrinks.
    const int count = 1 + (transforms.size() - 1 - variant) / variant_count;
    if (count > batch->get_instance_count()) batch->set_instance_count(count);
    batch->set_visible_instance_count(count);
    for (int i = 0; i < count; ++i) {
      batch->set_instance_transform(i, transforms[variant + i * variant_count]);
    }
  }
}

}  // namespace

void update_mountain_vegetation(Node3D* grid, float diameter, const Dictionary& groups, const Dictionary& models) {
  auto* layer = Object::cast_to<Node3D>(grid->get_node_or_null(NodePath("Vegetation")));
  if (!layer) {
    layer = memnew(Node3D);
    layer->set_name("Vegetation");
    // Grid regeneration clears regular children.
    grid->add_child(layer, false, Node::INTERNAL_MODE_BACK);
  }
  layer->set_scale(Vector3(diameter, diameter / grid->get_scale().y, diameter));

  const Array labels = models.keys();
  for (int i = 0; i < labels.size(); ++i) {
    const String label = labels[i];
    update_variants(layer, label, groups.get(label, Array()), models[label]);
  }
}

}  // namespace sota
