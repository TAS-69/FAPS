# SDK events

*For mod authors.*

## Two kinds of listener

| | `add_listener` | `add_event_listener` (SDK 2) |
| --- | --- | --- |
| Hears | The scene's six events, always | The events you choose in a mask, any of the thirteen |
| Callback | `(user, event, state)` | `(user, event, detail, state)` |
| Detail | - | Which hold or role, for the SDK 2 events |

Both are called on the game's thread, once per event, with nothing of F.A.P.S held, so any F.A.P.S call may be made from
them. Up to 64 of each. The same callback and `user` together are one listener; adding them again with
`add_event_listener` changes the mask.

```c
faps->add_event_listener(heard, NULL,
    FAPS_EVENT_BIT(FAPS_EVENT_WAITING) | FAPS_EVENT_BIT(FAPS_EVENT_TRIGGERED) |
    FAPS_EVENT_BIT(FAPS_EVENT_HOLD_BEGAN) | FAPS_EVENT_BIT(FAPS_EVENT_HOLD_ENDED));
```

## The events

| Event | Value | When | Detail |
| --- | --- | --- | --- |
| `FAPS_EVENT_OPENED` | 1 | A scene began | 0 |
| `FAPS_EVENT_SECTION` | 2 | It entered another section | 0 |
| `FAPS_EVENT_WAITING` | 3 | The section now waits for its trigger: show your own button | 0 |
| `FAPS_EVENT_TRIGGERED` | 4 | The trigger was pressed, by anyone (the key, a button, a mod): hide your button again | 0 |
| `FAPS_EVENT_FINISHED` | 5 | It played to its end | 0 |
| `FAPS_EVENT_CLOSED` | 6 | It was stopped or replaced | 0 |
| `FAPS_EVENT_HOLD_BEGAN` | 7 | A hold took hold | The hold's number: its pack's from 1, or an added hold's id |
| `FAPS_EVENT_HOLD_ENDED` | 8 | A hold let go | As above |
| `FAPS_EVENT_CUT` | 9 | A role's animation cut away and its body started again from it | The role, from 1 |
| `FAPS_EVENT_STUCK` | 10 | A role's holds could not close and its body started again | The role, from 1 |
| `FAPS_EVENT_CAMERA` | 11 | **SDK 3.** The view changed hands | Who has it now: `FAPS_CAMERA_GAME`, `_USER`, `_MMD`, `_SHOT`, `_MOD` or, from F.A.P.S 1.0.6, `_POV` (5): the player watches in first person, through a role's own eyes |
| `FAPS_EVENT_SHOT` | 12 | **SDK 3.** A placed shot began: the timeline's, or a cut to one | The shot, from 1 |
| `FAPS_EVENT_CAMERA_CUT` | 13 | **SDK 3.** The pack's MMD camera cut to another of its shots | The MMD frame it cut at (30 a second) |

Events 7 to 13 only go to listeners added with `add_event_listener` that chose them.

Note the numbering: hold numbers and roles in **details** count from 1, while roles in **calls** (`add_hold`,
`body_state`...) count from 0.

## The state

Every event comes with a `FapsState` describing the scene at that moment (see the
[reference](SDK-Reference#fapsstate)). For **CLOSED** it is the scene as it last was, with `open`, `playing`, `waiting`
and `pending` cleared.

## Order

Events are told once per game frame, in this order:

1. If the scene that was open has gone (stopped, or replaced by another): **its last events first** - a trigger
   pressed, holds letting go - described as it last was, then **CLOSED**.
2. If a new scene opened: **OPENED**.
3. What happened this frame: **TRIGGERED**, **HOLD_BEGAN**, **HOLD_ENDED**, **CUT**, **STUCK**, **CAMERA**, **SHOT**,
   **CAMERA_CUT**, in the order they happened, before the section they led to.
4. **SECTION**, when the section changed (or the scene just opened in one).
5. **WAITING**, when a section starts waiting.
6. **FINISHED**, when it played to its end.

So a trigger pressed in the same frame the scene was stopped still arrives, as **TRIGGERED** then **CLOSED**; and a
trigger that moves the scene on arrives as **TRIGGERED**, then **SECTION**, then perhaps **WAITING** again for the next
stage.

## Patterns

**Your own trigger button**: hide F.A.P.S's with `show_prompt("yourmod", 0)`; show yours on **WAITING** (with
`state->button` as its text); hide it on **TRIGGERED**, **FINISHED** and **CLOSED**; call `trigger()` when it is
pressed. See `own_trigger_button.c` in [SDK examples](SDK-Examples).

**React to a hold**: keep the id `add_hold` returned, and act on **HOLD_BEGAN** with that detail. See `live_hold.c`.

**Keep your own state tidy**: on **CLOSED**, forget hold and expression ids you were keeping; they end with the scene.
