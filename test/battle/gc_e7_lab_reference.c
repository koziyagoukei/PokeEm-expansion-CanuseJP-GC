#include "global.h"
#include "test/battle.h"

// M4-B1d-c Expansion references for the E7 Labs (gba-gc-extension
// docs/b1d-e7-design.md 18): the Single Labs L250-L268 played in this build's
// battle engine with the Pokemon of sLabFixtures / sLabE1 (Snorlax, Immunity,
// level 50, 999 HP, Attack to Sp. Def 100, the Lab's Speed) and the written
// plan of each Lab (docs/verification/e7-lab-expected.json "plan"). A case runs
// the plan for 1..N turns (PARAMETRIZE), and prints after turn n what the next
// command screen offers each lead, read the way the game reads it:
//   E7LREF lab=L n=N side=S sel=M struggle=0|1 pp=a,b,c,d choiced=C taunt=T
//          enc=move/timer dis=move/timer torment=0|1 party=I last=L turns=T
// turns is the battle's count of completed turns (gBattleResults
// .battleTurnCounter): a case that did not play its n turns fails here (THEN
// checks turns == n) and in tools/e7_lab_expected.py (M4-B1e hardening: a
// reference that ran no turn once printed the starting state and passed).
// sel is the bit mask of the selectable slots (decimal: Test_MgbaPrintf has no %x) (CheckMoveLimitations,
// MOVE_LIMITATIONS_ALL; an empty slot is never selectable), struggle is 1
// when no slot is. The GC's PH8 LIMITS line of the same turn must show the
// same mask, Struggle and PP. An empty slot's PP prints 0 (Expansion keeps
// 127 there). The damage Labs (L250, L251, L253) print their first hit at
// each of the 16 rolls (E7LREF_DMG), as the E1 references do.
// Double and Triple Labs (L269, L270) have no reference here: the GC's AI
// picks the foes' targets, so only Dolphin and GC Native are compared.

#define E7L_FORCED 0xFFF0u  // Fight chosen, the game picks (Struggle)
#define E7L_SW(i)  (0xFFE0u + (i))
#define E7L_IS_SW(m) ((m) >= 0xFFE0u && (m) < 0xFFF0u)
#define E7L_ACT(b, m)                                      \
    do {                                                   \
        if ((m) == E7L_FORCED) FORCED_MOVE(b);             \
        else if (E7L_IS_SW(m)) SWITCH(b, (m) - 0xFFE0u);   \
        else MOVE(b, (m));                                 \
    } while (0)

struct E7LabMon
{
    u16 item;
    u16 moves[MAX_MON_MOVES];
    u8 pp;      // every move's PP (0: the move's own)
    u8 speed;
};

struct E7LabCase
{
    u16 lab;
    u8 turns;
    struct E7LabMon player[2], foe[2];  // a second Pokemon only where moves[0] is set
    u16 p[6], o[6];                     // each turn's action
};

#define MON(item_, spe, ...) {.item = ITEM_##item_, .speed = spe, .moves = {__VA_ARGS__}}
#define MONP(item_, spe, pp_, ...) {.item = ITEM_##item_, .speed = spe, .pp = pp_, .moves = {__VA_ARGS__}}
#define S MOVE_SCRATCH
#define G MOVE_GROWL
#define F E7L_FORCED

