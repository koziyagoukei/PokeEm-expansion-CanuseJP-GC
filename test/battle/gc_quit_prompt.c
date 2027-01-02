#include "global.h"
#include "test/test.h"
#include "event_data.h"
#include "frontier_gc_battle.h"
#include "frontier_gc_rental.h"
#include "gc_extension.h"
#include "main.h"
#include "malloc.h"
#include "palette.h"
#include "script.h"
#include "task.h"
#include "constants/opponents.h"

// M4-B1o (gba-gc-extension docs/b1o-quit-prompt.md): B gives a battle up only
// through a "Stop the battle?" prompt with No chosen first. The mode's own
// handler gets states as the GameCube sends them and keys as the main loop
// does; what it would send back is read with the action opcode.

void FrontierGcBattle_Start(void);

static void AfterStart(void)
{
    ResetTasks();
    ResetPaletteFadeControl();
    UnlockPlayerFieldControls();
}

enum { RENTAL_SINGLE = 1, RENTAL_DOUBLE = 2 };

static const struct GcModeHandler *Begin(u32 format, u32 rental)
{
    const struct GcModeHandler *mode;
    const u8 *reason = NULL;
    if (rental)
    {
        const u8 picks[GC_RENTAL_TEAM] = {1, 0, 2};
        FrontierGcRental_TestSetFormat(rental == RENTAL_DOUBLE ? GC_RENTAL_DOUBLE : GC_RENTAL_SINGLE);
        FrontierGcRental_TestSetTeam(picks, 0);
        FrontierGcBattle_StartRental();
    }
    else
    {
        gSpecialVar_0x8004 = 0;
        gSpecialVar_0x8005 = TRAINER_CALVIN_1;
        gSpecialVar_0x8006 = 0x8000 | format;
        FrontierGcBattle_Start();
    }
    AfterStart();
    mode = FrontierGcBattle_TestMode();
    EXPECT(mode->init(&reason));
    return mode;
}

static void End(const struct GcModeHandler *mode)
{
    mode->free();
    GcExtension_SetExtraMons(NULL, 0);
    FrontierGcRental_TakeOutcome();
    gMain.newKeys = gMain.heldKeys = gMain.newAndRepeatedKeys = 0;
}

static void Press(const struct GcModeHandler *mode, u16 key)
{
    gMain.newKeys = gMain.heldKeys = gMain.newAndRepeatedKeys = key;
    mode->input();
    gMain.newKeys = gMain.heldKeys = gMain.newAndRepeatedKeys = 0;
    mode->input();
}

// Held: new on the first frame, then repeated as the main loop repeats it.
static void Hold(const struct GcModeHandler *mode, u16 key, u32 frames)
{
    gMain.heldKeys = key;
    for (u32 i = 0; i < frames; i++)
    {
        gMain.newKeys = i == 0 ? key : 0;
        gMain.newAndRepeatedKeys = i == 0 || (i >= 40 && i % 5 == 0) ? key : 0;
        mode->input();
    }
    gMain.newKeys = gMain.heldKeys = gMain.newAndRepeatedKeys = 0;
}

static EWRAM_DATA u8 sClosedSlots = 0;  // move slots that the GameCube says cannot be chosen

static void SendState(const struct GcModeHandler *mode, u32 phase, u32 active, u32 actor, u32 token, u32 reserves)
{
    BattleRosterState *s = AllocZeroed(sizeof(*s));
    u8 *bytes = AllocZeroed(BATTLE_VOLATILE_STATE_BYTES);
    u8 out[16];
    u16 outLength = 0;
    s->field_state.phase = phase;
    s->field_state.turn = 3;
    s->field_state.actor = actor;
    s->field_state.token = token;
    for (u32 side = 0; side < 2; side++)
        for (u32 pos = 0; pos < BATTLE_FIELD_SLOTS; pos++)
        {
            const bool32 empty = pos >= active || (phase == BPHASE_REPLACE && side == 0 && pos == actor);
            s->field_state.field[side][pos] = (BattleFieldMon){
                empty ? BATTLE_SLOT_NONE : GC_EXTRA_SLOT_BASE + side * 3 + pos, empty ? 0 : 50, empty ? 0 : 50};
        }
    for (u32 pos = 0; pos < active; pos++)
        for (u32 m = 0; m < MAX_MON_MOVES; m++)
        {
            s->field_state.pp[pos][m] = 7;
            s->field_state.targets[pos][m] = sClosedSlots & (1u << m) ? 0 : (1u << active) - 1;
        }
    for (u32 i = 0; i < BATTLE_MAX_PER_SIDE; i++)
        s->player[i] = (BattleFieldMon){i < 3 ? GC_EXTRA_SLOT_BASE + i : BATTLE_SLOT_NONE, i < 3 ? 50 : 0, i < 3 ? 50 : 0};
    s->reserves = reserves;
    EXPECT_EQ(mode->handleApp(BATTLE_OP_STATE_ROSTER, bytes, battle_volatile_state_encode(s, bytes), out, &outLength), APP_OK);
    Free(bytes);
    Free(s);
}

