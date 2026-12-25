# Made the Blender samples of this folder (Blender 5.3.1), among some 140 others: every way a Blender user plausibly
# exports an animation. The samples kept here are the outputs named in README.md; pass a name as the filter to make
# one again (an FBX carries the time it was written, so it will not come out the same byte for byte).
#
# Builds test rigs in Blender (headless), poses them distinctly and asymmetrically, and exports them the ways a Blender
# user plausibly would. Beside each exported file goes <name>.truth.json: how it was made and, for the posed frames, the
# direction of each upper arm, forearm, thigh and shin and the pelvis's forward and up as the Blender viewport shows them
# (body axes: +X the character's left, +Y up, -Z forward).
#
#   blender --background --factory-startup --python make_blender.py -- <out folder> [name filter] [--game-rig <rig.json>]
#
# Frames: 1 rest, 13 pose A (left arm up, right arm and right knee forward, hips turned 30 degrees to the left),
#         25 pose B (kneeling, trunk leaning forward, shins and toes pointing back).
import bpy, sys, os, json, math, traceback
from mathutils import Vector, Matrix, Quaternion

argv = sys.argv[sys.argv.index("--") + 1:]
OUT = argv[0]
FILTER = argv[1] if len(argv) > 1 and not argv[1].startswith("--") else ""
GAME_RIG = argv[argv.index("--game-rig") + 1] if "--game-rig" in argv else ""
os.makedirs(OUT, exist_ok=True)

ROLES = ["hips", "spine", "chest", "upper_chest", "neck", "head"] + [p + s for s in ("L", "R") for p in
         ("shoulder.", "upper_arm.", "forearm.", "hand.", "thigh.", "shin.", "foot.", "toe.")]

def role_names(style):
    if style == "blender":
        return {r: r for r in ROLES}
    if style == "mixamo":
        m = {"hips": "Hips", "spine": "Spine", "chest": "Spine1", "upper_chest": "Spine2", "neck": "Neck", "head": "Head"}
        part = {"shoulder.": "Shoulder", "upper_arm.": "Arm", "forearm.": "ForeArm", "hand.": "Hand", "thigh.": "UpLeg", "shin.": "Leg",
                "foot.": "Foot", "toe.": "ToeBase"}
        for s, side in (("L", "Left"), ("R", "Right")):
            for p, n in part.items():
                m[p + s] = side + n
        return {r: "mixamorig:" + n for r, n in m.items()}
    if style == "bip":  # 3ds Max Biped, as the game's own skeletons are named
        m = {"hips": "Bip01 Pelvis", "spine": "Bip01 Spine", "chest": "Bip01 Spine1", "upper_chest": "Bip01 Spine2", "neck": "Bip01 Neck",
             "head": "Bip01 Head"}
        part = {"shoulder.": "Clavicle", "upper_arm.": "UpperArm", "forearm.": "Forearm", "hand.": "Hand", "thigh.": "Thigh", "shin.": "Calf",
                "foot.": "Foot", "toe.": "Toe0"}
        for s in ("L", "R"):
            for p, n in part.items():
                m[p + s] = "Bip01 %s %s" % (s, n)
        return m
    raise ValueError(style)

# ---- The simple humanoid, in the character's own frame: (left, up, forward), metres ---------------------------------

def humanoid_points(rest):
    arm = {"T": 0.0, "A": 45.0, "down": 78.0}[rest]
    p = {"hips": (0, .95, 0), "spine": (0, 1.05, 0), "chest": (0, 1.17, 0), "upper_chest": (0, 1.29, 0), "neck": (0, 1.45, 0),
         "head": (0, 1.55, 0), "head_end": (0, 1.75, 0)}
    for s, k in (("L", 1.0), ("R", -1.0)):
        sh = Vector((.18 * k, 1.42, 0))
        def swing(length, back=0.0):
            a = math.radians(arm)
            return Vector((k * length * math.cos(a), -length * math.sin(a), back))
        p["shoulder." + s] = (.03 * k, 1.42, 0)
        p["upper_arm." + s] = tuple(sh)
        elbow = sh + swing(.27, -.02)            # a little behind, so IK knows which way to bend
        wrist = elbow + swing(.26, .02)
        p["forearm." + s] = tuple(elbow)
        p["hand." + s] = tuple(wrist)
        p["hand_end." + s] = tuple(wrist + swing(.09))
        p["thigh." + s] = (.09 * k, .89, 0)
        p["shin." + s] = (.09 * k, .47, .02)     # knee a little ahead
        p["foot." + s] = (.09 * k, .07, 0)
        p["toe." + s] = (.09 * k, .02, .13)
        p["toe_end." + s] = (.09 * k, .02, .20)
    return {k: Vector(v) for k, v in p.items()}

PARENT = {"spine": "hips", "chest": "spine", "upper_chest": "chest", "neck": "upper_chest", "head": "neck"}
TAIL = {"hips": "spine", "spine": "chest", "chest": "upper_chest", "upper_chest": "neck", "neck": "head", "head": "head_end"}
for s in ("L", "R"):
    PARENT.update({"shoulder." + s: "upper_chest", "upper_arm." + s: "shoulder." + s, "forearm." + s: "upper_arm." + s,
                   "hand." + s: "forearm." + s, "thigh." + s: "hips", "shin." + s: "thigh." + s, "foot." + s: "shin." + s,
                   "toe." + s: "foot." + s})
    TAIL.update({"shoulder." + s: "upper_arm." + s, "upper_arm." + s: "forearm." + s, "forearm." + s: "hand." + s,
                 "hand." + s: "hand_end." + s, "thigh." + s: "shin." + s, "shin." + s: "foot." + s, "foot." + s: "toe." + s,
                 "toe." + s: "toe_end." + s})

class Rig:
    pass

def frame_vectors(facing):
    # Armature-space vectors of the character's NAMED left, up and forward.
    if facing == "-Y":
        return Vector((1, 0, 0)), Vector((0, 0, 1)), Vector((0, -1, 0))
    if facing == "+Y_proper":       # turned round as a whole: its .L bones are on -X
        return Vector((-1, 0, 0)), Vector((0, 0, 1)), Vector((0, 1, 0))
    if facing == "+Y_mirrornames":  # faces +Y, but .L bones are on +X: names mirrored against its anatomy
        return Vector((1, 0, 0)), Vector((0, 0, 1)), Vector((0, 1, 0))
    raise ValueError(facing)

