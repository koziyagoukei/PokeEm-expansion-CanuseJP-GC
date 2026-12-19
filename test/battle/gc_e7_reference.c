#include "global.h"
#include "test/battle.h"

// M4-B1d-a (gba-gc-extension docs/b1d-e7-design.md): what this build's
// Expansion does for the eight E7 action limits, measured by battles before
// any GC or exporter change:
//   Choice Band / Specs / Scarf, Assault Vest, Taunt, Encore, Disable, Torment.
// Each case runs a short battle and, at the end of its last turn (the battle
// ends when the next selection would start), prints one E7REF line with the
// subject's limit state, read the way the game reads it:
//   sel     per slot, the first reason CheckMoveLimitations gives in its own
//           order: '-' selectable, 'E' empty slot, 'P' no PP, 'D' disabled,
//           'T' tormented, 'U' taunted, 'N' encore, 'C' choice lock,
//           'V' Assault Vest, 'O' another limit. "PPPP"-like lines (no '-')
//           mean the next selection is Struggle.
//   pp      the PP left in each slot; last / res: gLastMoves (the last move
//           that ran, Torment's and Encore's subject) and gLastResultingMoves
//           (MOVE_UNAVAILABLE = 0xFFFF after a move that could not run)
//   choiced gBattleStruct->choicedMove; enc encoredMove/slot/timer;
//           dis disabledMove/timer; taunt timer; torment flag/timer.
// A timeline case runs the same script for 1..N turns (PARAMETRIZE n), so the
// lines of one case show the state after each turn. The EXPECTs hold the facts
// the GC must reproduce; the prints are the raw record the GC tests use.
// No exporter or GC code is changed by this file.

#define ROLL WITH_RNG(RNG_DAMAGE_MODIFIER, 0)

// Script actions besides a move id.
#define E7_FORCED   0xFFF0u   // Fight chosen, the game picks (Encore / Struggle)
#define E7_SKIP     0xFFF1u   // no choice (recharge, the charge move's second turn)
#define E7_SW(i)    (0xFFE0u + (i))
#define E7_IS_SW(m) ((m) >= 0xFFE0u && (m) < 0xFFF0u)
#define E7_ACT(b, m)                                   \
    do {                                               \
        if ((m) == E7_FORCED) FORCED_MOVE(b);          \
        else if ((m) == E7_SKIP) SKIP_TURN(b);         \
        else if (E7_IS_SW(m)) SWITCH(b, (m) - 0xFFE0u); \
        else MOVE(b, (m));                             \
    } while (0)
#define E7_RUN(n, p, o) \
    for (u32 k_ = 0; k_ < (n); k_++) TURN { E7_ACT(player, (p)[k_]); E7_ACT(opponent, (o)[k_]); }

static const u32 sE7Checks[] = {
    MOVE_LIMITATION_ZEROMOVE, MOVE_LIMITATION_PP, MOVE_LIMITATION_DISABLED, MOVE_LIMITATION_TORMENTED,
    MOVE_LIMITATION_TAUNT, MOVE_LIMITATION_ENCORE, MOVE_LIMITATION_CHOICE_ITEM, MOVE_LIMITATION_ASSAULT_VEST,
};
static const char sE7Codes[] = "EPDTUNCV";

// The slots the battler may select (bit i = slot i), as the game decides.
static u32 E7Selectable(enum BattlerId b)
{
    return ~CheckMoveLimitations(b, 0, MOVE_LIMITATIONS_ALL) & 0xF;
}

static void E7Reasons(enum BattlerId b, char out[MAX_MON_MOVES + 1])
{
    u32 all = CheckMoveLimitations(b, 0, MOVE_LIMITATIONS_ALL);
    for (u32 i = 0; i < MAX_MON_MOVES; i++)
    {
        out[i] = '-';
        if (!(all & (1u << i)))
            continue;
        out[i] = 'O';
        for (u32 c = 0; c < ARRAY_COUNT(sE7Checks); c++)
        {
            if (CheckMoveLimitations(b, 0, sE7Checks[c]) & (1u << i))
            {
                out[i] = sE7Codes[c];
                break;
            }
        }
    }
    out[MAX_MON_MOVES] = '\0';
}

static void E7Dump(const char *tag, u32 n, enum BattlerId b)
{
    char sel[MAX_MON_MOVES + 1];
    const struct BattlePokemon *m = &gBattleMons[b];
    E7Reasons(b, sel);
    Test_MgbaPrintf("E7REF %s n=%d b=%d sel=%s moves=%d/%d/%d/%d pp=%d/%d/%d/%d last=%d res=%d choiced=%d "
                    "enc=%d/%d/%d dis=%d/%d taunt=%d torment=%d/%d item=%d hp=%d party=%d",
                    tag, n, b, sel, m->moves[0], m->moves[1], m->moves[2], m->moves[3],
                    m->pp[0], m->pp[1], m->pp[2], m->pp[3], gLastMoves[b], gLastResultingMoves[b],
                    gBattleStruct->choicedMove[b], m->volatiles.encoredMove, m->volatiles.encoredMovePos,
                    m->volatiles.encoreTimer, m->volatiles.disabledMove, m->volatiles.disableTimer,
                    m->volatiles.tauntTimer, m->volatiles.torment, m->volatiles.tormentTimer, m->item, m->hp,
                    gBattlerPartyIndexes[b]);
}

// ===================================================================== Taunt

// Taunt used before the target moves lasts 3 turns (B_TAUNT_TIMER - 1, minus
// one): the status move it chose this turn fails, and its status moves stay
// unselectable for the next 2 turns. The timer falls at each end of turn.
SINGLE_BATTLE_TEST("GC E7 reference: Taunt before the target acts (3 turns, chosen status move fails)")
{
    static const u16 p[] = {MOVE_GROWL, MOVE_SCRATCH, MOVE_SCRATCH, MOVE_GROWL};
    static const u16 o[] = {MOVE_TAUNT, MOVE_CELEBRATE, MOVE_CELEBRATE, MOVE_CELEBRATE};
    u32 n = 0;
    PARAMETRIZE { n = 1; }
    PARAMETRIZE { n = 2; }
    PARAMETRIZE { n = 3; }
    PARAMETRIZE { n = 4; }
    GIVEN {
        ASSUME(GetMoveEffect(MOVE_TAUNT) == EFFECT_TAUNT);
        ASSUME(IsBattleMoveStatus(MOVE_GROWL));
        PLAYER(SPECIES_WOBBUFFET) { Speed(1); Moves(MOVE_SCRATCH, MOVE_GROWL); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(2); Ability(ABILITY_TELEPATHY); Moves(MOVE_TAUNT, MOVE_CELEBRATE); }
    } WHEN {
        E7_RUN(n, p, o);
    } THEN {
        E7Dump("taunt-before", n, B_BATTLER_0);
        static const u8 timer[] = {0, 2, 1, 0, 0};
        EXPECT_EQ((u32)player->volatiles.tauntTimer, timer[n]);
        EXPECT_EQ(E7Selectable(B_BATTLER_0), (n <= 2) ? 0x1 : 0x3);
        if (n == 1)
        {
            EXPECT_EQ(player->pp[1], GetMovePP(MOVE_GROWL));  // failed before the PP step
            EXPECT_EQ(gLastMoves[B_BATTLER_0], MOVE_NONE);    // and is not the last move
        }
    }
}

// Taunt used after the target moved lasts 4 turns: 3 turns without status moves.
SINGLE_BATTLE_TEST("GC E7 reference: Taunt after the target acted (4 turns)")
{
    static const u16 p[] = {MOVE_SCRATCH, MOVE_SCRATCH, MOVE_SCRATCH, MOVE_SCRATCH, MOVE_GROWL};
    static const u16 o[] = {MOVE_TAUNT, MOVE_CELEBRATE, MOVE_CELEBRATE, MOVE_CELEBRATE, MOVE_CELEBRATE};
    u32 n = 0;
    PARAMETRIZE { n = 1; }
    PARAMETRIZE { n = 2; }
    PARAMETRIZE { n = 3; }
    PARAMETRIZE { n = 4; }
    PARAMETRIZE { n = 5; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(2); Moves(MOVE_SCRATCH, MOVE_GROWL); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(1); Ability(ABILITY_TELEPATHY); Moves(MOVE_TAUNT, MOVE_CELEBRATE); }
    } WHEN {
        E7_RUN(n, p, o);
    } THEN {
        E7Dump("taunt-after", n, B_BATTLER_0);
        static const u8 timer[] = {0, 3, 2, 1, 0, 0};
        EXPECT_EQ((u32)player->volatiles.tauntTimer, timer[n]);
        EXPECT_EQ(E7Selectable(B_BATTLER_0), (n <= 3) ? 0x1 : 0x3);
    }
}

