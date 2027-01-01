/*
 * Real-Time Clock for Majora's Mask: Recompiled
 *
 * The game clock becomes the PC's local clock: 24 real hours per in-game day, 72 real hours per cycle.
 *
 * How it works
 * ------------
 * Vanilla advances save.time by 3 units per frame in Environment_UpdateTime, ahead a long list of conditions
 * (not paused, not in a cutscene, not in a textbox, scene allows time...). We leave that function alone and only
 * look at whether it advanced the clock. When it did, the result is replaced by the real time of day.
 *
 * Positions on the 3-day timeline are handled as "day * 0x10000 + units since 6:00 AM", so that they are monotonic
 * within a day (a Majora's Mask day runs 6 AM to 6 AM) and bit 15 says whether it is the day or the night half.
 *
 * The day/night handover itself belongs to the EnTest4 actor, which notices the clock crossing 6:00 and 18:00. If the
 * real clock has moved on to another half-day, the game clock is put exactly on the boundary, so each dawn, dusk and
 * moon crash still runs through the original code. Days that were missed entirely are skipped.
 */
#include "modding.h"
#include "global.h"
#include "stddef.h"
#include "recomputils.h"
#include "recompconfig.h"
#include "overlays/actors/ovl_En_Test4/z_en_test4.h"
#include "overlays/actors/ovl_Obj_Um/z_obj_um.h"

#ifdef __mips__
_Static_assert(offsetof(ObjUm, lastTime) == 0x4C8, "ObjUm layout");
_Static_assert(offsetof(EnTest4, prevTime) == 0x146, "EnTest4 layout");
#endif

// Seconds since 2020-01-01 00:00:00 in the PC's local time zone.
RECOMP_IMPORT(".", u32 realtime_local_seconds(void));

#define SECONDS_PER_DAY 86400
#define DAWN_SECONDS (6 * 3600)
#define DAWN CLOCK_TIME(6, 0)
#define DUSK CLOCK_TIME(18, 0)
#define HALF_DAY 0x8000
// Scripts nudge the clock forward by up to a minute at each transition. If the game is ahead of the real clock by no
// more than this, wait for the real clock to catch up rather than stepping backwards.
#define MAX_WAIT (10 * CLOCK_TIME_MINUTE)
// Per-frame clock increments done by individual actors and cutscene commands are at most a few units.
#define MAX_DRIFT 12
// The real clock counts as "away from the game" if it ran for this many seconds without the game clock following.
#define AWAY_SECONDS 600
// Sun's Song speeds time up by setting R_TIME_SPEED to 400.
#define MAX_NORMAL_TIME_SPEED 100

typedef enum { SKIPS_OFF, SKIPS_ON } TimeSkips;
typedef enum { MOON_WAITS, MOON_FALLS } MoonWhileAway;
typedef enum { HUD_CLOCK_24H, HUD_CLOCK_12H, HUD_CLOCK_OFF } HudClock;

/*
 * Persistent state, stored in two save fields the game never reads or writes. They are part of every save type, so the
 * state follows the file through owl saves, autosaves and file copies.
 *   unk_E5C: tag (upper 8 bits) and the real-world date of day 1 of the current cycle (lower 24 bits)
 *   unk_E60: how far time skips have pushed the game clock ahead of the real one, in seconds
 */
#define ANCHOR_TAG 0xA5000000
#define ANCHOR_TAG_MASK 0xFF000000
#define sAnchor gSaveContext.save.saveInfo.unk_E5C
#define sSkippedSeconds gSaveContext.save.saveInfo.unk_E60

typedef struct {
    s32 day;  // 1 is the first day. Not limited to 3.
    u16 time; // Same format as save.time
} ClockPos;

static u16 sExpectedTime;
static u16 sTimeBeforeUpdate;
static u8 sClockRanThisFrame;
static u8 sClockRanLastFrame;
static u32 sLastSyncSeconds;
static PlayState* sHudPlay;
static u8 sStartedCycleNow;
// Set to the current day while the clock has been put on 6:00 but EnTest4 has not started the next day yet.
static s32 sDawnPendingDay;

static u32 get_skips(void) {
    return recomp_get_config_u32("time_skips");
}

static s32 to_timeline(s32 day, u16 time) {
    return (day << 16) + (u16)(time - DAWN);
}

