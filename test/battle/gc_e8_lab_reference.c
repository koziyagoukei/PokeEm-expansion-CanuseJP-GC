#include "global.h"
#include "battle_move_resolution.h"
#include "frontier_gc_battle.h"
#include "test/battle.h"

// M4-B1k (gba-gc-extension docs/b1k-v26-dolphin.md): the E8 Labs' Expansion
// references. The Labs' own Pokemon (FrontierGcBattle_TestLabMon) play each Lab's
// written plan in this build's battle engine; a case runs the plan for its first n
// turns and prints what they leave, for tools/e8_lab_expected.py:
//   E8LREF lab=L seed=K n=N turns=T end=E plan=aaaaaaaarrrr.  (turn N alone: gc_e8_native.c's
//       letters: the action of battlers 0..3, two hex digits each: 80 + party index = switch,
//       ff = none, else move slot + 10 x (target battler + 1); then who replaces each one)
//   E8LMON lab= seed= n= side= slot= start= hp= max= status= item= pp=a,b,c,d   (start: the HP before turn 1)
//   E8LPOS lab= seed= n= b= slot= sel= atk= def= seeded= wish= choice= taunt= last= types=a,b
//       slot: the party index on the field (-1: nobody); sel: the slots it may choose now
//   E8LCALL lab= seed= n= b= move= target=     what Sleep Talk called on turn N, and the
//       battler it was aimed at (as the game drew it, not worked out from the HP)
// Sleep Talk draws with an untagged Random(): a Lab with more than one outcome is
// played with several seeds, and the tool keeps each different line of calls.
// The foe a called move takes is a tagged draw (RNG_RANDOM_TARGET), which the test
// runner answers with the highest value whatever the seed: L322 is told each turn's
// target instead (bit t of the seed), so that its 8 seeds are its 8 outcomes.
// Everything else is the same whatever is drawn: each attack misses its mark by
// type or ability, or knocks out at any roll. Leech Seed lands here, as every
// move does in a battle test; the tool asks the GC's to have landed too.
// No reference: L323 and L325 (the GC's AI chooses the foes' moves), L324 (refused),
// L326 (L296's own reference) and L327 (Snore, which the GC does not run).

#define NO 0xFF
#define SW(i) (0x80 | (i))
#define AT(slot, battler) ((slot) | (((battler) + 1) << 4))
#define PLAN_TURNS 8

struct E8LabPlan
{
    u16 lab;
    u8 turns, seeds;
    u8 acts[PLAN_TURNS][MAX_BATTLERS_COUNT];
    u8 send[PLAN_TURNS][MAX_BATTLERS_COUNT];
};
#define A(p) {p, 0, NO, NO}  // Single: the player's action; the foe's only move

static const struct E8LabPlan sSingles[] = {
    {297, 6, 1, {A(1), A(0), A(2), A(0), A(0), A(2)}, {{0}, {1}, {0, 1}}},
    {298, 4, 1, {A(0), A(1), A(1), A(1)}},
    {299, 8, 1, {A(0), A(SW(1)), A(SW(0)), A(0), A(1), A(SW(1)), A(1), A(1)}, {{0}, {0}, {0}, {0}, {0}, {0}, {0, 1}}},
    {300, 3, 1, {A(0), A(0), A(1)}},
    {301, 3, 1, {A(0), A(0), A(1)}},
    {302, 6, 1, {A(0), A(1), A(SW(1)), A(0), A(1), A(1)}, {{0}, {0}, {0}, {0}, {0, 1}}},
    {303, 2, 1, {A(0), A(0)}, {{0, 1}}},
    {304, 4, 1, {A(0), A(1), A(1), A(1)}},
    {305, 8, 1, {A(0), A(1), A(1), A(1), A(0), A(1), A(1), A(2)}},
    {306, 8, 1, {A(0), A(1), A(SW(1)), A(0), A(SW(0)), A(1), A(1), A(1)}, {{0}, {0}, {0}, {0}, {0}, {0}, {0, 1}}},
    {307, 8, 1, {A(0), A(SW(1)), A(0), A(SW(2)), A(0), A(0), A(1), A(1)}},
    {308, 4, 1, {A(0), A(0), A(0), A(0)}},
    {309, 4, 1, {A(0), A(0), A(0), A(0)}},
    {310, 4, 1, {A(0), A(0), A(0), A(0)}},
    {311, 4, 1, {A(0), A(0), A(0), A(0)}},
    {312, 4, 1, {A(0), A(0), A(0), A(0)}},
    {313, 6, 1, {A(0), A(SW(1)), A(0), A(SW(2)), A(0), A(0)}},
    {314, 4, 1, {A(0), A(0), A(0), A(0)}},
    {315, 4, 1, {A(0), A(0), A(0), A(0)}},
    {316, 4, 1, {A(0), A(0), A(0), A(0)}},
    {317, 4, 1, {A(1), A(1), A(1), A(1)}},
    {318, 4, 1, {A(0), A(1), A(1), A(1)}},
    {319, 4, 1, {A(0), A(1), A(1), A(1)}},
    {320, 5, 1, {A(0), A(1), A(1), A(1), A(1)}},
    {321, 5, 1, {A(0), A(1), A(1), A(1), A(0)}},
    {328, 3, 48, {A(0), A(0), A(1)}},
    {329, 4, 1, {A(0), A(0), A(0), A(0)}},
};
#undef A