// The timer falls on turns the target cannot move (asleep): sleep does not
// extend Taunt.
SINGLE_BATTLE_TEST("GC E7 reference: Taunt's timer falls while the target sleeps")
{
    static const u16 p[] = {MOVE_SCRATCH, MOVE_SCRATCH, MOVE_SCRATCH};
    static const u16 o[] = {MOVE_TAUNT, MOVE_CELEBRATE, MOVE_CELEBRATE};
    u32 n = 0;
    PARAMETRIZE { n = 1; }
    PARAMETRIZE { n = 2; }
    PARAMETRIZE { n = 3; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(1); Status1(STATUS1_SLEEP_TURN(5)); Moves(MOVE_SCRATCH, MOVE_GROWL); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(2); Ability(ABILITY_TELEPATHY); Moves(MOVE_TAUNT, MOVE_CELEBRATE); }
    } WHEN {
        E7_RUN(n, p, o);
    } THEN {
        E7Dump("taunt-sleep", n, B_BATTLER_0);
        static const u8 timer[] = {0, 2, 1, 0};
        EXPECT_EQ((u32)player->volatiles.tauntTimer, timer[n]);
    }
}

// Oblivious (Gen 6+) and Aroma Veil block Taunt; a second Taunt fails and
// does not reset the timer.
SINGLE_BATTLE_TEST("GC E7 reference: Taunt blocked by Oblivious / Aroma Veil, no refresh")
{
    u32 ability = 0, species = 0, second = 0;
    PARAMETRIZE { species = SPECIES_SLOWPOKE;  ability = ABILITY_OBLIVIOUS;   second = FALSE; }
    PARAMETRIZE { species = SPECIES_SPRITZEE;  ability = ABILITY_AROMA_VEIL;  second = FALSE; }
    PARAMETRIZE { species = SPECIES_WOBBUFFET; ability = ABILITY_TELEPATHY;   second = TRUE; }
    GIVEN {
        PLAYER(species) { Speed(2); Ability(ability); Moves(MOVE_SCRATCH, MOVE_GROWL); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(1); Ability(ABILITY_TELEPATHY); Moves(MOVE_TAUNT, MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_SCRATCH); MOVE(opponent, MOVE_TAUNT); }
        if (second)
            TURN { MOVE(player, MOVE_SCRATCH); MOVE(opponent, MOVE_TAUNT); }
    } THEN {
        E7Dump(second ? "taunt-again" : "taunt-blocked", ability, B_BATTLER_0);
        EXPECT_EQ((u32)player->volatiles.tauntTimer, second ? 2 : 0);
    }
}

// ==================================================================== Encore

// Encore before the target moves: the move it chose is replaced this turn
// (the encored slot pays the PP), 3 turns in all.
SINGLE_BATTLE_TEST("GC E7 reference: Encore before the target acts (replaces the chosen move, 3 turns)")
{
    static const u16 p[] = {MOVE_CELEBRATE, MOVE_SCRATCH, MOVE_CELEBRATE, MOVE_CELEBRATE, MOVE_SCRATCH};
    static const u16 o[] = {MOVE_CELEBRATE, MOVE_ENCORE, MOVE_CELEBRATE, MOVE_CELEBRATE, MOVE_CELEBRATE};
    u32 n = 0;
    PARAMETRIZE { n = 2; }
    PARAMETRIZE { n = 3; }
    PARAMETRIZE { n = 4; }
    PARAMETRIZE { n = 5; }
    GIVEN {
        ASSUME(GetMoveEffect(MOVE_ENCORE) == EFFECT_ENCORE);
        PLAYER(SPECIES_WOBBUFFET) { Speed(1); Moves(MOVE_SCRATCH, MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(2); Ability(ABILITY_TELEPATHY); Moves(MOVE_ENCORE, MOVE_CELEBRATE); }
    } WHEN {
        E7_RUN(n, p, o);
    } THEN {
        E7Dump("encore-before", n, B_BATTLER_0);
        static const u8 timer[] = {0, 0, 2, 1, 0, 0};
        EXPECT_EQ((u32)player->volatiles.encoreTimer, timer[n]);
        EXPECT_EQ(E7Selectable(B_BATTLER_0), (n <= 3) ? 0x2 : 0x3);
        // Celebrate paid once per turn on turns 1..min(n,4); Scratch only on turn 5.
        EXPECT_EQ(player->pp[1], GetMovePP(MOVE_CELEBRATE) - (n < 4 ? n : 4));
        EXPECT_EQ(player->pp[0], GetMovePP(MOVE_SCRATCH) - (n == 5));
    }
}

// Encore after the target moved: 4 on the timer, 3 forced turns.
SINGLE_BATTLE_TEST("GC E7 reference: Encore after the target acted (4 on the timer)")
{
    static const u16 p[] = {MOVE_CELEBRATE, MOVE_CELEBRATE, MOVE_CELEBRATE, MOVE_CELEBRATE, MOVE_SCRATCH};
    static const u16 o[] = {MOVE_ENCORE, MOVE_CELEBRATE, MOVE_CELEBRATE, MOVE_CELEBRATE, MOVE_CELEBRATE};
    u32 n = 0;
    PARAMETRIZE { n = 1; }
    PARAMETRIZE { n = 2; }
    PARAMETRIZE { n = 3; }
    PARAMETRIZE { n = 4; }
    PARAMETRIZE { n = 5; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(2); Moves(MOVE_SCRATCH, MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(1); Ability(ABILITY_TELEPATHY); Moves(MOVE_ENCORE, MOVE_CELEBRATE); }
    } WHEN {
        E7_RUN(n, p, o);
    } THEN {
        E7Dump("encore-after", n, B_BATTLER_0);
        static const u8 timer[] = {0, 3, 2, 1, 0, 0};
        EXPECT_EQ((u32)player->volatiles.encoreTimer, timer[n]);
        EXPECT_EQ(E7Selectable(B_BATTLER_0), (n <= 3) ? 0x2 : 0x3);
    }
}

// Encore ends at the end of the turn its move runs out of PP; it fails on a
// last move with no PP left and on a target that has not moved.
SINGLE_BATTLE_TEST("GC E7 reference: Encore and PP (ends at 0 PP, fails on 0 PP or no last move)")
{
    u32 n = 0;
    PARAMETRIZE { n = 1; }  // Encore on a move with 1 PP left: 3 on the timer
    PARAMETRIZE { n = 2; }  // the forced use takes the last PP: Encore ends this turn
    PARAMETRIZE { n = 3; }  // Encore on a move with 0 PP left: fails
    PARAMETRIZE { n = 4; }  // Encore on a target with no last move: fails
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(2); MovesWithPP({MOVE_SCRATCH, (n == 3) ? 1 : 2}, {MOVE_CELEBRATE, 10}); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(n == 4 ? 3 : 1); Ability(ABILITY_TELEPATHY); Moves(MOVE_ENCORE, MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_SCRATCH); MOVE(opponent, MOVE_ENCORE); }
        if (n == 2)
            TURN { MOVE(player, MOVE_SCRATCH); MOVE(opponent, MOVE_CELEBRATE); }
    } THEN {
        E7Dump("encore-pp", n, B_BATTLER_0);
        EXPECT_EQ((u32)player->volatiles.encoredMove, n == 1 ? MOVE_SCRATCH : MOVE_NONE);
        EXPECT_EQ((u32)player->volatiles.encoreTimer, n == 1 ? 3 : 0);
        EXPECT_EQ(E7Selectable(B_BATTLER_0), n == 1 ? 0x1 : (n == 4 ? 0x3 : 0x2));
    }
}