def reset_scene():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.render.fps = 24
    scene.frame_start, scene.frame_end = 1, 25
    return scene

def new_armature(name):
    arm = bpy.data.armatures.new(name)
    obj = bpy.data.objects.new(name, arm)
    bpy.context.scene.collection.objects.link(obj)
    if bpy.context.object and bpy.context.object.mode != 'OBJECT':
        bpy.ops.object.mode_set(mode='OBJECT')
    for other in bpy.context.scene.objects:
        other.select_set(False)
    bpy.context.view_layer.objects.active = obj
    obj.select_set(True)
    return obj

def build_simple(name="Armature", names="blender", rest="T", facing="-Y", toes=True, controls=None, root=False, build_scale=1.0,
                 legs_under_root=False, offset=(0, 0, 0)):
    rig = Rig()
    obj = new_armature(name)
    L, U, F = frame_vectors(facing)
    pts = humanoid_points(rest)
    to_arm = lambda v: (L * v[0] + U * v[1] + F * v[2]) * build_scale
    nm = role_names(names)
    roles = [r for r in ROLES if toes or not r.startswith("toe.")]
    bpy.ops.object.mode_set(mode='EDIT')
    eb = obj.data.edit_bones
    made = {}
    top = None
    if root or controls or names == "bip" or legs_under_root:
        top = eb.new("Bip01" if names == "bip" else "root")
        top.head, top.tail = (0, 0, 0), to_arm((0, 0, -.2)) if False else Vector((0, .2 * build_scale, 0))
    if controls == "collide":
        # Pole targets named like joints, made before the limbs and hung under the hips (body-relative poles).
        pass
    for r in roles:
        b = eb.new(nm[r])
        b.head = to_arm(pts[r])
        tail = TAIL[r]
        if not toes and r.startswith("foot."):
            b.tail = to_arm(pts["toe." + r[-1]])
        else:
            b.tail = to_arm(pts[tail])
        par = PARENT.get(r)
        if par:
            b.parent = made[par]
        elif top:
            b.parent = top
        if legs_under_root and r.startswith("thigh."):
            b.parent = top
        b.use_connect = False
        made[r] = b
    rig.controls = []
    if controls:
        ctl = {"safe": {"hand": "hand_ik.%s", "foot": "foot_ik.%s", "elbow": "elbow_pole.%s", "knee": "knee_pole.%s"},
               "collide": {"hand": "wrist.%s", "foot": "ankle.%s", "elbow": "elbow.%s", "knee": "knee.%s"}}[controls]
        for s, k in (("L", 1.0), ("R", -1.0)):
            for kind, at, par in (("hand", pts["hand." + s], top), ("foot", pts["foot." + s], top),
                                  ("elbow", pts["forearm." + s] + Vector((0, 0, -.4)), made["hips"] if controls == "collide" else top),
                                  ("knee", pts["shin." + s] + Vector((0, 0, .5)), made["hips"] if controls == "collide" else top)):
                b = eb.new(ctl[kind] % s)
                b.head = to_arm(at)
                b.tail = to_arm(at) + Vector((0, 0, .08 * build_scale))
                b.parent = par
                b.use_deform = False
                rig.controls.append(b.name)
        rig.ctl = {k: v for k, v in ctl.items()}
    if top:
        top.use_deform = False
    bpy.ops.object.mode_set(mode='OBJECT')
    obj.location = offset
    rig.obj, rig.names, rig.roles, rig.frame = obj, nm, roles, (L, U, F)
    rig.read = {r: nm[r] for r in roles}   # bones whose heads are the joints, for the truth
    rig.fk = {r: nm[r] for r in roles}     # bones that are posed
    rig.hips_ctl = nm["hips"]
    rig.has_toes = toes
    rig.build_scale = build_scale
    for pb in obj.pose.bones:
        pb.rotation_mode = 'QUATERNION'
    return rig

def add_ik(rig):
    obj = rig.obj
    for s in ("L", "R"):
        for bone, target in ((rig.names["forearm." + s], rig.ctl["hand"] % s), (rig.names["shin." + s], rig.ctl["foot"] % s)):
            c = obj.pose.bones[bone].constraints.new('IK')
            c.target, c.subtarget, c.chain_count = obj, target, 2

def add_mesh(rig):
    # A triangle beside every joint, weighted to its bone and deformed by the armature: a skin, so the file has a bind pose.
    obj = rig.obj
    verts, faces, groups = [], [], []
    for r in rig.roles:
        b = obj.data.bones[rig.names[r]]
        h = b.head_local
        s = .03 * rig.build_scale
        i = len(verts)
        verts += [h + Vector((s, 0, 0)), h + Vector((0, s, 0)), h + Vector((0, 0, s))]
        faces.append((i, i + 1, i + 2))
        groups.append((b.name, (i, i + 1, i + 2)))
    me = bpy.data.meshes.new("Body")
    me.from_pydata(verts, [], faces)
    mo = bpy.data.objects.new("Body", me)
    bpy.context.scene.collection.objects.link(mo)
    for name, idx in groups:
        mo.vertex_groups.new(name=name).add(list(idx), 1.0, 'REPLACE')
    mo.parent = obj
    mod = mo.modifiers.new("Armature", 'ARMATURE')
    mod.object = obj
    rig.mesh = mo
    return mo

# ---- Posing ---------------------------------------------------------------------------------------------------------

def update():
    bpy.context.view_layer.update()

def aim(obj, bone, direction):
    update()
    b = obj.pose.bones[bone]
    m = b.matrix.copy()
    y = m.to_3x3().col[1].normalized()
    turn = y.rotation_difference(Vector(direction).normalized()).to_matrix()
    new = (turn @ m.to_3x3()).to_4x4()
    new.translation = m.translation
    b.matrix = new
    update()

def turn_about(obj, bone, axis, degrees, lift=None):
    update()
    b = obj.pose.bones[bone]
    m = b.matrix.copy()
    new = (Matrix.Rotation(math.radians(degrees), 3, Vector(axis).normalized()) @ m.to_3x3()).to_4x4()
    new.translation = m.translation if lift is None else lift
    b.matrix = new
    update()

# Directions in the character's own (named) frame: (left, up, forward).
POSE_A = {"hips_yaw": 30.0,
          "upper_arm.L": (.15, 1, .1), "forearm.L": (0, 1, .35),
          "upper_arm.R": (-.3, -.4, 1), "forearm.R": (.2, .3, 1),
          "thigh.R": (-.1, -.35, 1), "shin.R": (0, -1, -.15)}
