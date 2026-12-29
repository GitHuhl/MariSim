class_name HarbourPilot extends RefCounted
## Takes a ship out of a harbour and back to its berth (plan step 9, the vertical slice): lets
## go the mooring lines while two tugs pull her off the quay, follows waypoints out through
## the entrance and around a turning area at sea, comes back in, slows to a stop off the berth,
## has the tugs push her alongside, and makes the lines fast. Uses only what a crew has:
## engine order, helm, tug orders, lines.
##
##   var pilot := HarbourPilot.moor(sim, pack, harbour, "berth 1", "sea trial")
##   # every frame (before sim.advance) or physics step:
##   pilot.update(dt)

enum Phase { MOORED, LET_GO, TRANSIT, APPROACH, BERTH, MAKE_FAST, DONE }

const TUG_FORCE := 3.0e5 ## N, each tug's greatest push
const TUG_IDLE := 0.02 ## of TUG_FORCE: below this a tug takes up a new direction at once
const HOLD_OFF := 20.0 ## m between the hull and the quay while the tugs line her up

var sim : SimWorld
var ship := -1
var harbour : HarbourData
var berth : Dictionary
var fore_tug := -1
var aft_tug := -1
var lines : Array = [] ## line indices currently fast
var route : Array = [] ## Vector2 waypoints (harbour metres), out and back
var fairleads := {} ## name -> Vector3 hull frame (bow, stern, fwd_spring, aft_spring)
var beam := 10.0
var length := 56.0
var fender_gap := 1.0 ## m between the hull side and the quay face when alongside

var phase := Phase.MOORED
var phase_time := 0.0
var waypoint := 0
var leg_start := Vector2.ZERO
var turn_radius := 90.0 ## m: start the next leg this far before a waypoint (about her turning radius)
var arrive_heading := 0.0 ## berth heading she comes alongside on (either way along the quay)
var lined_up := false ## BERTH: abreast of the berth and parallel to it, so the tugs may push her in
var events : Array[String] = []
var max_contact := 0.0

func _init(world : SimWorld, id : int, h : HarbourData, berth_name : String, fore : int, aft : int) -> void:
	sim = world
	ship = id
	harbour = h
	berth = h.berths[berth_name]
	fore_tug = fore
	aft_tug = aft

## Spawns `pack` alongside `berth_name` with four lines fast and two tugs standing by, and
## returns her pilot, set to follow `route_name` out and back.
static func moor(world : SimWorld, pack : VesselPack, h : HarbourData, berth_name : String, route_name : String) -> HarbourPilot:
	var p := HarbourPilot.new(world, -1, h, berth_name, -1, -1)
	p.length = pack.hull.length
	p.beam = pack.hull.beam
	var heading := p.berth_heading()
	# The vessel frame faces -Z; yaw about +Y gives heading angle atan2(z, x) = -PI/2 - yaw.
	p.ship = pack.spawn(world, h.world(p.alongside_point(0.0)), -PI * 0.5 - heading)
	var half := 0.5 * p.length
	p.fairleads = {
		bow = Vector3(0.0, pack.hull.depth, -half + 3.0),
		stern = Vector3(0.0, pack.hull.depth, half - 3.0),
		fwd_spring = Vector3(0.0, pack.hull.depth, -6.0),
		aft_spring = Vector3(0.0, pack.hull.depth, 6.0),
	}
	p.fore_tug = world.add_tug(p.ship, Vector3(0.0, 2.0, -half + 8.0), TUG_FORCE)
	p.aft_tug = world.add_tug(p.ship, Vector3(0.0, 2.0, half - 8.0), TUG_FORCE)
	for i in 120: world.step() # settle in the water, then make fast
	for name in p.fairleads:
		p.lines.append(p._make_fast(p.fairleads[name]))
	p.route = h.routes.get(route_name, [])
	return p

# --- ship state in harbour metres ------------------------------------------------------
func position() -> Vector2:
	var com : PackedFloat64Array = sim.get_body_state(ship).centre_of_mass
	return Vector2(com[0] - harbour.origin_x, com[2] - harbour.origin_z)

func heading() -> float: ## direction angle atan2(z, x) of the bow
	var fwd := -sim.get_body_transform(ship).basis.z
	return atan2(fwd.z, fwd.x)

