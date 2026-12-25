# Writes the hand-made GLB samples of this folder: edge cases Blender's exporters cannot (or will not easily) produce,
# with the same skeleton and the same three poses as the Blender-made samples (make_blender.py). Pure Python, no
# dependencies; the same bytes every time.
#   python make_hand_glb.py <out folder> [--truth]
# --truth also writes <name>.truth.json beside each file: where every limb points and the trunk faces in each pose
# (body axes: +X the character's left, +Y up, -Z forward), as tests\import_tests.cpp has them built in.
# Poses: t = 0 rest, t = 0.5 pose A (left arm up, right arm and right knee forward, hips turned 30 degrees left),
#        t = 1.0 pose B (kneeling, trunk leaning forward, shins and toes pointing back).
# File space unless a case says otherwise: glTF's own, +Y up, the character facing +Z, its left on +X, metres.
import sys, os, json, math, struct

OUT = sys.argv[1]
TRUTH = "--truth" in sys.argv
os.makedirs(OUT, exist_ok=True)

# ---- small maths: vectors as tuples, quaternions as (x, y, z, w) -----------------------------------------------------
def add(a, b): return (a[0] + b[0], a[1] + b[1], a[2] + b[2])
def sub(a, b): return (a[0] - b[0], a[1] - b[1], a[2] - b[2])
def mul(a, s): return (a[0] * s, a[1] * s, a[2] * s)
def dot(a, b): return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]
def cross(a, b): return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])
def norm(a):
    l = math.sqrt(dot(a, a))
    return mul(a, 1 / l) if l > 1e-12 else (0.0, 0.0, 0.0)
def qmul(a, b):  # a after b
    ax, ay, az, aw = a; bx, by, bz, bw = b
    return (aw * bx + ax * bw + ay * bz - az * by, aw * by - ax * bz + ay * bw + az * bx, aw * bz + ax * by - ay * bx + az * bw,
            aw * bw - ax * bx - ay * by - az * bz)
def qinv(q): return (-q[0], -q[1], -q[2], q[3])
def qrot(q, v):
    p = qmul(qmul(q, (v[0], v[1], v[2], 0.0)), qinv(q))
    return (p[0], p[1], p[2])
def qaxis(axis, degrees):
    a = norm(axis); h = math.radians(degrees) / 2
    return (a[0] * math.sin(h), a[1] * math.sin(h), a[2] * math.sin(h), math.cos(h))
def qarc(a, b):
    a, b = norm(a), norm(b)
    d = dot(a, b)
    if d < -0.999999:
        axis = cross(a, (0, 1, 0))
        if dot(axis, axis) < 1e-6: axis = cross(a, (1, 0, 0))
        return qaxis(axis, 180)
    c = cross(a, b)
    q = (c[0], c[1], c[2], 1 + d)
    l = math.sqrt(sum(x * x for x in q))
    return tuple(x / l for x in q)
IDENT = (0.0, 0.0, 0.0, 1.0)

# ---- the skeleton, in the character's own frame (left, up, forward) --------------------------------------------------
SHAPE = {}  # joints a case has elsewhere than below (its `shape`)
def points():
    p = {"hips": (0, .95, 0), "spine": (0, 1.05, 0), "chest": (0, 1.17, 0), "upper_chest": (0, 1.29, 0), "neck": (0, 1.45, 0), "head": (0, 1.55, 0)}
    for s, k in (("L", 1.0), ("R", -1.0)):
        p["shoulder." + s] = (.03 * k, 1.42, 0)
        p["upper_arm." + s] = (.18 * k, 1.42, 0)
        p["forearm." + s] = (.45 * k, 1.42, -.02)
        p["hand." + s] = (.71 * k, 1.42, 0)
        p["thigh." + s] = (.09 * k, .89, 0)
        p["shin." + s] = (.09 * k, .47, .02)
        p["foot." + s] = (.09 * k, .07, 0)
        p["toe." + s] = (.09 * k, .02, .13)
    p.update(SHAPE)
    return p
PARENT = {"spine": "hips", "chest": "spine", "upper_chest": "chest", "neck": "upper_chest", "head": "neck"}
NEXT = {}
for s in ("L", "R"):
    PARENT.update({"shoulder." + s: "upper_chest", "upper_arm." + s: "shoulder." + s, "forearm." + s: "upper_arm." + s, "hand." + s: "forearm." + s,
                   "thigh." + s: "hips", "shin." + s: "thigh." + s, "foot." + s: "shin." + s, "toe." + s: "foot." + s})
    NEXT.update({"upper_arm." + s: "forearm." + s, "forearm." + s: "hand." + s, "thigh." + s: "shin." + s, "shin." + s: "foot." + s, "foot." + s: "toe." + s})
ORDERED = ["hips", "spine", "chest", "upper_chest", "neck", "head"] + [p + s for s in ("L", "R") for p in
           ("shoulder.", "upper_arm.", "forearm.", "hand.", "thigh.", "shin.", "foot.", "toe.")]
NAMES = {"hips": "Hips", "spine": "Spine", "chest": "Spine1", "upper_chest": "Spine2", "neck": "Neck", "head": "Head"}
for s, side in (("L", "Left"), ("R", "Right")):
    for p, n in (("shoulder.", "Shoulder"), ("upper_arm.", "Arm"), ("forearm.", "ForeArm"), ("hand.", "Hand"), ("thigh.", "UpLeg"), ("shin.", "Leg"),
                 ("foot.", "Foot"), ("toe.", "ToeBase")):
        NAMES[p + s] = side + n

POSE_A = {"hips_yaw": 30.0, "upper_arm.L": (.15, 1, .1), "forearm.L": (0, 1, .35), "upper_arm.R": (-.3, -.4, 1), "forearm.R": (.2, .3, 1),
          "thigh.R": (-.1, -.35, 1), "shin.R": (0, -1, -.15)}