POSE_B = {"hips_pitch": 25.0, "hips_height": .47,
          "thigh.L": (.05, -1, .15), "shin.L": (0, -.08, -1), "foot.L": (0, -.2, -1),
          "thigh.R": (-.05, -1, .15), "shin.R": (0, -.08, -1), "foot.R": (0, -.2, -1),
          "upper_arm.L": (.25, -.6, .75), "forearm.L": (0, -.3, 1),
          "upper_arm.R": (-.25, -.9, .3), "forearm.R": (-.1, -1, .3)}
POSE_C = {"spine_pitch": 40.0, "head_yaw": 50.0,     # a bow with the head turned left; legs as at rest
          "upper_arm.L": (.3, -1, .2), "forearm.L": (.1, -1, .5), "upper_arm.R": (-.3, -1, .2), "forearm.R": (-.1, -1, .5)}
POSE_B2 = dict(POSE_B, **{"upper_arm.L": (.2, 1, .3), "forearm.L": (0, 1, .2)})   # kneeling, left arm raised
ORDER = ["upper_arm.L", "forearm.L", "upper_arm.R", "forearm.R", "thigh.L", "shin.L", "foot.L", "thigh.R", "shin.R", "foot.R"]

def clear_pose(rig):
    for pb in rig.obj.pose.bones:
        pb.rotation_quaternion = (1, 0, 0, 0)
        pb.rotation_euler = (0, 0, 0)
        pb.location = (0, 0, 0)
        pb.scale = (1, 1, 1)
    update()

def apply_pose(rig, pose):
    obj = rig.obj
    L, U, F = rig.frame
    to_arm = lambda v: L * v[0] + U * v[1] + F * v[2]
    clear_pose(rig)
    if not pose:
        return
    hips = rig.hips_ctl
    if "hips_yaw" in pose:
        turn_about(obj, hips, F.cross(L), pose["hips_yaw"])          # forward turned toward the named left
    if "hips_pitch" in pose:
        update()
        at = obj.pose.bones[hips].matrix.translation.copy()
        at -= U * ((.95 - pose["hips_height"]) * rig.build_scale * getattr(rig, "height_scale", 1.0))   # the hips come down
        turn_about(obj, hips, U.cross(F), pose["hips_pitch"], lift=at)  # up leaning toward forward
    if "spine_pitch" in pose and "spine" in rig.fk:
        turn_about(obj, rig.fk["spine"], U.cross(F), pose["spine_pitch"])
    if "head_yaw" in pose and "head" in rig.fk:
        turn_about(obj, rig.fk["head"], F.cross(L), pose["head_yaw"])
    for r in ORDER:
        if r in pose and r in rig.fk:
            aim(obj, rig.fk[r], to_arm(pose[r]))

def key_bones(rig, frame, bones, paths=("rotation_quaternion", "location")):
    for name in bones:
        pb = rig.obj.pose.bones[name]
        for path in paths:
            if path == "rotation_quaternion" and pb.rotation_mode != 'QUATERNION':
                pb.keyframe_insert("rotation_euler", frame=frame)
            else:
                pb.keyframe_insert(path, frame=frame)

def animate_fk(rig, frames=((1, None), (13, POSE_A), (25, POSE_B)), only=None):
    scene = bpy.context.scene
    bones = sorted(set(rig.fk.values()) | {rig.hips_ctl})
    if only:
        bones = [b for b in bones if only(b)]
    for frame, pose in frames:
        scene.frame_set(frame)
        apply_pose(rig, pose)
        key_bones(rig, frame, bones)
    scene.frame_set(1)

def animate_ik(rig, frames=((1, None), (13, POSE_A), (25, POSE_B))):
    # Pose with FK to find where the wrists and ankles go, then key only the IK targets (and the hips) there.
    scene = bpy.context.scene
    obj = rig.obj
    goals = {}
    for frame, pose in frames:
        scene.frame_set(frame)
        apply_pose(rig, pose)
        update()
        goals[frame] = ({s + k: obj.pose.bones[rig.names[k + "." + s]].matrix.translation.copy() for s in ("L", "R") for k in ("hand", "foot")},
                        obj.pose.bones[rig.hips_ctl].matrix.copy())
    clear_pose(rig)
    add_ik(rig)
    for frame, pose in frames:
        scene.frame_set(frame)
        clear_pose(rig)
        where, hips = goals[frame]
        obj.pose.bones[rig.hips_ctl].matrix = hips
        update()
        for s in ("L", "R"):
            for k in ("hand", "foot"):
                pb = obj.pose.bones[rig.ctl[k] % s]
                m = pb.matrix.copy()
                m.translation = where[s + k]
                pb.matrix = m
                update()
        key_bones(rig, frame, [rig.ctl[k] % s for s in ("L", "R") for k in ("hand", "foot")], paths=("location",))
        key_bones(rig, frame, [rig.hips_ctl])
    scene.frame_set(1)

# ---- Truth ----------------------------------------------------------------------------------------------------------

SEGMENTS = {"UpperArm": ("upper_arm.", "forearm."), "Forearm": ("forearm.", "hand."), "Thigh": ("thigh.", "shin."), "Shin": ("shin.", "foot.")}