func velocity() -> Vector2:
	var v : Vector3 = sim.get_body_state(ship).velocity
	return Vector2(v.x, v.z)

func surge() -> float:
	var h := heading()
	return velocity().dot(Vector2(cos(h), sin(h)))

# Berth geometry: the quay face line, the direction along it (a -> b) and the outward normal
# (into the water).
func berth_axis() -> Vector2:
	return (berth.b - berth.a).normalized()

func berth_normal() -> Vector2:
	var d := berth_axis()
	var n := Vector2(-d.y, d.x)
	var mid : Vector2 = 0.5 * (berth.a + berth.b)
	# Point into the water: away from the quay (check the obstacle depth a few metres out).
	var probe := harbour.world(mid + n * 6.0)
	if float(harbour.obstacles.sample(probe[0], probe[2]).depth) <= 0.0: n = -n
	return n

func berth_heading() -> float: ## heading alongside with the berth's side to the quay
	var d := berth_axis()
	var n := berth_normal()
	# Port side to the quay: the quay is on the left of the bow, i.e. the bow direction d has
	# the quay (-n) to port. Port of a heading h (x east, z south, starboard = clockwise) is
	# h rotated counter-clockwise: (d.y, -d.x).
	var port := Vector2(d.y, -d.x)
	var want_port : bool = berth.side == "port"
	if (port.dot(-n) > 0.0) != want_port: d = -d
	return atan2(d.y, d.x)

func alongside_point(offset : float) -> Vector2: ## ship centre `offset` m off the berth line
	var mid : Vector2 = 0.5 * (berth.a + berth.b)
	return mid + berth_normal() * (0.5 * beam + fender_gap + offset)

func gap() -> float: ## hull to quay face, m (from the hull's vertices; negative: on the fenders)
	return sim.get_body_clearance(ship)

# --- control helpers -------------------------------------------------------------------
func _steer(target_heading : float, gain := 2.5) -> float:
	var err := wrapf(target_heading - heading(), -PI, PI)
	var r : float = sim.get_body_state(ship).get("yaw_rate_deg", 0.0) * PI / 180.0
	return clampf(gain * err - 12.0 * r, -1.0, 1.0)

func _engine_for_speed(target : float, gain := 0.35) -> float:
	# Proportional on surge speed around a rough steady-state map (throttle ~ speed / 6.5).
	return clampf(target / 6.5 + gain * (target - surge()), -1.0, 1.0)

# Line-of-sight path following: steer for a point `lookahead` m down the leg from a -> b,
# which brings her back onto the line when she's been set off it.
func _follow(a : Vector2, b : Vector2, lookahead := 2.0 * length) -> float:
	var d := (b - a).normalized()
	var n := Vector2(-d.y, d.x)
	var e := (position() - a).dot(n)
	var want := d * lookahead - n * e
	return atan2(want.y, want.x)

# Both tugs push (or pull) toward `direction` at `base`, the fore one more and the aft one less
# (or the reverse) to turn her by `turn` (> 0: bow to starboard, i.e. heading increasing). A
# push at the bow turns her by cross(bow direction, push direction).
func _tug_pair(base : float, turn : float, direction : float) -> void:
	var h := heading()
	var lever := signf(cos(h) * sin(direction) - sin(h) * cos(direction))
	_tugs(base + lever * turn, base - lever * turn, direction)

# How hard the tugs push her toward the quay (< 0: pull her off) to lie HOLD_OFF m from it,
# closing at no more than `fastest` m/s.
func _hold_off(n : Vector2, fastest := 0.3) -> float:
	return clampf(clampf(0.02 * (gap() - HOLD_OFF), -0.3, fastest) + velocity().dot(n), -0.6, 0.6)

func _tugs(fore_cmd : float, aft_cmd : float, direction : float) -> void:
	# Negative command: push the other way.
	var now := sim.get_tugs()
	_tug(fore_tug, now[fore_tug], fore_cmd, direction)
	_tug(aft_tug, now[aft_tug], aft_cmd, direction)

# A tug changing sides eases off first. One that swings round with power on pushes the ship
# along the quay on the way, and the two never swing quite together, which turns her.
func _tug(tug : int, now : Dictionary, command : float, direction : float) -> void:
	if command < 0.0: direction += PI
	if absf(wrapf(direction - now.direction, -PI, PI)) > PI * 0.5 and now.force > TUG_IDLE * TUG_FORCE:
		sim.set_tug(tug, 0.0, now.direction)
	else:
		sim.set_tug(tug, absf(command), direction)

