# Blender (headless): a Rigify human rig with distinct, checkable poses, exported four ways.
#   frame 1   rest
#   frame 30  LEFT arm straight up, right arm down
#   frame 60  RIGHT leg kicked forward
#   frame 90  trunk bent forward
#   frame 120 rest
# blender --background --factory-startup --python make_rigify.py -- <out folder>
import bpy, sys, os, json
from mathutils import Vector

out = sys.argv[sys.argv.index("--") + 1]
os.makedirs(out, exist_ok=True)
bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.ops.preferences.addon_enable(module="rigify")
bpy.ops.object.armature_human_metarig_add()
meta = bpy.context.object
bpy.ops.pose.rigify_generate()
rig = next(o for o in bpy.data.objects if o.type == 'ARMATURE' and o is not meta)
bpy.data.objects.remove(meta)
bpy.context.view_layer.objects.active = rig
rig.select_set(True)
bpy.ops.object.mode_set(mode='POSE')
pb = rig.pose.bones

# FK for every limb, so the FK controls drive the deform bones.
for name in ("upper_arm_parent.L", "upper_arm_parent.R", "thigh_parent.L", "thigh_parent.R"):
    if name in pb and "IK_FK" in pb[name]:
        pb[name]["IK_FK"] = 1.0

def key(bone, frame):
    b = pb[bone]
    if b.rotation_mode == 'QUATERNION':
        b.keyframe_insert("rotation_quaternion", frame=frame)
    else:
        b.keyframe_insert("rotation_euler", frame=frame)

def reset(bone):
    b = pb[bone]
    b.rotation_quaternion = (1, 0, 0, 0)
    b.rotation_euler = (0, 0, 0)

def aim(bone, direction):
    # Turns a pose bone so its length points along `direction` (armature space).
    bpy.context.view_layer.update()
    b = pb[bone]
    m = b.matrix.copy()
    y = m.to_3x3().col[1].normalized()
    turn = y.rotation_difference(Vector(direction).normalized()).to_matrix()
    new = (turn @ m.to_3x3()).to_4x4()
    new.translation = m.translation
    b.matrix = new
    bpy.context.view_layer.update()

controls = ["upper_arm_fk.L", "forearm_fk.L", "upper_arm_fk.R", "forearm_fk.R", "thigh_fk.R", "shin_fk.R", "thigh_fk.L", "shin_fk.L",
            "chest", "torso", "head"]
controls = [c for c in controls if c in pb]

def rest_pose(frame):
    for c in controls:
        reset(c)
    bpy.context.view_layer.update()
    for c in controls:
        key(c, frame)

scene = bpy.context.scene
scene.render.fps = 24
scene.frame_start, scene.frame_end = 1, 120

scene.frame_set(1); rest_pose(1)
# Left arm straight up; right arm straight down.
scene.frame_set(30); rest_pose(30)
aim("upper_arm_fk.L", (0, 0, 1)); aim("forearm_fk.L", (0, 0, 1))
aim("upper_arm_fk.R", (0, 0, -1)); aim("forearm_fk.R", (0, 0, -1))
for c in controls: key(c, 30)
# Right leg kicked forward (Blender characters face -Y).
scene.frame_set(60); rest_pose(60)
aim("thigh_fk.R", (0, -1, -0.2)); aim("shin_fk.R", (0, -1, -0.2))
for c in controls: key(c, 60)
# Trunk bent forward.
scene.frame_set(90); rest_pose(90)
if "chest" in pb:
    aim("chest", (0, -1, 0.6))
for c in controls: key(c, 90)
scene.frame_set(120); rest_pose(120)

# What the deform bones do, to check the import against.
report = {}
for frame in (1, 30, 60, 90):
    scene.frame_set(frame)
    bpy.context.view_layer.update()
    report[frame] = {n: list(rig.matrix_world @ pb[n].head) for n in
                     ("DEF-spine", "DEF-spine.006", "DEF-hand.L", "DEF-hand.R", "DEF-foot.L", "DEF-foot.R") if n in pb}
with open(os.path.join(out, "expected.json"), "w") as f:
    json.dump(report, f, indent=1)

bpy.ops.object.mode_set(mode='OBJECT')
bpy.ops.object.select_all(action='DESELECT')
rig.select_set(True)
bpy.context.view_layer.objects.active = rig
common = dict(use_selection=True, object_types={'ARMATURE'}, add_leaf_bones=False, bake_anim=True, bake_anim_use_all_actions=False,
              bake_anim_use_nla_strips=False)
bpy.ops.export_scene.fbx(filepath=os.path.join(out, "rigify_full.fbx"), **common)
bpy.ops.export_scene.fbx(filepath=os.path.join(out, "rigify_deform.fbx"), use_armature_deform_only=True, **common)
bpy.ops.export_scene.gltf(filepath=os.path.join(out, "rigify_full.glb"), export_format='GLB', use_selection=True, export_animations=True)
bpy.ops.export_scene.gltf(filepath=os.path.join(out, "rigify_deform.glb"), export_format='GLB', use_selection=True, export_animations=True,
                          export_def_bones=True)
print("RIGIFY bones:", len(rig.data.bones), "deform:", sum(1 for b in rig.data.bones if b.use_deform), "controls:", controls)