static BattleMultiAction Sent(const struct GcModeHandler *mode)
{
    u8 bytes[16] = {0};
    u16 length = 0;
    BattleMultiAction a = {0};
    EXPECT_EQ(mode->handleApp(BATTLE_OP_ACTION_ROSTER, NULL, 0, bytes, &length), APP_OK);
    EXPECT(battle_pivot_action_decode(bytes, length, &a));
    return a;
}

#define EXPECT_NOTHING_SENT(mode) EXPECT_EQ(Sent(mode).action, BACTION_NONE)

TEST("GC quit prompt: B asks with No first, and holding or tapping B never gives up")
{
    const struct GcModeHandler *mode = Begin(0, TRUE);
    SendState(mode, BPHASE_CHOOSE, 1, 0, 9, 6);
    Press(mode, B_BUTTON);
    EXPECT(FrontierGcBattle_TestQuitPromptOpen());
    EXPECT_NOTHING_SENT(mode);
    Press(mode, A_BUTTON);  // No
    EXPECT(!FrontierGcBattle_TestQuitPromptOpen());
    EXPECT_NOTHING_SENT(mode);
    Hold(mode, B_BUTTON, 300);
    EXPECT(FrontierGcBattle_TestQuitPromptOpen());
    EXPECT_NOTHING_SENT(mode);
    for (u32 i = 0; i < 101; i++)
    {
        Press(mode, B_BUTTON);
        EXPECT_NOTHING_SENT(mode);
    }
    EXPECT(!FrontierGcBattle_TestQuitPromptOpen());
    // Yes, then B: still no.
    Press(mode, B_BUTTON);
    Press(mode, DPAD_UP);
    Press(mode, B_BUTTON);
    EXPECT(!FrontierGcBattle_TestQuitPromptOpen());
    EXPECT_NOTHING_SENT(mode);
    // The next prompt starts on No again.
    Press(mode, B_BUTTON);
    Press(mode, A_BUTTON);
    EXPECT_NOTHING_SENT(mode);
    // Yes and back to No.
    Press(mode, B_BUTTON);
    Press(mode, DPAD_UP);
    Press(mode, DPAD_DOWN);
    Press(mode, A_BUTTON);
    EXPECT_NOTHING_SENT(mode);
    End(mode);
}

TEST("GC quit prompt: Yes gives up, for the command it was asked at")
{
    const struct GcModeHandler *mode = Begin(0, TRUE);
    BattleMultiAction a;
    SendState(mode, BPHASE_CHOOSE, 1, 0, 9, 6);
    Press(mode, B_BUTTON);
    Press(mode, DPAD_UP);
    EXPECT_NOTHING_SENT(mode);
    Press(mode, A_BUTTON);
    a = Sent(mode);
    EXPECT_EQ(a.action, BACTION_FORFEIT);
    EXPECT_EQ(a.token, 9);
    EXPECT_EQ(a.actor, 0);
    EXPECT_EQ(a.flags, 0);
    End(mode);
}

TEST("GC quit prompt: after No the same choice sends the same command")
{
    u32 cancels = 0;
    PARAMETRIZE { cancels = 0; }
    PARAMETRIZE { cancels = 1; }
    PARAMETRIZE { cancels = 5; }
    const struct GcModeHandler *mode = Begin(0, TRUE);
    BattleMultiAction a;
    SendState(mode, BPHASE_CHOOSE, 1, 0, 11, 6);
    for (u32 i = 0; i < cancels; i++)
    {
        Press(mode, B_BUTTON);
        Press(mode, i & 1 ? A_BUTTON : B_BUTTON);
    }
    Press(mode, A_BUTTON);
    Press(mode, DPAD_DOWN);
    Press(mode, DPAD_DOWN);
    Press(mode, A_BUTTON);
    EXPECT_NOTHING_SENT(mode);  // the target is asked
    Press(mode, A_BUTTON);
    a = Sent(mode);
    EXPECT_EQ(a.action, BACTION_MOVE);
    EXPECT_EQ(a.move_slot, 2);
    EXPECT_EQ(a.target, 0);
    EXPECT_EQ(a.token, 11);
    End(mode);
}

