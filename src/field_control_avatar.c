#include "global.h"
#include "battle_setup.h"
#include "bike.h"
#include "coord_event_weather.h"
#include "daycare.h"
#include "faraway_island.h"
#include "event_data.h"
#include "event_object_movement.h"
#include "event_scripts.h"
#include "fieldmap.h"
#include "field_control_avatar.h"
#include "field_player_avatar.h"
#include "field_poison.h"
#include "field_screen_effect.h"
#include "field_specials.h"
#include "fldeff_misc.h"
#include "item_menu.h"
#include "link.h"
#include "match_call.h"
#include "metatile_behavior.h"
#include "overworld.h"
#include "pokemon.h"
#include "safari_zone.h"
#include "script.h"
#include "secret_base.h"
#include "sound.h"
#include "start_menu.h"
#include "trainer_see.h"
#include "trainer_hill.h"
#include "wild_encounter.h"
#include "constants/event_bg.h"
#include "constants/event_objects.h"
#include "constants/field_poison.h"
#include "constants/map_types.h"
#include "constants/songs.h"
#include "constants/trainer_hill.h"
#include "field_effect.h"
#include "constants/field_effects.h"
#include "main.h"
#include "cable_club.h"
#include "money.h"
#include "region_map.h"
#include "field_message_box.h"
#include "constants/region_map_sections.h"
#include "constants/opponents.h"
#include "data/unshared_trainers.h"
#include "field_weather.h"
#include "item.h"

#include "constants/items.h"
#include "constants/moves.h"


static EWRAM_DATA u8 sWildEncounterImmunitySteps = 0;
static EWRAM_DATA u16 sPrevMetatileBehavior = 0;

COMMON_DATA u8 gSelectedObjectEvent = 0;

static void GetPlayerPosition(struct MapPosition *);
static void GetInFrontOfPlayerPosition(struct MapPosition *);
static u16 GetPlayerCurMetatileBehavior(int);
static bool8 TryStartInteractionScript(struct MapPosition *, u16, u8);
static const u8 *GetInteractionScript(struct MapPosition *, u8, u8);
static const u8 *GetInteractedObjectEventScript(struct MapPosition *, u8, u8);
static const u8 *GetInteractedBackgroundEventScript(struct MapPosition *, u8, u8);
static const u8 *GetInteractedMetatileScript(struct MapPosition *, u8, u8);
static const u8 *GetInteractedWaterScript(struct MapPosition *, u8, u8);
static bool32 TrySetupDiveDownScript(void);
static bool32 TrySetupDiveEmergeScript(void);
static bool8 TryStartStepBasedScript(struct MapPosition *, u16, u16);
static bool8 CheckStandardWildEncounter(u16);
static bool8 TryArrowWarp(struct MapPosition *, u16, u8);
static bool8 IsWarpMetatileBehavior(u16);
static bool8 IsArrowWarpMetatileBehavior(u16, u8);
static s8 GetWarpEventAtMapPosition(struct MapHeader *, struct MapPosition *);
static void SetupWarp(struct MapHeader *, s8, struct MapPosition *);
static bool8 TryDoorWarp(struct MapPosition *, u16, u8);
static s8 GetWarpEventAtPosition(struct MapHeader *, u16, u16, u8);
static const u8 *GetCoordEventScriptAtPosition(struct MapHeader *, u16, u16, u8);
static const struct BgEvent *GetBackgroundEventAtPosition(struct MapHeader *, u16, u16, u8);
static bool8 TryStartCoordEventScript(struct MapPosition *);
static bool8 TryStartWarpEventScript(struct MapPosition *, u16);
static bool8 TryStartMiscWalkingScripts(u16);
static bool8 TryStartStepCountScript(u16);
static void UpdateFriendshipStepCounter(void);
static bool8 UpdatePoisonStepCounter(void);
void Pvp_OnBattleEnd(void);

void FieldClearPlayerInput(struct FieldInput *input)
{
    input->pressedAButton = FALSE;
    input->checkStandardWildEncounter = FALSE;
    input->pressedStartButton = FALSE;
    input->pressedSelectButton = FALSE;
    input->heldDirection = FALSE;
    input->heldDirection2 = FALSE;
    input->tookStep = FALSE;
    input->pressedBButton = FALSE;
    input->input_field_1_0 = FALSE;
    input->input_field_1_1 = FALSE;
    input->input_field_1_2 = FALSE;
    input->input_field_1_3 = FALSE;
    input->dpadDirection = 0;
}

void FieldGetPlayerInput(struct FieldInput *input, u16 newKeys, u16 heldKeys)
{
    u8 tileTransitionState = gPlayerAvatar.tileTransitionState;
    u8 runningState = gPlayerAvatar.runningState;
    bool8 forcedMove = MetatileBehavior_IsForcedMovementTile(GetPlayerCurMetatileBehavior(runningState));

    if ((tileTransitionState == T_TILE_CENTER && forcedMove == FALSE) || tileTransitionState == T_NOT_MOVING)
    {
        if (GetPlayerSpeed() != PLAYER_SPEED_FASTEST)
        {
            if (newKeys & START_BUTTON)
                input->pressedStartButton = TRUE;
            if (newKeys & SELECT_BUTTON)
                input->pressedSelectButton = TRUE;
            if (newKeys & A_BUTTON)
                input->pressedAButton = TRUE;
            if (newKeys & B_BUTTON)
                input->pressedBButton = TRUE;
        }

        if (heldKeys & (DPAD_UP | DPAD_DOWN | DPAD_LEFT | DPAD_RIGHT))
        {
            input->heldDirection = TRUE;
            input->heldDirection2 = TRUE;
        }
    }

    if (forcedMove == FALSE)
    {
        if (tileTransitionState == T_TILE_CENTER && runningState == MOVING)
            input->tookStep = TRUE;
        if (forcedMove == FALSE && tileTransitionState == T_TILE_CENTER)
            input->checkStandardWildEncounter = TRUE;
    }

    if (heldKeys & DPAD_UP)
        input->dpadDirection = DIR_NORTH;
    else if (heldKeys & DPAD_DOWN)
        input->dpadDirection = DIR_SOUTH;
    else if (heldKeys & DPAD_LEFT)
        input->dpadDirection = DIR_WEST;
    else if (heldKeys & DPAD_RIGHT)
        input->dpadDirection = DIR_EAST;
}
struct GhostMailbox { u8 active; u8 mapGroup; u8 mapNum; u8 gender; s16 x; s16 y; u8 facing; u8 busy; };

EWRAM_DATA struct GhostMailbox gGhostMailbox = {0};
static u8 FindGhostObject(void)
{
    u8 i;

    for (i = 0; i < OBJECT_EVENTS_COUNT; i++)
    {
        if (gObjectEvents[i].active && IsGhostObject(&gObjectEvents[i]))
            return i;
    }
    return OBJECT_EVENTS_COUNT;
}

// Where is the other player, in this map's tile coordinates?
// TRUE if they're on this map or on a map directly connected to it.
static bool8 GetGhostLocalPos(s16 *outX, s16 *outY)
{
    const struct MapConnections *conns;
    const struct MapHeader *other;
    s32 i;

    if (!gGhostMailbox.active)
        return FALSE;

    if (gGhostMailbox.mapGroup == gSaveBlock1Ptr->location.mapGroup
     && gGhostMailbox.mapNum == gSaveBlock1Ptr->location.mapNum)
    {
        *outX = gGhostMailbox.x;
        *outY = gGhostMailbox.y;
        return TRUE;
    }

    conns = gMapHeader.connections;
    if (conns == NULL)
        return FALSE;

    for (i = 0; i < conns->count; i++)
    {
        const struct MapConnection *c = &conns->connections[i];

        if (c->mapGroup != gGhostMailbox.mapGroup || c->mapNum != gGhostMailbox.mapNum)
            continue;
        other = Overworld_GetMapHeaderByGroupAndId(c->mapGroup, c->mapNum);
        switch (c->direction)
        {
        case CONNECTION_SOUTH:
            *outX = gGhostMailbox.x + c->offset;
            *outY = gGhostMailbox.y + gMapHeader.mapLayout->height;
            return TRUE;
        case CONNECTION_NORTH:
            *outX = gGhostMailbox.x + c->offset;
            *outY = gGhostMailbox.y - other->mapLayout->height;
            return TRUE;
        case CONNECTION_WEST:
            *outX = gGhostMailbox.x - other->mapLayout->width;
            *outY = gGhostMailbox.y + c->offset;
            return TRUE;
        case CONNECTION_EAST:
            *outX = gGhostMailbox.x + gMapHeader.mapLayout->width;
            *outY = gGhostMailbox.y + c->offset;
            return TRUE;
        }
    }
    return FALSE;   // not here and not next door (or connected by Dive)
}