static u32 shifted_seconds(void) {
    u32 now = realtime_local_seconds();

    return (get_skips() == SKIPS_ON) ? now + sSkippedSeconds : now;
}

// Number of the real-world date, where the date changes at 6 AM.
static s32 shifted_date(void) {
    return (shifted_seconds() - DAWN_SECONDS) / SECONDS_PER_DAY;
}

static s32 has_anchor(void) {
    return (sAnchor & ANCHOR_TAG_MASK) == ANCHOR_TAG;
}

static void clear_anchor(void) {
    sAnchor = 0;
    sSkippedSeconds = 0;
}

// Makes the current real-world date count as the given in-game day.
static void set_anchor(s32 day) {
    sAnchor = ANCHOR_TAG | ((shifted_date() - (day - 1)) & ~ANCHOR_TAG_MASK);
}

static ClockPos real_clock(void) {
    ClockPos pos;
    u32 seconds;

    if (!has_anchor()) {
        sSkippedSeconds = 0;
        set_anchor(gSaveContext.save.day);
    }

    seconds = shifted_seconds();
    pos.day = (s32)((seconds - DAWN_SECONDS) / SECONDS_PER_DAY) - (s32)(sAnchor & ~ANCHOR_TAG_MASK) + 1;
    // 0x10000 units per 86400 seconds
    pos.time = (u16)(((seconds % SECONDS_PER_DAY) * 512) / 675);
    return pos;
}

static s32 in_normal_cycle(void) {
    return (gSaveContext.gameMode == GAMEMODE_NORMAL) && (gSaveContext.save.day >= 1) && (gSaveContext.save.day <= 3);
}

static s32 day_change_pending(void) {
    return CHECK_EVENTINF(EVENTINF_TRIGGER_DAYTELOP) || (gSaveContext.nextDayTime != NEXT_TIME_NONE);
}

static void set_game_time(u16 time) {
    gSaveContext.save.time = time;
    sExpectedTime = time;
}

static EnTest4* find_three_day_actor(PlayState* play) {
    Actor* actor = play->actorCtx.actorLists[ACTORCAT_SWITCH].first;

    while (actor != NULL) {
        if ((actor->id == ACTOR_EN_TEST4) && (actor->update != NULL)) {
            return (EnTest4*)actor;
        }
        actor = actor->next;
    }
    return NULL;
}

// The game clock is ahead of the real one, e.g. after Song of Double Time, the scarecrow's dance or Grandma's stories.
static void handle_game_ahead(s32 game, EnTest4* test4) {
    ClockPos real = real_clock();

    if (get_skips() == SKIPS_ON) {
        // Keep the skip: from now on the clock runs at real speed from the new position.
        s32 ahead = game - to_timeline(real.day, real.time);

        // Round up so the clock doesn't land just before the point that was skipped to.
        sSkippedSeconds += ((ahead * 675) + 511) / 512;
        return;
    }

    if (real.day < gSaveContext.save.day) {
        // A script moved on to the next day, or the PC's clock was moved back. The day sticks, but the time of day
        // stays real.
        set_anchor(gSaveContext.save.day);
        real = real_clock();
    }

    set_game_time(real.time);
    if (test4 != NULL) {
        test4->daytimeIndex =
            ((u16)(real.time - DAWN) & HALF_DAY) ? THREEDAY_DAYTIME_NIGHT : THREEDAY_DAYTIME_DAY;
        test4->prevTime = real.time;
    }
}