TEST("GC quit prompt: B on the move, target and switch screens goes back one step, as before")
{
    const struct GcModeHandler *mode = Begin(0, TRUE);
    SendState(mode, BPHASE_CHOOSE, 1, 0, 9, 6);
    Press(mode, A_BUTTON);  // the moves
    Press(mode, A_BUTTON);  // the target
    Press(mode, B_BUTTON);  // the moves
    EXPECT(!FrontierGcBattle_TestQuitPromptOpen());
    Press(mode, B_BUTTON);  // the command
    EXPECT(!FrontierGcBattle_TestQuitPromptOpen());
    Press(mode, START_BUTTON);  // the party
    Press(mode, B_BUTTON);      // the command
    EXPECT(!FrontierGcBattle_TestQuitPromptOpen());
    EXPECT_NOTHING_SENT(mode);
    Press(mode, B_BUTTON);
    EXPECT(FrontierGcBattle_TestQuitPromptOpen());
    End(mode);
}

TEST("GC quit prompt: a replacement and a pivot ask too, and No keeps the cursor")
{
    u32 phase = 0;
    PARAMETRIZE { phase = BPHASE_REPLACE; }
    PARAMETRIZE { phase = BPHASE_PIVOT; }
    const struct GcModeHandler *mode = Begin(0, TRUE);
    BattleMultiAction a;
    SendState(mode, phase, 1, 0, 20, 6);  // entries 1 and 2
    Press(mode, DPAD_DOWN);               // from 1 to 2
    Press(mode, B_BUTTON);
    EXPECT(FrontierGcBattle_TestQuitPromptOpen());
    Press(mode, B_BUTTON);
    EXPECT_NOTHING_SENT(mode);
    Press(mode, A_BUTTON);
    a = Sent(mode);
    EXPECT_EQ(a.action, phase == BPHASE_PIVOT ? BACTION_PIVOT : BACTION_REPLACE);
    EXPECT_EQ(a.target, 2);
    SendState(mode, phase, 1, 0, 21, 6);
    Press(mode, B_BUTTON);
    Press(mode, DPAD_UP);
    Press(mode, A_BUTTON);
    a = Sent(mode);
    EXPECT_EQ(a.action, BACTION_FORFEIT);
    EXPECT_EQ(a.token, 21);
    End(mode);
}

// The GameCube keeps the first ally's command; No must send nothing, and the
// second one's command must be the one it waits for.
TEST("GC quit prompt: No at the second ally of a Double leaves the command it waits for")
{
    const struct GcModeHandler *mode = Begin(BATTLE_FORMAT_DOUBLE, FALSE);
    BattleMultiAction a;
    SendState(mode, BPHASE_CHOOSE, 2, 0, 30, 0);
    Press(mode, A_BUTTON);
    Press(mode, A_BUTTON);
    Press(mode, DPAD_RIGHT);
    Press(mode, A_BUTTON);
    a = Sent(mode);
    EXPECT_EQ(a.action, BACTION_MOVE);
    EXPECT_EQ(a.actor, 0);
    EXPECT_EQ(a.target, 1);
    SendState(mode, BPHASE_CHOOSE, 2, 1, 31, 0);
    Press(mode, B_BUTTON);
    EXPECT(FrontierGcBattle_TestQuitPromptOpen());
    EXPECT_NOTHING_SENT(mode);
    Press(mode, A_BUTTON);
    a = Sent(mode);
    EXPECT_EQ(a.action, BACTION_NONE);
    EXPECT_EQ(a.actor, 1);
    EXPECT_EQ(a.token, 31);
    Press(mode, A_BUTTON);
    Press(mode, DPAD_DOWN);
    Press(mode, A_BUTTON);
    Press(mode, A_BUTTON);
    a = Sent(mode);
    EXPECT_EQ(a.action, BACTION_MOVE);
    EXPECT_EQ(a.actor, 1);
    EXPECT_EQ(a.move_slot, 1);
    EXPECT_EQ(a.token, 31);
    End(mode);
}

