# Makes blender_rudders.glb: a 6 m barge with two rudders and no engine: rudder1 and rudder2 with
# their origins on the stock. Bow toward -Y (Front view).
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

# Hull, 6 x 2.2 x 1 m.
rings = [(-3, .2), (-1.5, .9), (0, 1.1), (3, 1.1)]
v = [p for y, h in rings for p in ((-h * .7, y, 0), (h * .7, y, 0), (h, y, 1), (-h, y, 1))]
faces = [(0, 1, 2, 3), (12, 15, 14, 13)]
for r in range(len(rings) - 1):
    a, b = 4 * r, 4 * (r + 1)
    faces += [(a + k, b + k, b + (k + 1) % 4, a + (k + 1) % 4) for k in range(4)]
mesh("hull", v, faces, (.8, .8, .75))

# Two rudders: thin blades hung from their stocks, port is +X in Front view.
for number, x in ((1, .6), (2, -.6)):
    v = [(sx * .03, y, z) for z in (-.8, 0) for sx, y in ((-1, -.1), (1, -.1), (1, .4), (-1, .4))]
    r = mesh("rudder%d" % number, v, [(0,3,2,1),(4,5,6,7),(0,1,5,4),(1,2,6,5),(2,3,7,6),(3,0,4,7)], (.5, .1, .1))
    r.location = (x, 3.2, .8)
bpy.ops.export_scene.gltf(filepath=sys.argv[-1], export_format='GLB')
