class_name HarbourData extends RefCounted
## A harbour for the simulator (step 9), read from GeoJSON (WGS84 lon/lat), so a real port can
## come straight from an OpenStreetMap export (overpass-turbo -> GeoJSON) plus a few
## MariSim properties. Builds the WakeObstacles field (quays, breakwaters, beaches, land,
## dredged basins) and the berths/bollards the harbour work needs.
##
## Feature kinds, from `marisim:kind` or the equivalent OSM tags:
##   land        Polygon            natural=coastline (closed), place=island(et), landuse=*
##   quay        Polygon/LineString man_made=quay|pier (LineString: buffered by `width`, m)
##   breakwater  Polygon/LineString man_made=breakwater|groyne (rubble, absorbs)
##   beach       Polygon            natural=beach (sand; the seabed shoals over `slope_run` m)
##   rock        Polygon            natural=bare_rock|reef
##   basin       Polygon            dredged water: `depth` (m)
##   bollard     Point              `name`
##   berth       LineString (2 pt)  `name`, `side` ("port"/"starboard" alongside)
##   route       LineString         `name`: waypoints for the pilot (out and back to a berth)
## Collection properties: `marisim:depth` (open-water depth, m), `marisim:cell` (raster m),
## `marisim:origin` [lon, lat] (projection reference; default: first coordinate).
## Heights: `height` (m above water) on land/quay/breakwater features.
##
##   var h := HarbourData.load_file("res://harbours/demo/harbour.geojson", world_x, world_z)
##   sim.set_obstacles(h.obstacles); waves.set_obstacles(h.obstacles); harbour_view.build(h.obstacles)

const EARTH_RADIUS := 6371008.8

var name := ""
var attribution := ""
var obstacles := WakeObstacles.new()
var origin_x := 0.0 ## world position of the projection reference
var origin_z := 0.0
var bollards := {} ## name -> PackedFloat64Array(x, y, z) world
var berths := {} ## name -> {a: Vector2, b: Vector2 (harbour metres), side}
var routes := {} ## name -> Array of Vector2 (harbour metres)
var errors : Array[String] = []

var _lon0 := 0.0
var _lat0 := 0.0

## Projects lon/lat to local metres around the reference: x east, z south (north = -z).
func project(lon : float, lat : float) -> Vector2:
	var x := deg_to_rad(lon - _lon0) * EARTH_RADIUS * cos(deg_to_rad(_lat0))
	var z := -deg_to_rad(lat - _lat0) * EARTH_RADIUS
	return Vector2(x, z)

static func load_file(path : String, world_x := 0.0, world_z := 0.0) -> HarbourData:
	var h := HarbourData.new()
	h.origin_x = world_x
	h.origin_z = world_z
	var text := FileAccess.get_file_as_string(path)
	var json = JSON.parse_string(text)
	if typeof(json) != TYPE_DICTIONARY or json.get("type", "") != "FeatureCollection":
		h.errors.append("%s: not a GeoJSON FeatureCollection" % path)
		return h
	h._build(json)
	return h

func _kind(props : Dictionary) -> String:
	if props.has("marisim:kind"): return props["marisim:kind"]
	var mm : String = props.get("man_made", "")
	if mm in ["quay", "pier"]: return "quay"
	if mm in ["breakwater", "groyne"]: return "breakwater"
	var nat : String = props.get("natural", "")
	if nat == "beach": return "beach"
	if nat in ["bare_rock", "reef"]: return "rock"
	if nat == "coastline" or props.get("place", "") in ["island", "islet"] or props.has("landuse"): return "land"
	return ""

