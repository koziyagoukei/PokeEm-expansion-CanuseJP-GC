#include "global.h"
#include "test/test.h"
#include "pokemon.h"
#include "data.h"
#include "move.h"
#include "battle_main.h"
#include "constants/battle_frontier.h"
#include "constants/characters.h"
#include "battle_frontier.h"
#include "frontier_gc_battle.h"
#include "malloc.h"
#include "constants/battle_frontier_mons.h"

// M4-B1d-0c (gba-gc-extension docs/b1d0-e1-spec.md): what the exporter sends
// for the eight E1 elements, and that it sends exactly what it did before
// for every older request version and for V23 at the older generation.
// gc_e1_reference.c holds what this build's battles do (the Expansion side);
// the GC side of the same cases is gamecube/battle/battle_test.c (E1 cases).
//   Hidden Power         -> its IV type, power 60, special, no effect
//   Return / Frustration -> power 10 * f / 25 (or 255 - f), floored, at least 1
//   Beast Boost          -> BABIL_KO_STAT on the highest raw stat, unless a
//                           Pokemon of the battle can change it (the gate)
//   Battle Armor, Shell Armor, Sniper, Super Luck -> NONE under RULE_NO_CRITICAL_HITS

#define V22 BATTLE_APP_VERSION_ON_HIT_ITEMS
#define V23 BATTLE_APP_VERSION_HIT_STAT_ITEMS
#define GEN1 FGC_EXPORT_GENERATION_BASE
#define GEN2 FGC_EXPORT_GENERATION_E1

// A level-50 Pokemon, IVs 31, ability `num`, the given moves, no item.
static void MakeMon(struct Pokemon *mon, u16 species, u8 num, u16 m1, u16 m2, u16 m3, u16 m4)
{
    const u16 moves[MAX_MON_MOVES] = {m1, m2, m3, m4};
    u16 item = ITEM_NONE;
    CreateMonWithIVs(mon, species, 50, 0x4D0000 + species, OTID_STRUCT_PLAYER_ID, 31);
    for (u32 i = 0; i < MAX_MON_MOVES; i++)
        SetMonMoveSlot(mon, moves[i], i);
    SetMonData(mon, MON_DATA_HELD_ITEM, &item);
    SetMonData(mon, MON_DATA_ABILITY_NUM, &num);
}

// The first enabled species (and its slot) whose ability `num` is `ability`.
static bool32 FindAbility(u16 ability, u16 *species, u8 *num)
{
    for (u32 s = 1; s < NUM_SPECIES; s++)
    {
        if (!IsSpeciesEnabled(s) || gSpeciesInfo[s].isMegaEvolution || gSpeciesInfo[s].isGigantamax
         || gSpeciesInfo[s].isTeraForm || gSpeciesInfo[s].isPrimalReversion || gSpeciesInfo[s].isUltraBurst)
            continue;
        for (u32 n = 0; n < NUM_ABILITY_SLOTS; n++)
        {
            if (gSpeciesInfo[s].abilities[n] == ability)
            {
                *species = s;
                *num = n;
                return TRUE;
            }
        }
    }
    return FALSE;
}

static void MakeAbilityMon(struct Pokemon *mon, u16 ability, u16 m1, u16 m2)
{
    u16 species = SPECIES_WOBBUFFET;
    u8 num = 0;
    ASSUME(FindAbility(ability, &species, &num));
    MakeMon(mon, species, num, m1, m2, MOVE_NONE, MOVE_NONE);
    ASSUME(GetMonAbility(mon) == ability);
}

static void SetStats(struct Pokemon *mon, u16 atk, u16 def, u16 spa, u16 spd, u16 spe)
{
    SetMonData(mon, MON_DATA_ATK, &atk);
    SetMonData(mon, MON_DATA_DEF, &def);
    SetMonData(mon, MON_DATA_SPATK, &spa);
    SetMonData(mon, MON_DATA_SPDEF, &spd);
    SetMonData(mon, MON_DATA_SPEED, &spe);
}

static void Export(struct FrontierGcExportResult *r, struct Pokemon *mons, u8 count, u8 format, u8 roster,
                   u8 generation, bool8 strictAll, bool8 allowGimmicks, bool8 allowCriticalHits)
{
    const struct FrontierGcExportTest t = {
        .roster = roster, .format = format, .count = count, .strictAll = strictAll,
        .allowGimmicks = allowGimmicks, .allowCriticalHits = allowCriticalHits, .mons = mons,
    };
    FrontierGcBattle_TestSetExportGeneration(generation);
    FrontierGcBattle_TestExport(&t, r);
    FrontierGcBattle_TestSetExportGeneration(0);
}

static void SetIVs(struct Pokemon *mon, u32 hp, u32 atk, u32 def, u32 spa, u32 spd, u32 spe)
{
    SetMonData(mon, MON_DATA_HP_IV, &hp);
    SetMonData(mon, MON_DATA_ATK_IV, &atk);
    SetMonData(mon, MON_DATA_DEF_IV, &def);
    SetMonData(mon, MON_DATA_SPATK_IV, &spa);
    SetMonData(mon, MON_DATA_SPDEF_IV, &spd);
    SetMonData(mon, MON_DATA_SPEED_IV, &spe);
    CalculateMonStats(mon);
}

// The Hidden Power type of these IVs, by the formula (not by the game's function).
static enum Type HiddenPowerTypeFromIVs(u32 hp, u32 atk, u32 def, u32 spa, u32 spd, u32 spe)
{
    u32 bits = (hp & 1) | ((atk & 1) << 1) | ((def & 1) << 2) | ((spe & 1) << 3) | ((spa & 1) << 4) | ((spd & 1) << 5);
    enum Type types[NUMBER_OF_MON_TYPES];
    u32 count = 0;
    for (enum Type t = 0; t < NUMBER_OF_MON_TYPES; t++)
        if (gTypesInfo[t].isHiddenPowerType)
            types[count++] = t;
    return types[((count - 1) * bits) / 63];
}

