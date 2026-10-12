class_name HarbourView extends Node3D
## Shows a WakeObstacles field (step 7): a terrain mesh of the raster (land, quays,
## breakwaters, beaches and the seabed, coloured by material) and the shore map the water
## shader uses to flatten swell in shallow water and draw surf on absorbing shores.
##
##   var harbour := HarbourView.new(); add_child(harbour)
##   harbour.build(obstacles)
##   # every frame (floating origin):
##   harbour.update(sim.get_origin())

const WATER_MAT := preload('res://assets/water/mat_water.tres')
const COLORS := {
	0: Color(0.5, 0.48, 0.42), # open / unspecified land
	1: Color(0.62, 0.62, 0.6), # quay: concrete
	2: Color(0.33, 0.31, 0.28), # rubble
	3: Color(0.78, 0.71, 0.53), # beach sand
	4: Color(0.38, 0.36, 0.33), # rock
}
const SEABED := Color(0.42, 0.4, 0.3)

var obstacles : WakeObstacles
var terrain := MeshInstance3D.new()
var shore_texture : ImageTexture

func build(field : WakeObstacles, max_depth := 12.0) -> void:
	obstacles = field
	var w := field.get_width()
	var h := field.get_height()
	var c := field.get_cell()
	var data := field.get_texture_data()
	var st := SurfaceTool.new()
	st.begin(Mesh.PRIMITIVE_TRIANGLES)
	for j in h:
		for i in w:
			var k := 4 * (j * w + i)
			var d : float = data[k]
			var y := clampf(-d, -max_depth, 100.0)
			var col : Color = COLORS.get(int(data[k + 2]), COLORS[0]) if d <= 0.0 else SEABED.darkened(clampf(d / max_depth, 0.0, 0.6))
			st.set_color(col)
			st.add_vertex(Vector3((i + 0.5) * c, y, (j + 0.5) * c))
	for j in h - 1:
		for i in w - 1:
			var a := j * w + i
			# Clockwise seen from above (Godot front faces).
			st.add_index(a)
			st.add_index(a + 1)
			st.add_index(a + w)
			st.add_index(a + 1)
			st.add_index(a + w + 1)
			st.add_index(a + w)
	st.generate_normals()
	var mat := StandardMaterial3D.new()
	mat.vertex_color_use_as_albedo = true
	mat.roughness = 0.92
	st.set_material(mat)
	terrain.mesh = st.commit()
	if terrain.get_parent() == null: add_child(terrain)

	var img := Image.create_from_data(w, h, false, Image.FORMAT_RGBAF, field.get_shore_data().to_byte_array())
	shore_texture = ImageTexture.create_from_image(img)
	WATER_MAT.set_shader_parameter(&'shore_map', shore_texture)

func update(origin : PackedFloat64Array) -> void:
	if obstacles == null: return
	var p := Vector3(obstacles.get_origin_x() - origin[0], 0.0, obstacles.get_origin_z() - origin[2])
	terrain.position = p
	var c := obstacles.get_cell()
	WATER_MAT.set_shader_parameter(&'shore_rect', Vector4(p.x, p.z, obstacles.get_width() * c, obstacles.get_height() * c))

func _exit_tree() -> void:
	WATER_MAT.set_shader_parameter(&'shore_rect', Vector4.ZERO)
	WATER_MAT.set_shader_parameter(&'shore_map', null)