static const struct E8LabPlan sDoubles[] = {
    {322, 3, 8,  {{0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}}},
};

static void SetUpMon(const struct FrontierGcLabMon *m)
{
    Ability(m->ability);
    Level(50);
    MaxHP(m->maxHp);
    HP(m->hp);
    Attack(m->attack);
    Defense(m->defense);
    SpAttack(m->spAttack);
    SpDefense(m->spDefense);
    Speed(m->speed);
    Item(m->item);
    if (m->status)
        Status1(m->status);
    MovesWithPP({m->moves[0], m->pp[0]}, {m->moves[1], m->pp[1]}, {m->moves[2], m->pp[2]}, {m->moves[3], m->pp[3]});
}

static void PlanTurn(const struct E8LabPlan *s, u32 seed, u32 t, u32 battlers, u8 *party)
{
    struct FrontierGcLabMon m;
    for (u32 b = 0; b < battlers; b++)
    {
        const u32 act = s->acts[t][b];
        if (act == NO)
            continue;
        FrontierGcBattle_TestLabMon(s->lab, b & 1, party[b], &m);
        if (act & 0x80)
        {
            party[b] = act & 0xF;
            SWITCH(&gBattleMons[b], party[b]);
        }
        else if (act >> 4)
        {
            MOVE(&gBattleMons[b], m.moves[act & 0xF], target: &gBattleMons[(act >> 4) - 1]);
        }
        else if (battlers == 4 && m.moves[act] == MOVE_SLEEP_TALK)
        {
            MOVE(&gBattleMons[b], m.moves[act], WITH_RNG(RNG_RANDOM_TARGET, (seed >> t) & 1));
        }
        else
        {
            MOVE(&gBattleMons[b], m.moves[act]);
        }
    }
    for (u32 b = 0; b < battlers; b++)
        if (s->send[t][b])
        {
            party[b] = s->send[t][b];
            SEND_OUT(&gBattleMons[b], party[b]);
        }
}

static void PrintState(const struct E8LabPlan *s, u32 seed, u32 n, u32 battlers)
{
    static const char digits[] = "0123456789abcdef";
    struct FrontierGcLabMon m;
    char plan[2 * MAX_BATTLERS_COUNT + MAX_BATTLERS_COUNT + 1];
    u32 at = 0, alive[2] = {0, 0};
    for (u32 b = 0; b < MAX_BATTLERS_COUNT; b++)
    {
        const u32 act = b < battlers ? s->acts[n - 1][b] : NO;
        plan[at++] = digits[act >> 4];
        plan[at++] = digits[act & 15];
    }
    for (u32 b = 0; b < MAX_BATTLERS_COUNT; b++)
        plan[at++] = digits[s->send[n - 1][b]];
    plan[at] = '\0';
    for (u32 side = 0; side < 2; side++)
        for (u32 i = 0; FrontierGcBattle_TestLabMon(s->lab, side, i, &m); i++)
        {
            struct Pokemon *mon = &gParties[side ? B_TRAINER_OPPONENT_A : B_TRAINER_PLAYER][i];
            const u32 hp = GetMonData(mon, MON_DATA_HP);
            u32 pp[MAX_MON_MOVES];
            alive[side] += hp != 0;
            for (u32 k = 0; k < MAX_MON_MOVES; k++)
                pp[k] = m.moves[k] == MOVE_NONE ? 0 : GetMonData(mon, MON_DATA_PP1 + k);
            Test_MgbaPrintf("E8LMON lab=%d seed=%d n=%d side=%d slot=%d start=%d hp=%d max=%d status=%d item=%d pp=%d,%d,%d,%d", s->lab,
                            seed, n, side, i, m.hp, hp, GetMonData(mon, MON_DATA_MAX_HP),
                            hp ? GetMonData(mon, MON_DATA_STATUS) & 0xFF : 0, GetMonData(mon, MON_DATA_HELD_ITEM), pp[0], pp[1],
                            pp[2], pp[3]);
        }
    for (u32 b = 0; b < battlers; b++)
    {
        const struct BattlePokemon *mon = &gBattleMons[b];
        u32 sel = 0;
        if (mon->hp != 0)
        {
            FrontierGcBattle_TestLabMon(s->lab, b & 1, gBattlerPartyIndexes[b], &m);
            for (u32 k = 0; k < MAX_MON_MOVES; k++)
                sel |= (m.moves[k] != MOVE_NONE) << k;
            sel &= ~CheckMoveLimitations(b, 0, MOVE_LIMITATIONS_ALL);
        }
        Test_MgbaPrintf("E8LPOS lab=%d seed=%d n=%d b=%d slot=%d sel=%d atk=%d def=%d seeded=%d wish=%d choice=%d taunt=%d "
                        "last=%d types=%d,%d", s->lab, seed, n, b, mon->hp ? gBattlerPartyIndexes[b] : -1, sel,
                        mon->statStages[STAT_ATK] - DEFAULT_STAT_STAGE, mon->statStages[STAT_DEF] - DEFAULT_STAT_STAGE,
                        mon->volatiles.leechSeed, gBattleStruct->wish[b].counter, gBattleStruct->choicedMove[b],
                        mon->volatiles.tauntTimer, gLastMoves[b], mon->types[0], mon->types[1]);
        if (gTestCalledMoves[b].turn == n)
            Test_MgbaPrintf("E8LCALL lab=%d seed=%d n=%d b=%d move=%d target=%d", s->lab, seed, n, b, gTestCalledMoves[b].move,
                            gTestCalledMoves[b].target - 1);
    }
    Test_MgbaPrintf("E8LREF lab=%d seed=%d n=%d turns=%d end=%d plan=%s", s->lab, seed, n, gBattleResults.battleTurnCounter,
                    !alive[0] || !alive[1], plan);
}