// ---------------------------------------------------------------- Hidden Power

// Every one of the 64 IV parity patterns (each IV 30 or 31, and 0 or 1), and
// the Frontier's fixed IVs: the move is its IV type, 60, special, a plain hit.
TEST("GC E1 export: Hidden Power has the type of the Pokemon's IVs, power 60, special")
{
    u32 base = 0, bits = 0;
    struct Pokemon *mon = AllocZeroed(sizeof(*mon));
    PARAMETRIZE { base = 30; }
    PARAMETRIZE { base = 0; }
    PARAMETRIZE { base = 2; }
    ASSUME(GetMoveEffect(MOVE_HIDDEN_POWER) == EFFECT_HIDDEN_POWER);
    MakeMon(mon, SPECIES_WOBBUFFET, 0, MOVE_HIDDEN_POWER, MOVE_NONE, MOVE_NONE, MOVE_NONE);
    u32 typeSeen = 0;
    for (bits = 0; bits < 64; bits++)
    {
        BattleMove out;
        const u32 hp = base + (bits & 1), atk = base + ((bits >> 1) & 1), def = base + ((bits >> 2) & 1);
        const u32 spe = base + ((bits >> 3) & 1), spa = base + ((bits >> 4) & 1), spd = base + ((bits >> 5) & 1);
        SetIVs(mon, hp, atk, def, spa, spd, spe);
        FrontierGcBattle_TestResolveMonMove(V23, BATTLE_FORMAT_SINGLE, mon, MOVE_HIDDEN_POWER, &out);
        EXPECT_EQ(out.unsupported, 0);
        EXPECT_EQ(out.type, HiddenPowerTypeFromIVs(hp, atk, def, spa, spd, spe));
        EXPECT_EQ(out.power, 60);
        EXPECT_EQ(out.category, BCAT_SPECIAL);
        EXPECT_EQ(out.effect, BME_HIT);
        EXPECT_EQ(out.effect_count, 1);  // the damage descriptor of every damaging move, nothing else
        EXPECT_EQ(out.effects[0].kind, BEFF_DAMAGE);
        EXPECT_EQ(out.source_effect, EFFECT_HIDDEN_POWER);
        typeSeen |= 1u << out.type;
    }
    Free(mon);
    // All 16 Hidden Power types are reached.
    u32 hpTypes = 0;
    for (enum Type t = 0; t < NUMBER_OF_MON_TYPES; t++)
        if (gTypesInfo[t].isHiddenPowerType)
            hpTypes |= 1u << t;
    EXPECT_EQ(typeSeen, hpTypes);
}

// Frontier sets: the type of the IVs the Pokemon really has. A set with its
// own spread (fmon->iv) keeps it; the others take the fixed IV, all six equal:
// odd -> Dark, even -> Fighting.
TEST("GC E1 export: Hidden Power of Frontier sets has the type of the IVs they get")
{
    u32 iv = 0;
    PARAMETRIZE { iv = 0; }
    PARAMETRIZE { iv = 3; }
    PARAMETRIZE { iv = 6; }
    PARAMETRIZE { iv = 21; }
    PARAMETRIZE { iv = 31; }
    struct Pokemon *mon = AllocZeroed(sizeof(*mon));
    u32 found = 0, uniform = 0;
    for (u32 set = 0; set < NUM_FRONTIER_MONS; set++)
    {
        BattleMove out;
        u32 slot;
        for (slot = 0; slot < MAX_MON_MOVES && gBattleFrontierMons[set].moves[slot] != MOVE_HIDDEN_POWER; slot++)
            ;
        if (slot == MAX_MON_MOVES)
            continue;
        found++;
        CreateFacilityMon(&gBattleFrontierMons[set], 50, iv, 0x12345678, 0, mon);
        const u32 hp = GetMonData(mon, MON_DATA_HP_IV), atk = GetMonData(mon, MON_DATA_ATK_IV);
        const u32 def = GetMonData(mon, MON_DATA_DEF_IV), spa = GetMonData(mon, MON_DATA_SPATK_IV);
        const u32 spd = GetMonData(mon, MON_DATA_SPDEF_IV), spe = GetMonData(mon, MON_DATA_SPEED_IV);
        FrontierGcBattle_TestResolveMonMove(V23, BATTLE_FORMAT_SINGLE, mon, MOVE_HIDDEN_POWER, &out);
        EXPECT_EQ(out.unsupported, 0);
        EXPECT_EQ(out.type, HiddenPowerTypeFromIVs(hp, atk, def, spa, spd, spe));
        if (hp == atk && atk == def && def == spa && spa == spd && spd == spe)
        {
            uniform++;
            EXPECT_EQ(out.type, (hp & 1) ? TYPE_DARK : TYPE_FIGHTING);
        }
        EXPECT_EQ(out.power, 60);
        EXPECT_EQ(out.category, BCAT_SPECIAL);
    }
    Free(mon);
    Test_MgbaPrintf("E1X_HP_SETS iv=%d sets=%d uniform=%d", iv, found, uniform);
    EXPECT_GT(found, 0);
}