def truth_of(rig, frames, frame_override=None):
    scene = bpy.context.scene
    obj = rig.obj
    L, U, F = rig.frame
    world = obj.matrix_world.to_3x3()
    if frame_override:
        Lw, Uw, Fw = [Vector(v) for v in frame_override]
    else:
        Fw = (world @ F).normalized()
        Uw = Vector((0, 0, 1))
        Fw = (Fw - Uw * Fw.dot(Uw)).normalized()
        Lw = Uw.cross(Fw)                       # the left of a right-handed character facing Fw, as the viewport shows it
    named_left = (world @ L).normalized()
    names_mirrored = named_left.dot(Lw) < 0     # bones named .L sit on the shown character's right
    body = lambda d: [round(d.dot(Lw), 5), round(d.dot(Uw), 5), round(-d.dot(Fw), 5)]
    out = {"frame_axes_world": {"left": list(Lw), "up": list(Uw), "forward": list(Fw)}, "names_mirrored": bool(names_mirrored), "frames": {}}
    rest_hips = (obj.matrix_world @ obj.data.bones[rig.read["hips"]].matrix_local).to_3x3()
    others = {"Chest": rig.read.get("upper_chest"), "Head": rig.read.get("head")}
    rest_other = {k: (obj.matrix_world @ obj.data.bones[b].matrix_local).to_3x3() for k, b in others.items() if b}
    def read(frame):
        if frame is not None:
            scene.frame_set(frame)
        update()
        ev = obj.evaluated_get(bpy.context.evaluated_depsgraph_get())
        mw = ev.matrix_world
        head = lambda role: mw @ ev.pose.bones[rig.read[role]].head
        dirs = {}
        for s in ("L", "R"):
            shown = ("R" if s == "L" else "L") if names_mirrored else s
            for seg, (a, b) in SEGMENTS.items():
                dirs[shown + seg] = body((head(b + s) - head(a + s)).normalized())
        dirs["Trunk"] = body((head("neck") - head("hips")).normalized())
        turn = (mw @ ev.pose.bones[rig.read["hips"]].matrix).to_3x3() @ rest_hips.inverted()
        dirs["PelvisFwd"] = body((turn @ Fw).normalized())
        dirs["PelvisUp"] = body((turn @ Uw).normalized())
        for k, b in others.items():
            if b:
                t = (mw @ ev.pose.bones[b].matrix).to_3x3() @ rest_other[k].inverted()
                dirs[k + "Fwd"] = body((t @ Fw).normalized())
        return dirs
    for frame in frames:
        out["frames"][str(frame)] = read(frame)
    # The rest pose itself, for "nothing applied".
    saved = obj.data.pose_position
    obj.data.pose_position = 'REST'
    out["rest"] = read(None)
    obj.data.pose_position = saved
    update()
    return out

# ---- Export ---------------------------------------------------------------------------------------------------------

RESULTS = []

def export(rig_or_rigs, name, fmt, how, truth_frames=(1, 13, 25), at_frame=1, frame_override=None, expect="", rest_position=False, **kw):
    rigs = rig_or_rigs if isinstance(rig_or_rigs, (list, tuple)) else [rig_or_rigs]
    scene = bpy.context.scene
    truth = truth_of(rigs[0], truth_frames, frame_override)
    scene.frame_set(at_frame)
    if rest_position:
        for rig in rigs:
            rig.obj.data.pose_position = 'REST'
    update()
    if bpy.context.object and bpy.context.object.mode != 'OBJECT':
        bpy.ops.object.mode_set(mode='OBJECT')
    bpy.ops.object.select_all(action='DESELECT')
    for rig in rigs:
        rig.obj.select_set(True)
        if getattr(rig, "mesh", None):
            rig.mesh.select_set(True)
    bpy.context.view_layer.objects.active = rigs[0].obj
    path = os.path.join(OUT, name + (".fbx" if fmt == "fbx" else ".glb"))
    error = ""
    try:
        if fmt == "fbx":
            bpy.ops.export_scene.fbx(filepath=path, use_selection=True, **kw)
        else:
            bpy.ops.export_scene.gltf(filepath=path, export_format='GLB', use_selection=True, **kw)
    except Exception as e:
        error = "%s: %s" % (type(e).__name__, e)
        traceback.print_exc()
    side = {"file": os.path.basename(path), "how": how, "format": fmt, "options": {k: (sorted(v) if isinstance(v, set) else v) for k, v in kw.items()},
            "frame_showing_at_export": at_frame, "truth_frames": list(truth_frames), "fps": scene.render.fps,
            "scene_range": [scene.frame_start, scene.frame_end], "expect": expect, "export_error": error, "truth": truth,
            "actions": [a.name for a in bpy.data.actions], "blender": bpy.app.version_string}
    with open(os.path.join(OUT, name + ".truth.json"), "w") as f:
        json.dump(side, f, indent=1)
    RESULTS.append((name, error))
    print("EXPORTED", name, error)

def wanted(name):
    return not FILTER or FILTER in name

# ---- Variants -------------------------------------------------------------------------------------------------------

