# SDK examples

*For mod authors.* Five complete examples come in the separate SDK download (`FAPS-SDK-1.0.6.zip`) and the main download's `SDK` folder (and
[in the repository](https://github.com/TAS-69/FAPS/tree/main/sdk/examples)). Build them into your own ASI. All are
Zero-Clause BSD: copy them freely.

## register_action.c: an action of your own on every timeline

Offers **Dim the lights** in the Studio's **+ Action** list, under a group called Example, taking a value called
Brightness. When a scene reaches it, your callback runs with the value the pack's author typed; when the scene ends, it
runs again with `undo` set (if the author left **Put back after** on).

```c
static void FAPS_CALL dim_lights(void* user, void* actor, const char* value, const char* extra, int undo) {
    if (undo) { /* put the lights back */ }
    else { /* dim them to `value` */ }
}

api->register_action("example.lights", "Dim the lights", "Example", "Brightness", dim_lights, 0);
```

Use a permanent id with your mod's name in front: packs remember actions by it. Packs using your action still load for
players without your mod; the action is simply not done.

## own_trigger_button.c: your own Next button

For a mod with its own interface: F.A.P.S's on-screen button is hidden, and your button appears when a section waits.

```c
static void FAPS_CALL heard(void* user, uint32_t event, const FapsState* state) {
    if (event == FAPS_EVENT_WAITING) show_my_button(state->button);   /* "Go on" */
    else if (event == FAPS_EVENT_TRIGGERED || event == FAPS_EVENT_FINISHED || event == FAPS_EVENT_CLOSED)
        hide_my_button();
}

faps->show_prompt("example", 0);   /* ours replaces FAPS's on-screen button */
faps->add_listener(heard, 0);
/* ... when your button is pressed: */
faps->trigger();
```

F.A.P.S's key (numpad +) and its windows keep working alongside yours. Call `show_prompt("example", 1)` when your mod no
longer shows its button.

## live_hold.c: holds and faces while a scene plays (SDK 2)

With a two-role scene open: role 0's right hand takes role 1's left wrist, and when it has hold of her, she looks
worried for three seconds. Bodies respond a little faster for this scene, without changing the player's saved setting.

```c
faps->add_event_listener(heard, NULL, FAPS_EVENT_BIT(FAPS_EVENT_HOLD_BEGAN) | FAPS_EVENT_BIT(FAPS_EVENT_HOLD_ENDED));

if (faps->get_setting("Simulation.Speed", &speed)) faps->set_setting("Simulation.Speed", speed * 1.25, 0);

wrist = faps->add_hold(0, "r_hand", 1, "l_wrist", .5f, 0.f, 1.f);

/* in heard(), on FAPS_EVENT_HOLD_BEGAN with detail == wrist: */
faps->add_expression(1, "worry", .8f, .4f, 3.f, .6f, 0);

/* later: */
faps->release_hold(wrist, .33f);
faps->clear_expressions(-1, .5f);
```

It also lists every setting with `setting_count` and `setting_info`, for building your own menu.

## follow_camera.c: a camera of your own (SDK 3)

While a scene plays, the view follows the player from three metres behind and a metre and a half up, looking at their
head and trailing a little, as someone holding the camera would. Whenever a stage waits for its trigger it cuts to the
pack's shot named **Close-up**, if the pack has one. The player moving or looking still takes the camera, as always, and
it comes back once they leave it still.

```c
FapsCameraRig rig = {sizeof rig};
rig.eye.actor = faps->player();
rig.eye.spot = "feet";
rig.eye.offset[1] = 1.5f;  /* up */
rig.eye.offset[2] = 3.f;   /* back: behind them */
rig.target.actor = faps->player();
rig.target.spot = "head";
rig.glide = 1.f;
rig.lag = .3f;
faps->set_camera(&rig);                 /* on FAPS_EVENT_OPENED */

faps->cut_to_shot("Close-up", 0.f);     /* on FAPS_EVENT_WAITING */

faps->release_camera(0.f);              /* on FAPS_EVENT_CLOSED or FAPS_EVENT_FINISHED */
```

It checks `faps->size` first, so on an older F.A.P.S, whose table ends before the camera calls, it simply does nothing.

## walk_along.c: hand in hand (SDK 4)

The player takes an NPC's hand and they walk along together, and the player is still just playing: their keys, mouse,
camera and HUD stay the game's. F.A.P.S plays one of your packs on the NPC (a walk that walks on the spot), draws them
where the game has them, and the player's arm reaches back for the hand. Your mod moves the NPC, one short step a frame.

```c
FapsPlayOptions options = {sizeof options, FAPS_PLAY_PLAYER_FREE | FAPS_PLAY_WALK_ALONG};
if (faps->castable(npc) == 1 && faps->play_pack_ex("My walk", &npc, 1, &options)) {
    /* their right hand in the player's left, the player's arm reaching too, till let go */
    hand = faps->hold_character(0, "r_hand", faps->player(), "l_hand", .4f, 0.f, 1.f, FAPS_HOLD_REACH);
    faps->add_frame_listener(frame, NULL);
}

/* frame(): half a metre to the player's left, at most 0.6 m a step; the height is the game's */
faps->step_character(npc, to, yaw);

/* letting go */
faps->release_hold(hand, .3f);
faps->stop();
```

`castable` never says yes to a child. It knows everybody in the game's own files at once, and says -1 of anyone else (a
character another mod makes up as the game runs) until F.A.P.S has seen and measured them: ask again a moment later. For
somebody very small it can take some ten seconds.
Asking keeps a scene from starting without its partner. It isn't what keeps children out: F.A.P.S leaves them out of
every scene itself, whether your mod asked or not.
A step is refused (0) for someone the game didn't draw just now, so a partner flickering out of sight simply waits a
frame. My Hold Hands example mod is the whole thing, with a prompt on the game's interaction wheel.

