#include "global.h"
#include "test/battle.h"
#include "battle_frontier.h"
#include "frontier_gc_rental.h"

// M4-B1n: the rental battle's own Pokemon in this build's battles (the
// Expansion result). gamecube/battle/battle_b1n.c runs the same battles from
// the requests that gc_rental_battle.c prints and compares.
//   B1N_DMG side=S user=I foe=F other=J slot=M move=ID roll=R damage=D
//       the first hit of one Pokemon on another (side 0: rental I on team F's
//       J; 1: the other way), both with 999 HP, the user first, no critical
//       hit; roll 0 is the strongest, 15 the weakest.
//   B1N_MON / B1N_POS / B1N_PLAN: a plan's state after n turns (n = 1, 2 ..):
//       acts are pairs (player, foe): a move slot, or 8 + a party slot (switch).
// Every hit of a plan is the strongest, every move lands, and nothing left to chance happens
// (Apple Acid's drop is certain, so it does).

static EWRAM_DATA struct Pokemon sMon = {0};

static u32 SetMove(bool32 foe, u32 team, u32 index, u32 slot)
{
    return gBattleFrontierMons[FrontierGcRental_TestSet(foe, team, index)].moves[slot];
}

static void SetUp(struct Pokemon *mon, bool32 stats)
{
    Ability(GetMonAbility(mon));
    Level(GetMonData(mon, MON_DATA_LEVEL));
    MaxHP(stats ? GetMonData(mon, MON_DATA_MAX_HP) : 999);
    HP(stats ? GetMonData(mon, MON_DATA_MAX_HP) : 999);
    Attack(GetMonData(mon, MON_DATA_ATK));
    Defense(GetMonData(mon, MON_DATA_DEF));
    SpAttack(GetMonData(mon, MON_DATA_SPATK));
    SpDefense(GetMonData(mon, MON_DATA_SPDEF));
    Item(GetMonData(mon, MON_DATA_HELD_ITEM));
}

static void SetUpWithMoves(struct Pokemon *mon)
{
    SetUp(mon, TRUE);
    Speed(GetMonData(mon, MON_DATA_SPEED));
    Moves(GetMonData(mon, MON_DATA_MOVE1), GetMonData(mon, MON_DATA_MOVE2), GetMonData(mon, MON_DATA_MOVE3),
          GetMonData(mon, MON_DATA_MOVE4));
}

static struct Pokemon *RentalMon(u32 side, u32 foe, u32 index)
{
    if (side == 0)
    {
        FrontierGcRental_TestCreateChoice(index, &sMon);
    }
    else
    {
        static const u8 picks[GC_RENTAL_TEAM] = {0, 1, 2};
        FrontierGcRental_TestSetTeam(picks, foe);
        FrontierGcRental_CreateBattleMon(1, index, &sMon);
    }
    return &sMon;
}

// A damaging move that the user can make first (Circle Throw goes last).
static bool32 Measured(enum Move move)
{
    return GetMovePower(move) > 0 && move != MOVE_CIRCLE_THROW;
}

// No damage at all (Earthquake on a Flying type or Levitate, Close Combat on a ghost ..).
static bool32 Immune(enum Move move, struct Pokemon *user, struct Pokemon *other)
{
    const enum Type type = GetMoveType(move);
    const u32 species = GetMonData(other, MON_DATA_SPECIES);
    if (type == TYPE_GROUND && GetMonAbility(other) == ABILITY_LEVITATE)
        return TRUE;
    for (u32 k = 0; k < 2; k++)
        if (GetTypeModifier(type, gSpeciesInfo[species].types[k]) == 0
         && !(gSpeciesInfo[species].types[k] == TYPE_GHOST && GetMonAbility(user) == ABILITY_SCRAPPY))
            return TRUE;
    return FALSE;
}

static bool32 ImmuneCase(u32 side, u32 foe, u32 user, u32 other, enum Move move)
{
    static EWRAM_DATA struct Pokemon a = {0};
    a = *RentalMon(side, foe, user);
    return Immune(move, &a, RentalMon(!side, foe, other));
}

// What the one that is hit does: nothing, or Tackle with an Assault Vest. (With
// a Life Orb, Tackle would move its own HP bar.)
static enum Move Idle(u32 side, u32 foe, u32 index)
{
    return GetMonData(RentalMon(side, foe, index), MON_DATA_HELD_ITEM) == ITEM_ASSAULT_VEST ? MOVE_TACKLE : MOVE_CELEBRATE;
}

static u32 ChoiceSpecies(u32 side, u32 foe, u32 index)
{
    return GetMonData(RentalMon(side, foe, index), MON_DATA_SPECIES);
}

