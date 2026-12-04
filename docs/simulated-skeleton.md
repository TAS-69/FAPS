# The simulated skeleton

FAPS poses characters on a skeleton of its own, simulated apart from the game. Animations, holds, gravity and joint
limits all act on it; the game's skeleton only copies it. This replaces solving holds on the game's pose.

## What it is

One **simulated body** per character in the scene (up to eight). Each has the standard joints - hips, three spine joints,
neck, head, collarbones, upper arms, forearms, hands, thighs, shins, feet, toes - at that character's own bone lengths,
measured from the game. Fingers ride their hands and close around what a hand holds.

A body's pose is a short list of numbers:

- where its hips are, and how its hips are turned (the whole body's place and turn);
- for each joint, how it is turned against the joint above it, written so a joint's range is a range of those numbers:
  - **ball joints** (hips, shoulders, spine, neck, wrists, ankles, collarbones): a *swing* - which way and how far the bone
    leans - and a *twist* about the bone itself;
  - **hinges** (knees, elbows, toes): one angle.

Its velocity is kept between frames, so a moving body carries on moving and swings.

## Limits are hard

Every joint has a range: how far a hip swings forward, back and to each side, how far it rotates, how far a knee folds
(never backward or sideways), how far a wrist bends. Movement the **holds** cause can never leave that range: after each
step of the solve every joint's numbers are clamped into it, so a joint past its limit cannot exist.

Movement the **animation** asks for is not limited: an animation that bends further than the range keeps its bend, and
the range for holds starts from there.

## Each frame

1. Each character's animation is fitted to its body as now: that gives each simulated body its **animation pose**.
2. Characters joined by holds - directly, or through a chain of holds (A holds B, B holds C) - are solved **together, as
   one group**, any number of them. Characters held by nobody and holding nobody simply take their animation pose.
3. For each group, one solve finds the pose of every body in it that best agrees with:
   - **the holds, as pins**. Where each part is held is fixed as the hold begins:
     - a hand that holds a hand, wrist, forearm, arm, foot, ankle, calf, knee, thigh, head or neck takes hold as a hand
       would - palm onto it, fingers round it - and the held part sits in the hand at one place and one turn for the
       whole hold. The holder's wrist keeps the turn it took to grip, on top of its animation;
     - anything else (a hand on a breast or a back, a knee on a thigh) keeps the two parts' surfaces touching, on the
       side they met, the held part free to turn about its middle;
     - a held spot is held exactly where it is on the body, however the joints around it turn (a chest spot lies
       between the chest and neck joints, and is held there).

     Pins weigh far more than anything else, and the last step of each frame closes whatever is left exactly - moving
     the held body as a whole, and turning it about the held point when one gripping hold alone holds it: **a hold never
     separates and the held part never turns in the hand**;
   - **each body's animation**, joint by joint, with a weight that is its *authority*:
     - the holder leads: a body that holds and is not held keeps exactly to its animation. Only the wrists it holds with
       give (each hand and its forearm's twist), when what they hold cannot turn as far as the hand does - and, holding a
       body held twice, the arms, when that body cannot meet both holds by itself;
     - on the held body, from the pivot to the hold - the hip of a held foot, ankle, knee or thigh; the shoulder of a held
       hand, wrist or arm; the neck of a held head - the hold has the limb: little animation authority there. Where the
       body is and how it turns is a quarter the animation's, as far as it is held;
     - its other limbs keep their animation;
   - **weight and the floor**: a body's weight rests on the floor through whatever its animation stands, sits, kneels or
     lies on. While it does, its animation places it. As the holds lift it off (its lowest part rising over where the
     animation has it), its weight goes over to the holds, no faster than over two thirds of a second;
   - **gravity**: what is off the floor is pulled down. A body lifted by an ankle hangs below it, upside down, its trunk
     folding at the hip as far as the hip goes; its free leg and arms fall toward the floor as far as their joints let
     them, still moving with their animation;
   - **inertia**: each body off the floor keeps its velocity from the frame before, so a held body swings when the holder
     moves and settles under the hold;
   - **a living body, not a rag doll**: joints stiffen toward the ends of their ranges; turning away from the animation
     is damped (moving with it is not); a body off the floor swings as a whole, damped; a body standing on its animation
     and pulled from it drifts back to it over a moment; what comes down onto the floor slows as it nears it and does not
     skate along it;
   - **the floor**: no part goes below it;
   - **one another**: bodies' trunks keep their depth apart (or as close as their animations have them).
4. The pose of every simulated body is written to its character exactly (see below).

Holds come in by moving the held part from where its own animation has it to the hand, as the hold's blend-in says.
They let go by holding less and less firmly: a body lifted and let go falls; one standing goes back to its animation.
A body let go stays simulated on its own - falling till the floor has it, then coming back to its animation - till it is
within a centimetre of its animation (three seconds at most); then the animation has it again.

While a held body is dragged from where its animation stands it, its animation is brought over (as far as the hold's
spacing allows), so its own feet come to stand under it; let go, it goes back.

## The game's skeleton follows it exactly

Every standard joint of the game's skeleton is written to sit where the simulated body has it - turn and place - at the
last step before the game draws the character, so nothing the game does (its own animation, its foot and hand reaching,
its AI moving the character) can move them. The game's own helper bones (twists, muscles) and body physics (hair,
cloth, breasts) follow from the simulated pose as they would from any animation.

## The solve

A damped least-squares solve (Levenberg-Marquardt) over every number of every body in the group, up to six iterations a
frame, starting from the frame before, no number moving more than 0.12 in one step. Joint numbers are clamped to their
ranges after every iteration, and numbers held at a limit are left out of the next step so the rest of the body moves
instead. A holder and the body they hold have about 65 numbers between them (the holder's are only its giving wrists);
the solve takes about a millisecond.

Settings > Holds and bodies > Simulated skeletons off (`[Simulation] On=0`) goes back to solving holds on the fitted
pose itself.

## Faces

Expressions (Studio's face lanes) are added onto each character's face as the game draws it; they do not touch the
simulated skeleton.

## Diagnostics

`[seq]` and `[limbs]` lines in `FAPS.log` give every frame: each hold's share and gap, each limb's range used, bend,
sideways bend and twist against its animation. `[sim]` lines add, for each group: its holds, how far apart they were
before the last exact step, how far a gripping hold turned, how much the joint limits clamped, the solve's iterations and
time; for each body whether it leads, its support (how much of it is on the floor) and how far its hips are from its
animation; and each gripping hold's turn against how it began, on the simulated bodies and on the skeletons that are
drawn. `[sim] hold N begins` says how each hold took hold.