static const struct E7LabCase sCases[] = {
    {250, 2, {MON(CHOICE_BAND, 100, S, G)}, {MON(NONE, 50, MOVE_TACKLE)}, {S, S}, {MOVE_TACKLE, MOVE_TACKLE}},
    {251, 2, {MON(CHOICE_SPECS, 100, MOVE_WATER_GUN, G)}, {MON(NONE, 50, MOVE_TACKLE)},
     {MOVE_WATER_GUN, MOVE_WATER_GUN}, {MOVE_TACKLE, MOVE_TACKLE}},
    {252, 2, {MON(CHOICE_SCARF, 60, S, G)}, {MON(NONE, 80, MOVE_TACKLE)}, {S, S}, {MOVE_TACKLE, MOVE_TACKLE}},
    {253, 2, {MON(ASSAULT_VEST, 100, G, S)}, {MON(NONE, 50, MOVE_WATER_GUN)}, {S, S},
     {MOVE_WATER_GUN, MOVE_WATER_GUN}},
    {254, 4, {MON(NONE, 50, G, S)}, {MONP(NONE, 100, 1, MOVE_TAUNT)}, {G, S, S, G}, {MOVE_TAUNT, F, F, F}},
    {255, 3, {MON(NONE, 50, G, S)}, {MON(NONE, 100, MOVE_ENCORE)}, {G, S, G},
     {MOVE_ENCORE, MOVE_ENCORE, MOVE_ENCORE}},
    {256, 3, {MON(NONE, 50, G, S)}, {MON(NONE, 100, MOVE_DISABLE)}, {G, G, S},
     {MOVE_DISABLE, MOVE_DISABLE, MOVE_DISABLE}},
    {257, 3, {MON(NONE, 50, G, S)}, {MON(NONE, 100, MOVE_TORMENT)}, {G, S, G},
     {MOVE_TORMENT, MOVE_TORMENT, MOVE_TORMENT}},
    {258, 2, {MON(CHOICE_BAND, 100, G, S)}, {MON(NONE, 50, MOVE_TAUNT)}, {G, F}, {MOVE_TAUNT, MOVE_TAUNT}},
    {259, 2, {MON(CHOICE_BAND, 100, S, G)}, {MON(NONE, 50, MOVE_DISABLE)}, {S, F}, {MOVE_DISABLE, MOVE_DISABLE}},
    {260, 2, {MON(CHOICE_SCARF, 50, S, G)}, {MON(NONE, 100, MOVE_ENCORE)}, {S, S}, {MOVE_ENCORE, MOVE_ENCORE}},
    {261, 3, {MON(CHOICE_BAND, 100, S, G)}, {MON(NONE, 50, MOVE_TORMENT)}, {S, F, S},
     {MOVE_TORMENT, MOVE_TORMENT, MOVE_TORMENT}},
    {262, 4, {MON(NONE, 100, MOVE_ENCORE, MOVE_DISABLE, S)}, {MON(NONE, 50, G)},
     {S, MOVE_ENCORE, MOVE_DISABLE, S}, {G, G, G, F}},
    {263, 4, {MON(NONE, 100, MOVE_ENCORE, MOVE_TAUNT, S)}, {MON(NONE, 50, G)},
     {S, MOVE_ENCORE, MOVE_TAUNT, S}, {G, G, G, F}},
    {264, 3, {MON(NONE, 100, MOVE_ENCORE, S)}, {MONP(NONE, 50, 2, G)}, {S, MOVE_ENCORE, S}, {G, G, F}},
    {265, 2, {MON(ASSAULT_VEST, 100, G, MOVE_HARDEN)}, {MON(NONE, 50, MOVE_TACKLE)}, {F, F},
     {MOVE_TACKLE, MOVE_TACKLE}},
    {266, 2, {MON(ASSAULT_VEST, 50, S, G)}, {MON(NONE, 100, MOVE_ENCORE)}, {S, S}, {MOVE_ENCORE, MOVE_ENCORE}},
    {267, 3, {MON(CHOICE_BAND, 100, S, G), MON(NONE, 100, S)}, {MON(NONE, 50, MOVE_ROAR), MON(NONE, 50, MOVE_TACKLE)},
     {S, S, G}, {MOVE_ROAR, MOVE_ROAR, MOVE_ROAR}},
    {268, 4, {MON(NONE, 50, G, S), MON(NONE, 50, S)}, {MONP(NONE, 100, 1, MOVE_TAUNT), MON(NONE, 50, MOVE_TACKLE)},
     {G, E7L_SW(1), E7L_SW(0), G}, {MOVE_TAUNT, F, F, F}},
};

#undef MON
#undef MONP
#undef S
#undef G
#undef F

static void GiveMon(const struct E7LabMon *m)
{
    struct moveWithPP moves[MAX_MON_MOVES] = {0};
    for (u32 i = 0; i < MAX_MON_MOVES; i++)
    {
        moves[i].moveId = m->moves[i];
        moves[i].pp = m->moves[i] == MOVE_NONE ? 0 : (m->pp ? m->pp : GetMovePP(m->moves[i]));
    }
    Ability(ABILITY_IMMUNITY);
    Level(50);
    MaxHP(999);
    HP(999);
    Attack(100);
    Defense(100);
    SpAttack(100);
    SpDefense(100);
    Speed(m->speed);
    if (m->item != ITEM_NONE)
        Item(m->item);
    MovesWithPP_(__LINE__, moves);
}

static void Dump(u32 lab, u32 n, u32 side, enum BattlerId b)
{
    const struct BattlePokemon *m = &gBattleMons[b];
    const u32 sel = ~CheckMoveLimitations(b, 0, MOVE_LIMITATIONS_ALL) & 0xF;
    u32 pp[MAX_MON_MOVES];
    for (u32 i = 0; i < MAX_MON_MOVES; i++)
        pp[i] = m->moves[i] == MOVE_NONE ? 0 : m->pp[i];
    Test_MgbaPrintf("E7LREF lab=%d n=%d side=%d sel=%d struggle=%d pp=%d,%d,%d,%d choiced=%d taunt=%d enc=%d/%d "
                    "dis=%d/%d torment=%d party=%d last=%d turns=%d",
                    lab, n, side, sel, sel == 0, pp[0], pp[1], pp[2], pp[3], gBattleStruct->choicedMove[b],
                    m->volatiles.tauntTimer, m->volatiles.encoredMove, m->volatiles.encoreTimer,
                    m->volatiles.disabledMove, m->volatiles.disableTimer, m->volatiles.torment,
                    gBattlerPartyIndexes[b], gLastMoves[b], gBattleResults.battleTurnCounter);
}

