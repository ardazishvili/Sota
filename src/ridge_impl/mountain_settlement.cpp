#include "ridge_impl/mountain_settlement.h"

#include "tal/object.h"

namespace sota {

void setup_mountain_settlement(Node3D* settlement, const Ref<Curve3D>& channel, const Dictionary& cover,
                               const Ref<TerrainSites>& sites) {
  if (!settlement || channel.is_null() || sites.is_null()) return;

  Vector3Array pads;
  const Array buildings = settlement->get_meta("pads", Array());
  for (int i = 0; i < buildings.size(); ++i) {
    const NodePath path = buildings[i];
    const auto* building = Object::cast_to<Node3D>(settlement->get_node_or_null(path));
    if (building) pads.push_back(building->get_position());
  }

  const Array authored_paths = settlement->get_meta("paths", Array());
  Array paths = authored_paths.duplicate();
  auto* bridge = Object::cast_to<Node3D>(settlement->get_node_or_null(NodePath("Bridge")));
  if (bridge) {
    const Vector3 crossing = settlement->get_meta("crossing", bridge->get_position());
    const Transform3D transform = sites->bridge_transform(channel, crossing, bridge->get_position().y);
    bridge->set_transform(transform);

    // The first trail crosses the channel. Insert both approaches between its authored points.
    if (!paths.is_empty() && paths[0].get_type() == Variant::PACKED_VECTOR2_ARRAY) {
      Vector2Array trail = paths[0];
      const int index = settlement->get_meta("bridge_index", -1);
      const float half_span = settlement->get_meta("bridge_half_span", 0.0f);
      if (index >= 0 && index <= trail.size() && half_span > 0.0f) {
        const Vector2 center(transform.origin.x, transform.origin.z);
        const Vector3 axis = transform.basis.get_column(2);
        const Vector2 offset = Vector2(axis.x, axis.z) * half_span;
        trail.insert(index, center - offset);
        trail.insert(index + 1, center + offset);
        paths[0] = trail;
      }
    }
  }
  sites->setup(pads, paths, cover["origin"], cover["extent"]);
}

}  // namespace sota