func let_go_lines() -> void:
	for l in lines: sim.release_mooring_line(l)
	lines.clear()

func is_fast() -> bool: ## moored: at least one line holds her
	var all := sim.get_mooring_lines()
	return lines.any(func(l): return not all[l].parted)

## Someone else takes the ship: the tugs stop pushing and pulling. Her engine and helm orders
## and any lines that are fast stay as they are. update() picks up again from the same phase.
func stand_down() -> void:
	sim.set_tug(fore_tug, 0.0, sim.get_tugs()[fore_tug].direction)
	sim.set_tug(aft_tug, 0.0, sim.get_tugs()[aft_tug].direction)

func _enter(p : Phase) -> void:
	phase = p
	phase_time = 0.0
	events.append("%.0f s: %s" % [sim.get_time(), Phase.keys()[p]])

func update(dt : float) -> void:
	phase_time += dt
	max_contact = maxf(max_contact, sim.get_contact_depth())
	var n := berth_normal()
	var away := atan2(n.y, n.x)
	match phase:
		Phase.MOORED:
			sim.set_body_controls(ship, 0.0, 0.0)
			if phase_time > 5.0:
				let_go_lines()
				_enter(Phase.LET_GO)
		Phase.LET_GO:
			# Both tugs pull her bodily off the quay at about half a metre per second, holding
			# the heading.
			var yaw := wrapf(berth_heading() - heading(), -PI, PI)
			var r : float = sim.get_body_state(ship).get("yaw_rate_deg", 0.0) * PI / 180.0
			var base := clampf(0.15 + 1.0 * (0.5 - velocity().dot(n)), 0.0, 0.6)
			_tug_pair(base, clampf(2.0 * yaw - 40.0 * r, -0.3, 0.3), away)
			sim.set_body_controls(ship, 0.0, 0.0)
			if gap() > 60.0: # room to turn
				_tugs(0.0, 0.0, away)
				leg_start = position()
				_enter(Phase.TRANSIT)
		Phase.TRANSIT:
			# Legs between waypoints; the next leg starts a turning radius before each waypoint
			# so she never has to turn tighter than she can.
			var b : Vector2 = route[waypoint]
			var a := leg_start
			var d := (b - a).normalized()
			var remaining := (b - position()).dot(d)
			var inside := harbour_inside(position())
			# Harbour speed inside the breakwaters, and from the leg to the entrance on (she has to shed her
			# way before turning onto the run-in: a coaster carries hers a long way).
			var slow := inside or waypoint + 2 >= route.size()
			sim.set_body_controls(ship, _engine_for_speed(1.2 if slow else 3.5), _steer(_follow(a, b)))
			# Intermediate waypoints: start the next leg a turning radius early. The last one
			# (the end of the hook onto the berth heading): be there, on the leg's heading, not
			# just past it along the leg (a quick-turning hull can swing onto the hook already
			# "past" its end while still pointing the other way).
			var last := waypoint + 1 >= route.size()
			var arrived := remaining < 20.0 and (b - position()).length() < 60.0 \
					and absf(wrapf(atan2(d.y, d.x) - heading(), -PI, PI)) < 0.6
			if (not last and remaining < turn_radius) or (last and arrived):
				leg_start = b
				waypoint += 1
				if waypoint >= route.size():
					# Come alongside heading along the berth toward it from where she is (either
					# side to the quay).
					var to : Vector2 = 0.5 * (berth.a + berth.b) - position()
					var ax := berth_axis()
					if ax.dot(to) < 0.0: ax = -ax
					arrive_heading = atan2(ax.y, ax.x)
					_enter(Phase.APPROACH)
		Phase.APPROACH:
			# Run in along a line 35 m off the berth, on the berth heading, no faster than she can
			# stop in the distance left (sqrt(2 a d), a = 0.006 m/s^2), stopping abreast of it.
			var h := arrive_heading
			var dir := Vector2(cos(h), sin(h))
			var target := alongside_point(35.0)
			var along := (target - position()).dot(dir)
			var speed := signf(along) * minf(1.5, sqrt(2.0 * 0.006 * absf(along)))
			sim.set_body_controls(ship, _engine_for_speed(speed), _steer(_follow(target - dir * 400.0, target)))
			# Wind and waves can set her onto the quay: the tugs keep her off it on the way in.
			_tug_pair(minf(_hold_off(n, 1.5), 0.0), 0.0, away + PI)
			# Hand her to the tugs as soon as she has lost her way near the berth, or a little past
			# it. She doesn't steer at this speed, so backing up to the mark on the engine
			# alone takes her wherever her stern points, which can be into the quay.
			if along < 30.0 and absf(surge()) < 0.25:
				sim.set_body_controls(ship, 0.0, 0.0)
				lined_up = false
				_enter(Phase.BERTH)
		Phase.BERTH:
			# The tugs hold her off while they swing her parallel to the quay and the engine brings
			# her abreast of the berth; then they push her alongside. PD on the gap, differential for
			# the heading.
			var g := gap()
			var lateral := velocity().dot(n) # + away from the quay
			var yaw := wrapf(arrive_heading - heading(), -PI, PI)
			var r : float = sim.get_body_state(ship).get("yaw_rate_deg", 0.0) * PI / 180.0
			var mid : Vector2 = 0.5 * (berth.a + berth.b)
			var off := (mid - position()).dot(Vector2(cos(arrive_heading), sin(arrive_heading)))
			if not lined_up and absf(yaw) < 0.05 and absf(off) < 3.0 and absf(surge()) < 0.15:
				lined_up = true
			elif lined_up and g > 5.0 and (absf(yaw) > 0.15 or absf(off) > 8.0):
				lined_up = false # set off it on the way in, while there's still room: line up again
			var push := 0.0
			if lined_up:
				# Close at no more than ~0.3 m/s, easing to 0.1 m/s near the fenders.
				var close := clampf(0.02 * g, 0.1, 0.3)
				push = clampf(0.1 + 1.0 * (close + lateral), 0.0, 0.6)
			else:
				push = _hold_off(n)
			_tug_pair(push, clampf(2.0 * yaw - 40.0 * r, -0.3, 0.3), away + PI)
			# Along the berth on the engine, but only once she points along it.
			var ahead := clampf(0.05 * off, -0.4, 0.4) if absf(yaw) < 0.2 else 0.0
			sim.set_body_controls(ship, _engine_for_speed(ahead, 1.0), 0.0)
			if g < 0.6 and absf(lateral) < 0.1:
				_enter(Phase.MAKE_FAST)
		Phase.MAKE_FAST:
			if lines.is_empty():
				for name in fairleads:
					lines.append(_make_fast(fairleads[name]))
			# Light push while the lines are hove in, then the tugs let go.
			_tugs(0.05 if phase_time < 20.0 else 0.0, 0.05 if phase_time < 20.0 else 0.0, away + PI)
			sim.set_body_controls(ship, 0.0, 0.0)
			if phase_time > 40.0:
				_enter(Phase.DONE)
		Phase.DONE:
			_tugs(0.0, 0.0, away)
			sim.set_body_controls(ship, 0.0, 0.0)

## Inside the breakwaters (a rough test: within the basin's depth, near the berth).
func harbour_inside(p : Vector2) -> bool:
	var mid : Vector2 = 0.5 * (berth.a + berth.b)
	return (p - mid).dot(berth_normal()) < 300.0

# A line from a fairlead to the nearest bollard, made fast at its current length and hove in
# by 0.4 m (slack taken up, a little tension against the fenders).
func _make_fast(fairlead : Vector3) -> int:
	var t := sim.get_body_transform(ship)
	var o := sim.get_origin()
	var f := t * fairlead
	var fw := Vector2(f.x + o[0], f.z + o[2])
	var best := ""
	var best_d := INF
	for name in harbour.bollards:
		var b : PackedFloat64Array = harbour.bollards[name]
		var d := Vector2(b[0], b[2]).distance_to(fw)
		if d < best_d:
			best_d = d
			best = name
	var line := sim.add_mooring_line(ship, fairlead, harbour.bollards[best], -1.0)
	var lines_now := sim.get_mooring_lines()
	sim.set_mooring_winch(line, maxf(1.0, float(lines_now[line].length) - 0.4))
	return line
