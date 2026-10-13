class_name HarbourView extends Node3D
## Shows a WakeObstacles field (steps 7 and 9): a terrain mesh of the raster (land, quays,
## breakwaters, beaches and the seabed, coloured by material) and the shore map the water
## shader uses to flatten swell in shallow water and draw surf on absorbing shores.
##
##   var harbour := HarbourView.new(); add_child(harbour)
##   harbour.build(obstacles)
##   # every frame (floating origin):
##   harbour.update(sim.get_origin())

const WATER_MAT := preload('res://assets/water/mat_water.tres')
const COLORS := [
	Color(0.5, 0.48, 0.42), # 0 open / unspecified land
	Color(0.62, 0.62, 0.6), # 1 quay: concrete
	Color(0.33, 0.31, 0.28), # 2 rubble
	Color(0.78, 0.71, 0.53), # 3 beach sand
	Color(0.38, 0.36, 0.33), # 4 rock
]
const SEABED := Color(0.42, 0.4, 0.3)

var obstacles : WakeObstacles
var terrain := MeshInstance3D.new()
var shore_texture : ImageTexture

## stride: every n-th raster cell becomes a terrain vertex.
func build(field : WakeObstacles, max_depth := 12.0, stride := 1) -> void:
	obstacles = field
	var mesh := ArrayMesh.new()
	mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, field.build_terrain(stride, max_depth, PackedColorArray(COLORS), SEABED))
	var mat := StandardMaterial3D.new()
	mat.vertex_color_use_as_albedo = true
	mat.roughness = 0.92
	mesh.surface_set_material(0, mat)
	terrain.mesh = mesh
	if terrain.get_parent() == null: add_child(terrain)

	var img := Image.create_from_data(field.get_width(), field.get_height(), false, Image.FORMAT_RGBAF, field.get_shore_data().to_byte_array())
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
