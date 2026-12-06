# FAPS 0.6.11 to 0.6.13: MMD in-game test, second round (2026-12-05)

Crimson Desert 2.06.01 (build 6b0d18e9), 3440x1440 HDR, installed through DMM's Install ASI Mod. MMD files from the
user's MMD folder, imported in game with Play > Import animation; cast on the player and on the companion beside him
("Modesty Witch Store", phw skeleton). Pictures are the game window alone from its HDR frame (tools\hdrshot), and the
interface drawn offline by tests\ui_preview at the game's size.

## Results

| Area | Result |
| --- | --- |
| Hand and finger grips (Favorite Dress) | Natural fists where the dance grips, open hands elsewhere |
| Waist cancel | Offline exact (legs keep their own way under a turned waist). In game the player's shield and cape hide the hips, so no clear picture |
| A VPD pose (右手グー, a right-hand fist) | Imports and plays: a 5 s pose, the hand posed, the rest of the body in MMD's own standing stance |
| Japanese file names (0.6.11) | The four poses had come out of a zip garbled ("ëEÄΦâOü[.vpd"); the pack was named that way |
| Japanese file names (0.6.12) | The same pose comes in as 右手グー, drawn in Japanese in the Play window; offline, Japanese, Chinese and Korean pack names all draw (01) |
| A duet with its music (0.6.12) | E1.vmd and E2.vmd picked together, **Together, in sync**: one pack, the player and the companion dancing side by side, "E1.vmd took cam.vmd and Innocently Annoying.wav from its folder" (02) |
| The song in the pack | On the Sound lane from 0 with **Keeps the time** on; decoded in game (the pack's length came from it). In time with the dancing (the user, listening) |
| MMD camera on the duet | Films the player through the dance: close-ups, the reach towards the camera, both dancers in the wide shots |
| Studio: Camera lane | The camera's block, 0 to 20.9 s |
| Studio: the song's **Offset** (frames) | +15 gives Starts 0.50 s; -30 gives Starts 0 and From 1.00 s; 0 puts it back |
| Settings: **MMD cameras direct the free camera** | Ticking it in Settings or in the Play window ticks the other; **Game's field of view** shows 45 degrees |
| 0.6.13 | The same two files make "Innocently Annoying - PFoxBee", 0:21.0 long: named after their folder, the song ending with the dance; it plays as before |

## Found and fixed

1. **Garbled Japanese names.** MMD files are mostly named in Japanese, and a zip that does not mark its names as
   Unicode, unpacked on a Windows set to English, turns each Japanese character into two Western ones (右手グー became
   ëEÄΦâOü[). Such names are now read back through the DOS and Windows code pages they went through (437, 850, 1252)
   as Shift-JIS, and kept only when the result is plainly Japanese: kana in it, two Japanese characters or more, and
   most of the name. Western names with accents (Château, Señora, Größe) are kept as they are.
2. **No Japanese in the interface.** The interface's font (Segoe UI) has no Japanese, Chinese or Korean, so such names
   would have been boxes. The characters names use are now merged in from Windows' own fonts (Yu Gothic, then Malgun
   Gothic for Korean, then Microsoft YaHei for Chinese characters the Japanese font lacks), only those characters, so
   the font atlas stays small; a name with new ones rebuilds the fonts before the next frame.
3. **MMD music (asked for in this round).** A dance picked alone now takes the one song beside it; Import animation
   takes music files too, so a song can be picked with its dance. The song goes on the Sound lane at 0, where MMD
   starts a dance's music, with **Keeps the time** on, so the dance, its faces and its camera follow the song frame by
   frame. The Studio's sound controls gained **Offset**, in MMD frames, for songs that start later or earlier.
4. **A song longer than its dance (0.6.13).** This duet's song is the whole 85 s track behind a 21 s dance, so the
   pack ran 1:25 with the dancers standing still after 0:21. MMD stops playing at a dance's last frame, music and all;
   the song now ends with the dance, its faces and its camera, and its block can still be drawn out in the Studio.
5. **A duet named "E1" (0.6.13).** Dancers imported together from one folder now make a pack named after the folder.

## Not a FAPS problem

- The Studio looked as if the duet's second dancer and camera were missing: the mouse wheel over the lanes zooms
  around the pointer, and the test had left the timeline zoomed right in at 1:22 to 1:26, past both blocks. The
  wheel over the lane names scrolls up and down.

## Open

- A hand-only pose (these four VPDs pose only the fingers) plays on a body standing in MMD's own stance. Laid over
  another animation, as MMD lays a hand pose over a dance, would be more use; F.A.P.S has no such layer yet.
- The game's own field of view cannot be set yet, so MMD's narrow lenses are matched by moving the camera.
- The first click on the F.A.P.S window right after opening it is sometimes not taken; a second click works.