#define GHOST_PAL_TAG 0x1150

static void ApplyGhostPalette(struct ObjectEvent *ghost)
{
    const struct ObjectEventGraphicsInfo *info = GetObjectEventGraphicsInfo(ghost->graphicsId);
    u8 slot = LoadObjectEventPaletteAsTag(info->paletteTag, GHOST_PAL_TAG + gGhostMailbox.gender);

    if (slot != 0xFF && gSprites[ghost->spriteId].oam.paletteNum != slot)
    {
        UpdateSpritePaletteWithWeather(slot);
        gSprites[ghost->spriteId].oam.paletteNum = slot;
    }
}

static void UpdateGhost(void)
{
    u8 id;
    struct ObjectEvent *ghost;
    s16 curX, curY, dx, dy, px, py, gx, gy;
    u16 gfx = (gGhostMailbox.gender == MALE) ? OBJ_EVENT_GFX_LINK_BRENDAN : OBJ_EVENT_GFX_LINK_MAY;

    // drop a ghost left over from the previous map, or one with the wrong sprite
    id = FindGhostObject();
    if (id != OBJECT_EVENTS_COUNT
     && (gObjectEvents[id].mapNum != gSaveBlock1Ptr->location.mapNum
      || gObjectEvents[id].mapGroup != gSaveBlock1Ptr->location.mapGroup
      || gObjectEvents[id].graphicsId != gfx))
    {
        RemoveObjectEvent(&gObjectEvents[id]);
        id = OBJECT_EVENTS_COUNT;
    }

    if (!GetGhostLocalPos(&gx, &gy))
    {
        if (id != OBJECT_EVENTS_COUNT)
            gObjectEvents[id].invisible = TRUE;   // other player is elsewhere
        return;
    }

    if (id == OBJECT_EVENTS_COUNT)
    {
        // no ghost yet: create one if the other player is near enough to be on screen
        PlayerGetDestCoords(&px, &py);
        px -= MAP_OFFSET;
        py -= MAP_OFFSET;
        dx = gx - px;
        dy = gy - py;
        if (dx > 9 || dx < -9 || dy > 7 || dy < -7)
            return;
        id = SpawnSpecialObjectEventParameterized(gfx, MOVEMENT_TYPE_NONE, GHOST_LOCAL_ID,
                 gx + MAP_OFFSET, gy + MAP_OFFSET, PlayerGetElevation());
        if (id == OBJECT_EVENTS_COUNT)
            return;
    }

    ghost = &gObjectEvents[id];
    ghost->invisible = FALSE;
    ObjectEventClearHeldMovementIfFinished(ghost);
    if (ObjectEventIsMovementOverridden(ghost))
        return; // still in the middle of a step

    curX = ghost->currentCoords.x - MAP_OFFSET;
    curY = ghost->currentCoords.y - MAP_OFFSET;
    dx = gx - curX;
    dy = gy - curY;

    if (dx == 0 && dy == 0)
    {
        // standing on the right tile: turn to face the way the other player faces
        if (gGhostMailbox.facing != DIR_NONE && ghost->facingDirection != gGhostMailbox.facing)
            ObjectEventSetHeldMovement(ghost, GetFaceDirectionMovementAction(gGhostMailbox.facing));
        return;
    }

    if (dx > 2 || dx < -2 || dy > 2 || dy < -2)
    {
        TryMoveObjectEventToMapCoords(GHOST_LOCAL_ID,
            gSaveBlock1Ptr->location.mapNum,
            gSaveBlock1Ptr->location.mapGroup,
            gx, gy);
        return;
    }

    ObjectEventSetHeldMovement(ghost,
        GetWalkNormalMovementAction(GetDirectionToFace(curX, curY, gx, gy)));
}

EWRAM_DATA struct GhostMailbox gGhostOutbox = {0};

static void UpdateOutbox(void)
{
    s16 px, py;

    PlayerGetDestCoords(&px, &py);
    gGhostOutbox.active = TRUE;
    gGhostOutbox.mapGroup = gSaveBlock1Ptr->location.mapGroup;
    gGhostOutbox.mapNum = gSaveBlock1Ptr->location.mapNum;
    gGhostOutbox.x = px - MAP_OFFSET;
    gGhostOutbox.y = py - MAP_OFFSET;
    gGhostOutbox.gender = gSaveBlock2Ptr->playerGender;
    gGhostOutbox.facing = GetPlayerFacingDirection();
}
#define SIGHT_RANGE 4

static EWRAM_DATA u8 sSightLatch = 0;

static EWRAM_DATA u16 sPvpCooldown = 0;

void Pvp_OnBattleEnd(void)
{
    sSightLatch = TRUE;        // must lose sight of each other before the next challenge
    sPvpCooldown = 60 * 10;    // and 10 seconds of free movement
}

static bool8 PlayerSeesOtherPlayer(void)
{
    struct ObjectEvent *player;
    s16 x, y, targetX, targetY, gx, gy;
    u8 dir, i;

    if (gGhostMailbox.busy)
        return FALSE;
    if (!GetGhostLocalPos(&gx, &gy))
        return FALSE;

    player = &gObjectEvents[gPlayerAvatar.objectEventId];
    dir = GetPlayerFacingDirection();
    x = player->currentCoords.x;
    y = player->currentCoords.y;
    targetX = gx + MAP_OFFSET;
    targetY = gy + MAP_OFFSET;

    for (i = 0; i < SIGHT_RANGE; i++)
    {
        MoveCoords(dir, &x, &y);
        if (x == targetX && y == targetY)
            return TRUE;
        if (GetCollisionFlagsAtCoords(player, x, y, dir) != 0)
            return FALSE;
    }
    return FALSE;
}

static bool8 CheckSightRisingEdge(void)
{
    if (PlayerSeesOtherPlayer())
    {
        if (!sSightLatch)
        {
            sSightLatch = TRUE;
            return TRUE;
        }
    }
    else
    {
        sSightLatch = FALSE;
    }
    return FALSE;
}

static void ShowExclamationOver(struct ObjectEvent *obj)
{
    ObjectEventGetLocalIdAndMap(obj, &gFieldEffectArguments[0], &gFieldEffectArguments[1], &gFieldEffectArguments[2]);
    FieldEffectStart(FLDEFF_EXCLAMATION_MARK_ICON);
}
struct PvpMailbox
{
    u8 sendChallenge;   // game -> Lua
    u8 sendAccept;      // game -> Lua
    u8 sendDecline;     // game -> Lua
    u8 gotChallenge;    // Lua -> game
    u8 gotAccept;       // Lua -> game
    u8 gotDecline;      // Lua -> game
};

EWRAM_DATA struct PvpMailbox gPvpMailbox = {0};

#define PVP_ANSWER_TIMEOUT 300   // 5 s game time
#define PVP_LINK_TIMEOUT   600   // 10 s game time

static void Task_PvpOpenAndBattle(u8 taskId)
{
    switch (gTasks[taskId].data[0])
    {
    case 0:
        if (!gVLinkMailbox.gameOpen)
        {
            gWirelessCommType = 0;
            gVirtualLink = TRUE;
            OpenLink();
        }
        gTasks[taskId].data[1] = 0;
        gTasks[taskId].data[0]++;
        break;
    case 1:
        if (gReceivedRemoteLinkPlayers)
        {
            StartVirtualLinkBattle();
            DestroyTask(taskId);
        }
        else if (gPvpMailbox.gotDecline || ++gTasks[taskId].data[1] > PVP_LINK_TIMEOUT)
        {
            gPvpMailbox.gotDecline = FALSE;   // challenger gave up, or link never came up
            CloseLink();
            UnlockPlayerFieldControls();
            DestroyTask(taskId);
        }
        break;
    }
}