POSE_B = {"hips_pitch": 25.0, "hips_height": .47, "thigh.L": (.05, -1, .15), "shin.L": (0, -.08, -1), "foot.L": (0, -.2, -1),
          "thigh.R": (-.05, -1, .15), "shin.R": (0, -.08, -1), "foot.R": (0, -.2, -1), "upper_arm.L": (.25, -.6, .75), "forearm.L": (0, -.3, 1),
          "upper_arm.R": (-.25, -.9, .3), "forearm.R": (-.1, -1, .3)}
POSE_LIE = {"hips_pitch": -90.0, "hips_height": .12}   # flat on the back
POSE_PRONE = {"hips_pitch": 90.0, "hips_height": .12}  # flat on the face
# A jump: legs straight, toes pointed down and a little back, arms up and out.
POSE_JUMP = {"foot.L": (0, -1, -.1), "foot.R": (0, -1, -.1), "upper_arm.L": (.6, .8, 0), "upper_arm.R": (-.6, .8, 0)}
# A rest pose that is no stance, as a creature's: thighs 30 degrees forward of straight down, shins 30 degrees back.
BENT = {"hips_pitch": 0.0, "hips_height": .95 - .82 * (1 - math.cos(math.radians(30))), "foot.L": (0, -.36, .93), "foot.R": (0, -.36, .93)}
for s_ in ("L", "R"):
    BENT["thigh." + s_] = (0, -math.cos(math.radians(30)), math.sin(math.radians(30)))
    BENT["shin." + s_] = (0, -math.cos(math.radians(30)), -math.sin(math.radians(30)))
# What a skeleton resting in BENT plays in make_blender_more.py's sample: legs straight with the hips turned 40 degrees to
# the left and both arms forward, then its rest pose with the left arm up.
STRAIGHT_TURNED = {"hips_yaw": 40.0, "upper_arm.L": (.3, -.2, 1), "upper_arm.R": (-.3, -.2, 1)}
for s_ in ("L", "R"):
    STRAIGHT_TURNED["thigh." + s_] = STRAIGHT_TURNED["shin." + s_] = (0, -1, 0)
BENT_ARM_UP = dict(BENT, **{"upper_arm.L": (.15, 1, .1), "forearm.L": (0, 1, .35)})

def solve(pose, joints):
    """World turn and place of every joint for a pose, in (left, up, forward). Rest turns are identity."""
    rest = points()
    W, P = {}, {}
    hips = IDENT
    at = rest["hips"]
    if pose:
        if "hips_yaw" in pose: hips = qmul(qaxis((0, 1, 0), pose["hips_yaw"]), hips)        # forward toward the left: about up (l,u,f is left-handed... see below)
        if "hips_pitch" in pose:
            hips = qmul(qaxis((1, 0, 0), pose["hips_pitch"]), hips)
            at = (at[0], pose["hips_height"], at[2])
    for j in joints:
        par = PARENT.get(j)
        if par is None:
            W[j], P[j] = hips, at
            continue
        W[j] = W[par]
        P[j] = add(P[par], qrot(W[par], sub(rest[j], rest[par])))
        if pose and j in pose and j in NEXT and NEXT[j] in rest:
            now = qrot(W[j], sub(rest[NEXT[j]], rest[j]))
            W[j] = qmul(qarc(now, pose[j]), W[j])
    return W, P
# The frame (left, up, forward) = file (x, y, z) is right-handed here (+X left, +Y up, +Z forward), so the turns above are
# ordinary right-handed ones: a turn about +Y by +30 takes forward (+Z) toward +X, the left. A turn about +X by +25 takes up
# (+Y) toward +Z, forward: a forward lean.

SEG = {"UpperArm": ("upper_arm.", "forearm."), "Forearm": ("forearm.", "hand."), "Thigh": ("thigh.", "shin."), "Shin": ("shin.", "foot.")}
def body(v): return [round(v[0], 5), round(v[1], 5), round(-v[2], 5)]   # body axes: +X left, +Y up, -Z forward
def truth_dirs(pose, joints, mirrored_view=False):
    W, P = solve(pose, ORDERED)
    d = {}
    for s in ("L", "R"):
        for seg, (a, b) in SEG.items():
            v = body(norm(sub(P[b + s], P[a + s])))
            if mirrored_view:
                d[("R" if s == "L" else "L") + seg] = [-v[0], v[1], v[2]]
            else:
                d[s + seg] = v
    for key, v in (("Trunk", norm(sub(P["neck"], P["hips"]))), ("PelvisFwd", qrot(W["hips"], (0, 0, 1))), ("PelvisUp", qrot(W["hips"], (0, 1, 0))),
                   ("ChestFwd", qrot(W["upper_chest"], (0, 0, 1))), ("HeadFwd", qrot(W["head"], (0, 0, 1)))):
        v = body(v)
        d[key] = [-v[0], v[1], v[2]] if mirrored_view else v
    return d