func _build(json : Dictionary) -> void:
	var props : Dictionary = json.get("properties", {})
	name = props.get("name", "")
	attribution = props.get("attribution", "")
	var features : Array = json.get("features", [])
	# Projection reference and extent.
	var ref = props.get("marisim:origin", null)
	var lonlat : Array = []
	for f in features:
		_collect(f.get("geometry", {}), lonlat)
	if lonlat.is_empty():
		errors.append("no coordinates")
		return
	if ref is Array and ref.size() == 2:
		_lon0 = float(ref[0])
		_lat0 = float(ref[1])
	else:
		_lon0 = lonlat[0].x
		_lat0 = lonlat[0].y
	var lo := Vector2(INF, INF)
	var hi := Vector2(-INF, -INF)
	for p in lonlat:
		var q := project(p.x, p.y)
		lo = lo.min(q)
		hi = hi.max(q)
	var margin := 100.0
	var cell := float(props.get("marisim:cell", 1.0))
	var depth := float(props.get("marisim:depth", 15.0))
	lo -= Vector2(margin, margin)
	hi += Vector2(margin, margin)
	obstacles.setup(origin_x + lo.x, origin_z + lo.y, cell, ceili((hi.x - lo.x) / cell), ceili((hi.y - lo.y) / cell), depth)

	# Dredged basins first (depth only), then solids on top.
	for kind_pass in ["basin", "solid"]:
		for f in features:
			var fp : Dictionary = f.get("properties", {})
			var kind := _kind(fp)
			var g : Dictionary = f.get("geometry", {})
			if kind_pass == "basin" and kind == "basin":
				for ring in _rings(g):
					obstacles.set_depth_polygon(ring, float(fp.get("depth", depth)))
			elif kind_pass == "solid" and kind in ["land", "quay", "breakwater", "beach", "rock"]:
				var material := {land = WakeObstacles.ROCK, quay = WakeObstacles.QUAY, breakwater = WakeObstacles.RUBBLE,
						beach = WakeObstacles.BEACH, rock = WakeObstacles.ROCK}[kind] as int
				var height := float(fp.get("height", 2.5 if kind != "beach" else 1.0))
				if g.get("type", "") == "LineString":
					var width := float(fp.get("width", 12.0 if kind == "breakwater" else 8.0))
					for poly in _buffer(g.coordinates, width):
						obstacles.add_polygon(poly, material, height)
				else:
					for ring in _rings(g):
						obstacles.add_polygon(ring, material, height)
	obstacles.finalize()
	for f in features:
		var fp : Dictionary = f.get("properties", {})
		if _kind(fp) == "beach":
			obstacles.slope_shore(WakeObstacles.BEACH, float(fp.get("slope_run", 40.0)), float(fp.get("slope_depth", 5.0)))
			break

	# Bollards and berths.
	for f in features:
		var fp : Dictionary = f.get("properties", {})
		var kind := _kind(fp)
		var g : Dictionary = f.get("geometry", {})
		if kind == "bollard" and g.get("type", "") == "Point":
			var q := project(g.coordinates[0], g.coordinates[1])
			bollards[fp.get("name", "b%d" % bollards.size())] = PackedFloat64Array([origin_x + q.x, float(fp.get("height", 2.5)), origin_z + q.y])
		elif kind == "berth" and g.get("type", "") == "LineString":
			var a := project(g.coordinates[0][0], g.coordinates[0][1])
			var b := project(g.coordinates[-1][0], g.coordinates[-1][1])
			berths[fp.get("name", "berth%d" % berths.size())] = {a = a, b = b, side = fp.get("side", "port")}
		elif kind == "route" and g.get("type", "") == "LineString":
			var pts := []
			for c in g.coordinates: pts.append(project(c[0], c[1]))
			routes[fp.get("name", "route%d" % routes.size())] = pts

## World x, z (double) of a local point.
func world(p : Vector2) -> PackedFloat64Array:
	return PackedFloat64Array([origin_x + p.x, 0.0, origin_z + p.y])

func _collect(g : Dictionary, out : Array) -> void:
	var t : String = g.get("type", "")
	var c = g.get("coordinates", [])
	match t:
		"Point": out.append(Vector2(c[0], c[1]))
		"LineString": for p in c: out.append(Vector2(p[0], p[1]))
		"Polygon": for ring in c: for p in ring: out.append(Vector2(p[0], p[1]))
		"MultiPolygon": for poly in c: for ring in poly: for p in ring: out.append(Vector2(p[0], p[1]))

# Outer rings as world x, z pairs.
func _rings(g : Dictionary) -> Array:
	var polys := []
	match g.get("type", ""):
		"Polygon": polys = [g.coordinates]
		"MultiPolygon": polys = g.coordinates
	var out := []
	for poly in polys:
		var flat := PackedFloat64Array()
		for p in poly[0]:
			var q := project(p[0], p[1])
			flat.append_array([origin_x + q.x, origin_z + q.y])
		out.append(flat)
	return out

# A polyline thickened to `width`: one rectangle per segment plus a square at each joint.
func _buffer(coords : Array, width : float) -> Array:
	var out := []
	var pts : Array[Vector2] = []
	for p in coords:
		pts.append(project(p[0], p[1]) + Vector2(origin_x, origin_z))
	var h := 0.5 * width
	for i in pts.size() - 1:
		var d := (pts[i + 1] - pts[i]).normalized()
		var n := Vector2(-d.y, d.x) * h
		var a := pts[i] - d * h
		var b := pts[i + 1] + d * h
		out.append(PackedFloat64Array([a.x + n.x, a.y + n.y, b.x + n.x, b.y + n.y, b.x - n.x, b.y - n.y, a.x - n.x, a.y - n.y]))
	return out