static void Task_PvpWaitForAnswer(u8 taskId)
{
    if (gPvpMailbox.gotChallenge)   // both challenged at once: treat it as accepted
    {
        gPvpMailbox.gotChallenge = FALSE;
        gPvpMailbox.sendAccept = TRUE;
        gTasks[taskId].func = Task_PvpOpenAndBattle;
    }
    else if (gPvpMailbox.gotAccept)
    {
        gPvpMailbox.gotAccept = FALSE;
        gTasks[taskId].func = Task_PvpOpenAndBattle;
    }
    else if (gPvpMailbox.gotDecline)
    {
        gPvpMailbox.gotDecline = FALSE;
        UnlockPlayerFieldControls();
        DestroyTask(taskId);
    }
    else if (++gTasks[taskId].data[1] > PVP_ANSWER_TIMEOUT)
    {
        gPvpMailbox.sendChallenge = FALSE;
        gPvpMailbox.sendDecline = TRUE;     // tells the other game to drop our challenge
        UnlockPlayerFieldControls();
        DestroyTask(taskId);
    }
}

static bool8 TryHandlePvp(void)
{
    bool8 sees = CheckSightRisingEdge();   // always update the latch
    u8 ghostId;
    if (sPvpCooldown > 0)
    {
        sPvpCooldown--;
        if (sPvpCooldown == 0)
            sSightLatch = FALSE;   // re-arm: if still in sight, battle starts next frame
        if (gPvpMailbox.gotChallenge)
        {
            gPvpMailbox.gotChallenge = FALSE;
            gPvpMailbox.sendDecline = TRUE;
        }
        return FALSE;
    }
    if (gPvpMailbox.gotDecline)   // a challenge was withdrawn before we answered it
    {
        gPvpMailbox.gotDecline = FALSE;
        gPvpMailbox.gotChallenge = FALSE;
    }
    if (gPvpMailbox.gotChallenge)
    {
        gPvpMailbox.gotChallenge = FALSE;
        if (!FlagGet(FLAG_SYS_POKEDEX_GET))
        {
            gPvpMailbox.sendDecline = TRUE;
            return FALSE;
        }
        gPvpMailbox.sendAccept = TRUE;
        ghostId = FindGhostObject();
        if (ghostId != OBJECT_EVENTS_COUNT)
            ShowExclamationOver(&gObjectEvents[ghostId]);
        LockPlayerFieldControls();
        CreateTask(Task_PvpOpenAndBattle, 80);
        return TRUE;
    }

    if (sees && FlagGet(FLAG_SYS_POKEDEX_GET))
    {
        gPvpMailbox.gotAccept = FALSE;    // clear anything left over from last time
        gPvpMailbox.gotDecline = FALSE;
        gPvpMailbox.sendChallenge = TRUE;
        ShowExclamationOver(&gObjectEvents[gPlayerAvatar.objectEventId]);
        LockPlayerFieldControls();
        CreateTask(Task_PvpWaitForAnswer, 80);
        return TRUE;
    }
    return FALSE;
}

static void ApplyIncomingMoney(void)
{
    if (gMoneyInbox != 0)
    {
        AddMoney(&gSaveBlock1Ptr->money, gMoneyInbox);
        gMoneyInbox = 0;
    }
}
#define ROLE_RUNNER 0
#define ROLE_HUNTER 1

EWRAM_DATA u8 gPlayerRole = ROLE_RUNNER;   // Lua -> game

static const u8 sText_CompassUp[]       = _("The compass points north. {UP_ARROW}");
static const u8 sText_CompassDown[]     = _("The compass points south. {DOWN_ARROW}");
static const u8 sText_CompassLeft[]     = _("The compass points west. {LEFT_ARROW}");
static const u8 sText_CompassRight[]    = _("The compass points east. {RIGHT_ARROW}");
static const u8 sText_CompassSameArea[] = _("The speedrunner is in this area!");
static const u8 sText_CompassNoSignal[] = _("The compass isn't picking\nanything up…");

static u16 GetMapSecOf(u8 mapGroup, u8 mapNum)
{
    return Overworld_GetMapHeaderByGroupAndId(mapGroup, mapNum)->regionMapSectionId;
}

// Position on the Hoenn region map, in 1/16ths of a map square.
static bool8 GetRegionMapPos(u8 mapGroup, u8 mapNum, s16 x, s16 y, s32 *outX, s32 *outY)
{
    const struct MapHeader *header = Overworld_GetMapHeaderByGroupAndId(mapGroup, mapNum);
    u16 mapsec = header->regionMapSectionId;
    const struct RegionMapLocation *loc;
    s32 w, h;

    if (mapsec >= MAPSEC_NONE)
        return FALSE;
    loc = &gRegionMapEntries[mapsec];
    w = header->mapLayout->width;
    h = header->mapLayout->height;
    if (w <= 0 || h <= 0)
        return FALSE;
    *outX = loc->x * 16 + (x * loc->width * 16) / w;
    *outY = loc->y * 16 + (y * loc->height * 16) / h;
    return TRUE;
}

static const u8 *GetCompassText(void)
{
    s16 px, py, gx, gy;
    s32 myX, myY, theirX, theirY, dx, dy, adx, ady;
    u8 myGroup = gSaveBlock1Ptr->location.mapGroup;
    u8 myNum = gSaveBlock1Ptr->location.mapNum;

    if (!gGhostMailbox.active)
        return sText_CompassNoSignal;

    PlayerGetDestCoords(&px, &py);
    px -= MAP_OFFSET;
    py -= MAP_OFFSET;

    if (GetGhostLocalPos(&gx, &gy))
    {
        dx = gx - px;
        dy = gy - py;
    }
    else
    {
        if (GetMapSecOf(myGroup, myNum) == GetMapSecOf(gGhostMailbox.mapGroup, gGhostMailbox.mapNum))
            return sText_CompassSameArea;
        if (!GetRegionMapPos(myGroup, myNum, px, py, &myX, &myY)
         || !GetRegionMapPos(gGhostMailbox.mapGroup, gGhostMailbox.mapNum,
                             gGhostMailbox.x, gGhostMailbox.y, &theirX, &theirY))
            return sText_CompassNoSignal;
        dx = theirX - myX;
        dy = theirY - myY;
    }

    adx = (dx < 0) ? -dx : dx;
    ady = (dy < 0) ? -dy : dy;
    if (adx == 0 && ady == 0)
        return sText_CompassSameArea;
    if (adx >= ady)
        return (dx > 0) ? sText_CompassRight : sText_CompassLeft;
    return (dy > 0) ? sText_CompassDown : sText_CompassUp;
}

static void Task_ShowCompass(u8 taskId)
{
    switch (gTasks[taskId].data[0])
    {
    case 0:
        ShowFieldMessage(GetCompassText());
        gTasks[taskId].data[0]++;
        break;
    case 1:
        if (IsFieldMessageBoxHidden())   // finished printing
            gTasks[taskId].data[0]++;
        break;
    case 2:
        if (JOY_NEW(A_BUTTON | B_BUTTON))
        {
            HideFieldMessageBox();
            UnlockPlayerFieldControls();
            DestroyTask(taskId);
        }
        break;
    }
}
#define SHARED_RING 32

struct SharedFlagMailbox
{
    u8 outHead;      // game writes
    u8 outTail;      // Lua writes
    u8 inHead;       // Lua writes
    u8 inTail;       // game writes
    u8 syncRequest;  // Lua -> game: 1 = send every shared flag that is set
    u8 padding;
    u16 out[SHARED_RING];
    u16 in[SHARED_RING];
};