# ---- writing a GLB --------------------------------------------------------------------------------------------------
def write_glb(path, nodes, anims, skin_joints=None, ibms=None, scene_roots=(0,)):
    binary = bytearray()
    views, accessors = [], []
    def put(data, kind, count, comp=5126, lo=None, hi=None):
        while len(binary) % 4: binary.append(0)
        views.append({"buffer": 0, "byteOffset": len(binary), "byteLength": len(data)})
        binary.extend(data)
        acc = {"bufferView": len(views) - 1, "componentType": comp, "count": count, "type": kind}
        if lo is not None: acc["min"], acc["max"] = lo, hi
        accessors.append(acc)
        return len(accessors) - 1
    gl = {"asset": {"version": "2.0", "generator": "gen_hand_glb.py"}, "scene": 0, "scenes": [{"nodes": list(scene_roots)}], "nodes": nodes, "animations": []}
    for name, channels in anims:
        samplers, chans = [], []
        for node, path_, times, values, interp in channels:
            ti = put(struct.pack("<%df" % len(times), *times), "SCALAR", len(times), lo=[min(times)], hi=[max(times)])
            flat = [x for v in values for x in v]
            vi = put(struct.pack("<%df" % len(flat), *flat), "VEC4" if path_ == "rotation" else "VEC3", len(values))
            samplers.append({"input": ti, "output": vi, "interpolation": interp})
            chans.append({"sampler": len(samplers) - 1, "target": {"node": node, "path": path_}})
        gl["animations"].append({"name": name, "samplers": samplers, "channels": chans})
    if skin_joints:
        flat = [x for m in ibms for x in m]
        ai = put(struct.pack("<%df" % len(flat), *flat), "MAT4", len(ibms))
        gl["skins"] = [{"joints": skin_joints, "inverseBindMatrices": ai}]
    if not gl["animations"]: del gl["animations"]
    gl["buffers"] = [{"byteLength": len(binary)}]
    gl["bufferViews"], gl["accessors"] = views, accessors
    js = json.dumps(gl, separators=(",", ":")).encode()
    while len(js) % 4: js += b" "
    while len(binary) % 4: binary.append(0)
    total = 12 + 8 + len(js) + 8 + len(binary)
    with open(path, "wb") as f:
        f.write(struct.pack("<III", 0x46546C67, 2, total))
        f.write(struct.pack("<II", len(js), 0x4E4F534A)); f.write(js)
        f.write(struct.pack("<II", len(binary), 0x004E4942)); f.write(bytes(binary))

