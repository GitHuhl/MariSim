class_name HullVisual
## Render mesh for a physics hull (SimWorld.make_ship_hull etc.): flat-shaded, one colour.
## Physics hulls wind counter-clockwise seen from outside; Godot's front faces are clockwise,
## so each triangle is flipped here.

static func build(vertices : PackedVector3Array, indices : PackedInt32Array, color := Color(0.55, 0.12, 0.1)) -> Mesh:
	var st := SurfaceTool.new()
	st.begin(Mesh.PRIMITIVE_TRIANGLES)
	for t in range(0, indices.size(), 3):
		st.add_vertex(vertices[indices[t]])
		st.add_vertex(vertices[indices[t + 2]])
		st.add_vertex(vertices[indices[t + 1]])
	st.generate_normals()
	var paint := StandardMaterial3D.new()
	paint.albedo_color = color
	paint.roughness = 0.6
	st.set_material(paint)
	return st.commit()