// The holder's ability does not change the exported move: GetDynamicMoveType
// gives Hidden Power its IV type before Normalize, the -ate abilities and
// Liquid Voice (gc_e1_reference.c); the abilities themselves stay UNSUPPORTED.
TEST("GC E1 export: Hidden Power keeps its IV type whatever the holder's ability")
{
    u16 ability = ABILITY_NONE;
    PARAMETRIZE { ability = ABILITY_NORMALIZE; }
    PARAMETRIZE { ability = ABILITY_PIXILATE; }
    PARAMETRIZE { ability = ABILITY_REFRIGERATE; }
    // Aerilate: only Mega forms have it in this build (no Pokemon outside battle).
    PARAMETRIZE { ability = ABILITY_GALVANIZE; }
    PARAMETRIZE { ability = ABILITY_LIQUID_VOICE; }
    PARAMETRIZE { ability = ABILITY_ADAPTABILITY; }
    struct Pokemon *mons = AllocZeroed(2 * sizeof(struct Pokemon));
    struct FrontierGcExportResult r;
    MakeAbilityMon(&mons[0], ability, MOVE_HIDDEN_POWER, MOVE_NONE);
    SetIVs(&mons[0], 31, 31, 31, 31, 31, 31);  // Dark
    MakeMon(&mons[1], SPECIES_SNORLAX, 0, MOVE_TACKLE, MOVE_NONE, MOVE_NONE, MOVE_NONE);
    Export(&r, mons, 1, BATTLE_FORMAT_SINGLE, V23, 0, FALSE, FALSE, FALSE);
    EXPECT(r.built && r.request != NULL);
    EXPECT_EQ(r.request->player[0].mon.moves[0].type, TYPE_DARK);
    EXPECT_EQ(r.request->player[0].mon.moves[0].power, 60);
    EXPECT_EQ(r.request->player[0].mon.moves[0].unsupported, 0);
    if (ability != ABILITY_ADAPTABILITY)
        EXPECT_EQ(r.request->player[0].mon.ability.cls, BACLASS_UNSUPPORTED);
    else
        EXPECT_EQ(r.request->player[0].mon.ability.cls, BACLASS_HOOKS);  // STAB is the GC's, at run time
    TRY_FREE_AND_SET_NULL(r.request);
    Free(mons);
}

// ------------------------------------------------------- Return / Frustration

TEST("GC E1 export: Return and Frustration have the power of the Pokemon's friendship")
{
    u32 f = 0;
    PARAMETRIZE { f = 0; }
    PARAMETRIZE { f = 1; }
    PARAMETRIZE { f = 2; }
    PARAMETRIZE { f = 3; }
    PARAMETRIZE { f = 24; }
    PARAMETRIZE { f = 25; }
    PARAMETRIZE { f = 26; }
    PARAMETRIZE { f = 127; }
    PARAMETRIZE { f = 128; }
    PARAMETRIZE { f = 229; }
    PARAMETRIZE { f = 230; }
    PARAMETRIZE { f = 252; }
    PARAMETRIZE { f = 253; }
    PARAMETRIZE { f = 254; }
    PARAMETRIZE { f = 255; }
    struct Pokemon *mon = AllocZeroed(sizeof(*mon));
    BattleMove ret, fru, tackle;
    ASSUME(GetMoveEffect(MOVE_RETURN) == EFFECT_RETURN);
    ASSUME(GetMoveEffect(MOVE_FRUSTRATION) == EFFECT_FRUSTRATION);
    MakeMon(mon, SPECIES_WOBBUFFET, 0, MOVE_RETURN, MOVE_FRUSTRATION, MOVE_NONE, MOVE_NONE);
    SetMonData(mon, MON_DATA_FRIENDSHIP, &f);
    FrontierGcBattle_TestResolveMonMove(V23, BATTLE_FORMAT_SINGLE, mon, MOVE_RETURN, &ret);
    FrontierGcBattle_TestResolveMonMove(V23, BATTLE_FORMAT_SINGLE, mon, MOVE_FRUSTRATION, &fru);
    FrontierGcBattle_TestResolveMonMove(V23, BATTLE_FORMAT_SINGLE, mon, MOVE_TACKLE, &tackle);
    const u32 rp = 10 * f / 25, fp = 10 * (255 - f) / 25;
    EXPECT_EQ(ret.power, rp ? rp : 1);
    EXPECT_EQ(fru.power, fp ? fp : 1);
    EXPECT_LE(ret.power, 102);
    EXPECT_LE(fru.power, 102);
    EXPECT_EQ(ret.unsupported, 0);
    EXPECT_EQ(fru.unsupported, 0);
    // Physical, Normal, contact, a plain hit: as Tackle but the power.
    EXPECT_EQ(ret.category, BCAT_PHYSICAL);
    EXPECT_EQ(fru.category, BCAT_PHYSICAL);
    EXPECT_EQ(ret.type, TYPE_NORMAL);
    EXPECT_EQ(fru.type, TYPE_NORMAL);
    EXPECT_EQ(ret.move_flags & BMF_CONTACT, BMF_CONTACT);
    EXPECT_EQ(fru.move_flags & BMF_CONTACT, BMF_CONTACT);
    EXPECT_EQ(ret.move_flags, tackle.move_flags);
    EXPECT_EQ(ret.effect, BME_HIT);
    EXPECT_EQ(ret.effect_count, tackle.effect_count);  // the damage descriptor only, as Tackle
    EXPECT_EQ(fru.effect_count, tackle.effect_count);
    EXPECT_EQ(ret.effects[0].kind, BEFF_DAMAGE);
    EXPECT_EQ(memcmp(&ret.effects[0], &tackle.effects[0], sizeof(ret.effects[0])), 0);
    EXPECT_EQ(ret.accuracy, GetMoveAccuracy(MOVE_RETURN));
    EXPECT_EQ(ret.priority, 0);
    Free(mon);
}