// Encore takes the last move that ran: a turn lost to flinching, full
// paralysis or a failed (taunted) move leaves the earlier move in place.
SINGLE_BATTLE_TEST("GC E7 reference: Encore takes the last move that ran (flinch / full paralysis)")
{
    u32 lost = 0;
    PARAMETRIZE { lost = 0; }  // flinched
    PARAMETRIZE { lost = 1; }  // fully paralyzed
    GIVEN {
        ASSUME(MoveHasAdditionalEffect(MOVE_HEADBUTT, MOVE_EFFECT_FLINCH));
        PLAYER(SPECIES_WOBBUFFET) { Speed(1); if (lost == 1) Status1(STATUS1_PARALYSIS); Moves(MOVE_CELEBRATE, MOVE_SCRATCH); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(10); Ability(ABILITY_TELEPATHY); Moves(MOVE_HEADBUTT, MOVE_ENCORE, MOVE_CELEBRATE); }
    } WHEN {
        if (lost == 0)
        {
            TURN { MOVE(player, MOVE_CELEBRATE); MOVE(opponent, MOVE_CELEBRATE); }
            TURN { MOVE(player, MOVE_SCRATCH); MOVE(opponent, MOVE_HEADBUTT, secondaryEffect: TRUE); }
            TURN { MOVE(player, MOVE_SCRATCH); MOVE(opponent, MOVE_ENCORE); }
        }
        else
        {
            TURN { MOVE(player, MOVE_CELEBRATE, WITH_RNG(RNG_PARALYSIS, FALSE)); MOVE(opponent, MOVE_CELEBRATE); }
            TURN { MOVE(player, MOVE_SCRATCH, WITH_RNG(RNG_PARALYSIS, TRUE)); MOVE(opponent, MOVE_CELEBRATE); }
            TURN { MOVE(player, MOVE_SCRATCH, WITH_RNG(RNG_PARALYSIS, FALSE)); MOVE(opponent, MOVE_ENCORE); }
        }
    } THEN {
        E7Dump("encore-lost-turn", lost, B_BATTLER_0);
        EXPECT_EQ((u32)player->volatiles.encoredMove, MOVE_CELEBRATE);
        EXPECT_EQ(player->pp[1], GetMovePP(MOVE_SCRATCH));  // Scratch never ran
    }
}

// Double: when the encored move is not the chosen one, the game picks a
// random opposing target for it (the chosen target is dropped).
DOUBLE_BATTLE_TEST("GC E7 reference: Encore replacing a different move picks a random target (Double)")
{
    u32 pick = 0;
    PARAMETRIZE { pick = 0; }
    PARAMETRIZE { pick = 1; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(1); Moves(MOVE_SCRATCH, MOVE_GROWL); }
        PLAYER(SPECIES_WYNAUT) { Speed(2); Moves(MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(10); Ability(ABILITY_TELEPATHY); Moves(MOVE_ENCORE, MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WYNAUT) { Speed(9); Ability(ABILITY_TELEPATHY); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(playerLeft, MOVE_SCRATCH, target: opponentLeft); MOVE(playerRight, MOVE_CELEBRATE);
               MOVE(opponentLeft, MOVE_CELEBRATE); MOVE(opponentRight, MOVE_CELEBRATE); }
        TURN { MOVE(playerLeft, MOVE_GROWL); MOVE(playerRight, MOVE_CELEBRATE);
               MOVE(opponentLeft, MOVE_ENCORE, target: playerLeft, WITH_RNG(RNG_RANDOM_TARGET, pick));
               MOVE(opponentRight, MOVE_CELEBRATE); }
    } THEN {
        E7Dump("encore-double-target", pick, B_BATTLER_0);
        Test_MgbaPrintf("E7REF encore-double-hp pick=%d left=%d/%d right=%d/%d", pick,
                        opponentLeft->hp, opponentLeft->maxHP, opponentRight->hp, opponentRight->maxHP);
        EXPECT_EQ((u32)playerLeft->volatiles.encoredMove, MOVE_SCRATCH);
        EXPECT_EQ(playerLeft->pp[0], GetMovePP(MOVE_SCRATCH) - 2);
        EXPECT_EQ(playerLeft->pp[1], GetMovePP(MOVE_GROWL));
    }
}

// =================================================================== Disable

// Disable before the target moves: the chosen (disabled) move fails this
// turn without PP; 4 on the timer whether or not the target has moved.
SINGLE_BATTLE_TEST("GC E7 reference: Disable before the target acts (chosen move fails, 4 turns)")
{
    static const u16 p[] = {MOVE_SCRATCH, MOVE_SCRATCH, MOVE_CELEBRATE, MOVE_CELEBRATE, MOVE_CELEBRATE, MOVE_SCRATCH};
    static const u16 o[] = {MOVE_CELEBRATE, MOVE_DISABLE, MOVE_CELEBRATE, MOVE_CELEBRATE, MOVE_CELEBRATE, MOVE_CELEBRATE};
    u32 n = 0;
    PARAMETRIZE { n = 2; }
    PARAMETRIZE { n = 3; }
    PARAMETRIZE { n = 4; }
    PARAMETRIZE { n = 5; }
    PARAMETRIZE { n = 6; }
    GIVEN {
        ASSUME(GetMoveEffect(MOVE_DISABLE) == EFFECT_DISABLE);
        PLAYER(SPECIES_WOBBUFFET) { Speed(1); Moves(MOVE_SCRATCH, MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(2); Ability(ABILITY_TELEPATHY); Moves(MOVE_DISABLE, MOVE_CELEBRATE); }
    } WHEN {
        E7_RUN(n, p, o);
    } THEN {
        E7Dump("disable-before", n, B_BATTLER_0);
        static const u8 timer[] = {0, 0, 3, 2, 1, 0, 0};
        EXPECT_EQ((u32)player->volatiles.disableTimer, timer[n]);
        EXPECT_EQ(E7Selectable(B_BATTLER_0), (n <= 4) ? 0x2 : 0x3);
        EXPECT_EQ(player->pp[0], GetMovePP(MOVE_SCRATCH) - 1 - (n == 6));  // turn 2's Scratch paid nothing
        if (n == 2)
            EXPECT_EQ(gLastMoves[B_BATTLER_0], MOVE_SCRATCH);
    }
}

SINGLE_BATTLE_TEST("GC E7 reference: Disable after the target acted (4 on the timer, 3 blocked turns)")
{
    static const u16 p[] = {MOVE_SCRATCH, MOVE_CELEBRATE, MOVE_CELEBRATE, MOVE_CELEBRATE, MOVE_SCRATCH};
    static const u16 o[] = {MOVE_DISABLE, MOVE_CELEBRATE, MOVE_CELEBRATE, MOVE_CELEBRATE, MOVE_CELEBRATE};
    u32 n = 0;
    PARAMETRIZE { n = 1; }
    PARAMETRIZE { n = 3; }
    PARAMETRIZE { n = 4; }
    PARAMETRIZE { n = 5; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(2); Moves(MOVE_SCRATCH, MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(1); Ability(ABILITY_TELEPATHY); Moves(MOVE_DISABLE, MOVE_CELEBRATE); }
    } WHEN {
        E7_RUN(n, p, o);
    } THEN {
        E7Dump("disable-after", n, B_BATTLER_0);
        static const u8 timer[] = {0, 3, 2, 1, 0, 0};
        EXPECT_EQ((u32)player->volatiles.disableTimer, timer[n]);
        EXPECT_EQ(E7Selectable(B_BATTLER_0), (n <= 3) ? 0x2 : 0x3);
    }
}

// Disable fails with no last move, on a last move with 0 PP, and while a move is disabled.
SINGLE_BATTLE_TEST("GC E7 reference: Disable fails (no last move / 0 PP / already disabled)")
{
    u32 n = 0;
    PARAMETRIZE { n = 0; }
    PARAMETRIZE { n = 1; }
    PARAMETRIZE { n = 2; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(n == 0 ? 1 : 2); MovesWithPP({MOVE_SCRATCH, n == 1 ? 1 : 10}, {MOVE_CELEBRATE, 10}); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(n == 0 ? 2 : 1); Ability(ABILITY_TELEPATHY); Moves(MOVE_DISABLE, MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_SCRATCH); MOVE(opponent, MOVE_DISABLE); }
        if (n == 2)
            TURN { MOVE(player, MOVE_CELEBRATE); MOVE(opponent, MOVE_DISABLE); }
    } THEN {
        E7Dump("disable-fail", n, B_BATTLER_0);
        EXPECT_EQ((u32)player->volatiles.disabledMove, n == 2 ? MOVE_SCRATCH : MOVE_NONE);
    }
}

// =================================================================== Torment

// Torment (measured, this build): the Torment move runs `settorment`
// (Cmd_settorment), which sets the flag only and no timer; B_TORMENT_TIMER (3)
// is used only by the `trysettorment` script command, not by the move. So the
// end-of-turn Torment handler never ends it: Torment lasts until the Pokemon
// leaves the field, and the last move that ran stays unselectable each turn.
SINGLE_BATTLE_TEST("GC E7 reference: Torment from the move has no timer and lasts until a switch")
{
    static const u16 p[] = {MOVE_SCRATCH, MOVE_CELEBRATE, MOVE_SCRATCH, MOVE_CELEBRATE, MOVE_SCRATCH, MOVE_CELEBRATE};
    static const u16 o[] = {MOVE_TORMENT, MOVE_CELEBRATE, MOVE_CELEBRATE, MOVE_CELEBRATE, MOVE_CELEBRATE, MOVE_CELEBRATE};
    u32 n = 0;
    PARAMETRIZE { n = 1; }
    PARAMETRIZE { n = 2; }
    PARAMETRIZE { n = 3; }
    PARAMETRIZE { n = 4; }
    PARAMETRIZE { n = 5; }
    PARAMETRIZE { n = 6; }
    GIVEN {
        ASSUME(GetMoveEffect(MOVE_TORMENT) == EFFECT_TORMENT);
        ASSUME(B_TORMENT_TIMER == 3);
        PLAYER(SPECIES_WOBBUFFET) { Speed(2); Moves(MOVE_SCRATCH, MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(1); Ability(ABILITY_TELEPATHY); Moves(MOVE_TORMENT, MOVE_CELEBRATE); }
    } WHEN {
        E7_RUN(n, p, o);
    } THEN {
        E7Dump("torment-timer", n, B_BATTLER_0);
        EXPECT_EQ((u32)player->volatiles.tormentTimer, 0);
        EXPECT_EQ((u32)player->volatiles.torment, 1);
        // Odd turns end on Scratch (slot 0 blocked), even turns on Celebrate.
        EXPECT_EQ(E7Selectable(B_BATTLER_0), (n & 1) ? 0x2 : 0x1);
    }
}

// Torment set before the target moves, which chose its last move again: the
// move still runs (Torment has no check when the move runs).
SINGLE_BATTLE_TEST("GC E7 reference: Torment set mid-turn does not stop the chosen repeat")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(1); Moves(MOVE_SCRATCH, MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(2); Ability(ABILITY_TELEPATHY); Moves(MOVE_TORMENT, MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_SCRATCH); MOVE(opponent, MOVE_CELEBRATE); }
        TURN { MOVE(player, MOVE_SCRATCH); MOVE(opponent, MOVE_TORMENT); }
    } SCENE {
        ANIMATION(ANIM_TYPE_MOVE, MOVE_SCRATCH, player);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_TORMENT, opponent);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_SCRATCH, player);
    } THEN {
        E7Dump("torment-midturn", 2, B_BATTLER_0);
        EXPECT_EQ(player->pp[0], GetMovePP(MOVE_SCRATCH) - 2);
        EXPECT_EQ((u32)player->volatiles.torment, 1);
        EXPECT_EQ((u32)player->volatiles.tormentTimer, 0);
    }
}