def simple_variants():
    V = []
    def add(name, fmt, how, rig=None, anim="fk", mesh=False, at_frame=1, single=False, extra_action=False, obj_rot=None, obj_scale=None,
            frame_override=None, expect="", post=None, rest_position=False, **kw):
        V.append(dict(name=name, fmt=fmt, how=how, rig=rig or {}, anim=anim, mesh=mesh, at_frame=at_frame, single=single, rest_position=rest_position,
                      extra_action=extra_action, obj_rot=obj_rot, obj_scale=obj_scale, frame_override=frame_override, expect=expect, post=post, kw=kw))
    for fmt in ("fbx", "glb"):
        P = fmt + "_"
        ctl_def = dict(use_armature_deform_only=True) if fmt == "fbx" else dict(export_def_bones=True)
        add(P + "default_f1", fmt, "simple humanoid (.L/.R names, T-pose rest, faces -Y, toes), FK keys on every bone, armature only, exporter defaults, rest frame showing")
        add(P + "default_f13", fmt, "same, exported while frame 13 (pose A) was showing", at_frame=13)
        add(P + "default_f25", fmt, "same, exported while frame 25 (kneeling pose B) was showing", at_frame=25)
        add(P + "mesh_f1", fmt, "same with a skinned mesh, rest frame showing", mesh=True)
        add(P + "mesh_f25", fmt, "same with a skinned mesh, exported while frame 25 (kneeling) was showing", mesh=True, at_frame=25)
        add(P + "ctrl_all", fmt, "with IK target and pole bones present (hand_ik, foot_ik, elbow_pole, knee_pole under a root), FK keys, all bones exported",
            rig=dict(controls="safe"))
        add(P + "ctrl_deformonly", fmt, "same, Only Deform Bones on", rig=dict(controls="safe"), **ctl_def)
        add(P + "ik_baked", fmt, "action keyed on the IK targets and hips only; exporter defaults (FBX Bake Animation on / glTF sampling on)",
            rig=dict(controls="safe"), anim="ik")
        add(P + "ik_baked_deformonly", fmt, "action keyed on the IK targets and hips only; Only Deform Bones on", rig=dict(controls="safe"), anim="ik", **ctl_def)
        add(P + "ik_baked_f25", fmt, "IK-keyed action, exported while frame 25 (kneeling) was showing", rig=dict(controls="safe"), anim="ik", at_frame=25)
        add(P + "ctrl_collide", fmt, "IK targets named wrist.L/ankle.L and poles named elbow.L/knee.L (poles under the hips), FK keys",
            rig=dict(controls="collide"))
        add(P + "ik_collide", fmt, "same colliding control names, action keyed on the IK targets only", rig=dict(controls="collide"), anim="ik")
        add(P + "objrot30", fmt, "armature object rotated 30 degrees about Z, not applied", obj_rot=(0, 0, 30))
        add(P + "objrot180", fmt, "armature object rotated 180 degrees about Z, not applied", obj_rot=(0, 0, 180))
        add(P + "objrotX90", fmt, "armature object rotated 90 degrees about X (laid on its back), not applied", obj_rot=(90, 0, 0),
            frame_override=((1, 0, 0), (0, 0, 1), (0, -1, 0)))
        add(P + "objscale001", fmt, "armature built 100x and object scaled 0.01, not applied (a centimetre rig)", rig=dict(build_scale=100.0),
            obj_scale=(.01, .01, .01))
        add(P + "objscale2", fmt, "armature object scaled 2, not applied", obj_scale=(2, 2, 2))
        add(P + "mirror_x", fmt, "armature object scaled -1 on X (mirrored), not applied", obj_scale=(-1, 1, 1))
        add(P + "mirror_x_notoes", fmt, "mirrored armature object, rig without toe bones", rig=dict(toes=False), obj_scale=(-1, 1, 1))
        add(P + "notoes", fmt, "rig without toe bones", rig=dict(toes=False))
        add(P + "restA", fmt, "A-pose rest (arms 45 degrees down)", rig=dict(rest="A"))
        add(P + "restDown", fmt, "arms-down rest (arms 78 degrees down)", rig=dict(rest="down"))
        add(P + "faceplusY_proper", fmt, "character built facing +Y, .L bones on its own left (-X)", rig=dict(facing="+Y_proper"))
        add(P + "faceplusY_mirrornames", fmt, "character built facing +Y with .L bones on +X (names mirrored against its anatomy)",
            rig=dict(facing="+Y_mirrornames"))
        add(P + "faceplusY_mirrornames_notoes", fmt, "same, without toe bones", rig=dict(facing="+Y_mirrornames", toes=False))
        add(P + "mixamo", fmt, "Mixamo bone names", rig=dict(names="mixamo"))
        add(P + "bip", fmt, "3ds Max Biped names as the game's skeletons have (Bip01 root)", rig=dict(names="bip"))
        add(P + "single_pose", fmt, "a single keyframe (pose A at frame 1), scene range 1 to 1", single=True)
        add(P + "single_pose_kneel", fmt, "a single keyframe (kneeling pose B at frame 1), scene range 1 to 1", single="B")
        add(P + "single_pose_bow", fmt, "a single keyframe (pose C: bowing 40 degrees, head turned 50 degrees left), scene range 1 to 1", single="C")
        add(P + "single_pose_bow_mesh", fmt, "the same single bowing pose, with a skinned mesh", single="C", mesh=True)
        add(P + "kneel_only_anim", fmt, "an animation that never stands: kneeling, kneeling with the left arm raised, kneeling (rest pose never shown)",
            anim="fk_kneel")
        add(P + "restposition_f25", fmt, "armature switched to Rest Position (Armature > Skeleton) before exporting, frame 25 on the timeline",
            at_frame=25, rest_position=True)
        add(P + "arms_only_keys_two_actions", fmt, "action keys only the arm bones (legs left kneeling, unkeyed) and the .blend holds a second action",
            anim="fk_arms", extra_action=True)
        add(P + "two_actions", fmt, "two actions in the .blend (the animation, and an older one-frame 'OldPose'), exporter defaults", extra_action=True)
        add(P + "two_armatures", fmt, "two armatures in one file, exporter defaults", rig=dict(two=True))
        add(P + "legs_under_root", fmt, "thighs parented to the root bone instead of the hips", rig=dict(legs_under_root=True))
        add(P + "arms_only_keys", fmt, "action keys only the arm bones (legs, spine and hips have no keys), exported while frame 25 was showing",
            anim="fk_arms", at_frame=25)
    # FBX only
    add("fbx_nobake", "fbx", "Bake Animation off", bake_anim=False)
    add("fbx_ik_nobake", "fbx", "IK-keyed action, Bake Animation off", rig=dict(controls="safe"), anim="ik", bake_anim=False)
    add("fbx_noleaf", "fbx", "Add Leaf Bones off", add_leaf_bones=False)
    add("fbx_keyallbones_off_ik", "fbx", "IK-keyed action, Key All Bones off", rig=dict(controls="safe"), anim="ik", bake_anim_use_all_bones=False)
    add("fbx_applytransform", "fbx", "Apply Transform on (bake_space_transform)", bake_space_transform=True)
    add("fbx_applytransform_f25", "fbx", "Apply Transform on, kneeling frame showing", bake_space_transform=True, at_frame=25)
    add("fbx_axis_Yfwd_Zup", "fbx", "Forward: Y Forward, Up: Z Up", axis_forward='Y', axis_up='Z')
    add("fbx_axis_mYfwd_Zup", "fbx", "Forward: -Y Forward, Up: Z Up", axis_forward='-Y', axis_up='Z')
    add("fbx_axis_Zfwd_Yup", "fbx", "Forward: Z Forward, Up: Y Up", axis_forward='Z', axis_up='Y')
    add("fbx_axis_Xfwd_Zup", "fbx", "Forward: X Forward, Up: Z Up", axis_forward='X', axis_up='Z')
    add("fbx_scale_all", "fbx", "Apply Scalings: FBX All", apply_scale_options='FBX_SCALE_ALL')
    add("fbx_scale_units", "fbx", "Apply Scalings: FBX Units Scale", apply_scale_options='FBX_SCALE_UNITS')
    add("fbx_scene_only", "fbx", "NLA Strips off, All Actions off (one take, the scene's)", bake_anim_use_all_actions=False, bake_anim_use_nla_strips=False)
    add("fbx_scene_only_f25", "fbx", "NLA Strips off, All Actions off, kneeling frame showing", bake_anim_use_all_actions=False,
        bake_anim_use_nla_strips=False, at_frame=25)
    add("fbx_armature_root", "fbx", "Armature FBXNode Type: Root", armature_nodetype='ROOT')
    add("fbx_simplify0", "fbx", "Simplify 0 (every frame kept)", bake_anim_simplify_factor=0.0)
    add("fbx_boneaxis_X", "fbx", "Primary Bone Axis X, Secondary Y", primary_bone_axis='X', secondary_bone_axis='Y')
    add("fbx_mesh_f13", "fbx", "skinned mesh, exported while frame 13 (pose A) was showing", mesh=True, at_frame=13)
    add("fbx_mesh_nomods_f25", "fbx", "skinned mesh, Apply Modifiers off, kneeling frame showing", mesh=True, at_frame=25, use_mesh_modifiers=False)
    # glTF only
    add("glb_restpos_off_f1", "glb", "Use Rest Position Armature off, rest frame showing", export_rest_position_armature=False)
    add("glb_restpos_off_f13", "glb", "Use Rest Position Armature off, frame 13 (pose A) showing", export_rest_position_armature=False, at_frame=13)
    add("glb_restpos_off_f25", "glb", "Use Rest Position Armature off, frame 25 (kneeling) showing", export_rest_position_armature=False, at_frame=25)
    add("glb_mesh_restpos_off_f25", "glb", "skinned mesh, Use Rest Position Armature off, kneeling frame showing", mesh=True,
        export_rest_position_armature=False, at_frame=25)
    add("glb_zup", "glb", "+Y Up off (file left Z-up)", export_yup=False)
    add("glb_zup_mesh", "glb", "+Y Up off, with skinned mesh", export_yup=False, mesh=True)
    add("glb_nosampling", "glb", "Sampling Animations off (keys exported as authored), FK keys", export_force_sampling=False)
    add("glb_ik_nosampling", "glb", "IK-keyed action, Sampling Animations off (not baked)", rig=dict(controls="safe"), anim="ik", export_force_sampling=False)
    add("glb_ik_nosampling_deformonly", "glb", "IK-keyed action, Sampling off, Only Deform Bones on", rig=dict(controls="safe"), anim="ik",
        export_force_sampling=False, export_def_bones=True)
    add("glb_optimize_off", "glb", "Optimize Animation Size off", export_optimize_animation_size=False)
    add("glb_keepanim_off", "glb", "Force keeping channels for bones off", export_optimize_animation_keep_anim_armature=False)
    add("glb_flatten_bones", "glb", "Flatten Bone Hierarchy on", export_hierarchy_flatten_bones=True)
    add("glb_remove_armature_object", "glb", "Remove Armature Object on", export_armature_object_remove=True)
    add("glb_scene_mode", "glb", "Animation mode: Scene", export_animation_mode='SCENE')
    add("glb_nla_mode", "glb", "Animation mode: NLA Tracks (action is only active, no tracks)", export_animation_mode='NLA_TRACKS')
    add("glb_active_actions", "glb", "two actions in the .blend, Animation mode: Active Actions merged", extra_action=True, export_animation_mode='ACTIVE_ACTIONS')
    add("glb_slide_to_zero", "glb", "Set all glTF animation starting at 0", export_anim_slide_to_zero=True)
    add("glb_current_frame_rest", "glb", "Use Current Frame as Object Rest Transformations, kneeling frame showing", export_current_frame=True, at_frame=25)
    add("glb_apply_mesh", "glb", "skinned mesh, Apply Modifiers on, kneeling frame showing", mesh=True, export_apply=True, at_frame=25)
    add("glb_bake_all", "glb", "Bake All Objects Animations on, IK-keyed action", rig=dict(controls="safe"), anim="ik", export_bake_animation=True)
    add("glb_leafbone", "glb", "Add Leaf Bones on", export_leaf_bone=True)
    add("glb_arms_only_keys_noreset", "glb", "arms-only action plus a second action, Reset Pose Bones Between Actions off", anim="fk_arms",
        extra_action=True, export_reset_pose_bones=False)
    add("glb_two_armatures_active", "glb", "two armatures, Animation mode: Active Actions merged", rig=dict(two=True), export_animation_mode='ACTIVE_ACTIONS')
    add("glb_two_armatures_scene", "glb", "two armatures, Animation mode: Scene", rig=dict(two=True), export_animation_mode='SCENE')
    add("glb_two_armatures_scene_nosplit", "glb", "two armatures, Animation mode: Scene, Split Animation by Object off", rig=dict(two=True),
        export_animation_mode='SCENE', export_anim_scene_split_object=False)
    add("fbx_two_armatures_scene", "fbx", "two armatures, NLA Strips off and All Actions off (one take)", rig=dict(two=True),
        bake_anim_use_all_actions=False, bake_anim_use_nla_strips=False)
    return V

