# FAPS 0.6.4 to 0.6.10: MMD in-game test (2026-12-04)

Crimson Desert 2.06.01 (build 6b0d18e9), 3440x1440 HDR, installed through DMM's Install ASI Mod. MMD files from the
user's MMD folder, imported in game with Play > Import animation; cast on the player and on the companion beside him
(listed in the cast as "Modesty Witch Store", phw skeleton), with **MMD camera directs the view** on. Pictures are the
game window alone from its HDR frame (tools\hdrshot), kept here as JPGs.

## Results

| Area | Result |
| --- | --- |
| Import a dance alone | Takes the single camera and face file beside it: "Elyas.vmd took camera.vmd from its folder", "Motion.vmd took Facials.vmd", "MOUSTACHE... took CAMERA....vmd" |
| MMD camera, placement | The game camera goes exactly where it is aimed; shots follow the filmed character's body, front and side, through the whole dance (04) |
| MMD camera, a multi-dancer scene (Pink Elephants) | Its close-ups aim at MMD's (0, 17.6, 0), where another of its dancers stood; laid over a single character they frame an empty spot a metre to the side. Right for that camera, not a fault |
| MMD camera, tight close-ups (Moustache, 6 degree lens at 8.8 units) | 0.6.5: matching the lens brought the camera 12 cm from the face and the game faded the character out (01). 0.6.6 kept 35 cm: still faded. The game fades a character within about 0.8 m (Kliffhanger's research); 0.6.8 keeps 1.05 m from the filmed head and 0.9 m from others: framed in every shot (04) |
| Faces, first conversion (0.6.5) | "Very broken" (the user): a held half-blink and fast lip sync became long blocks at full strength - eyes shut for 9 s, mouth wide for 8 s - and expressions added on top of each other |
| Faces, 0.6.7 | Blocks follow each morph's curve exactly (straight fades, one per key); overlapping expressions share the face. Eyes and smiles right; the open mouth still had the lower lip's middle pulled up into a notch (02, 03) |
| Faces, 0.6.10 | Natural: blinks, half-closed eyes, smiles and an open "ah" with the whole lower lip down (05, 06) |
| Face expressions on the companion | eyes closed, mouth open, smug and happy loaded from the game's clips as the timeline reached them |

## Found and fixed

1. **Face blocks held at their peak (0.6.5).** A block took the highest value of everything it spanned. Now a morph's
   curve becomes triangles, one per key it bends at, which add up to MMD's own straight-line curve (offline: a half-blink
   curve reproduced exactly, 13 blocks).
2. **Eye smile as closed eyes.** 笑い fed both "eyes closed" and "happy". It is happy alone now.
3. **Expressions adding up.** Faces sharing a bone now blend as whole shapes, never past the full move of one, and the
   open mouth has the mouth to itself as far as it is open.
4. **Expressions added onto the game's own face.** They now take each bone towards their shape (rest plus change) by
   their weight, so the game's own blinks and speech cannot add to them.
5. **mouth open was a shout.** It held the widest moment of an attack clip. It is now the character's own "ah", found in
   twelve of its family's spoken English lines (the frame whose lips part about half the mouth's width).
6. **The lower lip's middle left behind (the notch).** The mouth was chosen by bone name; this rig's lower lip middle and
   chin are named B_Forehead_11_C to _17_C, so the open mouth never moved them while the lips around them dropped 1.5 cm.
   The mouth's part of the face is now everything below a line a quarter of the way from the upper lip to the eyes, plus
   lips, teeth, tongue and jaw by name.
7. **Face scales dropped.** Face clips' scale channels were read and thrown away; now kept and applied (the tongue
   stretches up to 4% in an "ah").
8. **Close-ups inside the fade zone.** See above.

## Not a FAPS problem

- The first MMD camera test used Pink Elephants, a scene for several dancers: its shots frame the others' places.

## Open

- The game's own field of view cannot be set yet, so MMD's narrow lenses are matched by moving the camera, and the
  tightest close-ups are wider than in MMD.
- The first click on the F.A.P.S window right after opening it is sometimes not taken (seen with clicks sent at once
  after numpad Enter); a second click works.
- The installed build is 0.6.10 (it logs the MMD camera once a second while one plays); 0.6.11 is the same without
  that logging.
