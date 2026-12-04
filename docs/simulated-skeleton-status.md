# Simulated skeleton: where it stands (2026-12-04, FAPS 0.6.2)

## Done

- `core/sim.*`: simulated bodies (reduced coordinates, hard joint ranges, gravity, inertia, damping, floor, trunk
  separation), group solve for any number of characters joined by holds, exact last step for holds and grips.
  Design: `docs/simulated-skeleton.md`.
- `game/stage.cpp` `simulateLocks`: holds solved on the simulated bodies, the game skeleton put in their pose
  exactly (`setReferenceTurns`). Leaders keep their animation but for giving wrists (and arms for a body held twice).
  Holds come in by moving the target, let go by fading the grip; a body let go stays simulated till it is back on its
  animation (or `LetGoTime`).
- 0.5.3: cuts (joints jumping more than `CutDistance`) start a body again from its animation; bodies are clamped into
  their ranges at the start of every solve (damping still measured from before); a chordal turn residual for turning
  grips; learnt hinge axes keep their anatomical sign and ease back to the default fold when the joint is straight.
- 0.6.0: every setting by name (FAPS.ini `[Simulation]`, Settings > Holds and bodies and Advanced, SDK 2), rotation
  limits by region, solver, buffers, easing, fitting, faces; holds and faces added live through the SDK; events for
  holds beginning and ending, cuts and stuck holds; bodies measured as drawn (shaping mods).
- 0.6.1: a held body is started again for being stuck at most once while the same holds stay on; then the solve's
  closest pose is kept ("as close as its joints let them come - kept so"). Before, a hold its joints could not reach
  restarted it every `StuckFrames` frames - a visible 10-20 cm jitter (found in game: Maegu holds HexeMarie, "sit 2
  ankles"). Studio reworked; windows fade while a scene plays; calves in the Body panel and the SDK.
- 0.6.2: Studio placed below the F.A.P.S and Play windows once they are measured; a trigger pressed in the frame its
  scene stops is still told, before CLOSED.
- Tests: `tests/run_sim_tests.cmd` (in build.cmd), stage tests, hold matrix (`FAPS_SCENARIO="pose,yaw,path,his:her,..."`;
  the tour with `FAPS_TOUR_PLAY=1`, `FAPS_TOUR_WOMEN=1`, `FAPS_TOUR_HIS` / `FAPS_TOUR_HERS="legs,arms,trunk"`,
  `FAPS_TOUR_SET="Key=value;..."`, `FAPS_TOUR_STUCK_TURN`/`_GAP`; it reports restarts, holds kept and per-frame jumps),
  the UI preview at any display size, and `tests/ingame_sdk` for the SDK in the game.

## In game (see `docs/stress-test-0.6.0/NOTES.md`)

- Hold tour, Woosa holds HexeMarie (legs 1.16 m), twice: 0-1 frames over 5 mm, knees 0 deg, drawn within 1-2 mm (95%).
- Hold tour, Maegu holds HexeMarie: 0.6.0 looped (56 restarts in stop 20); 0.6.1 one restart, then held still;
  gap jumps over 2 cm in that stop 277 to 24.
- Hold lift, the player lifts Crow: no frame over 5 mm.
- SDK 2 driven in game: 46 of 46 checks on the final 0.6.2 (check tool on numpad .).

## Next

1. The crash at 17:49:45 on 2026-12-04 (game worker thread, CrimsonDesert.exe+0x4CF17C4): most likely a witch cast by
   the SDK check while Witching Hour dismissed her (its DismissAll is numpad 0, the check's old key). Repro: summon,
   cast a witch, dismiss her mid-scene (numpad 2/4/6/8/0), stop the scene, wait a minute. If it crashes, drop a cast
   member that another mod removes before touching them again.
2. Holds its joints cannot reach at all (her legs 1.45x: lying face down, both ankles): the spacing could bring the
   holder in, rather than leave them 0.1 m apart.
3. Settings in a file of FAPS's own (`bin64\FAPS\`), so a DMM update does not put them back to as shipped.
4. Before release: `LogFrames` off by default; tidy the many FAPS entries in DMM; remove the SDK check from DMM.
