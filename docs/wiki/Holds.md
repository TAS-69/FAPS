# Holds

*Simple guide at the top, advanced below.*

A **hold** (a "lock" in the Studio) keeps two body parts together for a while: a hand on a wrist, palms together, both
hands on one wrist, a hand on a hip, a head on a shoulder, a foot on a calf. It works between any two characters of a
pack, whatever their heights and builds, because where the parts meet comes from each body's own sizes.

![A hold in game](images/06-holds.jpg)

## Simple: adding a hold

1. In the Studio, move the playhead to where the hold should begin and click **+ Lock**.
2. The controls read as a sentence: **Who** *[character]* **with** *[part]* **holds** *[character]* **by** *[part]*
   **and** *[who leads]*. For example: *Lead* with *Right hand* holds *Partner* by *Left wrist* and *the first leads,
   the second follows*.
3. On the **Locks** lane, drag the block to move it and its ends to set how long it lasts.
4. Press **Play**.

While the scene is open, the controls say **Holding: 2 mm apart** (green when the hold is closed, red when it is not)
or **Not holding at this moment**.

**Exact alignment** in the [Play window](Play-Window#exact-alignment) lets every hold of the pack go, so if nothing
holds, look there first. With **Loop smoothly**, a hold that runs from the pack's start to its end never lets go
between rounds.

### Or let F.A.P.S find them

Got a duet where hands already rest on the partner? **Find holds** looks through the pack's animations for hands and
feet resting on a partner and adds a lock for each one, so they keep resting there whatever the bodies.

## The 32 spots

Any of these, on either character:

| | | | |
| --- | --- | --- | --- |
| Head | Neck | Chest | Belly |
| Left breast | Right breast | Hips | Back |
| Left buttock | Right buttock | Left shoulder | Right shoulder |
| Left upper arm | Right upper arm | Left elbow | Right elbow |
| Left forearm | Right forearm | Left wrist | Right wrist |
| Left hand | Right hand | Left thigh | Right thigh |
| Left knee | Right knee | Left calf | Right calf |
| Left ankle | Right ankle | Left foot | Right foot |

Their ids, for the SDK and `pack.json`: `head`, `neck`, `chest`, `l_breast`, `r_breast`, `belly`, `hips`, `back`,
`l_buttock`, `r_buttock`, `l_shoulder`, `r_shoulder`, `l_upper_arm`, `r_upper_arm`, `l_elbow`, `r_elbow`,
`l_forearm`, `r_forearm`, `l_wrist`, `r_wrist`, `l_hand`, `r_hand`, `l_thigh`, `r_thigh`, `l_knee`, `r_knee`, `l_calf`,
`r_calf`, `l_ankle`, `r_ankle`, `l_foot`, `r_foot`.

## Advanced: every control

| Control | Range | What it does |
| --- | --- | --- |
| **Who ... with** | role, spot | The first character and their part (usually the holding hand) |
| **holds ... by** | role, spot | The second character and their part (what is held) |
| **and** | four choices | Who leads (below) |
| **Starts** / **Lasts** | seconds | When the hold is on |
| **Blend in** / **out** | 0 to 10 s | How long it takes to take hold and to let go (defaults 0.3 s) |
| **Strength** | 0 to 1 | How firmly it holds. 1: exactly |
| **Body gives** | 0 to 1 | Once the held arm or leg reaches the end of its range, how much the rest of the body goes with it (below) |
| **Gap** | -100 to 500 mm | Space left between the two surfaces. 0 touches, more hovers, less presses in |
| **Spacing up to** | 0 to 3 m | How far the scene may move a character so the parts can meet when an arm or leg is too short. 0 keeps everyone where the pack puts them. Default 0.5 m |
| **Nudge left / up / forward** | -1 to 1 m | Moves where they meet by hand, seen from the second character |
| **Label** | text | Shown on the block. Empty: a short description of the hold |

### Who leads

| Choice | What happens |
| --- | --- |
| **the first leads, the second follows** | The usual one. The second character's part goes wherever the first's goes, every moment: a held wrist, and the arm it belongs to, goes with the hand instead of where its own animation would put it |
| **the second leads, the first follows** | The other way round |
| **they meet half way** | Both move toward each other |
| **neither moves, only spacing** | Nobody's limbs are taken over; only the characters' places are moved (within **Spacing up to**) so the parts meet |

The one who follows has that part of their body taken over. The leader keeps their animation: only the wrists they hold
with give a little, when what they hold cannot turn as far as the hand.

### How a hold behaves

These are what [the simulated skeleton](Simulated-Skeleton) does with every hold:

- **A grip is a grip.** A hand holding a wrist, arm, ankle, leg, neck or hand turns its palm to it and closes its fingers
  round it, and the part is pinned there, at one place and one turn for the whole hold. A held foot or hand goes with
  its shin or forearm. A hand on a chest, back or hip rests on the surface where it met it.
- **Joints have real limits.** A held arm or leg moves only as far as its joint does: a hip barely goes back, a shoulder
  hardly at all behind, and each stiffens toward the end of its range. Movement the hold causes can never take a joint
  past it. (The animation's own movement is never limited.)
- **Then the body gives.** Past that, the rest of the body gives way as much as **Body gives** says: the collarbone and
  back for an arm; for someone lying down, the lower back most, then the upper back, hips lifting and the chest staying
  where it lies. Lift a face-down character's ankle over them and their back arches.
- **A hold is a link.** The two parts cannot come apart. When the follower can go no further, the leader's hand stays
  with them: their arm comes back, then their back bends. A lifted ankle stops where the body stops, still in the hand.
- **Weight and gravity.** What a hold lifts off the floor is pulled down and hangs from the hold. A body lifted by an
  ankle hangs below it, folding at the hip as far as the hip goes, its free limbs falling as far as their joints let
  them.
- **Too short?** Only if a limb cannot reach even straight does the follower's whole body come the rest of the way,
  no further than **Spacing up to**.
- **Letting go.** A hold lets go by holding less and less firmly over **Blend out**. A lifted body falls; a standing one
  goes back to its animation. It stays simulated for up to three seconds (**Let go: simulated for** in
  [Settings](Settings)) until it is back on its animation.
- **Unreachable holds.** If a hold cannot close within someone's joints at all, F.A.P.S starts that body again from its
  animation once, then keeps the closest pose it can reach and says so in `FAPS.log`, rather than jittering.

### How close is close?

In the 1.0 testing on Crimson Desert 2.06.01, a full tour of standing, sitting, kneeling, bent-over and lying holds
kept fully-held parts within 5 mm of each other on all but one or two frames out of about 4,000, grips turned by under 3
degrees, knees never bent sideways or backwards, and the drawn skeletons sat within 1 to 2 mm of the simulated ones. See
the [stress test notes](https://github.com/TAS-69/FAPS/blob/main/docs/stress-test-0.6.0/NOTES.md).

## Tuning

- Holds feel too floaty or too stiff: **Response speed** and the damping sliders in [Settings](Settings#holds-and-bodies).
- A joint goes further than looks right, or not far enough: [Rotation limits](Advanced-Settings#rotation-limits).
- Hands sink into a fuller body: [Bodies](Bodies).
- A hold "snaps" in: a longer **Blend in**, or a different **Holds come and go** curve in
  [Easing and blending](Advanced-Settings#easing-and-blending).

## For other mods

Holds can be added to the scene playing, between any of its roles, with `add_hold` and taken off with `release_hold` or
`release_holds`. `hold_info` reports every hold, the pack's too, with how far on it is and its gap now. Listeners hear
**HOLD_BEGAN**, **HOLD_ENDED** and **STUCK**. See the [SDK reference](SDK-Reference#holds-live) and `live_hold.c`.
