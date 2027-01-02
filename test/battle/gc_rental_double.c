#include "global.h"
#include "test/battle.h"
#include "battle_frontier.h"
#include "frontier_gc_rental.h"

// M4-B1p (gba-gc-extension docs/b1p-rental-double.md): the Double rental
// battle's own Pokemon in this build's battles (the Expansion result).
// gamecube/battle/battle_b1n.c runs the same battles from the requests that
// gc_rental_battle.c prints (ids 2FPQR) and compares.
//   B1P_DMG side=S foe=F user=U partner=P left=L right=R slot=M move=ID at=T roll=R damage=D
//       U and P stand left and right on side S (0: rentals, 1: team F), L and
//       R opposite. at: who loses D: 0 L, 1 R, 2 P. Everyone has 999 HP, the
//       user is first, no critical hit; roll 0 is the strongest, 15 the weakest.
//   B1P_MON / B1P_POS / B1P_PLAN: a plan's state after n turns (n = 1, 2 ..).
//       acts: per turn and battler (player left, foe left, player right, foe
//       right) two hex digits for the command, then one per battler for who is
//       sent out in its place (f: nobody).
// Every hit of a plan is the strongest, every move lands, and nothing left to
// chance happens (Lumina Crash's drop is certain, so it does).

static EWRAM_DATA struct Pokemon sMon = {0};

static struct Pokemon *DoubleMon(u32 side, u32 foe, u32 index)
{
    static const u8 picks[GC_RENTAL_TEAM] = {0, 1, 2};
    FrontierGcRental_TestSetFormat(GC_RENTAL_DOUBLE);
    FrontierGcRental_TestSetTeam(picks, foe);
    if (side == 0)
        FrontierGcRental_TestCreateChoice(index, &sMon);
    else
        FrontierGcRental_CreateBattleMon(1, index, &sMon);
    FrontierGcRental_TestSetFormat(GC_RENTAL_SINGLE);
    return &sMon;
}

static u32 Data(u32 side, u32 foe, u32 index, u32 what)
{
    return GetMonData(DoubleMon(side, foe, index), what);
}

static void SetUp(struct Pokemon *mon, bool32 whole)
{
    Ability(GetMonAbility(mon));
    Level(GetMonData(mon, MON_DATA_LEVEL));
    MaxHP(whole ? GetMonData(mon, MON_DATA_MAX_HP) : 999);
    HP(whole ? GetMonData(mon, MON_DATA_MAX_HP) : 999);
    Attack(GetMonData(mon, MON_DATA_ATK));
    Defense(GetMonData(mon, MON_DATA_DEF));
    SpAttack(GetMonData(mon, MON_DATA_SPATK));
    SpDefense(GetMonData(mon, MON_DATA_SPDEF));
    Item(GetMonData(mon, MON_DATA_HELD_ITEM));
    if (whole)
    {
        Speed(GetMonData(mon, MON_DATA_SPEED));
        Moves(GetMonData(mon, MON_DATA_MOVE1), GetMonData(mon, MON_DATA_MOVE2), GetMonData(mon, MON_DATA_MOVE3),
              GetMonData(mon, MON_DATA_MOVE4));
    }
}

// ---------------------------------------------------------------- the damage

static bool32 HitsPartner(enum Move move)
{
    return move == MOVE_EARTHQUAKE || move == MOVE_DISCHARGE || move == MOVE_SURF;
}

static bool32 HitsBothFoes(enum Move move)
{
    return HitsPartner(move) || move == MOVE_HEAT_WAVE || move == MOVE_DAZZLING_GLEAM || move == MOVE_HYPER_VOICE;
}

static bool32 Immune(enum Move move, u32 userSide, u32 foe, u32 user, u32 side, u32 target)
{
    const enum Type type = GetMoveType(move);
    const enum Ability mine = GetMonAbility(DoubleMon(userSide, foe, user));
    struct Pokemon *mon = DoubleMon(side, foe, target);
    const enum Ability ability = GetMonAbility(mon);
    const u32 species = GetMonData(mon, MON_DATA_SPECIES);
    if (type == TYPE_GROUND && ability == ABILITY_LEVITATE)
        return TRUE;
    if (type == TYPE_WATER && (ability == ABILITY_WATER_ABSORB || ability == ABILITY_DRY_SKIN))
        return TRUE;
    for (u32 k = 0; k < 2; k++)
        if (GetTypeModifier(type, gSpeciesInfo[species].types[k]) == 0
         && !(gSpeciesInfo[species].types[k] == TYPE_GHOST && mine == ABILITY_SCRAPPY))
            return TRUE;
    return FALSE;
}