#define DAMAGE_CASES(FROM)                                                                          \
    u32 user = 0, foe = 0, other = 0, slot = 0, roll = 0;                                           \
    for (u32 f = 0; f < GC_RENTAL_FOES; f++)                                                        \
        for (u32 u = 0; u < ((FROM) ? GC_RENTAL_TEAM : GC_RENTAL_CHOICES); u++)                     \
            for (u32 m = 0; m < MAX_MON_MOVES; m++)                                                 \
                for (u32 o = 0; Measured(SetMove(FROM, f, u, m)) && o < ((FROM) ? GC_RENTAL_CHOICES : GC_RENTAL_TEAM); o++) \
                    for (u32 r = 0; r < 2; r++)                                                     \
                        PARAMETRIZE { user = u; foe = f; other = o; slot = m; roll = r ? 15 : 0; }  \
    const enum Move move = SetMove(FROM, foe, user, slot)

SINGLE_BATTLE_TEST("GC rental native: the damage of every rental's move on every foe", s16 damage)
{
    DAMAGE_CASES(FALSE);
    GIVEN {
        PLAYER(ChoiceSpecies(0, foe, user)) { SetUp(RentalMon(0, foe, user), FALSE); Speed(999); Moves(move); }
        OPPONENT(ChoiceSpecies(1, foe, other)) { SetUp(RentalMon(1, foe, other), FALSE); Speed(1); Moves(Idle(1, foe, other)); }
    } WHEN {
        TURN { MOVE(player, move, hit: TRUE, criticalHit: FALSE, secondaryEffect: FALSE, WITH_RNG(RNG_DAMAGE_MODIFIER, roll));
               MOVE(opponent, Idle(1, foe, other)); }
    } SCENE {
        if (ImmuneCase(0, foe, user, other, move))
            NOT HP_BAR(opponent);
        else
            HP_BAR(opponent, captureDamage: &results[i].damage);
    } THEN {
        Test_MgbaPrintf("B1N_DMG side=0 user=%d foe=%d other=%d slot=%d move=%d roll=%d damage=%d", user, foe, other, slot,
                        move, roll, results[i].damage);
    }
}

SINGLE_BATTLE_TEST("GC rental native: the damage of every foe's move on every rental", s16 damage)
{
    DAMAGE_CASES(TRUE);
    GIVEN {
        PLAYER(ChoiceSpecies(0, foe, other)) { SetUp(RentalMon(0, foe, other), FALSE); Speed(1); Moves(Idle(0, foe, other)); }
        OPPONENT(ChoiceSpecies(1, foe, user)) { SetUp(RentalMon(1, foe, user), FALSE); Speed(999); Moves(move); }
    } WHEN {
        TURN { MOVE(opponent, move, hit: TRUE, criticalHit: FALSE, secondaryEffect: FALSE, WITH_RNG(RNG_DAMAGE_MODIFIER, roll));
               MOVE(player, Idle(0, foe, other)); }
    } SCENE {
        if (ImmuneCase(1, foe, user, other, move))
            NOT HP_BAR(player);
        else
            HP_BAR(player, captureDamage: &results[i].damage);
    } THEN {
        Test_MgbaPrintf("B1N_DMG side=1 user=%d foe=%d other=%d slot=%d move=%d roll=%d damage=%d", user, foe, other, slot,
                        move, roll, results[i].damage);
    }
}

// ----------------------------------------------------------------- the plans

#define PLAN_TURNS 4
#define SW(slot) (8 + (slot))

struct RentalPlan
{
    u16 id;
    u8 picks[GC_RENTAL_TEAM];
    u8 foe, turns;
    u8 acts[PLAN_TURNS][2];
};

static const struct RentalPlan sPlans[] = {
    // Talonflame taunts Mismagius (Leftovers) after its Pain Split, heals with Roost, burns it.
    {100, {0, 1, 2}, 0, 3, {{3, 3}, {2, 0}, {1, 0}}},
    // Regice: Amnesia, burnt, Pain Split, then Rest and the Chesto Berry.
    {200, {5, 1, 3}, 1, 4, {{2, 0}, {1, 2}, {3, 3}, {0, 0}}},
    // Appletun seeds Arbok, whose Disable closes Leech Seed; Recover.
    {300, {3, 4, 0}, 2, 3, {{3, 0}, {0, 2}, {2, 3}}},
    // Swampert (Intimidate, Assault Vest) against Throh, sent in, which rests.
    {400, {1, 0, 5}, 2, 3, {{2, SW(1)}, {1, 2}, {2, 1}}},
    // Hydreigon, locked in Dark Pulse by its Choice Scarf, against Rotom's Pain Split.
    {500, {2, 3, 4}, 1, 3, {{1, 2}, {1, 3}, {1, 2}}},
    // Lucario (Life Orb) against Granbull (Assault Vest), sent in.
    {600, {4, 5, 0}, 1, 3, {{0, SW(1)}, {3, 3}, {1, 3}}},
    // Talonflame (Rocky Helmet) against Tauros, sent in: Iron Head locked by its Choice Scarf.
    {700, {0, 1, 2}, 0, 2, {{1, SW(1)}, {0, 3}}},
};

