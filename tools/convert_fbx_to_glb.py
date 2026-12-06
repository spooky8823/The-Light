"""Convert The Light's authored James FBX into a raylib-compatible GLB.

Usage:
  blender --background --python tools/convert_fbx_to_glb.py -- input.fbx output.glb
"""
import os
import sys
import bpy

args = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
if len(args) != 2:
    raise SystemExit("Expected input FBX and output GLB paths")

fbx_path = os.path.abspath(args[0])
glb_path = os.path.abspath(args[1])
if not os.path.isfile(fbx_path):
    raise SystemExit("James FBX not found: " + fbx_path)

# Start from an empty scene so the export contains only the character.
bpy.ops.object.select_all(action="SELECT")
bpy.ops.object.delete(use_global=False)

bpy.ops.import_scene.fbx(
    filepath=fbx_path,
    use_anim=True,
    automatic_bone_orientation=False,
    use_image_search=True,
)

meshes = [obj for obj in bpy.context.scene.objects if obj.type == "MESH"]
armatures = [obj for obj in bpy.context.scene.objects if obj.type == "ARMATURE"]
if not meshes:
    raise SystemExit("The FBX did not contain a mesh")
if not armatures:
    print("WARNING: FBX has no armature; exporting a static character")

# Select all imported character objects, including armature and mesh objects.
bpy.ops.object.select_all(action="DESELECT")
for obj in bpy.context.scene.objects:
    obj.select_set(True)
if bpy.context.view_layer.objects.active is None and meshes:
    bpy.context.view_layer.objects.active = meshes[0]

os.makedirs(os.path.dirname(glb_path), exist_ok=True)
bpy.ops.export_scene.gltf(
    filepath=glb_path,
    export_format="GLB",
    export_animations=True,
    export_skins=True,
    export_nla_strips=True,
    export_materials="EXPORT",
    export_image_format="AUTO",
    export_yup=True,
)

if not os.path.isfile(glb_path) or os.path.getsize(glb_path) == 0:
    raise SystemExit("Blender did not produce a valid GLB")
print("Exported James runtime model:", glb_path)