// What the three others do: nothing, or with an Assault Vest a move that
// touches nobody, at the user (who is never the one measured).
static enum Move Idle(u32 side, u32 foe, u32 index)
{
    return Data(side, foe, index, MON_DATA_HELD_ITEM) == ITEM_ASSAULT_VEST ? MOVE_WATER_GUN : MOVE_CELEBRATE;
}

static void IdleTurn(struct BattlePokemon *battler, enum Move idle, struct BattlePokemon *user)
{
    if (idle == MOVE_WATER_GUN)
        MOVE(battler, idle, target: user);
    else
        MOVE(battler, idle);
}

static void UserTurn(struct BattlePokemon *user, enum Move move, struct BattlePokemon *foe, u32 roll)
{
    if (HitsBothFoes(move))
        MOVE(user, move, hit: TRUE, criticalHit: FALSE, secondaryEffect: FALSE, WITH_RNG(RNG_DAMAGE_MODIFIER, roll));
    else
        MOVE(user, move, target: foe, hit: TRUE, criticalHit: FALSE, secondaryEffect: FALSE, WITH_RNG(RNG_DAMAGE_MODIFIER, roll));
}

// SIDE's Pokemon u beside the next of its team, against `left` and the next one.
#define DAMAGE_CASES(SIDE, USERS, OTHERS, LEFTS)                                                        \
    u32 user = 0, foe = 0, left = 0, slot = 0, at = 0, roll = 0;                                        \
    for (u32 f = 0; f < GC_RENTAL_FOES; f++)                                                            \
        for (u32 u = 0; u < (USERS); u++)                                                               \
            for (u32 m = 0; m < MAX_MON_MOVES; m++)                                                     \
            {                                                                                           \
                const enum Move mv = Data(SIDE, f, u, MON_DATA_MOVE1 + m);                              \
                for (u32 o = 0; GetMovePower(mv) > 0 && o < (LEFTS); o++)                               \
                    for (u32 t = 0; t < (HitsPartner(mv) ? 3 : HitsBothFoes(mv) ? 2 : 1); t++)          \
                        for (u32 r = 0; r < 2; r++)                                                     \
                            PARAMETRIZE { user = u; foe = f; slot = m; at = t; roll = r ? 15 : 0;       \
                                          left = (SIDE) ? 2 * o : (u + o) % (OTHERS); }                 \
            }                                                                                           \
    const enum Move move = Data(SIDE, foe, user, MON_DATA_MOVE1 + slot);                                \
    const u32 partner = (user + 1) % (USERS), right = (left + 1) % (OTHERS);                            \
    const enum Move idle[3] = {Idle(!(SIDE), foe, left), Idle(!(SIDE), foe, right), Idle(SIDE, foe, partner)}; \
    const bool32 immune = Immune(move, SIDE, foe, user, at == 2 ? (SIDE) : !(SIDE), at == 2 ? partner : at ? right : left)

#define PRINT_DAMAGE(SIDE)                                                                              \
    Test_MgbaPrintf("B1P_DMG side=%d foe=%d user=%d partner=%d left=%d right=%d slot=%d move=%d at=%d roll=%d damage=%d", \
                    SIDE, foe, user, partner, left, right, slot, move, at, roll, results[i].damage)

