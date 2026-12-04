# 0.6.0 in-game stress test - running notes
## Hold tour, Woosa holds HexeMarie (first run, 16:26)
fully held frames 3738 of 4928
  apart before last step: median 0.00 mm, 95% 0.2, 99% 1.5 mm; over 5 mm in 1 frames
  grip turn: median 0.00 deg, 95% 0.0, 99% 0.1; over 3 deg in 1 frames
  bad stretches at t: 64 80
  her knees while held, beyond the animation: sideways worst 0 deg (>25 in 0 frames), wrong way worst 0 deg (>15 in 0 frames)
  drawn against meant, fully held: median 0.0 mm, 95% 2.0 mm
## Hold tour, second run (16:38, same cast, replayed at the first run's place)
fully held frames 4076 of 5376
  apart before last step: median 0.00 mm, 95% 0.2, 99% 0.6 mm; over 5 mm in 0 frames
  grip turn: median 0.00 deg, 95% 0.1, 99% 0.2; over 3 deg in 0 frames
  her knees while held, beyond the animation: sideways worst 0 deg (>25 in 0 frames), wrong way worst 0 deg (>15 in 0 frames)
  drawn against meant, fully held: median 0.0 mm, 95% 1.0 mm
## Hold tour, third run (16:41, Maegu holds HexeMarie, new place in the open)
fully held frames 3993 of 5263
  apart before last step: median 0.00 mm, 95% 0.7, 99% 472.8 mm; over 5 mm in 170 frames
  grip turn: median 0.00 deg, 95% 0.1, 99% 54.0; over 3 deg in 172 frames
  bad stretches at t: 48 64 76
  her knees while held, beyond the animation: sideways worst 0 deg (>25 in 0 frames), wrong way worst 0 deg (>15 in 0 frames)
  drawn against meant, fully held: median 0.0 mm, 95% 13.0 mm

## FOUND: stuck-restart loop (run 3, stop 20 "sit 2 ankles", Maegu holds HexeMarie)
- 56 "[sim] role 2 stuck" restarts in 3 s: the hold could not close within her joints (24 mm, 33 deg), so every 3 frames
  (StuckFrames) her body started again from its animation and snapped back - a visible 10-20 cm jitter, drawn a frame behind.
- Not reproducible from body proportions alone (36-build sweep: 35 clean; her legs 1.45 hits a different reach limit at 80 s).
- Reproduced offline by tightening Advanced rotation limits (arms 0.3x): old code 59 restarts, 66-78 gap jumps over 2 cm.
- FIX (stage.cpp): a held body is started again at most once while the same holds stay fully on; after that the solve's
  closest pose is kept and logged once ("as close as its joints let them come - kept so, not started again").
  After: 1 restart, 6 jumps (0.3x); 1 restart, 3-4 jumps (0.5x); her legs 1.45: restarts 5 -> 1, worst gap 190 -> 98 mm.
  Default tour unchanged: 0 of 30 apart, 0 restarts.
- Test: hold_matrix tour play gained FAPS_TOUR_HIS / FAPS_TOUR_HERS / FAPS_TOUR_WOMEN / FAPS_TOUR_SET / FAPS_TOUR_STUCK_*,
  and reports restarts, holds kept, the largest per-frame gap jump and jumps over 2 cm.

## UI findings so far
- Body panel has no Calves slider (girth now has calves).
- Cast dropdown re-sorts by distance while open: picks can land on the wrong person as witches walk.
- Advanced group names show in lowercase ("rotation limits"); group descriptions run past the window edge (not wrapped).
- After a scene ends with "Go back to the start" the cast stays held at the scene's place until Stop; Play replays there.
- Settings switches (Hold player, Free camera) save to FAPS.ini at once.
- Other mods: Two Reasons, Hex Appeal, Witching Hour, Instant Surgery, Kliffhanger all detected; [compat] logged once.

## 0.6.1 in game: the same case again (17:36, Maegu holds HexeMarie, Hold tour)
- stop 20: 1 restart, then "holds 95 mm apart, turned 59 deg, as close as its joints let them come - kept so, not started again"
  (0.6.0: 56 restarts). Drawn against meant in stop 20: median 0 mm (was 48), worst 74 mm (was 238).
  Frame-to-frame gap jumps over 2 cm in stop 20: 24 (was 277).
- Whole tour: 3895 fully held frames; knees 0 deg; drawn against meant 95% 1 mm. The remaining apart-before-last-step
  frames are stop 20's hold its joints cannot reach, now held still instead of snapping.

## Game crash, 17:49:45 (0.6.2 with the SDK check)
- Access violation reading 0xFFFFFFFFFFFFFFFF at CrimsonDesert.exe+0x4CF17C4, on a game worker thread whose stack is
  the game's own code only (job worker 0x16C38BF -> 0x16A8ECF -> ... -> 0x1397D86 -> 0x4CF10B7 -> 0x4CF17C4). No FAPS or
  check-tool frame on it; FAPS's and the check's threads were idle in waits. (DMM crash_dumps, crash_2925d95d....dmp.)
- 24 s after the SDK check stopped its scene and two witches were let go; FAPS logged nothing in between.
- SDK scene calls are safe by design: stage::close() takes the scene lock and hands the scene to the game thread.
- Yesterday's dump (crash_bc4b2afe) is a different one: DXGI device removed (0x887A0005).
- Not tied to FAPS by this evidence, not ruled out either.

## Final pass, 0.6.2 (18:02-18:10)
- Hold tour, Crow holds HexeMarie: 4128 fully held frames; drawn within 1 mm (95%); knees 0 deg; stop 20 unreachable ->
  1 restart, then kept. Windows faded during play, Pause solid.
- SDK check with numpad 0 (18:04): witches dismissed by Witching Hour (DismissAll=NUM0) -> nearby found none.
- SDK check 1.2 on numpad . (18:08): 46 of 46 passed, TRIGGERED heard, witches stayed; game stable 85 s+ after.