// Called on frames in which the game clock is allowed to run.
static void sync_clock(PlayState* play) {
    EnTest4* test4 = find_three_day_actor(play);
    u32 now = realtime_local_seconds();
    s32 was_away = (sLastSyncSeconds != 0) && ((s32)(now - sLastSyncSeconds) > AWAY_SECONDS);
    ClockPos real = real_clock();
    s32 game_pos = to_timeline(gSaveContext.save.day, gSaveContext.save.time);
    s32 real_pos;

    sLastSyncSeconds = now;

    if ((real.day > 3) && was_away && (recomp_get_config_u32("moon_while_away") == MOON_WAITS)) {
        set_anchor(3);
        real = real_clock();
    }
    real_pos = to_timeline(real.day, real.time);

    if ((test4 != NULL) && (((game_pos & HALF_DAY) != 0) != (test4->daytimeIndex == THREEDAY_DAYTIME_NIGHT))) {
        u16 boundary = (test4->daytimeIndex == THREEDAY_DAYTIME_NIGHT) ? DAWN : DUSK;

        // Same test as in EnTest4_HandleEvents.
        if (((s16)(gSaveContext.save.time - boundary) * (s16)(test4->prevTime - boundary)) <= 0) {
            // EnTest4 is in the middle of a day/night transition, or about to start one. Don't touch the clock until
            // it is done: it may or may not have moved on to the next day already.
            return;
        }
        // The transition is over, but EnTest4 didn't take note. This happens if a scene without a transition cutscene
        // is entered at exactly 6:00.
        test4->daytimeIndex ^= 1;
    }

    if ((game_pos >> 15) == (real_pos >> 15)) {
        if (game_pos <= real_pos) {
            set_game_time(real.time);
        } else if ((game_pos - real_pos) > MAX_WAIT) {
            handle_game_ahead(game_pos, test4);
        }
    } else if (real_pos > game_pos) {
        s32 is_night = (game_pos & HALF_DAY) != 0;

        if (test4 != NULL) {
            if ((play->transitionMode != TRANS_MODE_OFF) || (play->transitionTrigger != TRANS_TRIGGER_OFF)) {
                // EnTest4 can't act while the scene is changing. Stay short of the boundary until it can: a scene that
                // is entered at exactly 6:00 would start the same day over.
                return;
            }
            if (real.day > gSaveContext.save.day) {
                // Go straight to the last dawn instead of playing every dusk and dawn on the way there.
                while ((gSaveContext.save.day < 3) && (gSaveContext.save.day < (real.day - 1))) {
                    Sram_IncrementDay();
                }
                test4->daytimeIndex = THREEDAY_DAYTIME_NIGHT;
                test4->prevTime = DAWN - 1;
                set_game_time(DAWN);
                sDawnPendingDay = gSaveContext.save.day;
            } else {
                // Put the clock on the boundary and let EnTest4 take it from there.
                set_game_time(DUSK);
            }
        } else if (is_night) {
            // Nothing here can start a new day. Wait at the last moment of the night for a scene that can.
            set_game_time(DAWN - 1);
        } else {
            set_game_time(DUSK + CLOCK_TIME_MINUTE);
        }
    } else if ((game_pos - real_pos) > MAX_WAIT) {
        handle_game_ahead(game_pos, test4);
    }
}

RECOMP_HOOK("Environment_UpdateTime")
void realtime_before_update_time(PlayState* play, EnvironmentContext* envCtx, PauseContext* pauseCtx,
                                 MessageContext* msgCtx, GameOverContext* gameOverCtx) {
    sHudPlay = play;
    sTimeBeforeUpdate = gSaveContext.save.time;
}

RECOMP_HOOK_RETURN("Environment_UpdateTime")
void realtime_after_update_time(void) {
    u16 time;

    if (!in_normal_cycle() || (gSaveContext.save.time == sTimeBeforeUpdate) ||
        (R_TIME_SPEED > MAX_NORMAL_TIME_SPEED)) {
        return;
    }

    // Undo the vanilla increment.
    set_game_time(sTimeBeforeUpdate);
    sClockRanThisFrame = true;

    if (!day_change_pending()) {
        sync_clock(sHudPlay);
    }

    // Redo the rest of Environment_UpdateTime with the corrected time.
    time = gSaveContext.save.time;
    if ((gSaveContext.skyboxTime >= DAWN) || (time < DAWN) || (time >= (DAWN + 0x10))) {
        gSaveContext.skyboxTime = time;
    }
    gSaveContext.save.isNight = (time >= DUSK) || (time < DAWN);
}

RECOMP_CALLBACK("*", recomp_on_play_update)
void realtime_on_play_update(PlayState* play) {
    if (gSaveContext.save.day == 0) {
        // A new cycle is about to start. Its first day is whichever day it is when the clock first runs.
        clear_anchor();
    }

    sClockRanLastFrame = sClockRanThisFrame;
    sClockRanThisFrame = false;
    sExpectedTime = gSaveContext.save.time;

    if (in_normal_cycle()) {
        // Inverted Song of Time can't slow down real time, and Song of Double Time may only skip if allowed to. Both
        // then get the game's own "your notes echoed far, but nothing happened" response.
        gSaveContext.save.timeSpeedOffset = 0;
        play->interfaceCtx.restrictions.invSongOfTime = 1;
        if (get_skips() == SKIPS_OFF) {
            play->interfaceCtx.restrictions.songOfDoubleTime = 1;
        }
    }
}