// The Battle Factory turns Return into Frustration and sets friendship 0
// (CreateFacilityMon); other facilities keep Return at friendship 255.
TEST("GC E1 export: Return in Frontier sets, and Frustration in the Battle Factory")
{
    struct Pokemon *mon = AllocZeroed(sizeof(*mon));
    u32 set, sets = 0;
    for (set = 0; set < NUM_FRONTIER_MONS; set++)
    {
        u32 slot;
        for (slot = 0; slot < MAX_MON_MOVES && gBattleFrontierMons[set].moves[slot] != MOVE_RETURN; slot++)
            ;
        if (slot == MAX_MON_MOVES)
            continue;
        BattleMove out;
        sets++;
        CreateFacilityMon(&gBattleFrontierMons[set], 50, 31, 0x12345678, 0, mon);
        EXPECT_EQ(GetMonData(mon, MON_DATA_MOVE1 + slot), MOVE_RETURN);
        FrontierGcBattle_TestResolveMonMove(V23, BATTLE_FORMAT_SINGLE, mon, MOVE_RETURN, &out);
        EXPECT_EQ(out.power, 102);
        EXPECT_EQ(out.unsupported, 0);
        CreateFacilityMon(&gBattleFrontierMons[set], 50, 31, 0x12345678, FLAG_FRONTIER_MON_FACTORY, mon);
        EXPECT_EQ(GetMonData(mon, MON_DATA_MOVE1 + slot), MOVE_FRUSTRATION);
        EXPECT_EQ(GetMonData(mon, MON_DATA_FRIENDSHIP), 0);
        FrontierGcBattle_TestResolveMonMove(V23, BATTLE_FORMAT_SINGLE, mon, MOVE_FRUSTRATION, &out);
        EXPECT_EQ(out.power, 102);
        EXPECT_EQ(out.unsupported, 0);
    }
    Free(mon);
    Test_MgbaPrintf("E1X_RETURN_SETS sets=%d", sets);
    EXPECT_GT(sets, 0);
}

// The move in a whole request: the record's friendship is the one used.
TEST("GC E1 export: a request carries Return's power from the record's friendship")
{
    struct Pokemon *mons = AllocZeroed(2 * sizeof(struct Pokemon));
    struct FrontierGcExportResult r;
    u32 f = 100;
    MakeMon(&mons[0], SPECIES_WOBBUFFET, 0, MOVE_RETURN, MOVE_FRUSTRATION, MOVE_HIDDEN_POWER, MOVE_NONE);
    SetMonData(&mons[0], MON_DATA_FRIENDSHIP, &f);
    MakeMon(&mons[1], SPECIES_SNORLAX, 0, MOVE_TACKLE, MOVE_NONE, MOVE_NONE, MOVE_NONE);
    Export(&r, mons, 1, BATTLE_FORMAT_SINGLE, V23, 0, TRUE, FALSE, FALSE);
    EXPECT(r.built && r.request != NULL);
    EXPECT_EQ(r.request->player[0].record.friendship, 100);
    EXPECT_EQ(r.request->player[0].mon.moves[0].power, 40);
    EXPECT_EQ(r.request->player[0].mon.moves[1].power, 62);
    EXPECT_EQ(r.request->player[0].mon.moves[2].power, 60);
    for (u32 m = 0; m < 3; m++)
        EXPECT_EQ(r.request->player[0].mon.moves[m].unsupported, 0);
    TRY_FREE_AND_SET_NULL(r.request);
    Free(mons);
}

// ----------------------------------------------------- generation and version

// Generation 1 at V23 and every version before V23 at any generation: the
// three moves stay unsupported effects, as in M4-B1d-0.
TEST("GC E1 export: the E1 moves stay unsupported before V23 and at generation 1")
{
    u32 roster = 0, generation = 0;
    for (roster = BATTLE_APP_VERSION_EFFECTS; roster <= V23; roster++)
    {
        PARAMETRIZE { generation = GEN1; }
        PARAMETRIZE { generation = GEN2; }
    }
    roster = BATTLE_APP_VERSION_EFFECTS + gFunctionTestRunnerState->runParameter / 2;
    generation = gFunctionTestRunnerState->runParameter % 2 ? GEN2 : GEN1;
    struct Pokemon *mon = AllocZeroed(sizeof(*mon));
    static const u16 moves[] = {MOVE_HIDDEN_POWER, MOVE_RETURN, MOVE_FRUSTRATION};
    MakeMon(mon, SPECIES_WOBBUFFET, 0, MOVE_RETURN, MOVE_NONE, MOVE_NONE, MOVE_NONE);
    FrontierGcBattle_TestSetExportGeneration(generation);
    for (u32 i = 0; i < ARRAY_COUNT(moves); i++)
    {
        BattleMove out;
        FrontierGcBattle_TestResolveMonMove(roster, BATTLE_FORMAT_SINGLE, mon, moves[i], &out);
        if (roster >= V23 && generation >= GEN2)
        {
            EXPECT_EQ(out.unsupported, 0);
            continue;
        }
        EXPECT_NE(out.unsupported, 0);
        // Exactly what the exporter without a Pokemon (M4-B1d-0) gives.
        const u8 u = FrontierGcBattle_TestMoveSupport(roster, BATTLE_FORMAT_SINGLE, moves[i]);
        EXPECT_EQ(out.unsupported, u);
    }
    FrontierGcBattle_TestSetExportGeneration(0);
    Free(mon);
}

// M4-B1d-b: battles now use generation 3 (E7), which contains E1, and V24 is the
// latest version; E1 still needs V23 (gc_e7_export.c checks generation 3 at V23).
TEST("GC E1 export: battles use generation 2, which needs V23")
{
    EXPECT_GE(FGC_EXPORT_GENERATION, FGC_EXPORT_GENERATION_E1);
    EXPECT_EQ(FGC_E1_MIN_VERSION, BATTLE_APP_VERSION_HIT_STAT_ITEMS);
    EXPECT_GE(BATTLE_REQUEST_VERSION_LATEST, BATTLE_APP_VERSION_HIT_STAT_ITEMS);
}

// ----------------------------------------------------------------- Beast Boost

