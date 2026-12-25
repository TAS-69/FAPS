# Makes an FBX that DECLARES left-handed axes from one of make_blender.py's files, by changing one number in its
# header: GlobalSettings' CoordAxisSign from 1 to -1 (the X axis then points to the viewer's left). Nothing else in the
# file changes. Blender cannot export such a file; other tools (and FBX converters set to a "DirectX" axis system) do.
#
#   python make_lefthanded_fbx.py <in.fbx> <out.fbx>
#
# Made from fbx_faceplusY_mirrornames_notoes.fbx (a toe-less character whose .L bones are on its right in a right-handed
# reading) the result is a file whose bones are named correctly once its declared axes are honoured: a reader that
# mirrors X, as the declaration asks, puts the .L bones on the character's own left.
import struct, sys
data = bytearray(open(sys.argv[1], "rb").read())
assert data[:20] == b"Kaydara FBX Binary  ", "a binary FBX is expected"
name = b"CoordAxisSign"
at = data.find(name)
assert at >= 0 and data.find(name, at + 1) < 0, "CoordAxisSign should appear exactly once"
# A Properties70 record: P: S"CoordAxisSign", S"int", S"Integer", S"", I<value>. Strings are 'S', a 32-bit length, the text.
p = at + len(name)
for expected in (b"int", b"Integer", b""):
    assert data[p:p + 1] == b"S", data[p:p + 16]
    length = struct.unpack_from("<I", data, p + 1)[0]
    assert bytes(data[p + 5:p + 5 + length]) == expected, bytes(data[p + 5:p + 5 + length])
    p += 5 + length
assert data[p:p + 1] == b"I" and struct.unpack_from("<i", data, p + 1)[0] == 1, "CoordAxisSign is expected to be 1"
struct.pack_into("<i", data, p + 1, -1)
open(sys.argv[2], "wb").write(data)
print("wrote", sys.argv[2], "with CoordAxisSign -1 at byte", p + 1)