CASES = []
def case(name, how, joints=None, keys=((0.0, None), (0.5, POSE_A), (1.0, POSE_B)), rest_pose=None, skin=False, convert=None, root=None,
         names=None, key_only=None, mirrored_view=False, truth_keys=None, interp="LINEAR", extra_nodes=None, second=False, expect="",
         extras_first=False, pos_scale=1.0, partner=None, shape=None, axes=None, root_bone=None):
    """convert: a function file <- (left, up, forward) for places and turn axes. root: (name, rotation, scale) of a node above the hips.
    rest_pose: the pose the nodes rest in (None: the T rest). key_only: predicate on the joint for which joints get keys.
    partner: (the pose it rests in,) for a second character a metre to the left that plays the same poses in a take of its own.
    shape: where some joints sit in the T instead, for a skeleton of another shape. axes: how some joints' own axes are turned
    in it (none are, else). root_bone: (name, turn) of a bone above the hips, keyed to that turn, that the character is not turned by."""
    SHAPE.clear()
    SHAPE.update(shape or {})
    axes = axes or {}
    joints = joints or ORDERED
    names = names or NAMES
    turnv = convert or (lambda v: v)
    conv = lambda v: tuple(x * pos_scale for x in turnv(v))
    cq = lambda q: tuple(turnv((q[0], q[1], q[2]))) + (q[3],)
    rest = points()
    def local(pose):
        W, P = solve(pose, joints)
        for j in axes: W[j] = qmul(W[j], axes[j])
        out = {}
        for j in joints:
            par = PARENT.get(j)
            while par is not None and par not in joints: par = PARENT.get(par)
            if par is None and root_bone: out[j] = (qrot(qinv(root_bone[1]), P[j]), qmul(qinv(root_bone[1]), W[j]))
            elif par is None: out[j] = (P[j], W[j])
            else: out[j] = (qrot(qinv(W[par]), sub(P[j], P[par])), qmul(qinv(W[par]), W[j]))
        return out, W, P
    base, Wr, Pr = local(rest_pose)
    nodes = []
    index = {}
    offset = 0
    if root:
        node = {"name": root[0], "children": [1]}
        if root[1] != IDENT: node["rotation"] = list(root[1])
        if root[2] != (1, 1, 1): node["scale"] = list(root[2])
        nodes.append(node)
        offset = 1
    if root_bone:
        nodes.append({"name": root_bone[0], "rotation": list(cq(root_bone[1])), "children": [offset + 1]})
        offset += 1
    for i, j in enumerate(joints):
        index[j] = i + offset
    for j in joints:
        t, q = base[j]
        node = {"name": names[j], "translation": list(conv(t))}
        if q != IDENT: node["rotation"] = list(cq(q))
        kids = [index[c] for c in joints if c != j and index.get(next_parent(c, joints)) == index[j]]
        if kids: node["children"] = kids
        nodes.append(node)
    roots = [0]
    if extra_nodes:
        for n in extra_nodes:
            nodes.append(dict(n))
            if n.get("_root"):
                del nodes[-1]["_root"]; roots.append(len(nodes) - 1)
            if "_parent" in n:
                del nodes[-1]["_parent"]
                nodes[index[n["_parent"]] if isinstance(n["_parent"], str) else n["_parent"]].setdefault("children", []).append(len(nodes) - 1)
            nodes[-1]["translation"] = [x * pos_scale for x in nodes[-1].get("translation", [0, 0, 0])]
    channels = []
    times = [t for t, _ in keys]
    locals_at = [local(p)[0] for _, p in keys]
    for j in joints:
        if key_only and not key_only(j): continue
        channels.append((index[j], "rotation", times, [cq(l[j][1]) for l in locals_at], interp))
        if j == joints[0]:
            channels.append((index[j], "translation", times, [conv(l[j][0]) for l in locals_at], interp))
    if root_bone: channels.append((offset - 1, "rotation", times, [cq(root_bone[1]) for _ in times], interp))
    anims = [("Take", channels)] if channels else []
    skin_joints = ibms = None
    if skin:
        # The skin binds the T rest, whatever pose the nodes rest in.
        skin_joints = [index[j] for j in joints]
        ibms = []
        for j in joints:
            p = conv(rest[j])
            ibms.append([1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -p[0], -p[1], -p[2], 1])
    if second:
        # A second, independent character a metre to the left, playing the poses in the other order.
        n0 = len(nodes)
        names2 = {j: "B_" + names[j] if j != "hips" else "B_Hips" for j in joints}
        keys2 = [(keys[0][0], None), (keys[1][0], POSE_B), (keys[2][0], POSE_A)]
        for j in joints:
            t, q = base[j]
            if j == joints[0]: t = add(t, (1.0, 0, 0))
            node = {"name": names2[j].replace("B_", "", 1) if False else names[j], "translation": list(conv(t))}
            kids = [n0 + joints.index(c) for c in joints if c != j and next_parent(c, joints) == j]
            if kids: node["children"] = kids
            nodes.append(node)
        holder = {"name": "Partner", "children": [n0]}
        nodes.append(holder)
        roots.append(len(nodes) - 1)
        loc2 = [local(p)[0] for _, p in keys2]
        for j in joints:
            anims[0][1].append((n0 + joints.index(j), "rotation", times, [cq(l[j][1]) for l in loc2], interp))
            if j == joints[0]:
                anims[0][1].append((n0, "translation", times, [conv(add(l[j][0], (1.0, 0, 0))) for l in loc2], interp))
    if partner:
        # A second character under a node of its own, resting in its own pose; each take keys one of the two only.
        n0 = len(nodes)
        base2 = local(partner[0])[0]
        for j in joints:
            t, q = base2[j]
            if j == joints[0]: t = add(t, (1.0, 0, 0))
            node = {"name": names[j], "translation": list(conv(t))}
            if q != IDENT: node["rotation"] = list(cq(q))
            kids = [n0 + joints.index(c) for c in joints if c != j and next_parent(c, joints) == j]
            if kids: node["children"] = kids
            nodes.append(node)
        nodes.append({"name": "Partner", "children": [n0]})
        roots.append(len(nodes) - 1)
        own = []
        for j in joints:
            own.append((n0 + joints.index(j), "rotation", times, [cq(l[j][1]) for l in locals_at], interp))
            if j == joints[0]:
                own.append((n0, "translation", times, [conv(add(l[j][0], (1.0, 0, 0))) for l in locals_at], interp))
        anims.append(("Partner", own))
    if extras_first and extra_nodes:
        # The extra nodes come straight after the hips in the file, ahead of the limbs they are named like.
        count, n = len(extra_nodes), len(nodes)
        old_order = list(range(offset + 1)) + list(range(n - count, n)) + list(range(offset + 1, n - count))
        new_of = {old: new for new, old in enumerate(old_order)}
        moved = []
        for old in old_order:
            node = dict(nodes[old])
            if "children" in node: node["children"] = [new_of[c] for c in node["children"]]
            moved.append(node)
        nodes = moved
        anims = [(a, [(new_of[c[0]],) + tuple(c[1:]) for c in ch]) for a, ch in anims]
        if skin_joints: skin_joints = [new_of[j] for j in skin_joints]
        roots = [new_of[r] for r in roots]
    path = os.path.join(OUT, name + ".glb")
    write_glb(path, nodes, anims, skin_joints, ibms, scene_roots=roots)
    truth_keys = truth_keys or keys
    truth = {"names_mirrored": mirrored_view, "frames": {}, "rest": truth_dirs(None, joints, mirrored_view), "times": {}}
    for n, (t, p) in enumerate(truth_keys):
        label = str(n)
        truth["frames"][label] = truth_dirs(p, joints, mirrored_view)
        truth["times"][label] = t - truth_keys[0][0]
    side = {"file": name + ".glb", "how": how, "format": "glb", "options": {}, "truth_frames": list(truth["frames"]), "expect": expect,
            "export_error": "", "truth": truth, "hand_written": True}
    if TRUTH: json.dump(side, open(os.path.join(OUT, name + ".truth.json"), "w"), indent=1)
    CASES.append(name)

def next_parent(j, joints):
    par = PARENT.get(j)
    while par is not None and par not in joints: par = PARENT.get(par)
    return par

NOTOES = [j for j in ORDERED if not j.startswith("toe.")]
ZUP = lambda v: (v[0], -v[2], v[1])   # Y-up to Z-up: a quarter turn about X (up +Z, the character facing -Y)
Q_ZUP_TO_YUP = qaxis((1, 0, 0), -90)


# ---- The samples ----------------------------------------------------------------------------------------------------
case("hand_mirrored_toes", "the whole skeleton under a root scaled -1 on X (mirrored), with toes", root=("Mirror", IDENT, (-1, 1, 1)), mirrored_view=True)
case("hand_zup_noroot", "Z-up data with no converting root (up +Z, facing -Y, written as it is)", convert=ZUP)
case("hand_zup_rootconv", "Z-up data under a root turned -90 degrees about X (what a correct exporter writes)", convert=ZUP, root=("Armature", Q_ZUP_TO_YUP, (1, 1, 1)))
case("hand_rest_kneeling_skin", "the nodes rest in the kneeling pose B, and a skin binds the T rest", rest_pose=POSE_B, skin=True)
case("hand_rest_lying", "the nodes rest lying flat on the back, no skin", rest_pose=POSE_LIE)
case("hand_knee_pole_under_hips_after", "pole targets named LeftKnee / RightKnee hung under the hips, after the legs in the file",
     extra_nodes=[{"name": "LeftKnee", "translation": [.09, -.45, .5], "_parent": "hips"}, {"name": "RightKnee", "translation": [-.09, -.45, .5], "_parent": "hips"}])