// Torment with one move: the turn after it, Struggle; Struggle becomes the
// last move, so the move is selectable again the turn after, then blocked
// again (Torment has no end in this build).
SINGLE_BATTLE_TEST("GC E7 reference: Torment with a single move alternates with Struggle")
{
    static const u16 p[] = {MOVE_SCRATCH, E7_FORCED, MOVE_SCRATCH};
    static const u16 o[] = {MOVE_TORMENT, MOVE_CELEBRATE, MOVE_CELEBRATE};
    u32 n = 0;
    PARAMETRIZE { n = 1; }
    PARAMETRIZE { n = 2; }
    PARAMETRIZE { n = 3; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(2); MaxHP(400); HP(400); Moves(MOVE_SCRATCH); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(1); Ability(ABILITY_TELEPATHY); Moves(MOVE_TORMENT, MOVE_CELEBRATE); }
    } WHEN {
        E7_RUN(n, p, o);
    } THEN {
        E7Dump("torment-single-move", n, B_BATTLER_0);
        static const u16 last[] = {0, MOVE_SCRATCH, MOVE_STRUGGLE, MOVE_SCRATCH};
        EXPECT_EQ(gLastMoves[B_BATTLER_0], last[n]);
        // Torment does not end: after the move runs again it is blocked again.
        EXPECT_EQ(E7Selectable(B_BATTLER_0), (n == 2) ? 0x1 : 0x0);
    }
}

// A turn lost to flinching keeps the earlier last move under Torment.
SINGLE_BATTLE_TEST("GC E7 reference: Torment after a flinch keeps the earlier last move blocked")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(1); Moves(MOVE_SCRATCH, MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(2); Ability(ABILITY_TELEPATHY); Moves(MOVE_TORMENT, MOVE_HEADBUTT); }
    } WHEN {
        TURN { MOVE(player, MOVE_SCRATCH); MOVE(opponent, MOVE_TORMENT); }
        TURN { MOVE(player, MOVE_CELEBRATE); MOVE(opponent, MOVE_HEADBUTT, secondaryEffect: TRUE); }
    } THEN {
        E7Dump("torment-flinch", 2, B_BATTLER_0);
        EXPECT_EQ(gLastMoves[B_BATTLER_0], MOVE_SCRATCH);
        EXPECT_EQ(E7Selectable(B_BATTLER_0), 0x2);
    }
}

// ============================================================= Choice items

// The lock is set by the first move that gets past the early checks, whether
// it then hits, misses or has no effect.
SINGLE_BATTLE_TEST("GC E7 reference: Choice lock is set by a move that hits, misses or has no effect")
{
    u32 item = 0, outcome = 0, target = 0;
    PARAMETRIZE { item = ITEM_CHOICE_BAND;  outcome = 0; target = SPECIES_WOBBUFFET; }
    PARAMETRIZE { item = ITEM_CHOICE_SPECS; outcome = 0; target = SPECIES_WOBBUFFET; }
    PARAMETRIZE { item = ITEM_CHOICE_SCARF; outcome = 0; target = SPECIES_WOBBUFFET; }
    PARAMETRIZE { item = ITEM_CHOICE_BAND;  outcome = 1; target = SPECIES_WOBBUFFET; }  // misses
    PARAMETRIZE { item = ITEM_CHOICE_BAND;  outcome = 2; target = SPECIES_GASTLY; }     // no effect
    GIVEN {
        ASSUME(GetItemHoldEffect(ITEM_CHOICE_BAND) == HOLD_EFFECT_CHOICE_BAND);
        ASSUME(GetItemHoldEffect(ITEM_CHOICE_SPECS) == HOLD_EFFECT_CHOICE_SPECS);
        ASSUME(GetItemHoldEffect(ITEM_CHOICE_SCARF) == HOLD_EFFECT_CHOICE_SCARF);
        PLAYER(SPECIES_WOBBUFFET) { Speed(2); Item(item); Moves(MOVE_EMBER, MOVE_SCRATCH, MOVE_CELEBRATE); }
        OPPONENT(target) { Speed(1); Moves(MOVE_CELEBRATE); }
    } WHEN {
        if (outcome == 1)
            TURN { MOVE(player, MOVE_SCRATCH, hit: FALSE); MOVE(opponent, MOVE_CELEBRATE); }
        else
            TURN { MOVE(player, MOVE_SCRATCH); MOVE(opponent, MOVE_CELEBRATE); }
    } THEN {
        E7Dump("choice-lock", item * 10 + outcome, B_BATTLER_0);
        EXPECT_EQ(gBattleStruct->choicedMove[B_BATTLER_0], MOVE_SCRATCH);
        EXPECT_EQ(E7Selectable(B_BATTLER_0), 0x2);
    }
}

// A turn lost before the lock step (flinch, full paralysis, sleep, a move
// failing to Taunt / Disable) sets no lock.
SINGLE_BATTLE_TEST("GC E7 reference: Choice lock is not set by a turn lost before the move runs")
{
    u32 lost = 0;
    PARAMETRIZE { lost = 0; }  // flinched
    PARAMETRIZE { lost = 1; }  // fully paralyzed
    PARAMETRIZE { lost = 2; }  // asleep
    PARAMETRIZE { lost = 3; }  // chose a status move, taunted before it ran
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(1); Item(ITEM_CHOICE_SCARF);
                                    if (lost == 1) Status1(STATUS1_PARALYSIS);
                                    if (lost == 2) Status1(STATUS1_SLEEP_TURN(3));
                                    Moves(MOVE_SCRATCH, MOVE_GROWL); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(10); Ability(ABILITY_TELEPATHY); Moves(MOVE_FAKE_OUT, MOVE_TAUNT, MOVE_CELEBRATE); }
    } WHEN {
        if (lost == 0)
            TURN { MOVE(player, MOVE_SCRATCH); MOVE(opponent, MOVE_FAKE_OUT); }
        else if (lost == 1)
            TURN { MOVE(player, MOVE_SCRATCH, WITH_RNG(RNG_PARALYSIS, TRUE)); MOVE(opponent, MOVE_CELEBRATE); }
        else if (lost == 2)
            TURN { MOVE(player, MOVE_SCRATCH); MOVE(opponent, MOVE_CELEBRATE); }
        else
            TURN { MOVE(player, MOVE_GROWL); MOVE(opponent, MOVE_TAUNT); }
    } THEN {
        E7Dump("choice-no-lock", lost, B_BATTLER_0);
        EXPECT_EQ(gBattleStruct->choicedMove[B_BATTLER_0], MOVE_NONE);
    }
}

