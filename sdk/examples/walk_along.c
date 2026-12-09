/* Walking hand in hand (SDK 4): the player keeps their keys and camera while F.A.P.S plays a pack on an NPC walking along
 * at their side, the player's hand in theirs. The whole thing, with a prompt on the game's interaction wheel, is my Hold
 * Hands example mod. Zero-Clause BSD.
 *
 * Build it into your own mod; FAPS.asi only has to be loaded. Call walk_along_init once, outside DllMain, then
 * walk_along_start and walk_along_stop from the game's thread (a frame listener of yours, say). The pack is one of yours
 * with one role, a walk that walks on the spot: F.A.P.S takes its travel out, and this file moves the partner. */
#include <windows.h>
#include <math.h>

#include "../include/faps.h"

static const FapsApi* faps;
static void* partner;
static uint32_t hand;

/* Each frame, before anyone is posed: a step for the partner toward half a metre to the player's left, facing the way the
 * player faces. A step is at most 0.6 m, so a partner left behind catches up over a few frames; the height is the game's. */
static void FAPS_CALL frame(void* user, float seconds) {
    float me[3], them[3], to[3], yaw, dx, dz, apart;
    (void)user;
    (void)seconds;
    if (!partner || !faps->character_place(faps->player(), me, &yaw) || !faps->character_place(partner, them, NULL)) return;
    /* Facing (-sin, 0, -cos), so their right is (cos, 0, -sin): the left is the other way. */
    to[0] = me[0] - .5f * cosf(yaw);
    to[1] = them[1];
    to[2] = me[2] + .5f * sinf(yaw);
    dx = to[0] - them[0];
    dz = to[2] - them[2];
    apart = sqrtf(dx * dx + dz * dz);
    if (apart > .5f) {
        to[0] = them[0] + dx * .5f / apart;
        to[2] = them[2] + dz * .5f / apart;
    }
    faps->step_character(partner, to, yaw);  /* 0 now and then (not drawn this moment): the next frame steps */
}

int walk_along_init(void) {
    HMODULE module = GetModuleHandleW(L"FAPS.asi");
    Faps_GetApi_t get = module ? (Faps_GetApi_t)(void*)GetProcAddress(module, "Faps_GetApi") : NULL;
    faps = get ? get(FAPS_VERSION) : NULL;
    /* F.A.P.S before 1.0.4 has no SDK 4: its table is shorter. */
    return faps && faps->size >= sizeof(FapsApi);
}

/* Takes `npc`'s hand and walks along with them, playing `pack` on them. 1 when it starts. */
int walk_along_start(void* npc, const char* pack) {
    FapsPlayOptions options;
    void* actors[1];
    if (!faps || partner) return 0;
    /* Never a child, and only someone F.A.P.S has drawn and measured: -1 means ask again in a moment. */
    if (faps->castable(npc) != 1) return 0;
    actors[0] = npc;
    options.size = sizeof options;
    options.flags = FAPS_PLAY_PLAYER_FREE | FAPS_PLAY_WALK_ALONG;
    if (!faps->play_pack_ex(pack, actors, 1, &options)) return 0;
    partner = npc;
    /* Their right hand in the player's left, the player's arm reaching too, till let go. */
    hand = faps->hold_character(0, "r_hand", faps->player(), "l_hand", .4f, 0.f, 1.f, FAPS_HOLD_REACH);
    faps->add_frame_listener(frame, NULL);
    return 1;
}

/* Lets go: the hands part, the scene ends, and the partner stays where they stand, the game's again. */
void walk_along_stop(void) {
    if (!partner) return;
    faps->remove_frame_listener(frame, NULL);
    if (hand) faps->release_hold(hand, .3f);
    faps->stop();
    partner = NULL;
    hand = 0;
}