SINGLE_BATTLE_TEST("GC E7 Lab reference: the Single Labs' command screens turn by turn")
{
    u32 c = 0, n = 0;
    for (u32 k = 0; k < ARRAY_COUNT(sCases); k++)
        for (u32 t = 1; t <= sCases[k].turns; t++)
            PARAMETRIZE { c = k; n = t; }
    const struct E7LabCase *x = &sCases[c];
    GIVEN {
        PLAYER(SPECIES_SNORLAX) { GiveMon(&x->player[0]); }
        if (x->player[1].moves[0] != MOVE_NONE)
            PLAYER(SPECIES_SNORLAX) { GiveMon(&x->player[1]); }
        OPPONENT(SPECIES_SNORLAX) { GiveMon(&x->foe[0]); }
        if (x->foe[1].moves[0] != MOVE_NONE)
            OPPONENT(SPECIES_SNORLAX) { GiveMon(&x->foe[1]); }
    } WHEN {
        for (u32 k = 0; k < n; k++)
            TURN { E7L_ACT(player, x->p[k]); E7L_ACT(opponent, x->o[k]); }
    } THEN {
        EXPECT_EQ(gBattleResults.battleTurnCounter, n);
        Dump(x->lab, n, 0, B_BATTLER_0);
        Dump(x->lab, n, 1, B_BATTLER_1);
    }
}

struct E7DamageCase { u16 lab, item, move; bool8 foeHits; };

// The Lab's first hit: the holder's boosted hit (L250, L251), or the foe's
// hit on the Assault Vest holder (L253).
static const struct E7DamageCase sDamage[] = {
    {250, ITEM_CHOICE_BAND, MOVE_SCRATCH, FALSE},
    {251, ITEM_CHOICE_SPECS, MOVE_WATER_GUN, FALSE},
    {253, ITEM_ASSAULT_VEST, MOVE_WATER_GUN, TRUE},
};

SINGLE_BATTLE_TEST("GC E7 Lab reference: the first hit of each damage Lab at every roll", s16 damage)
{
    u32 c = 0, roll = 0;
    for (u32 k = 0; k < ARRAY_COUNT(sDamage); k++)
        for (u32 r = 0; r <= DMG_ROLL_PERCENT_HI - DMG_ROLL_PERCENT_LO; r++)
            PARAMETRIZE { c = k; roll = r; }
    const struct E7DamageCase *x = &sDamage[c];
    GIVEN {
        PLAYER(SPECIES_SNORLAX) { Ability(ABILITY_IMMUNITY); Level(50); MaxHP(999); HP(999); Attack(100); Defense(100);
                                  SpAttack(100); SpDefense(100); Speed(100); Item(x->item);
                                  Moves(x->foeHits ? MOVE_SCRATCH : x->move); }
        OPPONENT(SPECIES_SNORLAX) { Ability(ABILITY_IMMUNITY); Level(50); MaxHP(999); HP(999); Attack(100); Defense(100);
                                    SpAttack(100); SpDefense(100); Speed(50); Moves(x->foeHits ? x->move : MOVE_TACKLE); }
    } WHEN {
        if (x->foeHits)
            TURN { MOVE(player, MOVE_SCRATCH, WITH_RNG(RNG_DAMAGE_MODIFIER, 0), criticalHit: FALSE);
                   MOVE(opponent, x->move, WITH_RNG(RNG_DAMAGE_MODIFIER, roll), criticalHit: FALSE); }
        else
            TURN { MOVE(player, x->move, WITH_RNG(RNG_DAMAGE_MODIFIER, roll), criticalHit: FALSE);
                   MOVE(opponent, MOVE_TACKLE, criticalHit: FALSE); }
    } SCENE {
        if (x->foeHits)
        {
            HP_BAR(opponent);
            HP_BAR(player, captureDamage: &results[i].damage);
        }
        else
        {
            HP_BAR(opponent, captureDamage: &results[i].damage);
        }
    } THEN {
        EXPECT_EQ(gBattleResults.battleTurnCounter, 1);
        Test_MgbaPrintf("E7LREF_DMG lab=%d roll=%d dmg=%d", x->lab, roll, results[i].damage);
    }
}