// The lock ends on switching out (choicedMove cleared on the way in), and on
// a forced switch (Roar): the Pokemon that comes back can choose again.
SINGLE_BATTLE_TEST("GC E7 reference: Choice lock is cleared by switching and by Roar")
{
    u32 how = 0;
    PARAMETRIZE { how = 0; }  // switched out and back
    PARAMETRIZE { how = 1; }  // Roared out, then switched back
    GIVEN {
        ASSUME(GetMoveEffect(MOVE_ROAR) == EFFECT_ROAR);
        PLAYER(SPECIES_WOBBUFFET) { Speed(2); Item(ITEM_CHOICE_BAND); Moves(MOVE_SCRATCH, MOVE_CELEBRATE); }
        PLAYER(SPECIES_WYNAUT) { Speed(2); Moves(MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(1); Ability(ABILITY_TELEPATHY); Moves(MOVE_ROAR, MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_SCRATCH); MOVE(opponent, MOVE_CELEBRATE); }
        if (how == 0)
            TURN { SWITCH(player, 1); MOVE(opponent, MOVE_CELEBRATE); }
        else
            TURN { MOVE(player, MOVE_SCRATCH); MOVE(opponent, MOVE_ROAR); }
        TURN { SWITCH(player, 0); MOVE(opponent, MOVE_CELEBRATE); }
    } THEN {
        E7Dump("choice-switch", how, B_BATTLER_0);
        EXPECT_EQ(gBattleStruct->choicedMove[B_BATTLER_0], MOVE_NONE);
        EXPECT_EQ(E7Selectable(B_BATTLER_0), 0x3);
    }
}

// The locked move out of PP: Struggle (the lock stays, Struggle does not change it).
SINGLE_BATTLE_TEST("GC E7 reference: Choice lock on a move with no PP left gives Struggle")
{
    static const u16 p[] = {MOVE_SCRATCH, E7_FORCED, E7_FORCED};
    static const u16 o[] = {MOVE_CELEBRATE, MOVE_CELEBRATE, MOVE_CELEBRATE};
    u32 n = 0;
    PARAMETRIZE { n = 1; }
    PARAMETRIZE { n = 2; }
    PARAMETRIZE { n = 3; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(2); MaxHP(400); HP(400); Item(ITEM_CHOICE_BAND);
                                    MovesWithPP({MOVE_SCRATCH, 1}, {MOVE_CELEBRATE, 10}); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(1); Ability(ABILITY_TELEPATHY); Moves(MOVE_CELEBRATE); }
    } WHEN {
        E7_RUN(n, p, o);
    } THEN {
        E7Dump("choice-pp0", n, B_BATTLER_0);
        EXPECT_EQ(gBattleStruct->choicedMove[B_BATTLER_0], MOVE_SCRATCH);
        EXPECT_EQ(E7Selectable(B_BATTLER_0), 0x0);
        EXPECT_EQ(gLastMoves[B_BATTLER_0], n == 1 ? MOVE_SCRATCH : MOVE_STRUGGLE);
    }
}

// Choice + Taunt / Disable / Torment on the locked move: Struggle; when the
// limit ends the lock is still there (Disable: back to the locked move; Torment:
// Struggle became the last move, so the locked move is selectable again, and
// Torment does not end, so the two alternate).
SINGLE_BATTLE_TEST("GC E7 reference: Choice lock combined with Taunt, Disable, Torment")
{
    u32 limit = 0, n = 0;
    for (u32 l = 0; l < 3; l++)
        for (u32 t = 1; t <= 5; t++)
            PARAMETRIZE { limit = l; n = t; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(2); MaxHP(500); HP(500); Item(ITEM_CHOICE_SCARF);
                                    Moves(limit == 0 ? MOVE_CELEBRATE : MOVE_SCRATCH, MOVE_EMBER); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(1); Ability(ABILITY_TELEPATHY);
                                      Moves(limit == 0 ? MOVE_TAUNT : limit == 1 ? MOVE_DISABLE : MOVE_TORMENT, MOVE_CELEBRATE); }
    } WHEN {
        u16 locked = limit == 0 ? MOVE_CELEBRATE : MOVE_SCRATCH;
        u16 limiter = limit == 0 ? MOVE_TAUNT : limit == 1 ? MOVE_DISABLE : MOVE_TORMENT;
        // Expected selection per turn: Taunt 4 turns (after acting): Struggle on 2..4, locked move on 5.
        // Disable 4: Struggle on 2..4, locked move on 5. Torment (measured: no end
        // until a switch in this build): Struggle and the locked move alternate.
        static const u16 tauntScript[] = {0, E7_FORCED, E7_FORCED, E7_FORCED, 0};
        static const u16 tormentScript[] = {0, E7_FORCED, 0, E7_FORCED, 0};
        for (u32 k = 0; k < n; k++)
        {
            u16 a = (limit == 2) ? tormentScript[k] : tauntScript[k];
            TURN { E7_ACT(player, a == 0 ? locked : a); MOVE(opponent, k == 0 ? limiter : MOVE_CELEBRATE); }
        }
    } THEN {
        static const char *const tags[] = {"choice+taunt", "choice+disable", "choice+torment"};
        E7Dump(tags[limit], n, B_BATTLER_0);
        EXPECT_EQ(gBattleStruct->choicedMove[B_BATTLER_0], limit == 0 ? MOVE_CELEBRATE : MOVE_SCRATCH);
    }
}

// Choice + Encore: the encored move is the locked move (the last move is
// always the locked one), so the choice is the same; Encore of Struggle fails.
SINGLE_BATTLE_TEST("GC E7 reference: Choice lock combined with Encore")
{
    u32 n = 0;
    PARAMETRIZE { n = 1; }
    PARAMETRIZE { n = 2; }
    PARAMETRIZE { n = 3; }  // locked move with 1 PP: Struggle, then Encore on Struggle fails
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(2); MaxHP(400); HP(400); Item(ITEM_CHOICE_BAND);
                                    MovesWithPP({MOVE_SCRATCH, n == 3 ? 1 : 10}, {MOVE_EMBER, 10}); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(1); Ability(ABILITY_TELEPATHY); Moves(MOVE_ENCORE, MOVE_CELEBRATE); }
    } WHEN {
        if (n == 3)
        {
            TURN { MOVE(player, MOVE_SCRATCH); MOVE(opponent, MOVE_CELEBRATE); }
            TURN { FORCED_MOVE(player); MOVE(opponent, MOVE_ENCORE); }
        }
        else
        {
            TURN { MOVE(player, MOVE_SCRATCH); MOVE(opponent, MOVE_ENCORE); }
            if (n == 2)
                TURN { MOVE(player, MOVE_SCRATCH); MOVE(opponent, MOVE_CELEBRATE); }
        }
    } THEN {
        E7Dump("choice+encore", n, B_BATTLER_0);
        EXPECT_EQ((u32)player->volatiles.encoredMove, n == 3 ? MOVE_NONE : MOVE_SCRATCH);
        EXPECT_EQ(E7Selectable(B_BATTLER_0), n == 3 ? 0x0 : 0x1);
    }
}

// Choice + recharge / charge moves: the lock is the move itself; the second
// turn is not a selection.
SINGLE_BATTLE_TEST("GC E7 reference: Choice lock with a recharge move and a charge move")
{
    u32 move = 0, n = 0;
    PARAMETRIZE { move = MOVE_HYPER_BEAM; n = 1; }
    PARAMETRIZE { move = MOVE_HYPER_BEAM; n = 2; }
    PARAMETRIZE { move = MOVE_RAZOR_WIND; n = 1; }
    PARAMETRIZE { move = MOVE_RAZOR_WIND; n = 2; }
    GIVEN {
        ASSUME(GetMoveEffect(MOVE_RAZOR_WIND) == EFFECT_TWO_TURNS_ATTACK);
        PLAYER(SPECIES_WOBBUFFET) { Speed(2); Item(ITEM_CHOICE_SPECS); Moves(move, MOVE_SCRATCH); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(1); MaxHP(999); HP(999); Ability(ABILITY_TELEPATHY); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, move); MOVE(opponent, MOVE_CELEBRATE); }
        if (n == 2)
            TURN { SKIP_TURN(player); MOVE(opponent, MOVE_CELEBRATE); }
    } THEN {
        E7Dump(move == MOVE_HYPER_BEAM ? "choice-recharge" : "choice-charge", n, B_BATTLER_0);
        EXPECT_EQ(gBattleStruct->choicedMove[B_BATTLER_0], move);
        EXPECT_EQ(player->pp[0], GetMovePP(move) - 1);
    }
}