case("hand_knee_pole_under_hips_first", "pole targets named LeftKnee / RightKnee hung under the hips, ahead of the legs in the file",
     extra_nodes=[{"name": "LeftKnee", "translation": [.09, -.45, .5], "_parent": "hips"}, {"name": "RightKnee", "translation": [-.09, -.45, .5], "_parent": "hips"}],
     extras_first=True)
BIP = {"hips": "Bip01 Pelvis", "spine": "Bip01 Spine", "chest": "Bip01 Spine1", "upper_chest": "Bip01 Spine2", "neck": "Bip01 Neck", "head": "Bip01 Head"}
for s_ in ("L", "R"):
    for p_, n_ in (("shoulder.", "Clavicle"), ("upper_arm.", "UpperArm"), ("forearm.", "Forearm"), ("hand.", "Hand"), ("thigh.", "Thigh"), ("shin.", "Calf"),
                   ("foot.", "Foot"), ("toe.", "Toe0")):
        BIP[p_ + s_] = "Bip01 %s %s" % (s_, n_)
HELPERS = [{"name": "Bip01 L Knee", "translation": [0, -.40, .07], "_parent": "thigh.L"}, {"name": "Bip01 R Knee", "translation": [0, -.40, .07], "_parent": "thigh.R"},
           {"name": "Bip01 L Ankle", "translation": [0, -.38, -.05], "_parent": "shin.L"}, {"name": "Bip01 R Ankle", "translation": [0, -.38, -.05], "_parent": "shin.R"},
           {"name": "Bip01 L Elbow", "translation": [.25, 0, -.06], "_parent": "upper_arm.L"}, {"name": "Bip01 R Elbow", "translation": [-.25, 0, -.06], "_parent": "upper_arm.R"}]
case("hand_bip_helpers_first", "the game's bone names with its helper bones Bip01 L/R Knee, Ankle and Elbow, ahead of the real joints in the file",
     root=("Bip01", IDENT, (1, 1, 1)), names=BIP, extra_nodes=HELPERS, extras_first=True)
# A helper named like the wrist (as a twist or IK bone may be) hung on each forearm beside the real hand, which alone has
# a finger below it, and ahead of the hands in the file.
WRISTS = [{"name": "LeftWrist", "translation": [.26, .05, -.08], "_parent": "forearm.L"}, {"name": "RightWrist", "translation": [-.26, .05, -.08], "_parent": "forearm.R"},
          {"name": "LeftHandIndex1", "translation": [.09, 0, .02], "_parent": "hand.L"}, {"name": "RightHandIndex1", "translation": [-.09, 0, .02], "_parent": "hand.R"}]
case("hand_wrist_helper_first", "helpers named LeftWrist / RightWrist on the forearms, ahead of the hands (which have a finger each) in the file", extra_nodes=WRISTS,
     extras_first=True)

# ---- Samples added for what a review of the importer's first change found ---------------------------------------------
# A rest pose that is one, though no stance: bent legs, the nodes resting in it with no skin. Its take stands up straight,
# turned, between; that frame is nearer a stance than the rest pose and must not be taken for it.
case("hand_bent_rest", "the nodes rest on bent legs (a rest pose that is no stance), no skin; the take stands straight and turned in between",
     rest_pose=BENT, keys=((0.0, BENT), (0.5, STRAIGHT_TURNED), (1.0, BENT_ARM_UP)))
# The nodes rest in pose A; the take's only stance is a jump with the toes pointed down and a little back.
case("hand_jump_toes_back", "the nodes rest in pose A, no skin; the take is pose A, a jump with pointed toes, the kneel", rest_pose=POSE_A,
     keys=((0.0, POSE_A), (0.5, POSE_JUMP), (1.0, POSE_B)))
# The nodes rest lying on the back and the take never stands: it kneels in between.
case("hand_lie_then_kneel", "the nodes rest lying flat on the back, no skin; the take lies, kneels, lies", rest_pose=POSE_LIE,
     keys=((0.0, POSE_LIE), (0.5, POSE_B), (1.0, POSE_LIE)))
# Z-up scenes whose take ends lying on the back: read with +Y for up, that last frame is the only one that "stands".
case("hand_zup_lies_down_skin", "Z-up data with no converting root, a skin binding the T; the take is rest, pose A, lying on the back", convert=ZUP, skin=True,
     keys=((0.0, None), (0.5, POSE_A), (1.0, POSE_LIE)))
case("hand_zup_lies_down", "the same without the skin", convert=ZUP, keys=((0.0, None), (0.5, POSE_A), (1.0, POSE_LIE)))
# +Y up, the nodes resting flat on the face with the head toward +Z, as a Z-up rest pose lies: but the take gets up.
case("hand_prone_then_stands", "the nodes rest lying flat on the face, no skin; the take lies, kneels, stands in the rest pose", rest_pose=POSE_PRONE,
     keys=((0.0, POSE_PRONE), (0.5, POSE_B), (1.0, None)))
# Two characters, each resting in a posed frame (one kneels, the other is in pose A) with a take of its own: no frame of
# either take has both standing.
case("hand_two_own_takes", "two characters without skins, one resting in the kneel and one in pose A, each keyed by a take of its own",
     rest_pose=POSE_B, partner=(POSE_A,))