DOUBLE_BATTLE_TEST("GC rental Double native: the damage of every rental's move, on each one it hits", s16 damage)
{
    DAMAGE_CASES(0, GC_RENTAL_CHOICES, GC_RENTAL_TEAM, 1);
    GIVEN {
        PLAYER(Data(0, foe, user, MON_DATA_SPECIES)) { SetUp(DoubleMon(0, foe, user), FALSE); Speed(99); Moves(move); }
        PLAYER(Data(0, foe, partner, MON_DATA_SPECIES)) { SetUp(DoubleMon(0, foe, partner), FALSE); Speed(3); Moves(idle[2]); }
        OPPONENT(Data(1, foe, left, MON_DATA_SPECIES)) { SetUp(DoubleMon(1, foe, left), FALSE); Speed(2); Moves(idle[0]); }
        OPPONENT(Data(1, foe, right, MON_DATA_SPECIES)) { SetUp(DoubleMon(1, foe, right), FALSE); Speed(1); Moves(idle[1]); }
    } WHEN {
        TURN {
            UserTurn(playerLeft, move, opponentLeft, roll);
            IdleTurn(opponentLeft, idle[0], playerLeft);
            IdleTurn(opponentRight, idle[1], playerLeft);
            IdleTurn(playerRight, idle[2], playerLeft);
        }
    } SCENE {
        if (immune)
            NOT HP_BAR(at == 2 ? playerRight : at ? opponentRight : opponentLeft);
        else
            HP_BAR(at == 2 ? playerRight : at ? opponentRight : opponentLeft, captureDamage: &results[i].damage);
    } THEN {
        PRINT_DAMAGE(0);
    }
}

DOUBLE_BATTLE_TEST("GC rental Double native: the damage of every foe's move, on each one it hits", s16 damage)
{
    DAMAGE_CASES(1, GC_RENTAL_TEAM, GC_RENTAL_CHOICES, 3);
    GIVEN {
        PLAYER(Data(0, foe, left, MON_DATA_SPECIES)) { SetUp(DoubleMon(0, foe, left), FALSE); Speed(2); Moves(idle[0]); }
        PLAYER(Data(0, foe, right, MON_DATA_SPECIES)) { SetUp(DoubleMon(0, foe, right), FALSE); Speed(1); Moves(idle[1]); }
        OPPONENT(Data(1, foe, user, MON_DATA_SPECIES)) { SetUp(DoubleMon(1, foe, user), FALSE); Speed(99); Moves(move); }
        OPPONENT(Data(1, foe, partner, MON_DATA_SPECIES)) { SetUp(DoubleMon(1, foe, partner), FALSE); Speed(3); Moves(idle[2]); }
    } WHEN {
        TURN {
            UserTurn(opponentLeft, move, playerLeft, roll);
            IdleTurn(playerLeft, idle[0], opponentLeft);
            IdleTurn(playerRight, idle[1], opponentLeft);
            IdleTurn(opponentRight, idle[2], opponentLeft);
        }
    } SCENE {
        if (immune)
            NOT HP_BAR(at == 2 ? opponentRight : at ? playerRight : playerLeft);
        else
            HP_BAR(at == 2 ? opponentRight : at ? playerRight : playerLeft, captureDamage: &results[i].damage);
    } THEN {
        PRINT_DAMAGE(1);
    }
}

// ----------------------------------------------------------------- the plans

#define PLAN_TURNS 4
#define AT(slot, battler) (((battler) + 1) << 4 | (slot))  // battler: 0 player left, 1 foe left, 2 player right, 3 foe right
#define SW(index) (0x80 | (index))
#define NO 0xFF  // nobody stands there
#define NOBODY {0xF, 0xF, 0xF, 0xF}

struct DoublePlan
{
    u16 id;
    u8 picks[GC_RENTAL_TEAM];
    u8 foe, turns;
    u8 acts[PLAN_TURNS][MAX_BATTLERS_COUNT];
    u8 sends[PLAN_TURNS][MAX_BATTLERS_COUNT];
};

enum { PL, OL, PR, OR };