// Double: the lock is per battler, the partner is free; the locked move can
// target either foe.
DOUBLE_BATTLE_TEST("GC E7 reference: Choice lock in a Double battle")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(4); Item(ITEM_CHOICE_SCARF); Moves(MOVE_SCRATCH, MOVE_EMBER); }
        PLAYER(SPECIES_WYNAUT) { Speed(3); Moves(MOVE_SCRATCH, MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(2); Ability(ABILITY_TELEPATHY); Moves(MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WYNAUT) { Speed(1); Ability(ABILITY_TELEPATHY); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(playerLeft, MOVE_SCRATCH, target: opponentLeft); MOVE(playerRight, MOVE_SCRATCH, target: opponentLeft);
               MOVE(opponentLeft, MOVE_CELEBRATE); MOVE(opponentRight, MOVE_CELEBRATE); }
        TURN { MOVE(playerLeft, MOVE_EMBER, target: opponentLeft, allowed: FALSE); MOVE(playerLeft, MOVE_SCRATCH, target: opponentRight);
               MOVE(playerRight, MOVE_CELEBRATE); MOVE(opponentLeft, MOVE_CELEBRATE); MOVE(opponentRight, MOVE_CELEBRATE); }
    } THEN {
        E7Dump("choice-double-left", 2, B_BATTLER_0);
        E7Dump("choice-double-right", 2, B_BATTLER_2);
        EXPECT_EQ(gBattleStruct->choicedMove[B_BATTLER_0], MOVE_SCRATCH);
        EXPECT_EQ(E7Selectable(B_BATTLER_2), 0x3);
        EXPECT_LT(opponentRight->hp, opponentRight->maxHP);
    }
}

// --------------------------------------------- Choice items: the modifiers

// Band raises the physical attacking stat x1.5, Specs the special one; each
// leaves the other category alone. Kept apart from the lock above.
SINGLE_BATTLE_TEST("GC E7 reference: Choice Band / Specs modify only their category", s16 damage)
{
    u32 item = 0, move = 0;
    PARAMETRIZE { move = MOVE_SCRATCH; item = ITEM_NONE; }
    PARAMETRIZE { move = MOVE_SCRATCH; item = ITEM_CHOICE_BAND; }
    PARAMETRIZE { move = MOVE_SCRATCH; item = ITEM_CHOICE_SPECS; }
    PARAMETRIZE { move = MOVE_EMBER;   item = ITEM_NONE; }
    PARAMETRIZE { move = MOVE_EMBER;   item = ITEM_CHOICE_SPECS; }
    PARAMETRIZE { move = MOVE_EMBER;   item = ITEM_CHOICE_BAND; }
    GIVEN {
        ASSUME(GetMoveCategory(MOVE_SCRATCH) == DAMAGE_CATEGORY_PHYSICAL);
        ASSUME(GetMoveCategory(MOVE_EMBER) == DAMAGE_CATEGORY_SPECIAL);
        PLAYER(SPECIES_WOBBUFFET) { Level(50); Attack(101); SpAttack(101); Speed(2); Item(item); Moves(move); }
        OPPONENT(SPECIES_WOBBUFFET) { Level(50); Defense(100); SpDefense(100); MaxHP(999); HP(999); Speed(1);
                                      Ability(ABILITY_TELEPATHY); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, move, ROLL, criticalHit: FALSE); MOVE(opponent, MOVE_CELEBRATE); }
    } SCENE {
        HP_BAR(opponent, captureDamage: &results[i].damage);
    } THEN {
        Test_MgbaPrintf("E7REF choice-mod move=%d item=%d damage=%d", move, item, results[i].damage);
    } FINALLY {
        EXPECT_MUL_EQ(results[0].damage, Q_4_12(1.5), results[1].damage);
        EXPECT_EQ(results[0].damage, results[2].damage);
        EXPECT_MUL_EQ(results[3].damage, Q_4_12(1.5), results[4].damage);
        EXPECT_EQ(results[3].damage, results[5].damage);
    }
}

// Choice Scarf: speed x150/100 (floored) after the stages, before paralysis.
// Each pair sits on either side of the computed speed.
SINGLE_BATTLE_TEST("GC E7 reference: Choice Scarf speed in turn order (stages, paralysis)")
{
    u32 spe = 0, foe = 0, para = 0, playerFirst = 0;
    PARAMETRIZE { spe = 100; foe = 149; para = FALSE; playerFirst = TRUE;  }  // 150
    PARAMETRIZE { spe = 100; foe = 151; para = FALSE; playerFirst = FALSE; }
    PARAMETRIZE { spe = 101; foe = 150; para = FALSE; playerFirst = TRUE;  }  // 151 (151.5 floored)
    PARAMETRIZE { spe = 101; foe = 152; para = FALSE; playerFirst = FALSE; }
    PARAMETRIZE { spe = 100; foe = 74;  para = TRUE;  playerFirst = TRUE;  }  // 150 / 2 = 75
    PARAMETRIZE { spe = 100; foe = 76;  para = TRUE;  playerFirst = FALSE; }
    PARAMETRIZE { spe = 101; foe = 74;  para = TRUE;  playerFirst = TRUE;  }  // 151 / 2 = 75
    PARAMETRIZE { spe = 101; foe = 76;  para = TRUE;  playerFirst = FALSE; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(spe); Item(ITEM_CHOICE_SCARF); if (para) Status1(STATUS1_PARALYSIS); Moves(MOVE_SCRATCH); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(foe); Ability(ABILITY_TELEPATHY); Moves(MOVE_SCRATCH); }
    } WHEN {
        if (para)
            TURN { MOVE(player, MOVE_SCRATCH, WITH_RNG(RNG_PARALYSIS, FALSE)); MOVE(opponent, MOVE_SCRATCH); }
        else
            TURN { MOVE(player, MOVE_SCRATCH); MOVE(opponent, MOVE_SCRATCH); }
    } SCENE {
        if (playerFirst) {
            ANIMATION(ANIM_TYPE_MOVE, MOVE_SCRATCH, player);
            ANIMATION(ANIM_TYPE_MOVE, MOVE_SCRATCH, opponent);
        } else {
            ANIMATION(ANIM_TYPE_MOVE, MOVE_SCRATCH, opponent);
            ANIMATION(ANIM_TYPE_MOVE, MOVE_SCRATCH, player);
        }
    } THEN {
        Test_MgbaPrintf("E7REF scarf-order spe=%d para=%d foe=%d playerFirst=%d speed=%d", spe, para, foe, playerFirst,
                        GetBattlerTotalSpeedStat(B_BATTLER_0, GetBattlerAbility(B_BATTLER_0), GetBattlerHoldEffect(B_BATTLER_0)));
    }
}

// Scarf after a +1 speed stage: (stage first) 100 * 3/2 = 150, then x1.5 = 225.
SINGLE_BATTLE_TEST("GC E7 reference: Choice Scarf applies after the speed stage")
{
    u32 foe = 0, playerFirst = 0;
    PARAMETRIZE { foe = 224; playerFirst = TRUE; }
    PARAMETRIZE { foe = 226; playerFirst = FALSE; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(100); Item(ITEM_CHOICE_SCARF); Moves(MOVE_FLAME_CHARGE); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(foe); MaxHP(999); HP(999); Ability(ABILITY_TELEPATHY); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_FLAME_CHARGE); MOVE(opponent, MOVE_CELEBRATE); }
        TURN { MOVE(player, MOVE_FLAME_CHARGE); MOVE(opponent, MOVE_CELEBRATE); }
    } SCENE {
        ANIMATION(ANIM_TYPE_MOVE, MOVE_CELEBRATE, opponent);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_FLAME_CHARGE, player);
        if (playerFirst) {
            ANIMATION(ANIM_TYPE_MOVE, MOVE_FLAME_CHARGE, player);
            ANIMATION(ANIM_TYPE_MOVE, MOVE_CELEBRATE, opponent);
        } else {
            ANIMATION(ANIM_TYPE_MOVE, MOVE_CELEBRATE, opponent);
            ANIMATION(ANIM_TYPE_MOVE, MOVE_FLAME_CHARGE, player);
        }
    } THEN {
        Test_MgbaPrintf("E7REF scarf-stage foe=%d playerFirst=%d speed=%d", foe, playerFirst,
                        GetBattlerTotalSpeedStat(B_BATTLER_0, GetBattlerAbility(B_BATTLER_0), GetBattlerHoldEffect(B_BATTLER_0)));
    }
}

