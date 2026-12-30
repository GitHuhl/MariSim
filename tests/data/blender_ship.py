# Makes blender_ship.glb: a ship modelled the Blender way, bow toward -Y (Front view, numpad 1),
# with a full bow and a finer stern, and marks that tell the ends and sides apart.
import bpy, math, sys
bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene

def mesh(name, verts, faces, at=(0, 0, 0), colour=None):
    m = bpy.data.meshes.new(name); m.from_pydata(verts, [], faces); m.update()
    o = bpy.data.objects.new(name, m); o.location = at; scene.collection.objects.link(o)
    if colour:
        mat = bpy.data.materials.new(name); mat.use_nodes = True
        mat.node_tree.nodes["Principled BSDF"].inputs["Base Color"].default_value = (*colour, 1)
        m.materials.append(mat)
    return o

def box(name, size, at, colour):
    x, y, z = (s / 2 for s in size)
    v = [(-x,-y,-z),(x,-y,-z),(x,y,-z),(-x,y,-z),(-x,-y,z),(x,-y,z),(x,y,z),(-x,y,z)]
    f = [(0,3,2,1),(4,5,6,7),(0,1,5,4),(1,2,6,5),(2,3,7,6),(3,0,4,7)]
    return mesh(name, v, f, at, colour)

# Hull, 40 x 8 x 4 m: half-breadths from bow (y = -20) to stern (y = 20).
rings = [(-20, 3.4), (-14, 4.0), (0, 4.0), (12, 3.0), (20, 1.0)]
v = [p for y, h in rings for p in ((-h * .8, y, 0), (h * .8, y, 0), (h, y, 4), (-h, y, 4))]
f = [(0, 1, 2, 3), (16, 19, 18, 17)]
for r in range(len(rings) - 1):
    a, b = 4 * r, 4 * (r + 1)
    f += [(a + k, b + k, b + (k + 1) % 4, a + (k + 1) % 4) for k in range(4)]
mesh("hull", v, f, colour=(.1, .15, .3))
box("wheelhouse", (5, 5, 4), (0, 10, 6), (.9, .9, .9))
# Seen from ahead (Front view) the ship's port side is on the right, +X.
box("port_mark", (.5, 1, .5), (2.5, -10, 4.4), (1, 0, 0))
box("starboard_mark", (.5, 1, .5), (-2.5, -10, 4.4), (0, 1, 0))
box("bow_mark", (.5, .5, 1), (0, -18, 4.5), (1, 1, 0))
# The helmsman looks along the empty's +Y, so it's turned half round to look at the bow.
e = bpy.data.objects.new("camera_bridge", None); e.location = (0, 8, 7); e.rotation_euler = (0, 0, math.pi)
scene.collection.objects.link(e)
bpy.ops.export_scene.gltf(filepath=sys.argv[-1], export_format='GLB')
