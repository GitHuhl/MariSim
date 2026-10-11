extends Node3D
## Visual check for the CPU ocean (OceanSampler): red buoys placed at the sampled surface
## height must sit half-submerged on the rendered GPU water and ride the waves with it.
## Run: godot4 --path . res://tests/ocean_buoys.tscn  (marisim-smoke renders it to frames)

const ROWS := 5
const COLS := 7
const SPACING := 7.0 # m
const FIRST_ROW := 14.0 # m ahead of the camera
const RADIUS := 0.5 # m

@onready var main := $Main
@onready var water := $Main/Water

var ocean := OceanSampler.new()
var buoys: Array[MeshInstance3D] = []

func _ready() -> void:
	main.should_render_imgui = false
	for params in water.parameters:
		ocean.add_cascade(params, water.map_size)

	var mesh := SphereMesh.new()
	mesh.radius = RADIUS
	mesh.height = 2.0 * RADIUS
	var material := StandardMaterial3D.new()
	material.albedo_color = Color(0.9, 0.08, 0.05)
	material.emission_enabled = true
	material.emission = Color(0.5, 0.02, 0.0)
	mesh.material = material

	var camera := get_viewport().get_camera_3d()
	var forward := -camera.global_basis.z
	forward.y = 0.0
	forward = forward.normalized()
	var right := forward.cross(Vector3.UP)
	var origin := Vector3(camera.global_position.x, 0.0, camera.global_position.z)
	for r in ROWS:
		for c in COLS:
			var buoy := MeshInstance3D.new()
			buoy.mesh = mesh
			buoy.position = origin + forward * (FIRST_ROW + r * SPACING) + right * ((c - (COLS - 1) * 0.5) * SPACING)
			add_child(buoy)
			buoys.append(buoy)

func _process(_delta: float) -> void:
	# Use each cascade's current wave time, i.e. what the GPU was last given. (Once physics
	# owns the clock, it will drive both instead.)
	var times := PackedFloat64Array()
	for params in water.parameters:
		times.append(params.time)
	ocean.update(times)
	for buoy in buoys:
		buoy.position.y = ocean.sample_height(buoy.position.x, buoy.position.z)