// ============================================================ Assault Vest

// Status moves cannot be selected; with only status moves, Struggle. The
// vest's Sp. Def x1.5 touches special hits only.
SINGLE_BATTLE_TEST("GC E7 reference: Assault Vest selection (status moves blocked, all-status gives Struggle)")
{
    u32 onlyStatus = 0;
    PARAMETRIZE { onlyStatus = FALSE; }
    PARAMETRIZE { onlyStatus = TRUE; }
    GIVEN {
        ASSUME(GetItemHoldEffect(ITEM_ASSAULT_VEST) == HOLD_EFFECT_ASSAULT_VEST);
        PLAYER(SPECIES_WOBBUFFET) { Speed(2); MaxHP(400); HP(400); Item(ITEM_ASSAULT_VEST);
                                    if (onlyStatus) Moves(MOVE_GROWL, MOVE_CELEBRATE);
                                    else Moves(MOVE_SCRATCH, MOVE_GROWL, MOVE_EMBER, MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(1); Ability(ABILITY_TELEPATHY); Moves(MOVE_CELEBRATE); }
    } WHEN {
        if (onlyStatus)
            TURN { FORCED_MOVE(player); MOVE(opponent, MOVE_CELEBRATE); }
        else
            TURN { MOVE(player, MOVE_GROWL, allowed: FALSE); MOVE(player, MOVE_EMBER); MOVE(opponent, MOVE_CELEBRATE); }
    } THEN {
        E7Dump("vest-select", onlyStatus, B_BATTLER_0);
        EXPECT_EQ(E7Selectable(B_BATTLER_0), onlyStatus ? 0x0 : 0x5);
        EXPECT_EQ(gLastMoves[B_BATTLER_0], onlyStatus ? MOVE_STRUGGLE : MOVE_EMBER);
    }
}

SINGLE_BATTLE_TEST("GC E7 reference: Assault Vest Sp. Def modifier (special only)", s16 damage)
{
    u32 item = 0, move = 0;
    PARAMETRIZE { move = MOVE_EMBER;   item = ITEM_NONE; }
    PARAMETRIZE { move = MOVE_EMBER;   item = ITEM_ASSAULT_VEST; }
    PARAMETRIZE { move = MOVE_SCRATCH; item = ITEM_NONE; }
    PARAMETRIZE { move = MOVE_SCRATCH; item = ITEM_ASSAULT_VEST; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Level(50); Attack(100); SpAttack(100); Speed(2); Moves(move); }
        OPPONENT(SPECIES_WOBBUFFET) { Level(50); Defense(101); SpDefense(101); MaxHP(999); HP(999); Speed(1);
                                      Item(item); Ability(ABILITY_TELEPATHY); Moves(MOVE_SCRATCH); }
    } WHEN {
        // The vest holder cannot select a status move, so it uses Scratch (after the player).
        TURN { MOVE(player, move, ROLL, criticalHit: FALSE); MOVE(opponent, MOVE_SCRATCH); }
    } SCENE {
        HP_BAR(opponent, captureDamage: &results[i].damage);
    } THEN {
        Test_MgbaPrintf("E7REF vest-mod move=%d item=%d damage=%d", move, item, results[i].damage);
    } FINALLY {
        EXPECT_LT(results[1].damage, results[0].damage);
        EXPECT_EQ(results[2].damage, results[3].damage);
    }
}

// Vest + Encore: a damaging last move is encored as usual (the chosen move is
// replaced). A status last move is only reachable by receiving the vest with
// Trick: the encored Trick then replaces the chosen damaging move when it runs
// (the vest has no check when the move runs; recorded, not assumed).
SINGLE_BATTLE_TEST("GC E7 reference: Assault Vest combined with Encore")
{
    u32 trick = 0;
    PARAMETRIZE { trick = FALSE; }
    PARAMETRIZE { trick = TRUE; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(1); MaxHP(400); HP(400); if (!trick) Item(ITEM_ASSAULT_VEST);
                                    Moves(MOVE_SCRATCH, MOVE_EMBER, MOVE_TRICK); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(2); MaxHP(400); HP(400); Ability(ABILITY_TELEPATHY); if (trick) Item(ITEM_ASSAULT_VEST);
                                      Moves(MOVE_ENCORE, MOVE_SCRATCH, MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, trick ? MOVE_TRICK : MOVE_SCRATCH); MOVE(opponent, trick ? MOVE_SCRATCH : MOVE_CELEBRATE); }
        TURN { MOVE(player, MOVE_EMBER); MOVE(opponent, MOVE_ENCORE); }
    } THEN {
        E7Dump("vest+encore", trick, B_BATTLER_0);
        Test_MgbaPrintf("E7REF vest+encore-items trick=%d player=%d opponent=%d", trick, player->item, opponent->item);
        if (!trick)
        {
            EXPECT_EQ(gLastMoves[B_BATTLER_0], MOVE_SCRATCH);
            EXPECT_EQ(player->pp[1], GetMovePP(MOVE_EMBER));
            EXPECT_EQ(E7Selectable(B_BATTLER_0), 0x1);
        }
    }
}

// ============================================================ Combinations

// Encore + Disable on the encored move: no move left (Struggle); Encore stays
// until its own end of turn.
SINGLE_BATTLE_TEST("GC E7 reference: Encore + Disable on the encored move")
{
    static const u16 p[] = {MOVE_SCRATCH, MOVE_SCRATCH, E7_FORCED, E7_FORCED, MOVE_CELEBRATE};
    static const u16 o[] = {MOVE_ENCORE, MOVE_DISABLE, MOVE_CELEBRATE, MOVE_CELEBRATE, MOVE_CELEBRATE};
    u32 n = 0;
    PARAMETRIZE { n = 1; }
    PARAMETRIZE { n = 2; }
    PARAMETRIZE { n = 3; }
    PARAMETRIZE { n = 4; }
    PARAMETRIZE { n = 5; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(2); MaxHP(500); HP(500); Moves(MOVE_SCRATCH, MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(1); Ability(ABILITY_TELEPATHY); Moves(MOVE_ENCORE, MOVE_DISABLE, MOVE_CELEBRATE); }
    } WHEN {
        E7_RUN(n, p, o);
    } THEN {
        E7Dump("encore+disable", n, B_BATTLER_0);
    }
}

// Encore + Taunt on an encored status move: Struggle until one of them ends.
SINGLE_BATTLE_TEST("GC E7 reference: Encore + Taunt on an encored status move")
{
    static const u16 p[] = {MOVE_CELEBRATE, MOVE_CELEBRATE, E7_FORCED, E7_FORCED, MOVE_SCRATCH};
    static const u16 o[] = {MOVE_ENCORE, MOVE_TAUNT, MOVE_CELEBRATE, MOVE_CELEBRATE, MOVE_CELEBRATE};
    u32 n = 0;
    PARAMETRIZE { n = 1; }
    PARAMETRIZE { n = 2; }
    PARAMETRIZE { n = 3; }
    PARAMETRIZE { n = 4; }
    PARAMETRIZE { n = 5; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(2); MaxHP(500); HP(500); Moves(MOVE_CELEBRATE, MOVE_SCRATCH); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(1); Ability(ABILITY_TELEPATHY); Moves(MOVE_ENCORE, MOVE_TAUNT, MOVE_CELEBRATE); }
    } WHEN {
        E7_RUN(n, p, o);
    } THEN {
        E7Dump("encore+taunt", n, B_BATTLER_0);
    }
}

// Taunt set first, then Encore on a damaging move (status moves were already out).
SINGLE_BATTLE_TEST("GC E7 reference: Taunt then Encore on a damaging move")
{
    static const u16 p[] = {MOVE_SCRATCH, MOVE_SCRATCH, MOVE_SCRATCH};
    static const u16 o[] = {MOVE_TAUNT, MOVE_ENCORE, MOVE_CELEBRATE};
    u32 n = 0;
    PARAMETRIZE { n = 1; }
    PARAMETRIZE { n = 2; }
    PARAMETRIZE { n = 3; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(2); Moves(MOVE_SCRATCH, MOVE_CELEBRATE, MOVE_EMBER); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(1); Ability(ABILITY_TELEPATHY); Moves(MOVE_TAUNT, MOVE_ENCORE, MOVE_CELEBRATE); }
    } WHEN {
        E7_RUN(n, p, o);
    } THEN {
        E7Dump("taunt+encore", n, B_BATTLER_0);
    }
}