EWRAM_DATA struct SharedFlagMailbox gSharedFlags = {0};
static EWRAM_DATA bool8 sApplyingRemoteFlag = FALSE;
static const u16 sSharedGiftFlags[] =
{
    // held items
    FLAG_RECEIVED_AMULET_COIN,
    FLAG_RECEIVED_CHARCOAL,
    FLAG_RECEIVED_CLEANSE_TAG,
    FLAG_RECEIVED_EXP_SHARE,
    FLAG_RECEIVED_FOCUS_BAND,
    FLAG_RECEIVED_KINGS_ROCK,
    FLAG_RECEIVED_MACHO_BRACE,
    FLAG_RECEIVED_MENTAL_HERB,
    FLAG_RECEIVED_MIRACLE_SEED,
    FLAG_RECEIVED_QUICK_CLAW,
    FLAG_RECEIVED_SILK_SCARF,
    FLAG_RECEIVED_SOFT_SAND,
    FLAG_RECEIVED_SOOTHE_BELL,
    FLAG_RECEIVED_WHITE_HERB,
    FLAG_RECEIVED_RED_SCARF,
    FLAG_RECEIVED_BLUE_SCARF,
    FLAG_RECEIVED_PINK_SCARF,
    FLAG_RECEIVED_GREEN_SCARF,
    FLAG_RECEIVED_YELLOW_SCARF,
    // consumables
    FLAG_RECEIVED_POTION_OLDALE,
    FLAG_RECEIVED_PREMIER_BALL_RUSTBORO,
    FLAG_RECEIVED_REPEAT_BALL,
    FLAG_RECEIVED_6_SODA_POP,
    FLAG_RECEIVED_20_COINS,
    // berries
    FLAG_RECEIVED_CHESTO_BERRY_ROUTE_104,
    FLAG_RECEIVED_SPELON_BERRY,
    FLAG_RECEIVED_PAMTRE_BERRY,
    FLAG_RECEIVED_WATMEL_BERRY,
    FLAG_RECEIVED_DURIN_BERRY,
    FLAG_RECEIVED_BELUE_BERRY,
    // evolution stone
    FLAG_RECEIVED_SUN_STONE_MOSSDEEP,
    // Shoal Cave
    FLAG_RECEIVED_SHOAL_SALT_1,
    FLAG_RECEIVED_SHOAL_SALT_2,
    FLAG_RECEIVED_SHOAL_SALT_3,
    FLAG_RECEIVED_SHOAL_SALT_4,
    FLAG_RECEIVED_SHOAL_SHELL_1,
    FLAG_RECEIVED_SHOAL_SHELL_2,
    FLAG_RECEIVED_SHOAL_SHELL_3,
    FLAG_RECEIVED_SHOAL_SHELL_4,
    // TMs from NPCs (not gym rewards)
    FLAG_RECEIVED_TM_BRICK_BREAK,
    FLAG_RECEIVED_TM_RETURN,
    FLAG_RECEIVED_TM_SLUDGE_BOMB,
    FLAG_RECEIVED_TM_ROAR,
    FLAG_RECEIVED_TM_GIGA_DRAIN,
    FLAG_RECEIVED_TM_REST,
    FLAG_RECEIVED_TM_ATTRACT,
    FLAG_RECEIVED_TM_SNATCH,
    FLAG_RECEIVED_TM_DIG,
    FLAG_RECEIVED_TM_BULLET_SEED,
    FLAG_RECEIVED_TM_HIDDEN_POWER,
    FLAG_RECEIVED_TM_TORMENT,
    FLAG_RECEIVED_TM_THIEF,
    FLAG_RECEIVED_SECRET_POWER,
};
static bool8 IsSharedFlag(u16 id)
{
    u16 i;
    for (i = 0; i < ARRAY_COUNT(sSharedGiftFlags); i++)
    {
        if (id == sSharedGiftFlags[i])
            return TRUE;
    }
    if (id >= FLAG_HIDDEN_ITEMS_START && id <= FLAG_HIDDEN_ITEM_ROUTE_105_BIG_PEARL)
        return TRUE;
    if (id >= FLAG_ITEM_ROUTE_102_POTION && id <= FLAG_ITEM_SAFARI_ZONE_SOUTH_EAST_BIG_PEARL)
        return TRUE;
    if (id >= TRAINER_FLAGS_START && id <= TRAINER_FLAGS_END)
    {
        for (i = 0; i < ARRAY_COUNT(sUnsharedTrainers); i++)
        {
            if (id == TRAINER_FLAGS_START + sUnsharedTrainers[i])
                return FALSE;
        }
        return TRUE;
    }
    return FALSE;
}

void SharedFlags_OnFlagSet(u16 id)
{
    u8 next;

    if (sApplyingRemoteFlag || !IsSharedFlag(id))
        return;
    next = (gSharedFlags.outHead + 1) % SHARED_RING;
    if (next == gSharedFlags.outTail)
        return;   // queue full (only if the connection is down for a long time)
    gSharedFlags.out[gSharedFlags.outHead] = id;
    gSharedFlags.outHead = next;
}

// Remove any on-screen object (item ball) that this flag hides.
static void RemoveObjectsHiddenByFlag(u16 flag)
{
    u8 i;

    for (i = 0; i < OBJECT_EVENTS_COUNT; i++)
    {
        struct ObjectEvent *obj = &gObjectEvents[i];

        if (!obj->active || obj->isPlayer || obj->localId >= GHOST_LOCAL_ID)
            continue;   // skip the player, the ghost and special objects (no map.json entry)
        if (GetObjectEventFlagIdForSharing(i) == flag)
            RemoveObjectEvent(obj);
    }
}

static void ApplyIncomingFlags(void)
{
    while (gSharedFlags.inTail != gSharedFlags.inHead)
    {
        u16 flag = gSharedFlags.in[gSharedFlags.inTail];

        gSharedFlags.inTail = (gSharedFlags.inTail + 1) % SHARED_RING;
        if (!FlagGet(flag))
        {
            sApplyingRemoteFlag = TRUE;   // don't send it back
            FlagSet(flag);
            sApplyingRemoteFlag = FALSE;
            RemoveObjectsHiddenByFlag(flag);
        }
    }
}
#define SYNC_IDLE 0xFFFF
#define SYNC_FLAGS_PER_FRAME 64

static EWRAM_DATA u16 sSyncCursor = SYNC_IDLE;

static void PumpFullSync(void)
{
    u16 budget = SYNC_FLAGS_PER_FRAME;

    if (gSharedFlags.syncRequest)
    {
        gSharedFlags.syncRequest = FALSE;
        sSyncCursor = 0;
    }
    if (sSyncCursor == SYNC_IDLE)
        return;

    while (sSyncCursor <= TRAINER_FLAGS_END && budget != 0)
    {
        u8 next = (gSharedFlags.outHead + 1) % SHARED_RING;

        if (next == gSharedFlags.outTail)
            return;   // queue full: continue next frame
        if (IsSharedFlag(sSyncCursor) && FlagGet(sSyncCursor))
        {
            gSharedFlags.out[gSharedFlags.outHead] = sSyncCursor;
            gSharedFlags.outHead = next;
        }
        sSyncCursor++;
        budget--;
    }
    if (sSyncCursor > TRAINER_FLAGS_END)
        sSyncCursor = SYNC_IDLE;   // done
}

#define FLY_COOLDOWN_FRAMES (5 * 60 * 60)
EWRAM_DATA u16 gFlyCooldown = 0;

void StartFlyCooldown(void)
{
    gFlyCooldown = FLY_COOLDOWN_FRAMES;
}
#define RIVAL_PAL_TAG 0x1160

static void FixRivalPalettes(void)
{
    u8 i, slot;
    struct ObjectEvent *obj;

    for (i = 0; i < OBJECT_EVENTS_COUNT; i++)
    {
        obj = &gObjectEvents[i];
        if (!obj->active)
            continue;
        if (obj->graphicsId != OBJ_EVENT_GFX_RIVAL_BRENDAN_NORMAL
         && obj->graphicsId != OBJ_EVENT_GFX_RIVAL_MAY_NORMAL)
            continue;
        slot = LoadObjectEventPaletteAsTag(GetObjectEventGraphicsInfo(obj->graphicsId)->paletteTag, RIVAL_PAL_TAG);
        if (slot != 0xFF && gSprites[obj->spriteId].oam.paletteNum != slot)
        {
            UpdateSpritePaletteWithWeather(slot);
            gSprites[obj->spriteId].oam.paletteNum = slot;
        }
    }
}

void TickModTimers(void)
{
    if (gFlyCooldown != 0)
        gFlyCooldown--;
    gGhostOutbox.busy = (gMain.inBattle || sPvpCooldown != 0);
    if (gMain.callback2 == CB2_Overworld)
        FixRivalPalettes();
}

static void Cheat_BadgesAndFly(void)
{
    u16 i;

    for (i = FLAG_BADGE01_GET; i <= FLAG_BADGE08_GET; i++)
        FlagSet(i);
    for (i = FLAG_VISITED_LITTLEROOT_TOWN; i <= FLAG_VISITED_EVER_GRANDE_CITY; i++)
        FlagSet(i);
    AddBagItem(ITEM_HM02, 1);
    SetMonMoveSlot(&gPlayerParty[0], MOVE_FLY, 3);
    PlaySE(SE_EXP_MAX);
}

