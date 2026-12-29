class_name HorizonMesh
## Water out to the horizon around the detailed mesh near the camera (clipmap_high.obj, a 512 m
## square, or Water's 128 m plane on low). Square rings whose vertex spacing grows with distance (constant angular detail),
## starting exactly on that mesh's outer edge with its spacing so there are no cracks.
## Neighbouring rings with different vertex counts are stitched by walking both perimeters in
## step, so the mesh is watertight. Rendered with the water material; the rings
## stay fine enough to carry the waves out to FINE_EXTENT, where water.gdshader has faded the
## displacement out (displacement_fade); beyond it only the shading normals matter.

const FINE_EXTENT := 1200.0 ## m, = displacement_fade.y in water.gdshader
const FINE_RATIO := 1.0 / 64.0 ## vertex spacing / distance up to there (12.5 m at 800 m)

## inner_half: half-size of the detailed square (m); inner_segments: its vertices per side;
## fine_ratio, spacing_ratio: vertex spacing / distance inside and beyond FINE_EXTENT.
static func build(inner_half := 256.0, inner_segments := 128, outer_half := 15000.0, fine_ratio := FINE_RATIO, spacing_ratio := 1.0 / 24.0) -> ArrayMesh:
	var rings : Array = [] # each: [half_size, segments_per_side]
	var half := inner_half
	var segments := inner_segments
	rings.append([half, segments])
	while half < outer_half:
		var spacing := maxf(2.0 * inner_half / inner_segments, half * (fine_ratio if half < FINE_EXTENT else spacing_ratio))
		half += spacing
		segments = maxi(4, int(round(2.0 * half / spacing)))
		rings.append([half, segments])

	var vertices := PackedVector3Array()
	var starts : Array[int] = []
	for r in rings:
		starts.append(vertices.size())
		var n : int = r[1]
		for i in 4 * n:
			vertices.append(_perimeter(float(r[0]), float(i) / n))
	var indices := PackedInt32Array()
	for k in rings.size() - 1:
		var na : int = 4 * int(rings[k][1])
		var nb : int = 4 * int(rings[k + 1][1])
		_stitch(indices, starts[k], na, starts[k + 1], nb)

	var normals := PackedVector3Array()
	normals.resize(vertices.size())
	normals.fill(Vector3.UP)
	var arrays := []
	arrays.resize(Mesh.ARRAY_MAX)
	arrays[Mesh.ARRAY_VERTEX] = vertices
	arrays[Mesh.ARRAY_NORMAL] = normals
	arrays[Mesh.ARRAY_INDEX] = indices
	var mesh := ArrayMesh.new()
	mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
	return mesh

## Point at perimeter parameter t in [0, 4) on a square of half-size h, counter-clockwise from
## the (-h, -h) corner, one unit of t per side.
static func _perimeter(h : float, t : float) -> Vector3:
	var side : int = int(floorf(t)) % 4
	var f : float = t - floorf(t)
	match side:
		0: return Vector3(-h + 2.0 * h * f, 0.0, -h)
		1: return Vector3(h, 0.0, -h + 2.0 * h * f)
		2: return Vector3(h - 2.0 * h * f, 0.0, h)
		_: return Vector3(-h, 0.0, h - 2.0 * h * f)

## Triangulate the strip between an inner ring (a0, na vertices) and an outer ring (b0, nb),
## advancing along whichever ring's next vertex comes first around the perimeter.
static func _stitch(out : PackedInt32Array, a0 : int, na : int, b0 : int, nb : int) -> void:
	var i := 0
	var j := 0
	while i < na or j < nb:
		var ta := float(i + 1) / na
		var tb := float(j + 1) / nb
		var a := a0 + (i % na)
		var b := b0 + (j % nb)
		if j >= nb or (i < na and ta <= tb):
			# Godot front faces are clockwise seen from above (+Y).
			out.append_array([a, b, a0 + ((i + 1) % na)])
			i += 1
		else:
			out.append_array([a, b, b0 + ((j + 1) % nb)])
			j += 1
