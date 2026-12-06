# FAPS 0.6.28: Skyrim animations (2026-12-05)

Crimson Desert 2.06.01 (build 6b0d18e9), 3440x1440 HDR, installed through DMM. Skyrim Special Edition installed on the
same computer, with XP32 Maximum Skeleton and a few loose SexLab, ZaZ, crank-handle and pipe-smoking clips.

## Results

| Area | Result |
| --- | --- |
| Offline (`tests\run_hkx_tests.cmd`) | Every clip in Skyrim's own `meshes\actors\character\animations` imports (39 of 39, none refused); 3000 damaged copies of a clip are refused or read within their data; the pipe-smoking clip sits (pelvis 0.16 m, head 0.83 m above the floor); a ZaZ yoke clip lies on its back (pelvis 0.23 m, head 0.29 m); SexLab scene lists and FNIS lists read as written by SexLab Animation Loader's generator |
| Import in game | Import animation, the picker's new filter (Skyrim HKX, SLAL JSON), `pipesmokingcrosslegged.hkx` from Skyrim's folder: a pack of 9.2 s, cast on the player |
| Playing it | On Kliff, then on Lysella: she sits cross-legged on the ground, knees out, back upright, as the clip has it (01, 02) |

## Found and fixed on the way

1. Skyrim's skeleton hangs the spine beside the pelvis, both under `NPC COM`: F.A.P.S looked only below the pelvis and saw
   legs alone. A body whose trunk is not below its hips is now read from the joint above them.
2. Skyrim's bone names (`NPC L UpperArm [LUar]`) and two-digit fingers (`Finger00` to `Finger42`) are recognised.

## Real packs, offline (after 0.6.28)

Leito's, FunnyBizness's (and its creature pack), Billyy's (with its P+ patches), BakaFactory's (SLAL and P+), Open
Animations (OStim NG), SexLab P+ itself, TNG and SOS, each extracted to its own folder and read there, never installed.

Every clip of each pack imported on its own (`hkx_tests.exe <folder>`):

| Pack | Imported | Refused | Why refused |
| --- | --- | --- | --- |
| Leito | 844 | 178 | 174 creatures, 4 Skyrim LE files |
| FunnyBizness | 3374 | 236 | 221 creatures, 15 behaviour files |
| BakaFactory | 2338 (was 1316) | 1132 | 1118 creatures, 9 behaviour files, 5 Skyrim LE files |
| Open Animations | 1566 (was 915) | 5 | 5 behaviour files |
| Billyy | 7161 (was 6865) | 2856 | 2834 creatures, 21 behaviour files, 1 werewolf clip the pack also puts under `character` |

The "was" counts are before clips made for a newer XP32 skeleton (more tracks than the installed one) were allowed.

Every scene's clips found (`hkx_tests.exe --scenes <folder>`): SexLab scene lists 628 of 628 (Leito), 3183 of 3183
(FunnyBizness), 4600 of 4600 (Billyy), 1304 of 1304 (Baka); OStim 1452 of 1510 actor speeds (the 58 others name clips
Open Animations does not ship); P+ with its SexLab pack beside it, 404 of 404 (Billyy Lesbian, Baka ZaZ).

Imported as packs in the interface preview: Leito's scene list (29 packs), Lap Pillow (OStim), Billyy Lesbian through
P+ and through its SexLab list (31 packs each), Baka's ZaZ pillory through P+ (1 pack).

### Found and fixed

1. Leito's and some of Baka's clips are Havok XML, not binary: read now.
2. Deep pack folders went past Windows' 260-character limit: opened with long paths.
3. Creature clips (under `meshes\actors\<creature>`) were read on the human skeleton: refused with their reason.
4. A P+ patch installed over a SexLab pack renames every clip in its FNIS lists with its `prefix_hash` (`rfl8B_B_...`):
   both the P+ file and the pack's own scene list find them now. A P+ patch alone (lists naming clips it does not bring)
   says it needs the pack it patches.
5. A failed pack import listed every missing clip of every scene: cut to the first six scenes.

## Stage offsets (0.6.33, in game)

SexLab's `forward` moves an actor the way their clip faces (Skyrim's +Y), `side` to their right (+X), `up` up; F.A.P.S
reads them so. Checked two ways on FunnyBizness's Extreme Doggy (actor 1 forward 33) and Amazon (actor 2 forward 38,
33.5), whose offsets are large enough to see:

- From the clips (`scratchpad\hkx\pairs.py`, the two actors' trunks on Skyrim's skeleton): forward taken along +Y
  brings the trunks within 10 to 17 units of each other without passing through; taken the other way, Extreme Doggy's
  trunks pass through each other (4.9 units) and Amazon's actors stand 41 to 44 units apart.
- In game: a two-scene list made from those two (`FBTest.json`, beside copies of their clips), imported through Import
  animation ("2 scenes from the SexLab pack FunnyBizness offset test"), Extreme Doggy played on a witch (Female 1) and
  Kliff (Male 1): both face the same way, her hips just ahead of his, as the clips mean. Wrong, she would be 94 cm off.

`rotate` is turned the same way as the clip's own yaw; every human scene in the packs here turns by 180 degrees, which
reads the same either way, so a smaller turn is not checked yet.

## Stages looping (0.6.33 to 0.6.35)

Seen by TASx69 on 0.6.33: in a SexLab stage (one 0.7 s clip looping until Next stage) both characters went back to
where they stood every loop. Two causes, both fixed:

1. Blends at a stage's edges are worked out from the time alone, so every lap of the first stage eased in from the
   game's pose (0.25 s), every lap of a later stage cross-faded from the stage before, and the last stage eased out to
   the game before each lap. The timeline now says when a looping stage has gone round (`Timeline::lap()`), and a lap
   carries on from its own end. Five checks in the pack tests.
2. The bodies' simulation, a hanging body's swing and the held poses' springs started again whenever the clock went
   back, as it does at every lap. They follow the clock as played (`Timeline::flow()`) now. Pack test checks.

In game on 0.6.35 (daylight, witch and Kliff): the stage loops without letting go, confirmed by TASx69.

## Game crash after a scene (open)

18:31:59 on 0.6.33, 35 s after the Extreme Doggy scene with a witch was stopped: an access violation in the game's
allocator (`free`, CrimsonDesert.exe+0x4CF1C8A, reading 0xFFFFFFFFFFFFFFFF, a game worker thread, no mod on the stack;
memory 89% used). The same pattern as 0.6.0's crash (+0x4CF17C4, 24 s after a scene with a witch). A garbage pointer
freed: heap corruption by someone earlier. Not reproduced: two more releases of the witch (0.6.34, 0.6.35) were
followed by 100 s each without a crash. Leads, untested: how F.A.P.S holds and lets go of an NPC (it sends the game's
"wait for interaction" AI event built on its own stack, and keeps nothing of the 32-byte result the game writes back);
the dev-only object hooks (game+b840e0, game+2a8afb0) were in the 0.6.33 run but not in 0.6.0's.

## Open

- OStim's actions (kissing, holding...), props and furniture, the schlong's bend, creatures, branching P+ stages.
- A SexLab `rotate` other than 180 degrees.
- The crash above.