static const BattleAbility *PlayerAbility(const struct FrontierGcExportResult *r, u32 i)
{
    return &r->request->player[i].mon.ability;
}

TEST("GC E1 export: Beast Boost raises the highest raw stat, the first on a tie, Speed only if higher")
{
    u16 atk = 0, def = 0, spa = 0, spd = 0, spe = 0;
    u8 stat = 0;
    PARAMETRIZE { atk = 200; def = 100; spa = 100; spd = 100; spe = 100; stat = BSTAT_ATK; }
    PARAMETRIZE { atk = 100; def = 200; spa = 100; spd = 100; spe = 100; stat = BSTAT_DEF; }
    PARAMETRIZE { atk = 100; def = 100; spa = 200; spd = 100; spe = 100; stat = BSTAT_SPA; }
    PARAMETRIZE { atk = 100; def = 100; spa = 100; spd = 200; spe = 100; stat = BSTAT_SPD; }
    PARAMETRIZE { atk = 100; def = 100; spa = 100; spd = 100; spe = 200; stat = BSTAT_SPE; }
    PARAMETRIZE { atk = 150; def = 150; spa = 150; spd = 150; spe = 150; stat = BSTAT_ATK; }  // all tied
    PARAMETRIZE { atk = 100; def = 150; spa = 150; spd = 150; spe = 150; stat = BSTAT_DEF; }
    PARAMETRIZE { atk = 100; def = 100; spa = 150; spd = 150; spe = 100; stat = BSTAT_SPA; }
    PARAMETRIZE { atk = 100; def = 100; spa = 100; spd = 150; spe = 150; stat = BSTAT_SPD; }  // Speed tie: not Speed
    PARAMETRIZE { atk = 150; def = 100; spa = 100; spd = 100; spe = 151; stat = BSTAT_SPE; }  // Speed one higher
    PARAMETRIZE { atk = 149; def = 150; spa = 100; spd = 100; spe = 100; stat = BSTAT_DEF; }
    PARAMETRIZE { atk = 100; def = 100; spa = 101; spd = 100; spe = 101; stat = BSTAT_SPA; }
    struct Pokemon *mons = AllocZeroed(2 * sizeof(struct Pokemon));
    struct FrontierGcExportResult r;
    MakeAbilityMon(&mons[0], ABILITY_BEAST_BOOST, MOVE_TACKLE, MOVE_NONE);
    SetStats(&mons[0], atk, def, spa, spd, spe);
    MakeMon(&mons[1], SPECIES_SNORLAX, 0, MOVE_TACKLE, MOVE_NONE, MOVE_NONE, MOVE_NONE);
    Export(&r, mons, 1, BATTLE_FORMAT_SINGLE, V23, 0, TRUE, FALSE, FALSE);
    EXPECT(r.built && r.request != NULL);
    EXPECT_EQ(r.request->player[0].record.attack, atk);
    EXPECT_EQ(r.request->player[0].record.speed, spe);
    EXPECT_EQ(r.beastBoostGate, FGC_BEAST_BOOST_SENT);
    EXPECT_EQ(PlayerAbility(&r, 0)->cls, BACLASS_HOOKS);
    EXPECT_EQ(PlayerAbility(&r, 0)->count, 1);
    EXPECT_EQ(PlayerAbility(&r, 0)->source, ABILITY_BEAST_BOOST);
    EXPECT_EQ(PlayerAbility(&r, 0)->hooks[0].kind, BABIL_KO_STAT);
    EXPECT_EQ(PlayerAbility(&r, 0)->hooks[0].arg0, stat);
    EXPECT_EQ(PlayerAbility(&r, 0)->hooks[0].arg1, 1);
    EXPECT_EQ(PlayerAbility(&r, 0)->hooks[0].arg2, 0);
    EXPECT_EQ(PlayerAbility(&r, 0)->hooks[0].flags, 0);
    TRY_FREE_AND_SET_NULL(r.request);
    Free(mons);
}

// Each holder has its own stat; Moxie beside it is unchanged.
TEST("GC E1 export: Beast Boost on both sides, and in Double with a partner")
{
    struct Pokemon *mons = AllocZeroed(4 * sizeof(struct Pokemon));
    struct FrontierGcExportResult r;
    MakeAbilityMon(&mons[0], ABILITY_BEAST_BOOST, MOVE_TACKLE, MOVE_NONE);
    SetStats(&mons[0], 100, 100, 200, 100, 100);
    MakeAbilityMon(&mons[1], ABILITY_MOXIE, MOVE_TACKLE, MOVE_NONE);
    MakeAbilityMon(&mons[2], ABILITY_BEAST_BOOST, MOVE_TACKLE, MOVE_NONE);
    SetStats(&mons[2], 100, 100, 100, 100, 200);
    MakeMon(&mons[3], SPECIES_SNORLAX, 0, MOVE_TACKLE, MOVE_NONE, MOVE_NONE, MOVE_NONE);
    Export(&r, mons, 2, BATTLE_FORMAT_DOUBLE, V23, 0, TRUE, FALSE, FALSE);
    EXPECT(r.built && r.request != NULL);
    EXPECT_EQ(r.beastBoostGate, FGC_BEAST_BOOST_SENT);
    EXPECT_EQ(r.request->player[0].mon.ability.hooks[0].arg0, BSTAT_SPA);
    EXPECT_EQ(r.request->opponent[0].mon.ability.cls, BACLASS_HOOKS);
    EXPECT_EQ(r.request->opponent[0].mon.ability.hooks[0].arg0, BSTAT_SPE);
    EXPECT_EQ(r.request->player[1].mon.ability.hooks[0].kind, BABIL_KO_STAT);  // Moxie unchanged
    EXPECT_EQ(r.request->player[1].mon.ability.hooks[0].arg0, BSTAT_ATK);
    TRY_FREE_AND_SET_NULL(r.request);
    Free(mons);
}

