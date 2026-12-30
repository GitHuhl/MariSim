# Makes blender_outboards.glb: a 6 m boat with two outboard motors, the way a maker would set them
# up in Blender: outboard1 and outboard2 with their origins on the swivel, each with its propeller
# (prop1, prop2) parented to it. Bow toward -Y (Front view).
import bpy, math, sys
from mathutils import Matrix, Vector
bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene

def mesh(name, verts, faces, colour):
    m = bpy.data.meshes.new(name); m.from_pydata(verts, [], faces); m.update()
    o = bpy.data.objects.new(name, m); scene.collection.objects.link(o)
    mat = bpy.data.materials.new(name); mat.use_nodes = True
    mat.node_tree.nodes["Principled BSDF"].inputs["Base Color"].default_value = (*colour, 1)
    m.materials.append(mat)
    return o

def propeller(name, at, diameter, hand, forward, colour):
    """Four blades about `forward` (the object's own shaft axis, toward the bow). hand: +1 turns
    clockwise seen from astern when going ahead, -1 the other way."""
    f = Vector(forward); side = Vector((1, 0, 0)); up = f.cross(side)
    v, faces = [], []
    for k in range(4):
        a = math.pi / 2 * k
        r = side * math.cos(a) + up * math.sin(a)
        chord = (f.cross(r) * math.cos(.6) + f * math.sin(.6) * hand) * diameter * .16
        n = len(v)
        v += [r * diameter * .06 - chord * .5, r * diameter * .4 - chord, r * diameter / 2, r * diameter * .4 + chord, r * diameter * .06 + chord * .5]
        faces.append((n, n + 1, n + 2, n + 3, n + 4))
    o = mesh(name, v, faces, colour); o.location = at
    return o

# Hull, 6 x 2.2 x 1 m.
rings = [(-3, .2), (-1.5, .9), (0, 1.1), (3, 1.1)]
v = [p for y, h in rings for p in ((-h * .7, y, 0), (h * .7, y, 0), (h, y, 1), (-h, y, 1))]
faces = [(0, 1, 2, 3), (12, 15, 14, 13)]
for r in range(len(rings) - 1):
    a, b = 4 * r, 4 * (r + 1)
    faces += [(a + k, b + k, b + (k + 1) % 4, a + (k + 1) % 4) for k in range(4)]
mesh("hull", v, faces, (.8, .8, .75))

for number, x in ((1, .5), (2, -.5)): # port is +X in Front view
    # Cowling above the swivel, leg below it, a little aft of it.
    v, faces = [], []
    for (x0, y0, z0, x1, y1, z1) in ((-.18, 0, .1, .18, .5, .7), (-.05, .1, -1.0, .05, .35, .1)):
        n = len(v)
        v += [(x0,y0,z0),(x1,y0,z0),(x1,y1,z0),(x0,y1,z0),(x0,y0,z1),(x1,y0,z1),(x1,y1,z1),(x0,y1,z1)]
        faces += [tuple(n + k for k in f) for f in [(0,3,2,1),(4,5,6,7),(0,1,5,4),(1,2,6,5),(2,3,7,6),(3,0,4,7)]]
    motor = mesh("outboard%d" % number, v, faces, (.1, .1, .12)); motor.location = (x, 3.1, .9)
    p = propeller("prop%d" % number, (0, .42, -.85), .36, 1 if number == 2 else -1, (0, -1, 0), (.7, .45, .15))
    p.parent = motor
bpy.ops.export_scene.gltf(filepath=sys.argv[-1], export_format='GLB')