int ProcessPlayerFieldInput(struct FieldInput *input)
{
    
    struct MapPosition position;
    u8 playerDirection;
    u16 metatileBehavior;

    gSpecialVar_LastTalked = LOCALID_NONE;
    gSelectedObjectEvent = 0;

    playerDirection = GetPlayerFacingDirection();
    GetPlayerPosition(&position);
    metatileBehavior = MapGridGetMetatileBehaviorAt(position.x, position.y);
    UpdateGhost();
    ApplyIncomingMoney();
    UpdateOutbox();
    ApplyIncomingFlags();
    PumpFullSync();
    if (TryHandlePvp() == TRUE)
        return TRUE;
    if (gPlayerRole == ROLE_HUNTER && JOY_NEW(R_BUTTON))
    {
        LockPlayerFieldControls();
        CreateTask(Task_ShowCompass, 80);
        return TRUE;
    }
    if (CheckForTrainersWantingBattle() == TRUE)
        return TRUE;

    if (TryRunOnFrameMapScript() == TRUE)
        return TRUE;

    if (input->pressedBButton && TrySetupDiveEmergeScript() == TRUE)
        return TRUE;
    if (input->tookStep)
    {
        IncrementGameStat(GAME_STAT_STEPS);
        IncrementBirthIslandRockStepCount();
        if (TryStartStepBasedScript(&position, metatileBehavior, playerDirection) == TRUE)
            return TRUE;
    }
    if (input->checkStandardWildEncounter && CheckStandardWildEncounter(metatileBehavior) == TRUE)
        return TRUE;
    if (input->heldDirection && input->dpadDirection == playerDirection)
    {
        if (TryArrowWarp(&position, metatileBehavior, playerDirection) == TRUE)
            return TRUE;
    }

    GetInFrontOfPlayerPosition(&position);
    metatileBehavior = MapGridGetMetatileBehaviorAt(position.x, position.y);
    if (input->pressedAButton && TryStartInteractionScript(&position, metatileBehavior, playerDirection) == TRUE)
        return TRUE;

    if (input->heldDirection2 && input->dpadDirection == playerDirection)
    {
        if (TryDoorWarp(&position, metatileBehavior, playerDirection) == TRUE)
            return TRUE;
    }
    if (input->pressedAButton && TrySetupDiveDownScript() == TRUE)
        return TRUE;
    if (input->pressedStartButton)
    {
        PlaySE(SE_WIN_OPEN);
        ShowStartMenu();
        return TRUE;
    }
    //debug cheat: give all badges and HM02 Fly
    if (input->pressedSelectButton && (gMain.heldKeys & L_BUTTON))
    {
        input->pressedSelectButton = FALSE;
        Cheat_BadgesAndFly();
    }
    if (input->pressedSelectButton && UseRegisteredKeyItemOnField() == TRUE)
        return TRUE;

    return FALSE;
}

static void GetPlayerPosition(struct MapPosition *position)
{
    PlayerGetDestCoords(&position->x, &position->y);
    position->elevation = PlayerGetElevation();
}

static void GetInFrontOfPlayerPosition(struct MapPosition *position)
{
    s16 x, y;

    GetXYCoordsOneStepInFrontOfPlayer(&position->x, &position->y);
    PlayerGetDestCoords(&x, &y);
    if (MapGridGetElevationAt(x, y) != ELEVATION_TRANSITION)
        position->elevation = PlayerGetElevation();
    else
        position->elevation = ELEVATION_TRANSITION;
}

static u16 GetPlayerCurMetatileBehavior(int runningState)
{
    s16 x, y;

    PlayerGetDestCoords(&x, &y);
    return MapGridGetMetatileBehaviorAt(x, y);
}

static bool8 TryStartInteractionScript(struct MapPosition *position, u16 metatileBehavior, u8 direction)
{
    const u8 *script = GetInteractionScript(position, metatileBehavior, direction);
    if (script == NULL)
        return FALSE;

    // Don't play interaction sound for certain scripts.
    if (script != LittlerootTown_BrendansHouse_2F_EventScript_PC
     && script != LittlerootTown_MaysHouse_2F_EventScript_PC
     && script != SecretBase_EventScript_PC
     && script != SecretBase_EventScript_RecordMixingPC
     && script != SecretBase_EventScript_DollInteract
     && script != SecretBase_EventScript_CushionInteract
     && script != EventScript_PC)
        PlaySE(SE_SELECT);

    ScriptContext_SetupScript(script);
    return TRUE;
}

static const u8 *GetInteractionScript(struct MapPosition *position, u8 metatileBehavior, u8 direction)
{
    const u8 *script = GetInteractedObjectEventScript(position, metatileBehavior, direction);
    if (script != NULL)
        return script;

    script = GetInteractedBackgroundEventScript(position, metatileBehavior, direction);
    if (script != NULL)
        return script;

    script = GetInteractedMetatileScript(position, metatileBehavior, direction);
    if (script != NULL)
        return script;

    script = GetInteractedWaterScript(position, metatileBehavior, direction);
    if (script != NULL)
        return script;

    return NULL;
}

const u8 *GetInteractedLinkPlayerScript(struct MapPosition *position, u8 metatileBehavior, u8 direction)
{
    u8 objectEventId;
    s32 i;

    if (!MetatileBehavior_IsCounter(MapGridGetMetatileBehaviorAt(position->x, position->y)))
        objectEventId = GetObjectEventIdByPosition(position->x, position->y, position->elevation);
    else
        objectEventId = GetObjectEventIdByPosition(position->x + gDirectionToVectors[direction].x, position->y + gDirectionToVectors[direction].y, position->elevation);

    if (objectEventId == OBJECT_EVENTS_COUNT || gObjectEvents[objectEventId].localId == LOCALID_PLAYER)
        return NULL;

    for (i = 0; i < 4; i++)
    {
        if (gLinkPlayerObjectEvents[i].active == TRUE && gLinkPlayerObjectEvents[i].objEventId == objectEventId)
            return NULL;
    }

    gSelectedObjectEvent = objectEventId;
    gSpecialVar_LastTalked = gObjectEvents[objectEventId].localId;
    gSpecialVar_Facing = direction;
    return GetObjectEventScriptPointerByObjectEventId(objectEventId);
}

static const u8 *GetInteractedObjectEventScript(struct MapPosition *position, u8 metatileBehavior, u8 direction)
{
    u8 objectEventId;
    const u8 *script;

    objectEventId = GetObjectEventIdByPosition(position->x, position->y, position->elevation);
    if (objectEventId == OBJECT_EVENTS_COUNT || gObjectEvents[objectEventId].localId == LOCALID_PLAYER)
    {
        if (MetatileBehavior_IsCounter(metatileBehavior) != TRUE)
            return NULL;

        // Look for an object event on the other side of the counter.
        objectEventId = GetObjectEventIdByPosition(position->x + gDirectionToVectors[direction].x, position->y + gDirectionToVectors[direction].y, position->elevation);
        if (objectEventId == OBJECT_EVENTS_COUNT || gObjectEvents[objectEventId].localId == LOCALID_PLAYER)
            return NULL;
    }
    if (gObjectEvents[objectEventId].localId == GHOST_LOCAL_ID)
        return NULL;

    gSelectedObjectEvent = objectEventId;
    gSpecialVar_LastTalked = gObjectEvents[objectEventId].localId;
    gSpecialVar_Facing = direction;

    if (InTrainerHill() == TRUE)
        script = GetTrainerHillTrainerScript();
    else
        script = GetObjectEventScriptPointerByObjectEventId(objectEventId);

    script = GetRamScript(gSpecialVar_LastTalked, script);
    return script;
}

static const u8 *GetInteractedBackgroundEventScript(struct MapPosition *position, u8 metatileBehavior, u8 direction)
{
    const struct BgEvent *bgEvent = GetBackgroundEventAtPosition(&gMapHeader, position->x - MAP_OFFSET, position->y - MAP_OFFSET, position->elevation);

    if (bgEvent == NULL)
        return NULL;
    if (bgEvent->bgUnion.script == NULL)
        return EventScript_TestSignpostMsg;

    switch (bgEvent->kind)
    {
    case BG_EVENT_PLAYER_FACING_ANY:
    default:
        return bgEvent->bgUnion.script;
    case BG_EVENT_PLAYER_FACING_NORTH:
        if (direction != DIR_NORTH)
            return NULL;
        break;
    case BG_EVENT_PLAYER_FACING_SOUTH:
        if (direction != DIR_SOUTH)
            return NULL;
        break;
    case BG_EVENT_PLAYER_FACING_EAST:
        if (direction != DIR_EAST)
            return NULL;
        break;
    case BG_EVENT_PLAYER_FACING_WEST:
        if (direction != DIR_WEST)
            return NULL;
        break;
    case 5:
    case 6:
    case BG_EVENT_HIDDEN_ITEM:
        gSpecialVar_0x8004 = ((u32)bgEvent->bgUnion.script >> 16) + FLAG_HIDDEN_ITEMS_START;
        gSpecialVar_0x8005 = (u32)bgEvent->bgUnion.script;
        if (FlagGet(gSpecialVar_0x8004) == TRUE)
            return NULL;
        return EventScript_HiddenItemScript;
    case BG_EVENT_SECRET_BASE:
        if (direction == DIR_NORTH)
        {
            gSpecialVar_0x8004 = bgEvent->bgUnion.secretBaseId;
            if (TrySetCurSecretBase())
                return SecretBase_EventScript_CheckEntrance;
        }
        return NULL;
    }

    return bgEvent->bgUnion.script;
}

