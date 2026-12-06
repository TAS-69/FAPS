# FAPS 0.6.16: camera triggers, glides and carried objects (2026-12-05)

Crimson Desert 2.06.01 (build 6b0d18e9), 3440x1440 HDR, installed through DMM's Install ASI Mod. MMD dances with
their MMD cameras; for handing things over, the duet pack "Innocently Annoying - PFoxBee" with the player as
Character 1 and the companion Lysella as Character 2. Pictures: the game window from its HDR frame (tools\hdrshot).

## Results

| Area | Result |
| --- | --- |
| A camera action on a stage button | A `camera.shot` action on the scene's **Next stage** button: pressing the on-screen button cut to the shot, gliding there; when the shot's block ended the MMD camera took the view back, gliding again (01) |
| Who films | The line at the top named the shot while it filmed, then the MMD camera (02) |
| Switching a shot's point | Moving **Stands** from a place in the scene to Character 2 started from her head's own place (0.10 m up, 1.40 m in front) instead of keeping the scene's numbers: the 0.6.15 fix, now seen in game |
| A sword drawn | + Object on the player, Object **Left hip (the right hand's)** to his **Right hand's grip**: the sword came out of the sheath into his hand over the blend and went back when the block ended (03) |
| A sword handed over | The player's hip sword to Lysella's **Right hand's grip** for 3 to 6 s: at 4 s she holds it as a drawn weapon, at 8 s her hand is empty again (04) |
| What the player carries where | Each carrying bone put in turn in Lysella's hand: his sword is on **Left hip (the right hand's)**, his shield on **Upper back**; the other eight carrying bones are empty on him with sword and shield (05). The hands' grips were not tried (nothing drawn) |
| Offline (0.6.17) | Pack, MMD, simulated skeleton, stage, MMD stage, factory and SDK checks pass; on the pretend game the carried bone sits 0.00 cm from the grip while drawn and 62 to 76 cm away after |

## Found and fixed

1. **+ Object started on an empty bone.** It took **Back (the right hand's)** to the right hand, and on the player that
   bone carries nothing, so the first press showed nothing. It now starts with the sword on the left hip (0.6.17;
   checked offline only). The wiki's table of carrying bones now says what the player carries where, and how to find
   out for anyone else.

## Not a FAPS problem

- On this machine **Num +** (the Next key) also opens the Steam overlay; the on-screen **Next stage** button does the
  same without it.
- Lysella's sunlit hat brim shows as a white blur at the top of the HDR captures: the highlight is clipped, nothing more.

## Open

- Which bones other weapons (bows, two-handed weapons) and other characters use is still to be seen.
- The game's own field of view still cannot be set.