// The gate: any Pokemon of the battle (either side, the bench, the partner)
// with one of these moves or abilities keeps Beast Boost UNSUPPORTED, strict
// or not (the strict rule then refuses the battle in the GC, as in M4-B1d-0).
TEST("GC E1 export: Beast Boost stays unsupported if a move of the battle can change its stats or ability")
{
    u16 move = MOVE_NONE;
    PARAMETRIZE { move = MOVE_POWER_TRICK; }
    PARAMETRIZE { move = MOVE_POWER_SPLIT; }
    PARAMETRIZE { move = MOVE_GUARD_SPLIT; }
    PARAMETRIZE { move = MOVE_SPEED_SWAP; }
    PARAMETRIZE { move = MOVE_TRANSFORM; }
    PARAMETRIZE { move = MOVE_WONDER_ROOM; }
    PARAMETRIZE { move = MOVE_SKILL_SWAP; }
    PARAMETRIZE { move = MOVE_ENTRAINMENT; }
    PARAMETRIZE { move = MOVE_ROLE_PLAY; }
    PARAMETRIZE { move = MOVE_SIMPLE_BEAM; }
    PARAMETRIZE { move = MOVE_WORRY_SEED; }
    PARAMETRIZE { move = MOVE_GASTRO_ACID; }
    PARAMETRIZE { move = MOVE_DOODLE; }
    PARAMETRIZE { move = MOVE_CORE_ENFORCER; }
    ASSUME(move == MOVE_CORE_ENFORCER || GetMoveEffect(move) != EFFECT_HIT);
    // w: 0 the foe, 1 the foe's bench, 2 the holder's partner (Double), 3 the holder itself,
    // 4 the player's bench (Single).
    struct Pokemon *mons = AllocZeroed(4 * sizeof(struct Pokemon));
    for (u32 w = 0; w < 5; w++)
    {
        struct FrontierGcExportResult r;
        const u8 format = w == 2 ? BATTLE_FORMAT_DOUBLE : BATTLE_FORMAT_SINGLE;
        MakeAbilityMon(&mons[0], ABILITY_BEAST_BOOST, MOVE_TACKLE, w == 3 ? move : MOVE_NONE);
        MakeMon(&mons[1], SPECIES_WOBBUFFET, 0, MOVE_TACKLE, (w == 2 || w == 4) ? move : MOVE_NONE, MOVE_NONE, MOVE_NONE);
        MakeMon(&mons[2], SPECIES_SNORLAX, 0, MOVE_TACKLE, w == 0 ? move : MOVE_NONE, MOVE_NONE, MOVE_NONE);
        MakeMon(&mons[3], SPECIES_SNORLAX, 0, MOVE_TACKLE, w == 1 ? move : MOVE_NONE, MOVE_NONE, MOVE_NONE);
        for (u32 strict = 0; strict < 2; strict++)
        {
            Export(&r, mons, 2, format, V23, 0, strict, FALSE, FALSE);
            EXPECT(r.built && r.request != NULL);
            EXPECT_EQ(r.beastBoostGate, FGC_BEAST_BOOST_OFF_MOVE);
            EXPECT_EQ(r.beastBoostGateBy, move);
            EXPECT_EQ(PlayerAbility(&r, 0)->cls, BACLASS_UNSUPPORTED);
            EXPECT_EQ(PlayerAbility(&r, 0)->count, 0);
            if (strict)
                EXPECT_EQ(r.request->rules & RULE_STRICT_ABILITIES, RULE_STRICT_ABILITIES);
            TRY_FREE_AND_SET_NULL(r.request);
        }
    }
    Free(mons);
}

TEST("GC E1 export: Beast Boost stays unsupported beside an ability that can change, copy or suppress it")
{
    u16 ability = ABILITY_NONE;
    PARAMETRIZE { ability = ABILITY_MUMMY; }
    PARAMETRIZE { ability = ABILITY_LINGERING_AROMA; }
    PARAMETRIZE { ability = ABILITY_WANDERING_SPIRIT; }
    PARAMETRIZE { ability = ABILITY_NEUTRALIZING_GAS; }
    PARAMETRIZE { ability = ABILITY_TRACE; }
    PARAMETRIZE { ability = ABILITY_RECEIVER; }
    PARAMETRIZE { ability = ABILITY_POWER_OF_ALCHEMY; }
    PARAMETRIZE { ability = ABILITY_IMPOSTER; }
    struct Pokemon *mons = AllocZeroed(4 * sizeof(struct Pokemon));
    for (u32 w = 0; w < 3; w++)  // the foe, the foe's bench, the holder's partner (Double)
    {
        struct FrontierGcExportResult r;
        MakeAbilityMon(&mons[0], ABILITY_BEAST_BOOST, MOVE_TACKLE, MOVE_NONE);
        MakeMon(&mons[1], SPECIES_WOBBUFFET, 0, MOVE_TACKLE, MOVE_NONE, MOVE_NONE, MOVE_NONE);
        MakeMon(&mons[2], SPECIES_SNORLAX, 0, MOVE_TACKLE, MOVE_NONE, MOVE_NONE, MOVE_NONE);
        MakeMon(&mons[3], SPECIES_SNORLAX, 0, MOVE_TACKLE, MOVE_NONE, MOVE_NONE, MOVE_NONE);
        MakeAbilityMon(&mons[w == 0 ? 2 : w == 1 ? 3 : 1], ability, MOVE_TACKLE, MOVE_NONE);
        Export(&r, mons, 2, w == 2 ? BATTLE_FORMAT_DOUBLE : BATTLE_FORMAT_SINGLE, V23, 0, FALSE, FALSE, FALSE);
        EXPECT(r.built && r.request != NULL);
        EXPECT_EQ(r.beastBoostGate, FGC_BEAST_BOOST_OFF_ABILITY);
        EXPECT_EQ(r.beastBoostGateBy, ability);
        EXPECT_EQ(PlayerAbility(&r, 0)->cls, BACLASS_UNSUPPORTED);
        TRY_FREE_AND_SET_NULL(r.request);
    }
    Free(mons);
}

