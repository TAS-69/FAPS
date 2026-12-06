# Carried objects

*Simple at the top, every detail below.*

Characters in Crimson Desert carry things on bones of their skeleton: a sword sheathed on a hip, a shield on the back,
whatever a hand is holding. F.A.P.S can put any of those somewhere else for a while: a sword drawn to a hand, a
shield taken onto an arm, a weapon handed from one character to another, something held against the chest. It moves the
bone the object hangs on, so the object goes with it, and it follows the bodies as they move.

## The short version

1. In the Studio, select the character and put the playhead where it should start.
2. Press **+ Object**. It takes the sword on the character's left hip to their right hand.
3. Play. Change **Object** and **Goes to** in its controls to choose what goes where.
4. To place it exactly, pause where it shows and press **Left**, **Right**, **Up**, **Nearer**, **Turn left**... in its
   controls: it moves and turns as you see it, whichever way that hand or part is turned.

## What can be carried

F.A.P.S knows the game's carrying bones. What each character actually has on them depends on what they carry, so try
them: an empty one moves nothing.

| Object | Where it sits | On the player with sword and shield |
| --- | --- | --- |
| **Right hand's grip** | In the right hand | What the right hand holds: a drawn weapon, a tool |
| **Left hand's grip** | In the left hand | What the left hand holds |
| **Left hip (the right hand's)** | On the left hip | **His sword**, sheathed where the right hand draws it |
| **Upper back** | High on the back | **His shield** |
| **Back (the right hand's)**, **Back (the left hand's)** | Across the back | Empty |
| **Right hip (the left hand's)** | On the right hip | Empty |
| **Middle of the back**, **Lower back**, **Back of the waist** | Along the back | Empty |
| **Front of the chest** | In front of the chest | Empty |
| **Left side** | At the left side | Empty |

Other weapons, and other characters, hang things on the bones the player leaves empty. To find where something is, put
each bone in turn on someone else's **Right hand's grip** and pause the scene: whatever it carries shows in their hand.

## Where it goes

**Goes to** is a character - the same one or anyone else in the pack - and a place on them:

- **Where things are carried**: the same list. A hand's **grip** holds the object exactly as the game holds a drawn
  weapon; a carrying bone hangs it there as it would hang its own. So "Back (the right hand's)" to "Right hand's grip"
  draws a sword, and the reverse sheathes it; "Right hand's grip" to someone else's "Right hand's grip" hands it over.
- **Parts of the body**: the [32 body spots](Holds#the-32-spots). The object is put on that part and turns with it.

## Controls

| Control | What it does |
| --- | --- |
| **Carried by** | Whose object it is |
| **Object** | Which carrying bone (see above) |
| **Goes to**, **on** | Whose part, and which: a carrying bone or a body spot |
| **Move X**, **Y**, **Z** | Metres from there, in that part's own axes |
| **Turn yaw**, **pitch**, **roll** | Degrees, turned about that part's own axes |
| **Size** | How big it is drawn: 1 as the game draws it, 0.1 to 5 |
| **Reset** | Back to where the part holds it, unturned, at its own size |
| **Move as you see it**: **Left**, **Right**, **Up**, **Down**, **Nearer**, **Farther**, **by** | Moves it that way as the camera sees it, by that many metres a press. Held, a button keeps going |
| **Turn as you see it**: **Turn left**, **Turn right**, **Tip toward**, **Tip away**, **Roll left**, **Roll right**, **by** | Turns it about its own place as the camera sees it, by that many degrees a press |
| **Starts**, **Lasts** | Its block on the **Objects** row |
| **Blend in**, **out** | Seconds it takes to move there and back. 0 jumps |
| **Label** | Shown on the block; empty shows what goes where |

Each part has its own axes (the game's bones are not all turned the same way), so **Move X** to **roll** go different
ways on different parts. The buttons that move and turn it as you see it do not care: pause the scene where it shows
(with the free camera on), look at it from where you like, and press them until it sits right. They change the same
numbers, so undo takes them back. With a grip or a carrying bone and nothing moved or turned, it already sits as the
game would put it.

When the block ends, the object goes back to where it hangs, over **Blend out**.

## From place to place

Blocks of the same object that follow one another carry it on: each later block moves it from where the earlier ones
have it, over its **Blend in**, rather than from where it hangs. So a sword can go from the hip to one hand, then on to
the other hand, then into someone else's: one block for each, each starting a little before the one before it ends.

## Good to know

- Only characters in the scene carry and receive objects.
- An object follows its bone, so it moves with the scene's animation and holds. The game's own idea of what the
  character holds does not change: when the scene ends, everything is where it was.
- Objects work on the game's player skeletons and every character built on them. A character whose skeleton has no such
  bone is left alone.

## For mod authors

`attach_object`, `release_object`, `release_objects`, `carry_count` and `carry_name` do the same while a scene plays
(see [SDK reference: Carried objects](SDK-Reference#carried-objects)); a pack's `attachments` are in its
[pack.json](Packs#the-packjson-format).