# ---- Samples added when rest poses began to be worked out from the skeleton's own shape -------------------------------
# A dancer waiting to begin: standing, hips turned 4 degrees, arms hanging and not alike. A stance, and no rest pose: the
# nodes rest in it, as an armature's do that was exported from Blender without its mesh while that frame was showing.
POSE_WAIT = {"hips_yaw": 4.0, "upper_arm.L": (.12, -1, .08), "forearm.L": (.05, -1, .15), "upper_arm.R": (-.2, -1, -.05), "forearm.R": (-.1, -1, .1)}
case("hand_stands_uneven", "the nodes rest in a waiting stance (hips turned 4 degrees, arms hanging and not alike), no skin; the take is that stance, pose A, the kneel",
     rest_pose=POSE_WAIT, keys=((0.0, POSE_WAIT), (0.5, POSE_A), (1.0, POSE_B)))
# Kneeling nodes under a parent turned 30 degrees: the character was modelled facing along its parent's axes, not the file's.
case("hand_turned_parent", "the nodes rest in the kneel under a root turned 30 degrees about the upright, no skin; the take kneels, is in pose A, kneels",
     rest_pose=POSE_B, root=("Armature", qaxis((0, 1, 0), 30), (1, 1, 1)), keys=((0.0, POSE_B), (0.5, POSE_A), (1.0, POSE_B)))
# Mirrored against its names with no toes to show it, resting in the kneel: only how its knees fold says which side is its left.
case("hand_mirrored_notoes_kneeling", "the skeleton without toes under a root scaled -1 on X, the nodes resting in the kneel; the take kneels, is in pose A, kneels",
     joints=NOTOES, root=("Mirror", IDENT, (-1, 1, 1)), mirrored_view=True, rest_pose=POSE_B, keys=((0.0, POSE_B), (0.5, POSE_A), (1.0, POSE_B)))
# A rest pose a hair from even, as modelled skeletons are (the game's own are 0.0007 of a leg out): the left hand 0.6 mm high.
case("hand_rest_nearly_even", "the nodes rest in the T with the left hand 0.6 mm higher than the right, no skin", rest_pose={"forearm.L": (.26, .0006, .02)})

# ---- Samples added when the stance worked out from a skeleton's shape was reviewed -------------------------------------
# Standing with the knees locked 6 degrees past straight and the elbows as far, as many a real idle does: neither folds the
# way it should. The fingers say which side of a hand its thumb is on.
POSE_LOCKED = dict(POSE_WAIT, **{"forearm.L": (.12, -1, -.03), "forearm.R": (-.2, -1, -.16)})
POSE_LOCKED_TOO = {"hips_yaw": -10.0, "upper_arm.L": (.25, -1, .3), "forearm.L": (.25, -1, .19), "upper_arm.R": (-.15, -1, -.2), "forearm.R": (-.15, -1, -.31)}
for p_ in (POSE_LOCKED, POSE_LOCKED_TOO):
    for s_ in ("L", "R"):
        p_["thigh." + s_], p_["shin." + s_] = (0, -1, -.04), (0, -1, .065)
        p_["foot." + s_] = qrot(qaxis((0, 1, 0), p_["hips_yaw"]), (0, -.05, .13))
FINGERS = [{"name": side_ + "Hand" + n_ + "1", "translation": [.09 * k_, 0, z_], "_parent": "hand." + s_} for s_, side_, k_ in (("L", "Left", 1), ("R", "Right", -1))
           for n_, z_ in (("Index", .03), ("Middle", .005), ("Pinky", -.04))]
case("hand_knees_locked", "the nodes rest standing with knees and elbows locked 6 degrees past straight, no skin; the take stands so throughout", rest_pose=POSE_LOCKED,
     keys=((0.0, POSE_LOCKED), (0.5, POSE_LOCKED_TOO), (1.0, POSE_LOCKED)), extra_nodes=FINGERS)
# A skeleton uneven in itself, resting in its T: the hips joint 8 mm off its middle, the left leg 4 cm longer (its toes that
# much lower), the back curved.
LONGER = {"shin.L": (.09, .89 - .42 * 1.05, .02 * 1.05), "foot.L": (.09, .89 - .82 * 1.05, 0), "toe.L": (.09, .84 - .82 * 1.05, .13)}
CURVED = {"spine": (0, 1.05, -.01), "chest": (0, 1.17, -.035), "upper_chest": (0, 1.29, -.03), "neck": (0, 1.45, .01), "head": (0, 1.55, .04)}
case("hand_uneven_skeleton", "the nodes rest in the T of a skeleton with its hips joint 8 mm off the middle, its left leg 4 cm longer and its back curved, no skin",
     shape=dict(CURVED, hips=(.008, .95, 0), **LONGER))
# A skeleton that rests on bent legs, its nodes resting where the take straightens them without its feet, whose toes then point up.
TOES_UP = dict(STRAIGHT_TURNED)
for s_ in ("L", "R"):
    TOES_UP["foot." + s_] = (math.sin(math.radians(40)), .16, math.cos(math.radians(40)))
case("hand_straightens_toes_up", "the nodes rest standing straight with the toes pointing 9 degrees up, no skin; the take stands on bent legs, so, on bent legs",
     rest_pose=TOES_UP, keys=((0.0, BENT), (0.5, TOES_UP), (1.0, BENT_ARM_UP)))
# Trunk joints whose own axes are not alike: the hips bone points down, one of the back's is rolled a quarter turn, the head's points ahead.
case("hand_own_axes", "the nodes rest in the kneel, no skin; the hips joint's own axes are upside down, Spine1's rolled a quarter turn, the head's tipped forward",
     rest_pose=POSE_B, keys=((0.0, POSE_B), (0.5, POSE_A), (1.0, POSE_B)),
     axes={"hips": qaxis((1, 0, 0), 180), "chest": qaxis((0, 1, 0), 90), "head": qaxis((1, 0, 0), 90)})