static const u8 *GetInteractedMetatileScript(struct MapPosition *position, u8 metatileBehavior, u8 direction)
{
    s8 elevation;

    if (MetatileBehavior_IsPlayerFacingTVScreen(metatileBehavior, direction) == TRUE)
        return EventScript_TV;
    if (MetatileBehavior_IsPC(metatileBehavior) == TRUE)
        return EventScript_PC;
    if (MetatileBehavior_IsClosedSootopolisDoor(metatileBehavior) == TRUE)
        return EventScript_ClosedSootopolisDoor;
    if (MetatileBehavior_IsSkyPillarClosedDoor(metatileBehavior) == TRUE)
        return SkyPillar_Outside_EventScript_ClosedDoor;
    if (MetatileBehavior_IsCableBoxResults1(metatileBehavior) == TRUE)
        return EventScript_CableBoxResults;
    if (MetatileBehavior_IsPokeblockFeeder(metatileBehavior) == TRUE)
        return EventScript_PokeBlockFeeder;
    if (MetatileBehavior_IsTrickHousePuzzleDoor(metatileBehavior) == TRUE)
        return Route110_TrickHousePuzzle_EventScript_Door;
    if (MetatileBehavior_IsRegionMap(metatileBehavior) == TRUE)
        return EventScript_RegionMap;
    if (MetatileBehavior_IsRunningShoesManual(metatileBehavior) == TRUE)
        return EventScript_RunningShoesManual;
    if (MetatileBehavior_IsPictureBookShelf(metatileBehavior) == TRUE)
        return EventScript_PictureBookShelf;
    if (MetatileBehavior_IsBookShelf(metatileBehavior) == TRUE)
        return EventScript_BookShelf;
    if (MetatileBehavior_IsPokeCenterBookShelf(metatileBehavior) == TRUE)
        return EventScript_PokemonCenterBookShelf;
    if (MetatileBehavior_IsVase(metatileBehavior) == TRUE)
        return EventScript_Vase;
    if (MetatileBehavior_IsTrashCan(metatileBehavior) == TRUE)
        return EventScript_EmptyTrashCan;
    if (MetatileBehavior_IsShopShelf(metatileBehavior) == TRUE)
        return EventScript_ShopShelf;
    if (MetatileBehavior_IsBlueprint(metatileBehavior) == TRUE)
        return EventScript_Blueprint;
    if (MetatileBehavior_IsPlayerFacingWirelessBoxResults(metatileBehavior, direction) == TRUE)
        return EventScript_WirelessBoxResults;
    if (MetatileBehavior_IsCableBoxResults2(metatileBehavior, direction) == TRUE)
        return EventScript_CableBoxResults;
    if (MetatileBehavior_IsQuestionnaire(metatileBehavior) == TRUE)
        return EventScript_Questionnaire;
    if (MetatileBehavior_IsTrainerHillTimer(metatileBehavior) == TRUE)
        return EventScript_TrainerHillTimer;

    elevation = position->elevation;
    if (elevation == MapGridGetElevationAt(position->x, position->y))
    {
        if (MetatileBehavior_IsSecretBasePC(metatileBehavior) == TRUE)
            return SecretBase_EventScript_PC;
        if (MetatileBehavior_IsRecordMixingSecretBasePC(metatileBehavior) == TRUE)
            return SecretBase_EventScript_RecordMixingPC;
        if (MetatileBehavior_IsSecretBaseSandOrnament(metatileBehavior) == TRUE)
            return SecretBase_EventScript_SandOrnament;
        if (MetatileBehavior_IsSecretBaseShieldOrToyTV(metatileBehavior) == TRUE)
            return SecretBase_EventScript_ShieldOrToyTV;
        if (MetatileBehavior_IsSecretBaseDecorationBase(metatileBehavior) == TRUE)
        {
            CheckInteractedWithFriendsFurnitureBottom();
            return NULL;
        }
        if (MetatileBehavior_HoldsLargeDecoration(metatileBehavior) == TRUE)
        {
            CheckInteractedWithFriendsFurnitureMiddle();
            return NULL;
        }
        if (MetatileBehavior_HoldsSmallDecoration(metatileBehavior) == TRUE)
        {
            CheckInteractedWithFriendsFurnitureTop();
            return NULL;
        }
    }
    else if (MetatileBehavior_IsSecretBasePoster(metatileBehavior) == TRUE)
    {
        CheckInteractedWithFriendsPosterDecor();
        return NULL;
    }

    return NULL;
}

static const u8 *GetInteractedWaterScript(struct MapPosition *unused1, u8 metatileBehavior, u8 direction)
{
    if (FlagGet(FLAG_BADGE05_GET) == TRUE && PartyHasMonWithSurf() == TRUE && IsPlayerFacingSurfableFishableWater() == TRUE)
        return EventScript_UseSurf;

    if (MetatileBehavior_IsWaterfall(metatileBehavior) == TRUE)
    {
        if (FlagGet(FLAG_BADGE08_GET) == TRUE && IsPlayerSurfingNorth() == TRUE)
            return EventScript_UseWaterfall;
        else
            return EventScript_CannotUseWaterfall;
    }
    return NULL;
}

static bool32 TrySetupDiveDownScript(void)
{
    if (FlagGet(FLAG_BADGE07_GET) && TrySetDiveWarp() == 2)
    {
        ScriptContext_SetupScript(EventScript_UseDive);
        return TRUE;
    }
    return FALSE;
}

static bool32 TrySetupDiveEmergeScript(void)
{
    if (FlagGet(FLAG_BADGE07_GET) && gMapHeader.mapType == MAP_TYPE_UNDERWATER && TrySetDiveWarp() == 1)
    {
        ScriptContext_SetupScript(EventScript_UseDiveUnderwater);
        return TRUE;
    }
    return FALSE;
}

static bool8 TryStartStepBasedScript(struct MapPosition *position, u16 metatileBehavior, u16 direction)
{
    if (TryStartCoordEventScript(position) == TRUE)
        return TRUE;
    if (TryStartWarpEventScript(position, metatileBehavior) == TRUE)
        return TRUE;
    if (TryStartMiscWalkingScripts(metatileBehavior) == TRUE)
        return TRUE;
    if (TryStartStepCountScript(metatileBehavior) == TRUE)
        return TRUE;
    if (UpdateRepelCounter() == TRUE)
        return TRUE;
    return FALSE;
}

static bool8 TryStartCoordEventScript(struct MapPosition *position)
{
    const u8 *script = GetCoordEventScriptAtPosition(&gMapHeader, position->x - MAP_OFFSET, position->y - MAP_OFFSET, position->elevation);

    if (script == NULL)
        return FALSE;
    ScriptContext_SetupScript(script);
    return TRUE;
}

static bool8 TryStartMiscWalkingScripts(u16 metatileBehavior)
{
    s16 x, y;

    if (MetatileBehavior_IsCrackedFloorHole(metatileBehavior))
    {
        ScriptContext_SetupScript(EventScript_FallDownHole);
        return TRUE;
    }
    else if (MetatileBehavior_IsBattlePyramidWarp(metatileBehavior))
    {
        ScriptContext_SetupScript(BattlePyramid_WarpToNextFloor);
        return TRUE;
    }
    else if (MetatileBehavior_IsSecretBaseGlitterMat(metatileBehavior) == TRUE)
    {
        DoSecretBaseGlitterMatSparkle();
        return FALSE;
    }
    else if (MetatileBehavior_IsSecretBaseSoundMat(metatileBehavior) == TRUE)
    {
        PlayerGetDestCoords(&x, &y);
        PlaySecretBaseMusicNoteMatSound(MapGridGetMetatileIdAt(x, y));
        return FALSE;
    }
    return FALSE;
}