// Gimmicks (Mega Evolution, Dynamax, Terastal) may change a Pokemon's stats
// or ability: a request that allows them keeps Beast Boost UNSUPPORTED. No
// species with Beast Boost changes form in this build; the form gate is kept
// for one that would (a test below counts them).
TEST("GC E1 export: Beast Boost stays unsupported at generation 1, before V23, and with gimmicks allowed")
{
    struct Pokemon *mons = AllocZeroed(2 * sizeof(struct Pokemon));
    struct FrontierGcExportResult r;
    MakeAbilityMon(&mons[0], ABILITY_BEAST_BOOST, MOVE_TACKLE, MOVE_NONE);
    MakeMon(&mons[1], SPECIES_SNORLAX, 0, MOVE_TACKLE, MOVE_NONE, MOVE_NONE, MOVE_NONE);
    Export(&r, mons, 1, BATTLE_FORMAT_SINGLE, V23, GEN1, FALSE, FALSE, FALSE);
    EXPECT_EQ(r.beastBoostGate, FGC_BEAST_BOOST_OFF_E1);
    EXPECT_EQ(PlayerAbility(&r, 0)->cls, BACLASS_UNSUPPORTED);
    TRY_FREE_AND_SET_NULL(r.request);
    Export(&r, mons, 1, BATTLE_FORMAT_SINGLE, V22, GEN2, FALSE, FALSE, FALSE);
    EXPECT_EQ(r.beastBoostGate, FGC_BEAST_BOOST_OFF_E1);
    EXPECT_EQ(PlayerAbility(&r, 0)->cls, BACLASS_UNSUPPORTED);
    TRY_FREE_AND_SET_NULL(r.request);
    Export(&r, mons, 1, BATTLE_FORMAT_SINGLE, V23, GEN2, FALSE, TRUE, FALSE);
    EXPECT_EQ(r.beastBoostGate, FGC_BEAST_BOOST_OFF_RULES);
    EXPECT_EQ(PlayerAbility(&r, 0)->cls, BACLASS_UNSUPPORTED);
    TRY_FREE_AND_SET_NULL(r.request);
    // Negative control: other unsupported or stat-stage moves (Toxic, Swords Dance) do not close the gate.
    MakeMon(&mons[1], SPECIES_SNORLAX, 0, MOVE_TACKLE, MOVE_TOXIC, MOVE_SWORDS_DANCE, MOVE_NONE);
    Export(&r, mons, 1, BATTLE_FORMAT_SINGLE, V23, GEN2, FALSE, FALSE, FALSE);
    EXPECT_EQ(r.beastBoostGate, FGC_BEAST_BOOST_SENT);
    EXPECT_EQ(PlayerAbility(&r, 0)->cls, BACLASS_HOOKS);
    TRY_FREE_AND_SET_NULL(r.request);
    Free(mons);
}

TEST("GC E1 export: no species with Beast Boost changes form in this build")
{
    u32 holders = 0;
    for (u32 s = 1; s < NUM_SPECIES; s++)
    {
        if (!IsSpeciesEnabled(s))
            continue;
        for (u32 n = 0; n < NUM_ABILITY_SLOTS; n++)
        {
            if (gSpeciesInfo[s].abilities[n] != ABILITY_BEAST_BOOST)
                continue;
            const struct FormChange *f = GetSpeciesFormChanges(s);
            holders++;
            if (f != NULL && f->method != FORM_CHANGE_TERMINATOR)
                Test_MgbaPrintf("E1X_BEAST_BOOST_FORMS species=%d method=%d", s, f->method);
            EXPECT(f == NULL || f->method == FORM_CHANGE_TERMINATOR);
            break;
        }
    }
    Test_MgbaPrintf("E1X_BEAST_BOOST_SPECIES count=%d", holders);
    EXPECT_GT(holders, 0);
}

// ----------------------------------------------------- critical-hit abilities