def run_simple(v):
    scene = reset_scene()
    rp = dict(v["rig"])
    two = rp.pop("two", False)
    rig = build_simple(**rp)
    rigs = [rig]
    if v["mesh"]:
        add_mesh(rig)
    frames = (1, 13, 25)
    if v["single"]:
        scene.frame_start, scene.frame_end = 1, 1
        animate_fk(rig, frames=((1, {"B": POSE_B, "C": POSE_C}.get(v["single"], POSE_A)),))
        frames = (1,)
    elif v["anim"] == "fk":
        animate_fk(rig)
    elif v["anim"] == "fk_kneel":
        animate_fk(rig, frames=((1, POSE_B), (13, POSE_B2), (25, POSE_B)))
    elif v["anim"] == "fk_arms":
        animate_fk(rig, only=lambda b: any(k in b for k in ("arm", "hand", "shoulder")))
        # The legs and trunk are left as the animator last posed them: kneeling, unkeyed.
    elif v["anim"] == "ik":
        animate_ik(rig)
    if v["extra_action"]:
        main = rig.obj.animation_data.action
        old = bpy.data.actions.new("OldPose")
        old.use_fake_user = True
        rig.obj.animation_data.action = old
        scene.frame_set(1)
        apply_pose(rig, {"upper_arm.L": (0, -1, .2), "upper_arm.R": (0, -1, .2), "thigh.L": (.6, -1, 0)})
        key_bones(rig, 1, sorted(set(rig.fk.values())))
        rig.obj.animation_data.action = main
        try:
            if main.slots:
                rig.obj.animation_data.action_slot = main.slots[0]
        except Exception as e:
            print("slot:", e)
        scene.frame_set(1)
        if v["anim"] == "fk_arms":
            # Back on the arms-only action: the legs and hips are posed kneeling again, still without keys.
            apply_pose(rig, POSE_B)
            scene.frame_set(1)
    if two:
        other = build_simple(name="Partner", offset=(1.0, 0, 0))
        animate_fk(other, frames=((1, None), (13, POSE_B), (25, POSE_A)))
        rigs.append(other)
    if v["obj_rot"]:
        rig.obj.rotation_euler = tuple(math.radians(a) for a in v["obj_rot"])
    if v["obj_scale"]:
        rig.obj.scale = v["obj_scale"]
    update()
    if v["anim"] == "fk_arms":
        # Truth for this one: what the viewport shows with the unkeyed legs left kneeling is not well defined across frames;
        # the arms are what is keyed. Measure frames as they evaluate.
        pass
    export(rigs, v["name"], v["fmt"], v["how"], truth_frames=frames, at_frame=v["at_frame"], frame_override=v["frame_override"],
           expect=v["expect"], rest_position=v["rest_position"], **v["kw"])