static bool8 TryStartStepCountScript(u16 metatileBehavior)
{
    if (InUnionRoom() == TRUE)
    {
        return FALSE;
    }

    IncrementRematchStepCounter();
    UpdateFriendshipStepCounter();
    UpdateFarawayIslandStepCounter();

    if (!(gPlayerAvatar.flags & PLAYER_AVATAR_FLAG_FORCED_MOVE) && !MetatileBehavior_IsForcedMovementTile(metatileBehavior))
    {
        if (UpdatePoisonStepCounter() == TRUE)
        {
            ScriptContext_SetupScript(EventScript_FieldPoison);
            return TRUE;
        }
        if (ShouldEggHatch())
        {
            IncrementGameStat(GAME_STAT_HATCHED_EGGS);
            ScriptContext_SetupScript(EventScript_EggHatch);
            return TRUE;
        }
        if (AbnormalWeatherHasExpired() == TRUE)
        {
            ScriptContext_SetupScript(AbnormalWeather_EventScript_EndEventAndCleanup_1);
            return TRUE;
        }
        if (ShouldDoBrailleRegicePuzzle() == TRUE)
        {
            ScriptContext_SetupScript(IslandCave_EventScript_OpenRegiEntrance);
            return TRUE;
        }
        if (ShouldDoWallyCall() == TRUE)
        {
            ScriptContext_SetupScript(MauvilleCity_EventScript_RegisterWallyCall);
            return TRUE;
        }
        if (ShouldDoScottFortreeCall() == TRUE)
        {
            ScriptContext_SetupScript(Route119_EventScript_ScottWonAtFortreeGymCall);
            return TRUE;
        }
        if (ShouldDoScottBattleFrontierCall() == TRUE)
        {
            ScriptContext_SetupScript(LittlerootTown_ProfessorBirchsLab_EventScript_ScottAboardSSTidalCall);
            return TRUE;
        }
        if (ShouldDoRoxanneCall() == TRUE)
        {
            ScriptContext_SetupScript(RustboroCity_Gym_EventScript_RegisterRoxanne);
            return TRUE;
        }
        if (ShouldDoRivalRayquazaCall() == TRUE)
        {
            ScriptContext_SetupScript(MossdeepCity_SpaceCenter_2F_EventScript_RivalRayquazaCall);
            return TRUE;
        }
    }

    if (SafariZoneTakeStep() == TRUE)
        return TRUE;
    if (CountSSTidalStep(1) == TRUE)
    {
        ScriptContext_SetupScript(SSTidalCorridor_EventScript_ReachedStepCount);
        return TRUE;
    }
    if (TryStartMatchCall())
        return TRUE;
    return FALSE;
}

static void UNUSED ClearFriendshipStepCounter(void)
{
    VarSet(VAR_FRIENDSHIP_STEP_COUNTER, 0);
}

static void UpdateFriendshipStepCounter(void)
{
    u16 *ptr = GetVarPointer(VAR_FRIENDSHIP_STEP_COUNTER);
    int i;

    (*ptr)++;
    (*ptr) %= 128;
    if (*ptr == 0)
    {
        struct Pokemon *mon = gPlayerParty;
        for (i = 0; i < PARTY_SIZE; i++)
        {
            AdjustFriendship(mon, FRIENDSHIP_EVENT_WALKING);
            mon++;
        }
    }
}

void ClearPoisonStepCounter(void)
{
    VarSet(VAR_POISON_STEP_COUNTER, 0);
}

static bool8 UpdatePoisonStepCounter(void)
{
    u16 *ptr;

    if (gMapHeader.mapType != MAP_TYPE_SECRET_BASE)
    {
        ptr = GetVarPointer(VAR_POISON_STEP_COUNTER);
        (*ptr)++;
        (*ptr) %= 4;
        if (*ptr == 0)
        {
            switch (DoPoisonFieldEffect())
            {
            case FLDPSN_NONE:
                return FALSE;
            case FLDPSN_PSN:
                return FALSE;
            case FLDPSN_FNT:
                return TRUE;
            }
        }
    }
    return FALSE;
}

void RestartWildEncounterImmunitySteps(void)
{
    // Starts at 0 and counts up to 4 steps.
    sWildEncounterImmunitySteps = 0;
}

static bool8 CheckStandardWildEncounter(u16 metatileBehavior)
{
    if (sWildEncounterImmunitySteps < 4)
    {
        sWildEncounterImmunitySteps++;
        sPrevMetatileBehavior = metatileBehavior;
        return FALSE;
    }

    if (StandardWildEncounter(metatileBehavior, sPrevMetatileBehavior) == TRUE)
    {
        sWildEncounterImmunitySteps = 0;
        sPrevMetatileBehavior = metatileBehavior;
        return TRUE;
    }

    sPrevMetatileBehavior = metatileBehavior;
    return FALSE;
}

static bool8 TryArrowWarp(struct MapPosition *position, u16 metatileBehavior, u8 direction)
{
    s8 warpEventId = GetWarpEventAtMapPosition(&gMapHeader, position);

    if (IsArrowWarpMetatileBehavior(metatileBehavior, direction) == TRUE && warpEventId != WARP_ID_NONE)
    {
        StoreInitialPlayerAvatarState();
        SetupWarp(&gMapHeader, warpEventId, position);
        DoWarp();
        return TRUE;
    }
    return FALSE;
}

static bool8 TryStartWarpEventScript(struct MapPosition *position, u16 metatileBehavior)
{
    s8 warpEventId = GetWarpEventAtMapPosition(&gMapHeader, position);

    if (warpEventId != WARP_ID_NONE && IsWarpMetatileBehavior(metatileBehavior) == TRUE)
    {
        StoreInitialPlayerAvatarState();
        SetupWarp(&gMapHeader, warpEventId, position);
        if (MetatileBehavior_IsEscalator(metatileBehavior) == TRUE)
        {
            DoEscalatorWarp(metatileBehavior);
            return TRUE;
        }
        if (MetatileBehavior_IsLavaridgeB1FWarp(metatileBehavior) == TRUE)
        {
            DoLavaridgeGymB1FWarp();
            return TRUE;
        }
        if (MetatileBehavior_IsLavaridge1FWarp(metatileBehavior) == TRUE)
        {
            DoLavaridgeGym1FWarp();
            return TRUE;
        }
        if (MetatileBehavior_IsAquaHideoutWarp(metatileBehavior) == TRUE)
        {
            DoTeleportTileWarp();
            return TRUE;
        }
        if (MetatileBehavior_IsUnionRoomWarp(metatileBehavior) == TRUE)
        {
            DoSpinExitWarp();
            return TRUE;
        }
        if (MetatileBehavior_IsMtPyreHole(metatileBehavior) == TRUE)
        {
            ScriptContext_SetupScript(EventScript_FallDownHoleMtPyre);
            return TRUE;
        }
        if (MetatileBehavior_IsMossdeepGymWarp(metatileBehavior) == TRUE)
        {
            DoMossdeepGymWarp();
            return TRUE;
        }
        DoWarp();
        return TRUE;
    }
    return FALSE;
}

static bool8 IsWarpMetatileBehavior(u16 metatileBehavior)
{
    if (MetatileBehavior_IsWarpDoor(metatileBehavior) != TRUE
     && MetatileBehavior_IsLadder(metatileBehavior) != TRUE
     && MetatileBehavior_IsEscalator(metatileBehavior) != TRUE
     && MetatileBehavior_IsNonAnimDoor(metatileBehavior) != TRUE
     && MetatileBehavior_IsLavaridgeB1FWarp(metatileBehavior) != TRUE
     && MetatileBehavior_IsLavaridge1FWarp(metatileBehavior) != TRUE
     && MetatileBehavior_IsAquaHideoutWarp(metatileBehavior) != TRUE
     && MetatileBehavior_IsMtPyreHole(metatileBehavior) != TRUE
     && MetatileBehavior_IsMossdeepGymWarp(metatileBehavior) != TRUE
     && MetatileBehavior_IsUnionRoomWarp(metatileBehavior) != TRUE)
        return FALSE;
    return TRUE;
}

static bool8 IsArrowWarpMetatileBehavior(u16 metatileBehavior, u8 direction)
{
    switch (direction)
    {
    case DIR_NORTH:
        return MetatileBehavior_IsNorthArrowWarp(metatileBehavior);
    case DIR_SOUTH:
        return MetatileBehavior_IsSouthArrowWarp(metatileBehavior);
    case DIR_WEST:
        return MetatileBehavior_IsWestArrowWarp(metatileBehavior);
    case DIR_EAST:
        return MetatileBehavior_IsEastArrowWarp(metatileBehavior);
    }
    return FALSE;
}