static const struct DoublePlan sPlans[] = {
    // Swampert, Hydreigon (Cresselia) against Granbull, Talonflame (Vikavolt):
    // Earthquakes beside Levitate and a Flying type; one side's switch beside
    // a move; Taunt; Swampert faints to Rocky Helmet and is replaced.
    {100, {1, 2, 3}, 0, 4,
     {{0, 1, AT(2, OL), AT(1, PL)},
      {SW(2), AT(3, PR), AT(2, OR), AT(3, PL)},
      {AT(1, OL), AT(0, PR), SW(0), AT(0, PL)},
      {AT(1, OR), AT(2, PL), AT(1, OR), 2}},
     {NOBODY, NOBODY, NOBODY, {0xF, 0xF, 1, 0xF}}},
    // Zapdos, Jirachi (Swampert) against Heliolisk, Lanturn (Sandaconda): Surf
    // beside Water Absorb; Protect against the partner's Discharge; Wish;
    // Swampert's Earthquake takes both foes and its own partner.
    {200, {0, 4, 1}, 1, 4,
     {{0, 2, 2, AT(3, PL)},
      {3, 2, 3, AT(3, PR)},
      {SW(2), 2, AT(1, OL), AT(0, PR)},
      {0, 2, 2, AT(3, PL)}},
     {NOBODY, NOBODY, NOBODY, {0xF, 2, 0, 0xF}}},
    // Espathra, Cresselia (Hydreigon) against Arbok, Stunfisk (Flamigo):
    // Disable; Discharge on three, the partner too; a foe faints before it
    // moves, its reserve comes; then one foe is left beside an empty place.
    {300, {5, 3, 2}, 2, 4,
     {{AT(0, OR), AT(2, PL), AT(2, OL), 1},
      {1, 0, AT(0, OL), 2},
      {1, AT(0, PR), AT(1, OL), AT(0, PL)},
      {3, NO, 3, AT(0, PL)}},
     {NOBODY, {0xF, 2, 0xF, 0xF}, NOBODY, NOBODY}},
    // Swampert, Zapdos (Jirachi) against Granbull, Talonflame (Vikavolt): Heat
    // Wave; Flip Turn brings Jirachi in before Granbull moves; Granbull faints
    // and Vikavolt comes, whose Volt Switch has nobody left to change with.
    {400, {1, 0, 4}, 0, 3,
     {{AT(3, OR), AT(2, PL), 2, AT(0, PL)},
      {AT(0, OL), AT(0, PL), 0, 2},
      {3, AT(3, PR), AT(1, OL), AT(3, PR)}},
     {{2, 0xF, 0xF, 0xF}, {0xF, 2, 0xF, 0xF}, NOBODY}},
};

static u32 LegalMoves(u32 battler)
{
    return gBattleMons[battler].hp == 0 ? 0 : ~CheckMoveLimitations(battler, 0, MOVE_LIMITATIONS_ALL) & 0xF;
}

static void PlanTurn(const struct DoublePlan *s, u32 t, u8 *party)
{
    for (u32 b = 0; b < MAX_BATTLERS_COUNT; b++)
    {
        const u32 act = s->acts[t][b];
        struct BattlePokemon *battler = &gBattleMons[b];
        if (act == NO)
        {
            // Never asked for. Without a command the test runner would plan a
            // Celebrate, which the fainted Pokemon has no room for.
            MOVE(battler, Data(b & 1, s->foe, b & 1 ? party[b] : s->picks[party[b]], MON_DATA_MOVE4));
            continue;
        }
        if (act & 0x80)
        {
            party[b] = act & 0xF;
            SWITCH(battler, party[b]);
        }
        else
        {
            const u32 index = b & 1 ? party[b] : s->picks[party[b]];
            const enum Move move = Data(b & 1, s->foe, index, MON_DATA_MOVE1 + (act & 0xF));
            const bool32 sure = move == MOVE_LUMINA_CRASH;
            if (act >> 4)
                MOVE(battler, move, target: &gBattleMons[(act >> 4) - 1], hit: TRUE, criticalHit: FALSE, secondaryEffect: sure,
                     WITH_RNG(RNG_DAMAGE_MODIFIER, 0));
            else if (GetMovePower(move) > 0)
                MOVE(battler, move, hit: TRUE, criticalHit: FALSE, secondaryEffect: FALSE, WITH_RNG(RNG_DAMAGE_MODIFIER, 0));
            else
                MOVE(battler, move);
        }
    }
    for (u32 b = 0; b < MAX_BATTLERS_COUNT; b++)
        if (s->sends[t][b] != 0xF)
        {
            party[b] = s->sends[t][b];
            SEND_OUT(&gBattleMons[b], party[b]);
        }
}