# ---- Rigify ---------------------------------------------------------------------------------------------------------

def build_rigify(fk):
    import addon_utils
    scene = reset_scene()
    addon_utils.enable("rigify", default_set=True)
    bpy.ops.object.armature_human_metarig_add()
    meta = bpy.context.object
    bpy.ops.pose.rigify_generate()
    obj = next(o for o in bpy.data.objects if o.type == 'ARMATURE' and o is not meta)
    bpy.data.objects.remove(meta)
    bpy.context.view_layer.objects.active = obj
    obj.select_set(True)
    rig = Rig()
    rig.obj, rig.frame, rig.build_scale, rig.has_toes = obj, frame_vectors("-Y"), 1.0, True
    read = {"hips": "DEF-spine", "neck": "DEF-spine.004", "head": "DEF-spine.006"}
    fkmap = {}
    for s in ("L", "R"):
        for r, d, c in (("upper_arm.", "DEF-upper_arm.", "upper_arm_fk."), ("forearm.", "DEF-forearm.", "forearm_fk."), ("hand.", "DEF-hand.", "hand_fk."),
                        ("thigh.", "DEF-thigh.", "thigh_fk."), ("shin.", "DEF-shin.", "shin_fk."), ("foot.", "DEF-foot.", "foot_fk."), ("toe.", "DEF-toe.", None)):
            read[r + s] = d + s
            if c:
                fkmap[r + s] = c + s
    rig.read, rig.fk, rig.hips_ctl = read, fkmap, "torso"
    rig.roles = list(read)
    rig.ctl = {"hand": "hand_ik.%s", "foot": "foot_ik.%s"}
    pb = obj.pose.bones
    if fk:
        for name in ("upper_arm_parent.L", "upper_arm_parent.R", "thigh_parent.L", "thigh_parent.R"):
            if name in pb and "IK_FK" in pb[name]:
                pb[name]["IK_FK"] = 1.0
    update()
    # Rigify's hips sit higher than the simple rig's; kneel at the same share of its leg.
    hips_height = (obj.matrix_world @ pb["DEF-spine"].head).z
    rig.height_scale = hips_height / .95
    return rig

def rigify_animate_ik(rig, frames=((1, None), (13, POSE_A), (25, POSE_B))):
    scene = bpy.context.scene
    obj = rig.obj
    pb = obj.pose.bones
    # Where FK would put the wrists and ankles, found with FK switched on, then keyed onto the IK controls with IK on.
    for name in ("upper_arm_parent.L", "upper_arm_parent.R", "thigh_parent.L", "thigh_parent.R"):
        pb[name]["IK_FK"] = 1.0
    goals = {}
    for frame, pose in frames:
        scene.frame_set(frame)
        apply_pose(rig, pose)
        update()
        ev = obj.evaluated_get(bpy.context.evaluated_depsgraph_get())
        goals[frame] = ({s + k: ev.pose.bones["DEF-%s.%s" % (k, s)].head.copy() for s in ("L", "R") for k in ("hand", "foot")},
                        pb["torso"].matrix.copy())
    for name in ("upper_arm_parent.L", "upper_arm_parent.R", "thigh_parent.L", "thigh_parent.R"):
        pb[name]["IK_FK"] = 0.0
    clear_pose(rig)
    for frame, pose in frames:
        scene.frame_set(frame)
        clear_pose(rig)
        where, torso = goals[frame]
        pb["torso"].matrix = torso
        update()
        for s in ("L", "R"):
            for k in ("hand", "foot"):
                c = pb["%s_ik.%s" % (k, s)]
                m = c.matrix.copy()
                m.translation = where[s + k]
                c.matrix = m
                update()
        key_bones(rig, frame, ["%s_ik.%s" % (k, s) for s in ("L", "R") for k in ("hand", "foot")] + ["torso"])
    scene.frame_set(1)

def rigify_variants():
    return [
        ("fbx_rigify_fk_full_f1", "fbx", True, 1, {}, "Rigify human rig, FK controls keyed, whole rig exported, FBX defaults"),
        ("fbx_rigify_fk_full_f25", "fbx", True, 25, {}, "Rigify, FK controls keyed, whole rig, kneeling frame showing"),
        ("fbx_rigify_fk_deform", "fbx", True, 1, dict(use_armature_deform_only=True), "Rigify, FK controls keyed, Only Deform Bones on"),
        ("fbx_rigify_ik_full", "fbx", False, 1, {}, "Rigify, IK controls (hand_ik, foot_ik, torso) keyed, whole rig"),
        ("fbx_rigify_ik_deform_f25", "fbx", False, 25, dict(use_armature_deform_only=True), "Rigify, IK controls keyed, Only Deform Bones on, kneeling frame showing"),
        ("glb_rigify_fk_full_f1", "glb", True, 1, {}, "Rigify, FK controls keyed, whole rig, glTF defaults"),
        ("glb_rigify_fk_deform", "glb", True, 1, dict(export_def_bones=True), "Rigify, FK controls keyed, Only Deform Bones on"),
        ("glb_rigify_ik_full", "glb", False, 1, {}, "Rigify, IK controls keyed, whole rig, glTF defaults"),
        ("glb_rigify_ik_deform_f25", "glb", False, 25, dict(export_def_bones=True), "Rigify, IK controls keyed, Only Deform Bones on, kneeling frame showing"),
        ("glb_rigify_ik_nosampling", "glb", False, 1, dict(export_force_sampling=False), "Rigify, IK controls keyed, Sampling Animations off (not baked)"),
        ("glb_rigify_ik_restpos_off_f25", "glb", False, 25, dict(export_rest_position_armature=False), "Rigify, IK controls keyed, Use Rest Position Armature off, kneeling frame showing"),
    ]