# Bones on the toes that are not their ends: a leaf bone standing straight up on the left; a joint for each toe on the right, the big one first and well inward.
TOES = [{"name": "LeftToeLeaf", "translation": [0, .05, .004], "_parent": "toe.L"}]
TOES += [{"name": "RightToe%d" % (i_ + 1), "translation": [x_, 0, z_], "_parent": "toe.R"} for i_, (x_, z_) in enumerate(((.04, .03), (.014, .05), (0, .05), (-.014, .045), (-.028, .04)))]
case("hand_toe_bones", "the nodes rest in the kneel, no skin; a leaf bone stands straight up on the left toe, the right has a joint for each toe",
     rest_pose=POSE_B, keys=((0.0, POSE_B), (0.5, POSE_A), (1.0, POSE_B)), extra_nodes=TOES)
# The take begins with the back turned, under an armature that stands Z-up as Blender's do.
POSE_AWAY = {"hips_yaw": 170.0, "upper_arm.L": (-.3, -1, .1), "upper_arm.R": (.2, -1, -.1), "thigh.R": (0, -1, -.4)}
case("hand_begins_turned", "Z-up data under a root that turns it; the nodes rest with the back turned (170 degrees), no skin; the take is that pose, pose A, the kneel",
     convert=ZUP, root=("Armature", Q_ZUP_TO_YUP, (1, 1, 1)), rest_pose=POSE_AWAY, keys=((0.0, POSE_AWAY), (0.5, POSE_A), (1.0, POSE_B)))
# A root bone whose own axes are rolled 30 degrees, keyed as every bone is: no sign of how the character was modelled facing.
case("hand_rolled_root", "the nodes rest in the kneel under a root bone rolled 30 degrees about the upright and keyed so, no skin; the character is not turned by it",
     rest_pose=POSE_B, root=("Armature", IDENT, (1, 1, 1)), root_bone=("Root", qaxis((0, 1, 0), 30)), keys=((0.0, POSE_B), (0.5, POSE_A), (1.0, POSE_B)))
# An animal, resting as it stands: back level, neck and shins long, hind legs bent.
ANIMAL = {"hips": (0, .95, -.45), "spine": (0, .97, -.3), "chest": (0, .97, -.1), "upper_chest": (0, .97, .1), "neck": (0, 1.05, .35), "head": (0, 1.5, .7)}
for s_, k_ in (("L", 1.0), ("R", -1.0)):
    ANIMAL.update({"shoulder." + s_: (.05 * k_, 1.0, .25), "upper_arm." + s_: (.1 * k_, .8, .35), "forearm." + s_: (.1 * k_, .5, .25), "hand." + s_: (.1 * k_, .15, .27),
                   "thigh." + s_: (.1 * k_, .9, -.45), "shin." + s_: (.1 * k_, .65, -.35), "foot." + s_: (.1 * k_, .15, -.55), "toe." + s_: (.1 * k_, .03, -.45)})
case("hand_animal", "an animal's skeleton (back level, long neck and shins), the nodes resting as it stands, no skin; the take is that pose", shape=ANIMAL,
     keys=((0.0, None), (0.5, {"hips_yaw": 20.0}), (1.0, None)))
# No legs, and a rest pose that is not even: too little to work one out from, and no more to say of it than before.
case("hand_no_legs", "a skeleton without legs resting with its arms not alike, no skin", joints=[j for j in ORDERED if not j.startswith(("thigh", "shin", "foot", "toe"))],
     rest_pose={"forearm.L": (.26, .05, .02)}, keys=((0.0, {"forearm.L": (.26, .05, .02)}), (0.5, {"forearm.L": (.26, .1, .02)}), (1.0, {"forearm.L": (.26, .05, .02)})))
# In flight, head first, legs straight and feet pointed, which says least of all which side is the left. Mirrored, the knees
# and the toes both say so a little; not mirrored, the toes point past the shins and only the knees are right.
FLYING = []
for ahead_ in (.12, -.25):
    fly_ = {"hips_pitch": 50.0, "hips_height": .95}
    fly_["foot.L"] = fly_["foot.R"] = qrot(qaxis((1, 0, 0), 50), (0, -1, ahead_))
    FLYING.append(dict(rest_pose=fly_, keys=((0.0, fly_), (0.5, dict(fly_, **{"upper_arm.L": (.3, .5, 1)})), (1.0, fly_))))
case("hand_mirrored_flying", "the skeleton with toes under a root scaled -1 on X, flying with straight legs and pointed feet from start to end, no skin",
     root=("Mirror", IDENT, (-1, 1, 1)), mirrored_view=True, **FLYING[0])
case("hand_pointed_flying", "the skeleton flying so with its toes past the line of its shins, no skin", **FLYING[1])
# An FBX as Maya and MotionBuilder write one, in text: every joint's rest pose in its own orientation (PreRotation), its turns
# from there in the animation, its nodes resting in whatever frame was showing (Lcl Rotation).
def euler(q):
    """Degrees about X, then Y, then Z, as FBX applies them."""
    x, y, z, w = q
    s = max(-1.0, min(1.0, 2 * (w * y - z * x)))
    if abs(s) > .999999: return (0.0, math.degrees(math.asin(s)), math.degrees(-2 * math.copysign(1, s) * math.atan2(x, w)))
    return (math.degrees(math.atan2(2 * (w * x + y * z), 1 - 2 * (x * x + y * y))), math.degrees(math.asin(s)),
            math.degrees(math.atan2(2 * (w * z + x * y), 1 - 2 * (y * y + z * z))))