## Recipes

### Play a pack on the player and the nearest character

```c
FapsCharacter people[8];
uint32_t count = faps->nearby(25.f, people, 8);   /* the player first */
if (count >= 2) {
    void* cast[2] = { people[0].actor, people[1].actor };
    faps->play_pack("Studio test duet", cast, 2);
}
```

### Do F.A.P.S's outfit actions with your own transmog

```c
static int FAPS_CALL my_hide(void* user, void* actor, const char* action, const char* value,
                             const char* extra, int undo) {
    if (!i_can_handle(actor)) return 0;          /* FAPS asks the next one */
    my_transmog_hide(actor, undo ? 0 : atoi(value));
    return 1;                                    /* taken */
}
faps->register_handler("outfit.hide", my_hide, NULL);
```

### Build a pack from code

```c
char id[64];
if (faps->new_pack("My generated scene", id, sizeof id)) {
    /* From your own thread: these read files. */
    faps->add_animation(id, "C:\\anims\\lead.fbx", 0, 0.f);
    faps->add_animation(id, "C:\\anims\\partner.fbx", 1, 0.f);
    faps->find_holds(id);
}
```

### Change a pack's JSON

```c
uint32_t need = faps->get_pack_json(id, NULL, 0);
char* json = malloc(need);
faps->get_pack_json(id, json, need);
/* ... edit it, keeping the pack.json format ... */
faps->set_pack_json(id, json);
free(json);
```

### Set a character's body

```c
FapsBody body = { sizeof body, 1.3f, 1.f, 1.2f, 1.18f, 1.f, 1.1f };   /* the Fuller body preset */
faps->set_body(people[1].id, &body);
```

### Wait for a scene to finish

```c
static void FAPS_CALL heard(void* user, uint32_t event, const FapsState* state) {
    if (event == FAPS_EVENT_FINISHED) { /* it played to its end */ }
}
faps->add_listener(heard, NULL);
```

### From a script, without the table

```c
typedef int (__cdecl *Faps_Trigger_t)(void);
Faps_Trigger_t press = (Faps_Trigger_t)GetProcAddress(GetModuleHandleW(L"FAPS.asi"), "Faps_Trigger");
if (press) press();
```
