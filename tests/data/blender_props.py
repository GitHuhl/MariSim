# Makes blender_props.glb: a ship with four propellers, the way a maker would set them up in
# Blender: objects prop1 to prop4 with their origins on the shaft, bow toward -Y (Front view).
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

# Hull, 40 x 8 x 4 m, cut up at the stern so the propellers are in clear water.
rings = [(-20, .5, 0), (-12, 3.6, 0), (0, 4, 0), (12, 4, 0), (20, 3.6, 2)]
v = [p for y, h, z in rings for p in ((-h * .7, y, z), (h * .7, y, z), (h, y, 4), (-h, y, 4))]
faces = [(0, 1, 2, 3), (16, 19, 18, 17)]
for r in range(len(rings) - 1):
    a, b = 4 * r, 4 * (r + 1)
    faces += [(a + k, b + k, b + (k + 1) % 4, a + (k + 1) % 4) for k in range(4)]
mesh("hull", v, faces, (.1, .15, .3))

Y, bronze = (0, -1, 0), (.7, .45, .15)
# Port is +X in Front view. The outer pair is smaller and further forward.
propeller("prop1", (1, 18, .8), 1.4, -1, Y, bronze)
tilted = propeller("prop2", (-1, 18, .8), 1.4, 1, Y, bronze)
tilted.rotation_euler = (math.radians(-8), 0, 0) # shaft sloping down aft
propeller("Prop3", (3, 15, .7), 1.0, -1, Y, bronze)
# Modelled flat, like a new cylinder, and stood up by turning the object: its shaft is its own Z.
turned = propeller("prop4", (-3, 15, .7), 1.0, 1, (0, 0, 1), bronze)
turned.rotation_euler = (math.radians(90), 0, 0)
bpy.ops.export_scene.gltf(filepath=sys.argv[-1], export_format='GLB')
