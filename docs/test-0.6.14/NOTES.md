# FAPS 0.6.14: overlays, placed shots and the camera director (2026-12-05)

Crimson Desert 2.06.01 (build 6b0d18e9), 3440x1440 HDR, installed through DMM's Install ASI Mod. The "Elyas" MMD
dance with the user's MMD hand pose 右手グー (a right-hand fist, fingers only) laid over it, filmed by a placed shot,
on the companion beside the player. Pictures: the game window from its HDR frame (tools\hdrshot), and the Studio drawn
offline by tests\ui_preview with a copy of the duet pack.

## Results

| Area | Result |
| --- | --- |
| A hand pose over a dance | + Animation at 3 s on Character 1: the pose came in as 右手グー, as an overlay, drawn as a slim block over the dance (05) |
| The overlay playing | The companion's right hand closes into a fist exactly as the pose bends it, at her hip where the dance holds her arm; the rest of the dance carries on (01) |
| + Shot | With the scene open and the MMD camera filming, the new shot stood where the view was (a place in the scene) and looked at Character 1's head |
| A shot following a hand | Stands on Character 1's right hand (up 0.25 m, 1.1 m in front), looks at it: the camera followed the hand through the dance, on the player and on the companion |
| Shots over the MMD camera | While the shot's block plays, it films; when it ends, the MMD camera takes over |
| Taking the camera | Pressing W while the shot filmed gave the camera to the player at once; the line at the top said who would take it back and when; after three still seconds the camera went back (to the MMD camera, the shot having ended meanwhile) (02, 03) |
| Studio | The Shots row, cues in paler blocks, and the shot's controls (04, 05) |
| Offline | Overlays: arm and hand stay the dance's, a finger bends as the pose bends it to within 0.06 degrees, the other hand untouched. Shots, follow shots, rigs and the fade-zone clearance on the game's own skeletons; the director's hand-offs and events; SDK 3 from plain C; 4,000 damaged MMD files |

## Found and fixed

1. **A hand pose took the whole body.** A VPD of fingers alone played as a whole body in MMD's standing pose, and laid
   over a dance it cross-faded the whole body for the whole overlap. Files that key only fingers, hands, arms or the head
   are now overlays: laid over another clip, they move only those parts, by each joint's bend (so a fist made with MMD's
   resting arm closes a hand held anywhere), with what hangs below following, positions included.
2. **The MMD camera locked the player out.** While it filmed, the mouse and keys did nothing. Now any move or look takes
   the camera, and shots and MMD cameras take it back, gliding, after three still seconds.
3. **Overlapping blocks on one row.** Shots on the MMD camera's row could not be clicked where they overlapped it (the
   block drawn first takes the click). Shots have their own row.
4. **Switching a shot's point kept its numbers.** Moving "Stands" from a place in the scene to a character kept the
   scene's offsets, putting the camera 1.7 m above the hand. A switch now starts from a sensible place (0.6.15; checked
   offline only).

## Not a FAPS problem

- On the player, the armoured gauntlet and hanging straps hide the fingers, so the fist was checked on the companion.

## Open

- The game's own field of view still cannot be set.
- A placed shot's numbers are typed in; dragging the camera in the world and pressing **Stand here** is the quicker way.