static void PrintPlan(const struct DoublePlan *s, u32 turns)
{
    static const char digits[] = "0123456789abcdef";
    char plan[12 * PLAN_TURNS + 1];
    const u32 id = s->id + turns;
    u32 n = 0;
    for (u32 t = 0; t < turns; t++)
    {
        for (u32 b = 0; b < MAX_BATTLERS_COUNT; b++)
        {
            plan[n++] = digits[s->acts[t][b] >> 4];
            plan[n++] = digits[s->acts[t][b] & 0xF];
        }
        for (u32 b = 0; b < MAX_BATTLERS_COUNT; b++)
            plan[n++] = digits[s->sends[t][b]];
    }
    plan[n] = '\0';
    for (u32 side = 0; side < 2; side++)
        for (u32 k = 0; k < GC_RENTAL_TEAM; k++)
        {
            struct Pokemon *mon = &gParties[side ? B_TRAINER_OPPONENT_A : B_TRAINER_PLAYER][k];
            const u32 hp = GetMonData(mon, MON_DATA_HP);
            Test_MgbaPrintf("B1P_MON id=%d side=%d slot=%d hp=%d status=%d item=%d pp=%d,%d,%d,%d", id, side, k, hp,
                            hp ? GetMonData(mon, MON_DATA_STATUS) & 0xFF : 0, GetMonData(mon, MON_DATA_HELD_ITEM),
                            GetMonData(mon, MON_DATA_PP1), GetMonData(mon, MON_DATA_PP2), GetMonData(mon, MON_DATA_PP3),
                            GetMonData(mon, MON_DATA_PP4));
        }
    for (u32 b = 0; b < MAX_BATTLERS_COUNT; b++)
    {
        const s8 *stages = gBattleMons[b].statStages;
        const bool32 stands = !(gAbsentBattlerFlags & (1u << b)) && gBattleMons[b].hp != 0;
        Test_MgbaPrintf("B1P_POS id=%d b=%d stands=%d slot=%d legal=%d stages=%d,%d,%d,%d,%d", id, b, stands,
                        stands ? gBattlerPartyIndexes[b] : 0, stands ? LegalMoves(b) : 0, stages[STAT_ATK] - DEFAULT_STAT_STAGE,
                        stages[STAT_DEF] - DEFAULT_STAT_STAGE, stages[STAT_SPATK] - DEFAULT_STAT_STAGE,
                        stages[STAT_SPDEF] - DEFAULT_STAT_STAGE, stages[STAT_SPEED] - DEFAULT_STAT_STAGE);
    }
    Test_MgbaPrintf("B1P_PLAN id=%d req=%d turns=%d played=%d acts=%s", id,
                    20000 + s->foe * 1000 + s->picks[0] * 100 + s->picks[1] * 10 + s->picks[2], turns,
                    gBattleResults.battleTurnCounter, plan);
}

// One test each, so that one that stops does not hide the others.
#define PLAN_TEST(K, NAME)                                                                              \
    DOUBLE_BATTLE_TEST("GC rental Double native: turn by turn, " NAME)                                  \
    {                                                                                                   \
        const struct DoublePlan *s = &sPlans[K];                                                        \
        u32 turns = 0;                                                                                  \
        for (u32 n = 1; n <= sPlans[K].turns; n++)                                                      \
            PARAMETRIZE { turns = n; }                                                                  \
        GIVEN {                                                                                         \
            for (u32 k = 0; k < GC_RENTAL_TEAM; k++)                                                    \
                PLAYER(Data(0, s->foe, s->picks[k], MON_DATA_SPECIES)) { SetUp(DoubleMon(0, s->foe, s->picks[k]), TRUE); } \
            for (u32 k = 0; k < GC_RENTAL_TEAM; k++)                                                    \
                OPPONENT(Data(1, s->foe, k, MON_DATA_SPECIES)) { SetUp(DoubleMon(1, s->foe, k), TRUE); } \
        } WHEN {                                                                                        \
            u8 party[MAX_BATTLERS_COUNT] = {0, 0, 1, 1};                                                \
            for (u32 t = 0; t < turns; t++)                                                             \
                TURN { PlanTurn(s, t, party); }                                                         \
        } THEN {                                                                                        \
            EXPECT_EQ(gBattleResults.battleTurnCounter, turns);                                         \
            PrintPlan(s, turns);                                                                        \
        }                                                                                               \
    }

PLAN_TEST(0, "a switch, Taunt, a faint and its replacement")
PLAN_TEST(1, "Surf, Protect, Wish, Earthquake on the partner")
PLAN_TEST(2, "Disable, Discharge, an empty place")
PLAN_TEST(3, "Heat Wave, Flip Turn, Volt Switch without a reserve")