def fbx_case(name, how, shape, rest_pose, keys):
    SHAPE.clear()
    SHAPE.update(shape)
    rest, number = points(), lambda v: "%.6g" % (v + 0.0 if abs(v) > 5e-7 else 0.0)
    along = dict({"hips": "spine", "spine": "chest", "chest": "upper_chest", "upper_chest": "neck", "neck": "head"}, **NEXT)
    axes = {j: qarc((1, 0, 0), sub(rest[along[j]], rest[j])) if j in along else IDENT for j in ORDERED}  # each joint's own +X down its bone
    before = {j: qmul(qinv(axes[PARENT[j]]), axes[j]) if j in PARENT else axes[j] for j in ORDERED}
    def turns(pose):
        W, P = solve(pose, ORDERED)
        world = {j: qmul(W[j], axes[j]) for j in ORDERED}
        return {j: euler(qmul(qinv(before[j]), qmul(qinv(world[PARENT[j]]), world[j]) if j in PARENT else world[j])) for j in ORDERED}, P["hips"]
    objects, links, base, seconds = [], [], turns(rest_pose), 46186158000
    objects += [' AnimationStack: 10, "AnimStack::Take", "" {\n  Properties70:  {\n   P: "LocalStart", "KTime", "Time", "",0\n   P: "LocalStop", "KTime", "Time", "",%d\n  }\n }'
                % int(keys[-1][0] * seconds), ' AnimationLayer: 11, "AnimLayer::Base", "" {\n }']
    links.append('C: "OO",11,10')
    for i, j in enumerate(ORDERED):
        model, held = 1000 + i * 20, sub(rest[j], rest[PARENT[j]]) if j in PARENT else base[1]
        if j in PARENT: held = qrot(qinv(axes[PARENT[j]]), held)
        lines = ['P: "RotationActive", "bool", "", "",1', 'P: "PreRotation", "Vector3D", "Vector", "",' + ",".join(map(number, euler(before[j]))),
                 'P: "Lcl Translation", "Lcl Translation", "", "A",' + ",".join(map(number, held)),
                 'P: "Lcl Rotation", "Lcl Rotation", "", "A",' + ",".join(map(number, base[0][j]))]
        objects.append(' Model: %d, "Model::%s", "LimbNode" {\n  Version: 232\n  Properties70:  {\n   %s\n  }\n }' % (model, NAMES[j], "\n   ".join(lines)))
        objects.append(' NodeAttribute: %d, "NodeAttribute::%s", "LimbNode" {\n  TypeFlags: "Skeleton"\n }' % (model + 1, NAMES[j]))
        links += ['C: "OO",%d,%d' % (model + 1, model), 'C: "OO",%d,%d' % (model, 1000 + ORDERED.index(PARENT[j]) * 20 if j in PARENT else 0)]
        moved = [("R", "Lcl Rotation", [turns(p)[0][j] for _, p in keys])] + ([("T", "Lcl Translation", [turns(p)[1] for _, p in keys])] if j == "hips" else [])
        for n, (short, whole, values) in enumerate(moved):
            node = model + 2 + n * 4
            objects.append(' AnimationCurveNode: %d, "AnimCurveNode::%s", "" {\n }' % (node, short))
            links += ['C: "OO",%d,11' % node, 'C: "OP",%d,%d, "%s"' % (node, model, whole)]
            for axis in range(3):
                objects.append(' AnimationCurve: %d, "AnimCurve::", "" {\n  KeyVer: 4008\n  KeyTime: *%d {\n   a: %s\n  }\n  KeyValueFloat: *%d {\n   a: %s\n  }\n  KeyAttrFlags: *1 {\n   a: 4\n  }\n'
                               '  KeyAttrDataFloat: *4 {\n   a: 0,0,0,0\n  }\n  KeyAttrRefCount: *1 {\n   a: %d\n  }\n }'
                               % (node + 1 + axis, len(keys), ",".join(str(int(t * seconds)) for t, _ in keys), len(keys), ",".join(number(v[axis]) for v in values), len(keys)))
                links.append('C: "OP",%d,%d, "d|%s"' % (node + 1 + axis, node, "XYZ"[axis]))
    settings = [("UpAxis", 1), ("UpAxisSign", 1), ("FrontAxis", 2), ("FrontAxisSign", 1), ("CoordAxis", 0), ("CoordAxisSign", 1)]
    text = ["; FBX 7.4.0 project file", "; " + how, "FBXHeaderExtension:  {", " FBXHeaderVersion: 1003", " FBXVersion: 7400", "}", "GlobalSettings:  {", " Version: 1000", " Properties70:  {"]
    text += ['  P: "%s", "int", "Integer", "",%d' % s for s in settings] + ['  P: "UnitScaleFactor", "double", "Number", "",100', " }", "}", "Objects:  {"] + objects
    text += ["}", "Connections:  {"] + [" " + l for l in links] + ["}", ""]
    with open(os.path.join(OUT, name + ".fbx"), "w", newline="\n") as f: f.write("\n".join(text))
    if TRUTH:
        frames = {str(n): truth_dirs(p, ORDERED) for n, (_, p) in enumerate(keys)}
        json.dump({"file": name + ".fbx", "how": how, "truth": {"frames": frames, "rest": truth_dirs(None, ORDERED)}}, open(os.path.join(OUT, name + ".truth.json"), "w"), indent=1)
# A T modelled by eye, its left arm 3 degrees lower than its right: a rest pose all the same, though not even.
fbx_case("hand_rest_in_orientations", "a rest pose in the joints' own orientations, the left arm 3 degrees lower; the nodes rest in the kneel", rest_pose=POSE_B,
         shape=dict(CURVED, **{"forearm.L": (.45, 1.42 - .27 * math.tan(math.radians(3)), -.02), "hand.L": (.71, 1.42 - .53 * math.tan(math.radians(3)), 0)}),
         keys=((0.0, POSE_B), (0.5, POSE_A), (1.0, POSE_B)))
print("wrote", len(CASES), "hand-made GLBs and an FBX to", OUT)