def run_rigify(name, fmt, fk, at_frame, kw, how):
    rig = build_rigify(fk)
    if fk:
        animate_fk(rig)
    else:
        rigify_animate_ik(rig)
    export(rig, name, fmt, how, at_frame=at_frame, **kw)

# ---- The game's own skeleton, as an importer add-on might bring it into Blender -------------------------------------

def build_game(conversion):
    data = json.load(open(GAME_RIG))
    bones = data["bones"]
    world_r, world_p = [], []
    for b in bones:
        q = Quaternion((b["bind"][3], b["bind"][0], b["bind"][1], b["bind"][2]))
        p = Vector(b["rest"])
        if b["parent"] >= 0:
            world_r.append(world_r[b["parent"]] @ q)
            world_p.append(world_p[b["parent"]] + world_r[b["parent"]] @ p)
        else:
            world_r.append(q)
            world_p.append(p)
    # The game: +X left, +Y up, -Z forward, left-handed. "proper" turns it into Blender's right-handed space facing -Y;
    # "raw" only stands it up (a turn about X), so it comes out mirrored against its bone names, facing +Y.
    conv = (lambda v: Vector((v.x, v.z, v.y))) if conversion == "proper" else (lambda v: Vector((v.x, -v.z, v.y)))
    slot = {i: b["slot"] for i, b in enumerate(bones) if b["slot"]}
    keep = set()
    for i, b in enumerate(bones):
        if b["slot"] or b["name"].startswith("Bip01"):
            j = i
            while j >= 0 and j not in keep:
                keep.add(j)
                j = bones[j]["parent"]
    scene = reset_scene()
    obj = new_armature("phw_01")
    bpy.ops.object.mode_set(mode='EDIT')
    eb = obj.data.edit_bones
    made = {}
    kids = {}
    for i in sorted(keep):
        kids.setdefault(bones[i]["parent"], []).append(i)
    slot_to_role = {"Pelvis": "hips", "Spine": "spine", "Spine1": "chest", "Spine2": "upper_chest", "Neck": "neck", "Head": "head"}
    for s in ("L", "R"):
        for a, r in (("Clavicle", "shoulder."), ("UpperArm", "upper_arm."), ("Forearm", "forearm."), ("Hand", "hand."), ("Thigh", "thigh."),
                     ("Calf", "shin."), ("Foot", "foot."), ("Toe", "toe.")):
            slot_to_role["%s %s" % (s, a)] = r + s
    names = {}
    chain_next = {"hips": "spine", "spine": "chest", "chest": "upper_chest", "upper_chest": "neck", "neck": "head"}
    for s in ("L", "R"):
        chain_next.update({"shoulder." + s: "upper_arm." + s, "upper_arm." + s: "forearm." + s, "forearm." + s: "hand." + s,
                           "thigh." + s: "shin." + s, "shin." + s: "foot." + s, "foot." + s: "toe." + s})
    role_index = {slot_to_role[v]: i for i, v in slot.items() if v in slot_to_role}
    for i in sorted(keep):
        b = eb.new(bones[i]["name"])
        b.head = conv(world_p[i])
        role = slot_to_role.get(slot.get(i, ""), None)
        nxt = role_index.get(chain_next.get(role, ""), None)
        if nxt is not None:
            b.tail = conv(world_p[nxt])
        else:
            par = bones[i]["parent"]
            d = (conv(world_p[i]) - conv(world_p[par])) if par >= 0 else Vector((0, 0, 1))
            if d.length < 1e-4:
                d = Vector((0, 0, 1))
            b.tail = b.head + d.normalized() * .05
        if (b.tail - b.head).length < 1e-3:
            b.tail = b.head + Vector((0, 0, .05))
        if bones[i]["parent"] in made:
            b.parent = made[bones[i]["parent"]]
        b.use_connect = False
        made[i] = b
        if role:
            names[role] = bones[i]["name"]
    bpy.ops.object.mode_set(mode='OBJECT')
    rig = Rig()
    rig.obj = obj
    rig.frame = frame_vectors("-Y" if conversion == "proper" else "+Y_mirrornames")
    rig.names = names
    rig.roles = [r for r in ROLES if r in names]
    rig.read = dict(names)
    rig.fk = dict(names)
    rig.hips_ctl = names["hips"]
    rig.build_scale, rig.has_toes = 1.0, True
    rig.height_scale = obj.data.bones[names["hips"]].head_local.z / .95
    for pb in obj.pose.bones:
        pb.rotation_mode = 'QUATERNION'
    return rig

def game_variants():
    out = []
    for fmt in ("fbx", "glb"):
        for conv, text in (("proper", "converted to Blender's right-handed space (faces -Y, L bones on its left)"),
                           ("raw", "only stood up Z-up without the handedness change (faces +Y, mirrored against its bone names)")):
            for at in (1, 25):
                out.append(("%s_gameskel_%s_f%d" % (fmt, conv, at), fmt, conv, at,
                            "the game's own female skeleton (phw_01, Bip01 bones, its bent-arm rest), %s; FK keys; frame %d showing" % (text, at)))
    return out

def run_game(name, fmt, conv, at, how):
    rig = build_game(conv)
    animate_fk(rig)
    export(rig, name, fmt, how, at_frame=at)

# ---- Main -----------------------------------------------------------------------------------------------------------

failures = []
for v in simple_variants():
    if not wanted(v["name"]):
        continue
    try:
        run_simple(v)
    except Exception as e:
        traceback.print_exc()
        failures.append((v["name"], str(e)))
for args in rigify_variants():
    if not wanted(args[0]):
        continue
    try:
        run_rigify(args[0], args[1], args[2], args[3], args[4], args[5])
    except Exception as e:
        traceback.print_exc()
        failures.append((args[0], str(e)))
if GAME_RIG:
    for args in game_variants():
        if not wanted(args[0]):
            continue
        try:
            run_game(*args)
        except Exception as e:
            traceback.print_exc()
            failures.append((args[0], str(e)))
print("GENERATED %d files; %d export errors; %d build failures" % (len(RESULTS), sum(1 for _, e in RESULTS if e), len(failures)))
for name, e in failures:
    print("BUILD FAILED", name, e)
for name, e in RESULTS:
    if e:
        print("EXPORT FAILED", name, e)