static void GiveSide(const struct E8LabPlan *s, u32 side)
{
    struct FrontierGcLabMon m;
    for (u32 i = 0; FrontierGcBattle_TestLabMon(s->lab, side, i, &m); i++)
    {
        if (side)
            OPPONENT(m.species) { SetUpMon(&m); }
        else
            PLAYER(m.species) { SetUpMon(&m); }
    }
}

static void Give(const struct E8LabPlan *s, u32 seed)
{
    memset(gTestCalledMoves, 0, sizeof(gTestCalledMoves));
    if (s->seeds > 1)
        RNGSeed(LocalRandomSeed(0x4C41 + 977 * seed));
    GiveSide(s, 0);
    GiveSide(s, 1);
}

SINGLE_BATTLE_TEST("GC E8 Lab reference: the Single Labs' plans, turn by turn")
{
    u32 c = 0, k = 0, n = 0;
    for (u32 lab = 0; lab < ARRAY_COUNT(sSingles); lab++)
        for (u32 seed = 0; seed < sSingles[lab].seeds; seed++)
            for (u32 t = 1; t <= sSingles[lab].turns; t++)
                PARAMETRIZE { c = lab; k = seed; n = t; }  // not i: PARAMETRIZE reads it
    const struct E8LabPlan *s = &sSingles[c];
    GIVEN {
        Give(s, k);
    } WHEN {
        u8 party[MAX_BATTLERS_COUNT] = {0, 0, 1, 1};
        for (u32 t = 0; t < n; t++)
            TURN { PlanTurn(s, k, t, 2, party); }
    } THEN {
        EXPECT_GE(gBattleResults.battleTurnCounter + 1, n);  // the tool compares it exactly
        PrintState(s, k, n, 2);
    }
}

DOUBLE_BATTLE_TEST("GC E8 Lab reference: the Double Lab's plan, turn by turn")
{
    u32 c = 0, k = 0, n = 0;
    for (u32 lab = 0; lab < ARRAY_COUNT(sDoubles); lab++)
        for (u32 seed = 0; seed < sDoubles[lab].seeds; seed++)
            for (u32 t = 1; t <= sDoubles[lab].turns; t++)
                PARAMETRIZE { c = lab; k = seed; n = t; }  // not i: PARAMETRIZE reads it
    const struct E8LabPlan *s = &sDoubles[c];
    GIVEN {
        Give(s, k);
    } WHEN {
        u8 party[MAX_BATTLERS_COUNT] = {0, 0, 1, 1};
        for (u32 t = 0; t < n; t++)
            TURN { PlanTurn(s, k, t, 4, party); }
    } THEN {
        EXPECT_GE(gBattleResults.battleTurnCounter + 1, n);
        PrintState(s, k, n, 4);
    }
}

// Which foe a called single-target move takes: the one as likely as the other. The
// runner plays every value of the draw and checks the share that takes the left foe.
DOUBLE_BATTLE_TEST("GC E8 Lab reference: Sleep Talk draws the called move's foe, one in two")
{
    PASSES_RANDOMLY(1, 2, RNG_RANDOM_TARGET);
    GIVEN {
        Give(&sDoubles[0], 0);
    } WHEN {
        TURN { MOVE(playerLeft, MOVE_SLEEP_TALK); }
    } THEN {
        const u32 target = gTestCalledMoves[0].target - 1;
        EXPECT_EQ(gTestCalledMoves[0].move, MOVE_PAIN_SPLIT);
        Test_MgbaPrintf("E8LTARGET target=%d", target);
        EXPECT(target == B_POSITION_OPPONENT_LEFT);
    }
}