TEST("GC E1 export: the critical-hit abilities have no effect under RULE_NO_CRITICAL_HITS only")
{
    u16 ability = ABILITY_NONE;
    PARAMETRIZE { ability = ABILITY_BATTLE_ARMOR; }
    PARAMETRIZE { ability = ABILITY_SHELL_ARMOR; }
    PARAMETRIZE { ability = ABILITY_SNIPER; }
    PARAMETRIZE { ability = ABILITY_SUPER_LUCK; }
    struct Pokemon *mons = AllocZeroed(2 * sizeof(struct Pokemon));
    struct FrontierGcExportResult r;
    MakeAbilityMon(&mons[0], ability, MOVE_TACKLE, MOVE_NONE);
    MakeAbilityMon(&mons[1], ability, MOVE_TACKLE, MOVE_NONE);
    // The battles' rule: both sides NONE, the request says no critical hits.
    Export(&r, mons, 1, BATTLE_FORMAT_SINGLE, V23, 0, TRUE, FALSE, FALSE);
    EXPECT(r.built && r.request != NULL);
    EXPECT_EQ(r.request->rules & RULE_NO_CRITICAL_HITS, RULE_NO_CRITICAL_HITS);
    EXPECT_EQ(PlayerAbility(&r, 0)->cls, BACLASS_NONE);
    EXPECT_EQ(PlayerAbility(&r, 0)->count, 0);
    EXPECT_EQ(PlayerAbility(&r, 0)->source, ability);
    EXPECT_EQ(r.request->opponent[0].mon.ability.cls, BACLASS_NONE);
    TRY_FREE_AND_SET_NULL(r.request);
    // Once a request allows critical hits (the GC would run them), UNSUPPORTED again.
    Export(&r, mons, 1, BATTLE_FORMAT_SINGLE, V23, 0, TRUE, FALSE, TRUE);
    EXPECT(r.built && r.request != NULL);
    EXPECT_EQ(r.request->rules & RULE_NO_CRITICAL_HITS, 0);
    EXPECT_EQ(PlayerAbility(&r, 0)->cls, BACLASS_UNSUPPORTED);
    EXPECT_EQ(r.request->opponent[0].mon.ability.cls, BACLASS_UNSUPPORTED);
    TRY_FREE_AND_SET_NULL(r.request);
    // Generation 1 and V22: as before.
    Export(&r, mons, 1, BATTLE_FORMAT_SINGLE, V23, GEN1, FALSE, FALSE, FALSE);
    EXPECT_EQ(PlayerAbility(&r, 0)->cls, BACLASS_UNSUPPORTED);
    TRY_FREE_AND_SET_NULL(r.request);
    Export(&r, mons, 1, BATTLE_FORMAT_SINGLE, V22, GEN2, FALSE, FALSE, FALSE);
    EXPECT_EQ(PlayerAbility(&r, 0)->cls, BACLASS_UNSUPPORTED);
    TRY_FREE_AND_SET_NULL(r.request);
    // The resolver alone (no rules known yet) keeps them UNSUPPORTED.
    BattleAbility a;
    FrontierGcBattle_TestResolveAbility(V23, ability, &a);
    EXPECT_EQ(a.cls, BACLASS_UNSUPPORTED);
    Free(mons);
}

// The moves that always land a critical hit stay unsupported moves: the
// no-crit rule would change them, not "have no effect".
TEST("GC E1 export: moves that always land a critical hit stay unsupported")
{
    struct Pokemon *mon = AllocZeroed(sizeof(*mon));
    u32 found = 0;
    MakeAbilityMon(mon, ABILITY_SNIPER, MOVE_TACKLE, MOVE_NONE);
    for (u32 move = 1; move < MOVES_COUNT; move++)
    {
        BattleMove out;
        if (!gMovesInfo[move].alwaysCriticalHit)
            continue;
        found++;
        FrontierGcBattle_TestResolveMonMove(V23, BATTLE_FORMAT_SINGLE, mon, move, &out);
        EXPECT_NE(out.unsupported, 0);
        EXPECT_NE(FrontierGcBattle_TestMoveSupport(V23, BATTLE_FORMAT_SINGLE, move), 0);
    }
    Free(mon);
    EXPECT_GT(found, 0);
}

// Guard for later work: the exporter sends a critical-hit ability as NONE
// only in a request that says no critical hits, in every format.
TEST("GC E1 export: a critical-hit ability is NONE only together with RULE_NO_CRITICAL_HITS")
{
    static const u16 abilities[] = {ABILITY_BATTLE_ARMOR, ABILITY_SHELL_ARMOR, ABILITY_SNIPER, ABILITY_SUPER_LUCK};
    static const u8 formats[] = {BATTLE_FORMAT_SINGLE, BATTLE_FORMAT_DOUBLE};
    struct Pokemon *mons = AllocZeroed(4 * sizeof(struct Pokemon));
    for (u32 i = 0; i < ARRAY_COUNT(abilities); i++)
    {
        for (u32 f = 0; f < ARRAY_COUNT(formats); f++)
        {
            for (u32 crit = 0; crit < 2; crit++)
            {
                struct FrontierGcExportResult r;
                for (u32 m = 0; m < 4; m++)
                    MakeAbilityMon(&mons[m], abilities[i], MOVE_TACKLE, MOVE_NONE);
                Export(&r, mons, 2, formats[f], V23, 0, FALSE, FALSE, crit);
                EXPECT(r.built && r.request != NULL);
                for (u32 m = 0; m < 2; m++)
                {
                    const u8 cls = r.request->player[m].mon.ability.cls;
                    EXPECT_EQ(cls == BACLASS_NONE, (r.request->rules & RULE_NO_CRITICAL_HITS) != 0);
                }
                TRY_FREE_AND_SET_NULL(r.request);
            }
        }
    }
    Free(mons);
}

// E1 names three moves. Other moves with the same effects (Pika Papow and
// Veevee Volley use EFFECT_RETURN) are not part of it and stay unsupported.
TEST("GC E1 export: only Hidden Power, Return and Frustration are converted")
{
    struct Pokemon *mon = AllocZeroed(sizeof(*mon));
    u32 others = 0;
    MakeMon(mon, SPECIES_EEVEE, 0, MOVE_TACKLE, MOVE_NONE, MOVE_NONE, MOVE_NONE);
    for (u32 move = 1; move < MOVES_COUNT; move++)
    {
        const enum BattleMoveEffects effect = GetMoveEffect(move);
        BattleMove out;
        if (effect != EFFECT_HIDDEN_POWER && effect != EFFECT_RETURN && effect != EFFECT_FRUSTRATION)
            continue;
        FrontierGcBattle_TestResolveMonMove(V23, BATTLE_FORMAT_SINGLE, mon, move, &out);
        if (move == MOVE_HIDDEN_POWER || move == MOVE_RETURN || move == MOVE_FRUSTRATION)
        {
            EXPECT_EQ(out.unsupported, 0);
            continue;
        }
        others++;
        Test_MgbaPrintf("E1X_OTHER move=%d effect=%d u=%d", move, effect, out.unsupported);
        EXPECT_NE(out.unsupported, 0);
    }
    Free(mon);
    EXPECT_GE(others, 1);  // Pika Papow, Veevee Volley in this build
}