RECOMP_CALLBACK("*", recomp_after_play_update)
void realtime_after_play_update(PlayState* play) {
    s32 drift = (s16)(gSaveContext.save.time - sExpectedTime);

    // Races, the telescope and some conversations run the clock by themselves at vanilla speed.
    if (in_normal_cycle() && (play->csCtx.state == CS_STATE_IDLE) && (drift != 0) && (drift >= -MAX_DRIFT) &&
        (drift <= MAX_DRIFT) && (R_TIME_SPEED <= MAX_NORMAL_TIME_SPEED)) {
        gSaveContext.save.time = sExpectedTime;
        sClockRanThisFrame = true;
    }
}

// Cremia's wagon only moves on frames where the clock has changed since the last one. The real clock stays on the same
// unit for over a second, so tell the wagon directly whether the clock is running.
RECOMP_HOOK("ObjUm_Update")
void realtime_before_wagon_update(Actor* thisx, PlayState* play) {
    ObjUm* this = (ObjUm*)thisx;

    if (in_normal_cycle()) {
        this->lastTime = gSaveContext.save.time - (sClockRanLastFrame ? 1 : 0);
    }
}

// Before a scene is set up, bring the time of day up to date so that it starts out with the right actors and lighting.
RECOMP_CALLBACK("*", recomp_on_play_init)
void realtime_on_play_init(PlayState* play) {
    ClockPos real;
    s32 game_pos;
    s32 real_pos;

    if (gSaveContext.save.day == 0) {
        clear_anchor();
    }

    sStartedCycleNow = false;
    if (in_normal_cycle() && !day_change_pending() && !has_anchor() && (gSaveContext.save.day == 1) &&
        (gSaveContext.save.time == DAWN)) {
        // A new cycle. Start day 1 at the current time rather than at dawn, unless it happens to be dawn.
        real = real_clock();
        if ((u16)(real.time - DAWN) > MAX_WAIT) {
            set_game_time(real.time);
            sStartedCycleNow = true;
        }
        return;
    }

    if (in_normal_cycle() && !day_change_pending() && (gSaveContext.save.time == DAWN) &&
        (sDawnPendingDay == gSaveContext.save.day)) {
        // The scene was left in the instant before its EnTest4 could end the day. Let the new one do it.
        set_game_time(DAWN - 1);
    }
    sDawnPendingDay = 0;

    // Exactly 6:00 is how the game requests the dawn cutscene.
    if (!in_normal_cycle() || day_change_pending() || (gSaveContext.save.time == DAWN) ||
        (gSaveContext.save.cutsceneIndex >= 0xFFF0) ||
        ((gSaveContext.nextCutsceneIndex != 0xFFEF) && (gSaveContext.nextCutsceneIndex != 0))) {
        return;
    }

    real = real_clock();
    game_pos = to_timeline(gSaveContext.save.day, gSaveContext.save.time);
    real_pos = to_timeline(real.day, real.time);

    if (game_pos > (real_pos + MAX_WAIT)) {
        handle_game_ahead(game_pos, NULL);
        if (get_skips() == SKIPS_ON) {
            // Leave the time as is. Exactly 18:00 makes the scene announce the night.
            return;
        }
        real = real_clock();
        real_pos = to_timeline(real.day, real.time);
        game_pos = to_timeline(gSaveContext.save.day, gSaveContext.save.time);
    }
    if (((game_pos >> 15) == (real_pos >> 15)) && (game_pos < real_pos)) {
        set_game_time(real.time);
    }
}

// The dawn transition normally does this for a new cycle.
RECOMP_CALLBACK("*", recomp_after_play_init)
void realtime_after_play_init(PlayState* play) {
    if (sStartedCycleNow) {
        sStartedCycleNow = false;
        Interface_NewDay(play, gSaveContext.save.day);
    }
}