// A link lost while it is open: the new battle's first state closes it.
TEST("GC quit prompt: a new state closes the prompt, and leaving a begun battle is asked")
{
    const struct GcModeHandler *mode = Begin(0, TRUE);
    EXPECT(!mode->confirmLeave());  // nothing has begun
    SendState(mode, BPHASE_CHOOSE, 1, 0, 9, 6);
    EXPECT(mode->confirmLeave());
    Press(mode, B_BUTTON);
    Press(mode, DPAD_UP);
    SendState(mode, BPHASE_CHOOSE, 1, 0, 1, 6);
    EXPECT(!FrontierGcBattle_TestQuitPromptOpen());
    EXPECT_NOTHING_SENT(mode);
    Press(mode, B_BUTTON);
    Press(mode, A_BUTTON);  // on No again
    EXPECT_NOTHING_SENT(mode);
    End(mode);
}

// M4-B1p: the Double rental battle.

TEST("GC rental Double: B steps back to another move and target, and sends nothing")
{
    const struct GcModeHandler *mode = Begin(0, RENTAL_DOUBLE);
    BattleMultiAction a;
    SendState(mode, BPHASE_CHOOSE, 2, 0, 40, 1u << 2);
    Press(mode, A_BUTTON);    // the moves
    Press(mode, A_BUTTON);    // the first move's target, the left foe
    Press(mode, DPAD_RIGHT);  // the right foe
    Press(mode, B_BUTTON);    // the moves
    EXPECT_NOTHING_SENT(mode);
    Press(mode, DPAD_DOWN);
    Press(mode, A_BUTTON);    // the second move's target, from the left again
    Press(mode, B_BUTTON);
    Press(mode, B_BUTTON);    // the command
    EXPECT(!FrontierGcBattle_TestQuitPromptOpen());
    EXPECT_NOTHING_SENT(mode);
    Press(mode, START_BUTTON);  // the reserve
    Press(mode, B_BUTTON);
    EXPECT_NOTHING_SENT(mode);
    Press(mode, A_BUTTON);
    Press(mode, DPAD_DOWN);
    Press(mode, DPAD_DOWN);
    Press(mode, A_BUTTON);
    Press(mode, DPAD_RIGHT);
    Press(mode, A_BUTTON);
    a = Sent(mode);
    EXPECT_EQ(a.action, BACTION_MOVE);
    EXPECT_EQ(a.actor, 0);
    EXPECT_EQ(a.move_slot, 2);
    EXPECT_EQ(a.target, 1);
    // The second one: back from its target to the command and on to the reserve.
    SendState(mode, BPHASE_CHOOSE, 2, 1, 41, 1u << 2);
    Press(mode, A_BUTTON);
    Press(mode, A_BUTTON);
    Press(mode, B_BUTTON);
    Press(mode, B_BUTTON);
    Press(mode, B_BUTTON);
    EXPECT(FrontierGcBattle_TestQuitPromptOpen());
    Press(mode, B_BUTTON);
    EXPECT_NOTHING_SENT(mode);
    Press(mode, START_BUTTON);
    Press(mode, A_BUTTON);
    a = Sent(mode);
    EXPECT_EQ(a.action, BACTION_SWITCH);
    EXPECT_EQ(a.actor, 1);
    EXPECT_EQ(a.target, 2);
    EXPECT_EQ(a.token, 41);
    End(mode);
}

TEST("GC rental Double: a move the GameCube closes is passed over and never sent")
{
    const struct GcModeHandler *mode = Begin(0, RENTAL_DOUBLE);
    BattleMultiAction a;
    sClosedSlots = 1u << 0 | 1u << 2;  // as Assault Vest closes status moves
    SendState(mode, BPHASE_CHOOSE, 2, 0, 50, 1u << 2);
    sClosedSlots = 0;
    Press(mode, A_BUTTON);  // on the first open one, slot 1
    for (u32 i = 0; i < 6; i++)
    {
        Press(mode, i & 2 ? DPAD_UP : DPAD_DOWN);
        Press(mode, A_BUTTON);  // its target
        EXPECT_NOTHING_SENT(mode);
        Press(mode, B_BUTTON);
    }
    Press(mode, A_BUTTON);
    Press(mode, A_BUTTON);
    a = Sent(mode);
    EXPECT_EQ(a.action, BACTION_MOVE);
    EXPECT(a.move_slot == 1 || a.move_slot == 3);
    End(mode);
    // Every slot closed: A opens nothing.
    mode = Begin(0, RENTAL_DOUBLE);
    sClosedSlots = 0xF;
    SendState(mode, BPHASE_CHOOSE, 2, 0, 60, 1u << 2);
    sClosedSlots = 0;
    for (u32 i = 0; i < 4; i++)
        Press(mode, A_BUTTON);
    EXPECT_NOTHING_SENT(mode);
    End(mode);
}