static s8 GetWarpEventAtMapPosition(struct MapHeader *mapHeader, struct MapPosition *position)
{
    return GetWarpEventAtPosition(mapHeader, position->x - MAP_OFFSET, position->y - MAP_OFFSET, position->elevation);
}

static void SetupWarp(struct MapHeader *unused, s8 warpEventId, struct MapPosition *position)
{
    const struct WarpEvent *warpEvent;

    u8 trainerHillMapId = GetCurrentTrainerHillMapId();

    if (trainerHillMapId)
    {
        if (trainerHillMapId == GetNumFloorsInTrainerHillChallenge())
        {
            if (warpEventId == 0)
                warpEvent = &gMapHeader.events->warps[0];
            else
                warpEvent = SetWarpDestinationTrainerHill4F();
        }
        else if (trainerHillMapId == TRAINER_HILL_ROOF)
        {
            warpEvent = SetWarpDestinationTrainerHillFinalFloor(warpEventId);
        }
        else
        {
            warpEvent = &gMapHeader.events->warps[warpEventId];
        }
    }
    else
    {
        warpEvent = &gMapHeader.events->warps[warpEventId];
    }

    if (warpEvent->mapNum == MAP_NUM(MAP_DYNAMIC))
    {
        SetWarpDestinationToDynamicWarp(warpEvent->warpId);
    }
    else
    {
        const struct MapHeader *mapHeader;

        SetWarpDestinationToMapWarp(warpEvent->mapGroup, warpEvent->mapNum, warpEvent->warpId);
        UpdateEscapeWarp(position->x, position->y);
        mapHeader = Overworld_GetMapHeaderByGroupAndId(warpEvent->mapGroup, warpEvent->mapNum);
        if (mapHeader->events->warps[warpEvent->warpId].mapNum == MAP_NUM(MAP_DYNAMIC))
            SetDynamicWarp(mapHeader->events->warps[warpEventId].warpId, gSaveBlock1Ptr->location.mapGroup, gSaveBlock1Ptr->location.mapNum, warpEventId);
    }
}

static bool8 TryDoorWarp(struct MapPosition *position, u16 metatileBehavior, u8 direction)
{
    s8 warpEventId;

    if (direction == DIR_NORTH)
    {
        if (MetatileBehavior_IsOpenSecretBaseDoor(metatileBehavior) == TRUE)
        {
            WarpIntoSecretBase(position, gMapHeader.events);
            return TRUE;
        }

        if (MetatileBehavior_IsWarpDoor(metatileBehavior) == TRUE)
        {
            warpEventId = GetWarpEventAtMapPosition(&gMapHeader, position);
            if (warpEventId != WARP_ID_NONE && IsWarpMetatileBehavior(metatileBehavior) == TRUE)
            {
                StoreInitialPlayerAvatarState();
                SetupWarp(&gMapHeader, warpEventId, position);
                DoDoorWarp();
                return TRUE;
            }
        }
    }
    return FALSE;
}

static s8 GetWarpEventAtPosition(struct MapHeader *mapHeader, u16 x, u16 y, u8 elevation)
{
    s32 i;
    const struct WarpEvent *warpEvent = mapHeader->events->warps;
    u8 warpCount = mapHeader->events->warpCount;

    for (i = 0; i < warpCount; i++, warpEvent++)
    {
        if ((u16)warpEvent->x == x && (u16)warpEvent->y == y)
        {
            if (warpEvent->elevation == elevation || warpEvent->elevation == ELEVATION_TRANSITION)
                return i;
        }
    }
    return WARP_ID_NONE;
}

static const u8 *TryRunCoordEventScript(const struct CoordEvent *coordEvent)
{
    if (coordEvent != NULL)
    {
        if (coordEvent->script == NULL)
        {
            DoCoordEventWeather(coordEvent->trigger);
            return NULL;
        }
        if (coordEvent->trigger == TRIGGER_RUN_IMMEDIATELY)
        {
            RunScriptImmediately(coordEvent->script);
            return NULL;
        }
        if (VarGet(coordEvent->trigger) == (u8)coordEvent->index)
            return coordEvent->script;
    }
    return NULL;
}

static const u8 *GetCoordEventScriptAtPosition(struct MapHeader *mapHeader, u16 x, u16 y, u8 elevation)
{
    s32 i;
    const struct CoordEvent *coordEvents = mapHeader->events->coordEvents;
    u8 coordEventCount = mapHeader->events->coordEventCount;

    for (i = 0; i < coordEventCount; i++)
    {
        if ((u16)coordEvents[i].x == x && (u16)coordEvents[i].y == y)
        {
            if (coordEvents[i].elevation == elevation || coordEvents[i].elevation == ELEVATION_TRANSITION)
            {
                const u8 *script = TryRunCoordEventScript(&coordEvents[i]);
                if (script != NULL)
                    return script;
            }
        }
    }
    return NULL;
}

const u8 *GetCoordEventScriptAtMapPosition(struct MapPosition *position)
{
    return GetCoordEventScriptAtPosition(&gMapHeader, position->x - MAP_OFFSET, position->y - MAP_OFFSET, position->elevation);
}

static const struct BgEvent *GetBackgroundEventAtPosition(struct MapHeader *mapHeader, u16 x, u16 y, u8 elevation)
{
    u8 i;
    const struct BgEvent *bgEvents = mapHeader->events->bgEvents;
    u8 bgEventCount = mapHeader->events->bgEventCount;

    for (i = 0; i < bgEventCount; i++)
    {
        if ((u16)bgEvents[i].x == x && (u16)bgEvents[i].y == y)
        {
            if (bgEvents[i].elevation == elevation || bgEvents[i].elevation == ELEVATION_TRANSITION)
                return &bgEvents[i];
        }
    }
    return NULL;
}

bool8 TryDoDiveWarp(struct MapPosition *position, u16 metatileBehavior)
{
    if (gMapHeader.mapType == MAP_TYPE_UNDERWATER && !MetatileBehavior_IsUnableToEmerge(metatileBehavior))
    {
        if (SetDiveWarpEmerge(position->x - MAP_OFFSET, position->y - MAP_OFFSET))
        {
            StoreInitialPlayerAvatarState();
            DoDiveWarp();
            PlaySE(SE_M_DIVE);
            return TRUE;
        }
    }
    else if (MetatileBehavior_IsDiveable(metatileBehavior) == TRUE)
    {
        if (SetDiveWarpDive(position->x - MAP_OFFSET, position->y - MAP_OFFSET))
        {
            StoreInitialPlayerAvatarState();
            DoDiveWarp();
            PlaySE(SE_M_DIVE);
            return TRUE;
        }
    }
    return FALSE;
}

u8 TrySetDiveWarp(void)
{
    s16 x, y;
    u8 metatileBehavior;

    PlayerGetDestCoords(&x, &y);
    metatileBehavior = MapGridGetMetatileBehaviorAt(x, y);
    if (gMapHeader.mapType == MAP_TYPE_UNDERWATER && !MetatileBehavior_IsUnableToEmerge(metatileBehavior))
    {
        if (SetDiveWarpEmerge(x - MAP_OFFSET, y - MAP_OFFSET) == TRUE)
            return 1;
    }
    else if (MetatileBehavior_IsDiveable(metatileBehavior) == TRUE)
    {
        if (SetDiveWarpDive(x - MAP_OFFSET, y - MAP_OFFSET) == TRUE)
            return 2;
    }
    return 0;
}

const u8 *GetObjectEventScriptPointerPlayerFacing(void)
{
    u8 direction;
    struct MapPosition position;

    direction = GetPlayerMovementDirection();
    GetInFrontOfPlayerPosition(&position);
    return GetInteractedObjectEventScript(&position, MapGridGetMetatileBehaviorAt(position.x, position.y), direction);
}

int SetCableClubWarp(void)
{
    struct MapPosition position;

    GetPlayerMovementDirection();  //unnecessary
    GetPlayerPosition(&position);
    MapGridGetMetatileBehaviorAt(position.x, position.y);  //unnecessary
    SetupWarp(&gMapHeader, GetWarpEventAtMapPosition(&gMapHeader, &position), &position);
    return 0;
}