static u32 LegalMoves(u32 battler)
{
    return gBattleMons[battler].hp == 0 ? 0 : ~CheckMoveLimitations(battler, 0, MOVE_LIMITATIONS_ALL) & 0xF;
}

static void PrintPlan(const struct RentalPlan *s, u32 turns)
{
    static const char digits[] = "0123456789abcdef";
    char plan[2 * PLAN_TURNS + 1];
    const u32 id = s->id + turns;
    for (u32 t = 0; t < turns; t++)
    {
        plan[2 * t] = digits[s->acts[t][0]];
        plan[2 * t + 1] = digits[s->acts[t][1]];
    }
    plan[2 * turns] = '\0';
    for (u32 side = 0; side < 2; side++)
        for (u32 k = 0; k < GC_RENTAL_TEAM; k++)
        {
            struct Pokemon *mon = &gParties[side ? B_TRAINER_OPPONENT_A : B_TRAINER_PLAYER][k];
            const u32 hp = GetMonData(mon, MON_DATA_HP);
            Test_MgbaPrintf("B1N_MON id=%d side=%d slot=%d hp=%d status=%d item=%d pp=%d,%d,%d,%d", id, side, k, hp,
                            hp ? GetMonData(mon, MON_DATA_STATUS) & 0xFF : 0, GetMonData(mon, MON_DATA_HELD_ITEM),
                            GetMonData(mon, MON_DATA_PP1), GetMonData(mon, MON_DATA_PP2), GetMonData(mon, MON_DATA_PP3),
                            GetMonData(mon, MON_DATA_PP4));
        }
    for (u32 b = 0; b < 2; b++)
    {
        const s8 *stages = gBattleMons[b].statStages;
        Test_MgbaPrintf("B1N_POS id=%d side=%d slot=%d legal=%d stages=%d,%d,%d,%d,%d", id, b, gBattlerPartyIndexes[b],
                        LegalMoves(b), stages[STAT_ATK] - DEFAULT_STAT_STAGE,
                        stages[STAT_DEF] - DEFAULT_STAT_STAGE, stages[STAT_SPATK] - DEFAULT_STAT_STAGE,
                        stages[STAT_SPDEF] - DEFAULT_STAT_STAGE, stages[STAT_SPEED] - DEFAULT_STAT_STAGE);
    }
    Test_MgbaPrintf("B1N_PLAN id=%d req=%d turns=%d played=%d acts=%s", id,
                    10000 + s->foe * 1000 + s->picks[0] * 100 + s->picks[1] * 10 + s->picks[2], turns,
                    gBattleResults.battleTurnCounter, plan);
}

static void Act(struct BattlePokemon *battler, u32 act, enum Move move)
{
    if (act >= 8)
        SWITCH(battler, act - 8);
    else
        MOVE(battler, move, hit: TRUE, criticalHit: FALSE, secondaryEffect: move == MOVE_APPLE_ACID, WITH_RNG(RNG_DAMAGE_MODIFIER, 0));
}

SINGLE_BATTLE_TEST("GC rental native: rental battles turn by turn")
{
    u32 c = 0, turns = 0;
    for (u32 k = 0; k < ARRAY_COUNT(sPlans); k++)
        for (u32 n = 1; n <= sPlans[k].turns; n++)
            PARAMETRIZE { c = k; turns = n; }
    const struct RentalPlan *s = &sPlans[c];
    GIVEN {
        for (u32 k = 0; k < GC_RENTAL_TEAM; k++)
            PLAYER(ChoiceSpecies(0, s->foe, s->picks[k])) { SetUpWithMoves(RentalMon(0, s->foe, s->picks[k])); }
        for (u32 k = 0; k < GC_RENTAL_TEAM; k++)
            OPPONENT(ChoiceSpecies(1, s->foe, k)) { SetUpWithMoves(RentalMon(1, s->foe, k)); }
    } WHEN {
        u32 at[2] = {0, 0};
        for (u32 t = 0; t < turns; t++)
        {
            TURN {
                if (s->acts[t][1] >= 8)
                    at[1] = s->acts[t][1] - 8;
                Act(player, s->acts[t][0], SetMove(FALSE, 0, s->picks[at[0]], s->acts[t][0] & 3));
                Act(opponent, s->acts[t][1], SetMove(TRUE, s->foe, at[1], s->acts[t][1] & 3));
            }
        }
    } THEN {
        EXPECT_EQ(gBattleResults.battleTurnCounter, turns);
        PrintPlan(s, turns);
    }
}
