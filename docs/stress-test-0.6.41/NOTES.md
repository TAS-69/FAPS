# FAPS 0.6.40 to 0.6.43: gear, casting and MMD stress test (2026-12-05)

Crimson Desert build 6b0d18e9, 3440x1440 HDR, with Item Hider, Witching Hour, BodyPhysics, Instant Surgery, Hex Appeal,
Kliffhanger and others loaded. Screenshots are the game window alone, HDR mapped to SDR (half size).

## Results

| Area | Result |
| --- | --- |
| Back-mounted gear, Kliff (tower shield, bow, arrows, quiver) | The guard routes all 14 of the game's calls to its part switch (found by signature, offline check too). On the first frame of every scene the game tried to show all four again; each was left out. No per-frame fallback fired. Frame-by-frame scan of 145 s of recordings around his back: no flash at all (01, 02) |
| Back-mounted gear, Damiane (pistol, shield) and an NPC's crutch | Same: held back on the first frame, never drawn (03, 04) |
| Put back after Stop | Everything back on, gear on the back again, `FAPS\Put back.txt` empty, every run |
| Casting by body | Damiane takes the woman's part; with **Plays: Men's parts** she takes the man's, and back again live when set to **Their body decides**. Female Kliff (a mod that gives him the woman's body, `phw`, 462 bones) is read as a woman and cast in the woman's part (0.6.43, 05) |
| Item Hider mounted | No interference: hidden items stay hidden, nothing extra shown |
| MMD dance pack (PFoxBee) on female Kliff and Lysella | Played with faces and camera until the crash below |
| MMD offline stress (new suite in every build) | 5-minute dance, 94,212 truncations, 3,000 corruptions, 10 hostile files, 14 VPD layouts: no crash, no non-finite pose, every refusal has a reason |

## Found and fixed

1. **Back-mounted gear flashing** (0.6.40): the per-frame check let a re-shown part be drawn for a frame or more. The
   game's own part switch calls are now routed while a scene holds parts; a change against a held part is left out.
2. **Wrong part for the player** (0.6.42): parts were filled in pack order, the player first, so Kliff played "her" in
   a pack whose first part was hers. Parts now carry whose they are (explicit, from importers, or from names); casting
   goes by the drawn body, with a per-character override in the Body panel.
3. **Cast decided before a body was seen** (0.6.43): the first second after opening, bodies are not known yet, and a
   tie later kept the early choice (female Kliff cast as "him"). Parts filled automatically are handed out again when a
   body becomes known.
4. MMD messages: an all-at-rest pose says so; an empty file says it is empty; VPD names read in either encoding.

## Loop wraps

One-frame pops at two loop wraps in the recording (06: the middle frame of each row). Offline, the same pack played
through with Next presses shows no jump at any wrap, and the clips start apart and end close together; most likely the
game's motion blur over the wrap's own jump. The real roughness offline is at stage changes (Kiss to Doggy: up to
0.5 m between two frames for a few frames), the known large-pose-change issue.

## Game crash, 22:05:44 (0.6.43, open)

Access violation reading 0xFFFFFFFFFFFFFFFF at CrimsonDesert.exe+0x4CF17C4, 16 s into an MMD scene. The same stack as
0.6.0's and 0.6.33's crashes, frame for frame (job worker 0x16C38BF -> 0x16A8ECF -> ... -> 0x1397D86 -> 0x4CF10B7 ->
0x4CF17C4): the game's allocator freeing a garbage pointer, heap corrupted earlier. F.A.P.S's two threads were idle in
waits; no mod on the faulting stack. Minidump: `%LOCALAPPDATA%\Pearl Abyss\DumpCache\reports\513b476d-....dmp`.

All three came 16-35 s after F.A.P.S held or let go of an NPC (and moved her to her mark or home).

### Chased further (0.6.44)

- **Not the AI event.** The send matches 67 of the game's own (slot 0x190: result, event, null); the event is 0xB2 bytes
  of plain fields; and a diagnostic build shows the handler (game+0xA77320) writes one 8-byte status (0xC1) into the
  result and nothing that points back at F.A.P.S's stack.
- **What the damage is.** 0xFFFFFFFFFFFFFFFF is how Windows reports a non-canonical address: the allocator's free-list
  head held 0xB6CE300035400000 when it handed out a 4 KB block (a job growing an array of 64-byte entries). Read as two
  floats that is 7.2e-7 and -6.1e-6. The 0.6.33 crash (another stack, the game freeing a pointer) had
  0xB9A8000043F71687: the floats 494.18 and -0.00032. Both times float data sat where the allocator keeps its links, so
  something wrote floats into memory after it had been freed. The dumps do not hold the heap, so not who.
- **What F.A.P.S writes into game objects** at the moments the crashes follow: an NPC's position and turn, into her
  scene node's physics body and transform sync (scene start: to her mark; scene end: home). Those objects were found
  through pointers and checked only by the position they hold - which a freed object still reads as, since freeing
  overwrites only its first 8 bytes. 0.6.44 checks each object's class table (its first 8 bytes) as well before writing,
  and the AI component before calling it; all three body objects have one, so the check is live.
- The game's own log for 22:05 also has a missing cloth-physics file for the woman's version of Kliff's boots
  (`ha_phw_00_foot_00_0160.hkx`) on the crashing thread two minutes earlier: a side effect of the female-Kliff mod,
  not in the other two crash logs.