// Loading an owl save or autosave: account for the days that passed while the game was closed.
RECOMP_CALLBACK("*", recomp_after_load_save)
void realtime_after_load_save(struct FileSelectState* fileSelect, SramContext* sramCtx) {
    ClockPos real;

    sLastSyncSeconds = 0;
    sClockRanThisFrame = false;
    sClockRanLastFrame = false;

    // Saves made by the Song of Time start a new cycle from this entrance. The isOwlSave flag is already reset by now.
    if ((gSaveContext.save.entrance == ENTRANCE(CUTSCENE, 0)) || (gSaveContext.save.day < 1) ||
        (gSaveContext.save.day > 3)) {
        clear_anchor();
        return;
    }

    real = real_clock();
    if (real.day < gSaveContext.save.day) {
        // The PC's date was moved back.
        set_anchor(gSaveContext.save.day);
        real = real_clock();
    } else if (real.day > 3) {
        if (recomp_get_config_u32("moon_while_away") == MOON_WAITS) {
            set_anchor(3);
            real = real_clock();
        } else {
            // Spawn just before the end. The clock then runs out as soon as it starts moving.
            real.day = 3;
            real.time = CLOCK_TIME(5, 58);
        }
    }

    while (gSaveContext.save.day < real.day) {
        Sram_IncrementDay();
    }

    // Exactly 6:00 would make the scene start yet another day.
    if (((u16)(real.time - DAWN)) < CLOCK_TIME_MINUTE) {
        real.time = DAWN + CLOCK_TIME_MINUTE;
    }
    gSaveContext.save.time = real.time;
    gSaveContext.save.isNight = (real.time >= DUSK) || (real.time < DAWN);
}

// Song of Time, and beating the game.
RECOMP_HOOK("Sram_SaveEndOfCycle")
void realtime_on_end_of_cycle(PlayState* play) {
    clear_anchor();
}

// Digital readout under the clock. Skipped whenever the rest of the HUD is hidden or the scene has no flow of time.
RECOMP_HOOK("Interface_DrawClock")
void realtime_before_draw_clock(PlayState* play) {
    sHudPlay = play;
}

RECOMP_HOOK_RETURN("Interface_DrawClock")
void realtime_after_draw_clock(void) {
    PlayState* play = sHudPlay;
    u32 style = recomp_get_config_u32("hud_clock");
    GfxPrint printer;
    u32 seconds;
    s32 ahead;
    s32 minutes;
    s32 hour;
    s32 alpha;

    if ((style == HUD_CLOCK_OFF) || !in_normal_cycle() || (R_TIME_SPEED == 0) || IS_PAUSED(&play->pauseCtx) ||
        (play->msgCtx.msgMode != MSGMODE_NONE)) {
        return;
    }

    alpha = play->interfaceCtx.bAlpha;
    if (alpha == 0) {
        return;
    }

    // A unit of game time is longer than a second, so take the minutes from the real clock whenever the two agree.
    seconds = shifted_seconds() % SECONDS_PER_DAY;
    ahead = (s16)(gSaveContext.save.time - (u16)((seconds * 512) / 675));
    if ((ahead >= -CLOCK_TIME_MINUTE) && (ahead <= MAX_WAIT)) {
        minutes = seconds / 60;
    } else {
        minutes = ((u32)gSaveContext.save.time * 1440) >> 16;
    }
    hour = minutes / 60;
    minutes %= 60;

    OPEN_DISPS(play->state.gfxCtx);

    GfxPrint_Init(&printer);
    GfxPrint_Open(&printer, OVERLAY_DISP);
    GfxPrint_SetColor(&printer, 255, 255, 155, alpha);
    // Characters are 8 pixels wide.
    if (style == HUD_CLOCK_12H) {
        GfxPrint_SetPosPx(&printer, 160 - (8 * 8) / 2, 221);
        GfxPrint_Printf(&printer, "%2d:%02d %s", ((hour + 11) % 12) + 1, minutes, (hour < 12) ? "AM" : "PM");
    } else {
        GfxPrint_SetPosPx(&printer, 160 - (5 * 8) / 2, 221);
        GfxPrint_Printf(&printer, "%02d:%02d", hour, minutes);
    }
    OVERLAY_DISP = GfxPrint_Close(&printer);
    GfxPrint_Destroy(&printer);

    // GfxPrint leaves its own render state ahead.
    Gfx_SetupDL39_Overlay(play->state.gfxCtx);

    CLOSE_DISPS(play->state.gfxCtx);
}
