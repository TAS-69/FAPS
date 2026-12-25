# Made the one Blender sample of this folder that make_blender.py does not: a skeleton whose own rest pose is no stance
# (bent legs, as a creature's). It builds, poses and exports with make_blender.py's own code (read from beside this
# file), so the rig and the way it is posed are the same; an FBX carries the time it was written, so it will not come
# out the same byte for byte.
#
#   blender --background --factory-startup --python make_blender_more.py -- <out folder>
#
# fbx_bent_rest_f1: the simple humanoid with its knees bent 30 degrees in its REST pose (thighs 30 degrees forward of
#   straight down, shins 30 degrees back), the armature alone, FBX defaults, the rest frame showing.
#   Frames: 1 its rest pose, 13 legs straight and hips turned 40 degrees to its left with both arms forward,
#           25 its rest pose with the LEFT arm up.
import sys, os, math
here = os.path.dirname(os.path.abspath(__file__))
source = open(os.path.join(here, "make_blender.py"), encoding="utf-8").read()
exec(source[:source.index("# ---- Main")])

points_as_made = humanoid_points
def humanoid_points(rest):
    p = points_as_made(rest)
    a = math.radians(30.0)
    for s in ("L", "R"):
        hip = Vector(p["thigh." + s])
        knee = hip + Vector((0, -.42 * math.cos(a), .42 * math.sin(a)))
        ankle = knee + Vector((0, -.40 * math.cos(a), -.40 * math.sin(a)))
        p["shin." + s], p["foot." + s] = knee, ankle
        p["toe." + s] = ankle + Vector((0, -.05, .13))
        p["toe_end." + s] = ankle + Vector((0, -.05, .20))
    drop = p["foot.L"][1] - .07
    return {k: Vector(v) - Vector((0, drop, 0)) for k, v in p.items()}

DOWN = {k + s: (0, -1, 0) for s in ("L", "R") for k in ("thigh.", "shin.")}
STRAIGHT_TURNED = dict(DOWN, **{"hips_yaw": 40.0, "upper_arm.L": (.3, -.2, 1), "upper_arm.R": (-.3, -.2, 1)})
ARM_UP = {"upper_arm.L": (.15, 1, .1), "forearm.L": (0, 1, .35)}

reset_scene()
rig = build_simple()
animate_fk(rig, frames=((1, None), (13, STRAIGHT_TURNED), (25, ARM_UP)))
update()
export([rig], "fbx_bent_rest_f1", "fbx", "a rest pose with the knees bent 30 degrees, armature only, the rest frame showing", at_frame=1)
print("EXPORTS", RESULTS)