// The encored move runs out of PP mid-Encore: the end of that turn ends Encore.
SINGLE_BATTLE_TEST("GC E7 reference: Encore ends when the encored move runs out of PP")
{
    static const u16 p[] = {MOVE_SCRATCH, MOVE_SCRATCH, MOVE_CELEBRATE};
    static const u16 o[] = {MOVE_ENCORE, MOVE_CELEBRATE, MOVE_CELEBRATE};
    u32 n = 0;
    PARAMETRIZE { n = 1; }
    PARAMETRIZE { n = 2; }
    PARAMETRIZE { n = 3; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(2); MovesWithPP({MOVE_SCRATCH, 2}, {MOVE_CELEBRATE, 10}); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(1); Ability(ABILITY_TELEPATHY); Moves(MOVE_ENCORE, MOVE_CELEBRATE); }
    } WHEN {
        E7_RUN(n, p, o);
    } THEN {
        E7Dump("encore-pp-out", n, B_BATTLER_0);
        EXPECT_EQ((u32)player->volatiles.encoredMove, n == 1 ? MOVE_SCRATCH : MOVE_NONE);
        EXPECT_EQ(player->pp[0], 2 - (n < 2 ? n : 2));
    }
}

// Encore on a Pokemon that is recharging (its last move is the recharge move).
SINGLE_BATTLE_TEST("GC E7 reference: Encore during a recharge turn")
{
    u32 n = 0;
    PARAMETRIZE { n = 2; }
    PARAMETRIZE { n = 3; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(1); Moves(MOVE_HYPER_BEAM, MOVE_SCRATCH); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(2); MaxHP(999); HP(999); Ability(ABILITY_TELEPATHY); Moves(MOVE_ENCORE, MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_HYPER_BEAM); MOVE(opponent, MOVE_CELEBRATE); }
        TURN { SKIP_TURN(player); MOVE(opponent, MOVE_ENCORE); }
        if (n == 3)
            TURN { MOVE(player, MOVE_HYPER_BEAM); MOVE(opponent, MOVE_CELEBRATE); }
    } THEN {
        E7Dump("encore-recharge", n, B_BATTLER_0);
    }
}

// Disable / Encore while a charge move is between its turns.
SINGLE_BATTLE_TEST("GC E7 reference: Disable and Encore during a charge move")
{
    u32 limiter = 0;
    PARAMETRIZE { limiter = MOVE_DISABLE; }
    PARAMETRIZE { limiter = MOVE_ENCORE; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(2); Moves(MOVE_RAZOR_WIND, MOVE_SCRATCH); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(1); MaxHP(999); HP(999); Ability(ABILITY_TELEPATHY); Moves(limiter, MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_SCRATCH); MOVE(opponent, MOVE_CELEBRATE); }
        TURN { MOVE(player, MOVE_RAZOR_WIND); MOVE(opponent, limiter); }
        TURN { SKIP_TURN(player); MOVE(opponent, MOVE_CELEBRATE); }
    } THEN {
        E7Dump(limiter == MOVE_DISABLE ? "disable-charge" : "encore-charge", 3, B_BATTLER_0);
        Test_MgbaPrintf("E7REF charge-foe-hp limiter=%d hp=%d", limiter, opponent->hp);
    }
}

// ================================================== Switching and fainting

// Taunt, Encore, Disable and Torment end when the Pokemon switches out.
SINGLE_BATTLE_TEST("GC E7 reference: switching out clears Taunt, Encore, Disable, Torment")
{
    u32 limiter = 0;
    PARAMETRIZE { limiter = MOVE_TAUNT; }
    PARAMETRIZE { limiter = MOVE_ENCORE; }
    PARAMETRIZE { limiter = MOVE_DISABLE; }
    PARAMETRIZE { limiter = MOVE_TORMENT; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(2); Moves(MOVE_SCRATCH, MOVE_GROWL); }
        PLAYER(SPECIES_WYNAUT) { Speed(2); Moves(MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(1); Ability(ABILITY_TELEPATHY); Moves(limiter, MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_SCRATCH); MOVE(opponent, limiter); }
        TURN { SWITCH(player, 1); MOVE(opponent, MOVE_CELEBRATE); }
        TURN { SWITCH(player, 0); MOVE(opponent, MOVE_CELEBRATE); }
    } THEN {
        E7Dump("switch-clears", limiter, B_BATTLER_0);
        EXPECT_EQ(E7Selectable(B_BATTLER_0), 0x3);
        EXPECT_EQ((u32)player->volatiles.tauntTimer, 0);
        EXPECT_EQ((u32)player->volatiles.encoreTimer, 0);
        EXPECT_EQ((u32)player->volatiles.disabledMove, MOVE_NONE);
        EXPECT_EQ((u32)player->volatiles.torment, FALSE);
    }
}

// Roar (a forced switch) clears them on the Pokemon dragged out.
SINGLE_BATTLE_TEST("GC E7 reference: a forced switch (Roar) clears Taunt")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(2); Moves(MOVE_SCRATCH, MOVE_GROWL); }
        PLAYER(SPECIES_WYNAUT) { Speed(2); Moves(MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(1); Ability(ABILITY_TELEPATHY); Moves(MOVE_TAUNT, MOVE_ROAR, MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_SCRATCH); MOVE(opponent, MOVE_TAUNT); }
        TURN { MOVE(player, MOVE_SCRATCH); MOVE(opponent, MOVE_ROAR); }
        TURN { SWITCH(player, 0); MOVE(opponent, MOVE_CELEBRATE); }
    } THEN {
        E7Dump("roar-clears", 3, B_BATTLER_0);
        EXPECT_EQ((u32)player->volatiles.tauntTimer, 0);
        EXPECT_EQ(E7Selectable(B_BATTLER_0), 0x3);
    }
}

// The limit stays when the Pokemon that set it faints; the replacement for a
// fainted limited Pokemon starts free.
SINGLE_BATTLE_TEST("GC E7 reference: fainting (the setter or the limited Pokemon)")
{
    u32 who = 0;
    PARAMETRIZE { who = 0; }  // the Taunt user faints
    PARAMETRIZE { who = 1; }  // the taunted Pokemon faints, the replacement comes in
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(2); if (who == 1) { MaxHP(100); HP(1); } Moves(MOVE_SCRATCH, MOVE_GROWL); }
        PLAYER(SPECIES_WYNAUT) { Speed(2); Moves(MOVE_SCRATCH, MOVE_GROWL); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(1); Ability(ABILITY_TELEPATHY); if (who == 0) { MaxHP(100); HP(1); } Moves(MOVE_TAUNT, MOVE_SCRATCH); }
        OPPONENT(SPECIES_WYNAUT) { Speed(1); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_GROWL); MOVE(opponent, MOVE_TAUNT); }
        if (who == 0)
            TURN { MOVE(player, MOVE_SCRATCH); MOVE(opponent, MOVE_SCRATCH); SEND_OUT(opponent, 1); }
        else
            TURN { MOVE(player, MOVE_SCRATCH); MOVE(opponent, MOVE_SCRATCH); SEND_OUT(player, 1); }
    } THEN {
        E7Dump(who == 0 ? "faint-setter" : "faint-limited", who, B_BATTLER_0);
        EXPECT_EQ((u32)player->volatiles.tauntTimer, who == 0 ? 2 : 0);
    }
}

// Double: Taunt on one battler leaves the partner free.
DOUBLE_BATTLE_TEST("GC E7 reference: Taunt in a Double battle limits its target only")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(4); Moves(MOVE_SCRATCH, MOVE_GROWL); }
        PLAYER(SPECIES_WYNAUT) { Speed(3); Moves(MOVE_SCRATCH, MOVE_GROWL); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(2); Ability(ABILITY_TELEPATHY); Moves(MOVE_TAUNT, MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WYNAUT) { Speed(1); Ability(ABILITY_TELEPATHY); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(playerLeft, MOVE_SCRATCH, target: opponentLeft); MOVE(playerRight, MOVE_SCRATCH, target: opponentLeft);
               MOVE(opponentLeft, MOVE_TAUNT, target: playerLeft); MOVE(opponentRight, MOVE_CELEBRATE); }
    } THEN {
        E7Dump("taunt-double-left", 1, B_BATTLER_0);
        E7Dump("taunt-double-right", 1, B_BATTLER_2);
        EXPECT_EQ(E7Selectable(B_BATTLER_0), 0x1);
        EXPECT_EQ(E7Selectable(B_BATTLER_2), 0x3);
    }
}
