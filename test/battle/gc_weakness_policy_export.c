#include "global.h"
#include "test/battle.h"
#include "battle_frontier.h"
#include "frontier_gc_battle.h"
#include "malloc.h"
#include "constants/battle_frontier_mons.h"

// M4-B1c-3a (gba-gc-extension docs/weakness-policy.md): Weakness Policy, Kee
// Berry and Maranga Berry as the exporter handles them today (no record: an
// unsupported item in V17-V22, so every item off or, with strict items,
// refused), and the V22 coverage of the 2,040 Battle Frontier sets that
// B1c-3 is measured against. Nothing here changes the exporter.

#define V17 BATTLE_APP_VERSION_ITEMS
#define V22 BATTLE_APP_VERSION_ON_HIT_ITEMS

static void MakeMon(struct Pokemon *mon, u16 species, u16 item, u16 move)
{
    u8 abilityNum = 0;
    CreateMonWithIVs(mon, species, 50, 0x4D0000 + species, OTID_STRUCT_PLAYER_ID, 31);
    SetMonMoveSlot(mon, move, 0);
    SetMonMoveSlot(mon, MOVE_NONE, 1);
    SetMonMoveSlot(mon, MOVE_NONE, 2);
    SetMonMoveSlot(mon, MOVE_NONE, 3);
    SetMonData(mon, MON_DATA_HELD_ITEM, &item);
    SetMonData(mon, MON_DATA_ABILITY_NUM, &abilityNum);
}

TEST("GC Weakness Policy export: V17-V22 send the policy and the hit berries as unsupported")
{
    static const u16 items[] = {ITEM_WEAKNESS_POLICY, ITEM_KEE_BERRY, ITEM_MARANGA_BERRY};
    for (u32 k = 0; k < ARRAY_COUNT(items); k++)
    {
        for (u8 roster = V17; roster <= V22; roster++)
        {
            for (u32 side = 0; side < 2; side++)
            {
                struct FrontierGcExportResult r;
                struct Pokemon *mons = AllocZeroed(2 * sizeof(struct Pokemon));
                MakeMon(&mons[side], SPECIES_SNORLAX, items[k], MOVE_TACKLE);
                MakeMon(&mons[1 - side], SPECIES_MACHAMP, ITEM_NONE, MOVE_TACKLE);
                struct FrontierGcExportTest t = {.roster = roster, .format = BATTLE_FORMAT_SINGLE, .count = 1, .mons = mons};
                FrontierGcBattle_TestExport(&t, &r);
                EXPECT(r.built);
                EXPECT_EQ(r.itemState, FGC_ITEMS_OFF_ITEM);
                EXPECT_EQ(r.itemReason, items[k]);
                if (r.request != NULL)
                {
                    const BattleEntry *e = side ? &r.request->opponent[0] : &r.request->player[0];
                    EXPECT(r.request->rules & RULE_IGNORE_ITEMS);
                    EXPECT_EQ(e->mon.item.cls, BICLASS_UNSUPPORTED);
                    EXPECT_EQ(e->mon.item.source, items[k]);
                }
                TRY_FREE_AND_SET_NULL(r.request);
                t.strictItems = TRUE;
                FrontierGcBattle_TestExport(&t, &r);
                EXPECT(!r.built);
                TRY_FREE_AND_SET_NULL(r.request);
                Free(mons);
            }
        }
    }
}

// The V22 coverage, the set-up of gc_v20_coverage.c: every gBattleFrontierMons
// set as the player's lead (level 50, IVs 31, personality 0x12345678) in a
// Single against a plain Snorlax (Immunity, Tackle, no item), request V22.
//   built        a request is built (non-strict)
//   items        held items simulated as held (no normalisation)
//   strictItems  a request is built with strict items
//   strictAll    strict items, abilities and moves: the battle starts
// For the holders of Weakness Policy / Kee / Maranga, the same four figures
// with the set holding nothing ("cf"): the item-only upper bound.
#define COVERAGE_CHUNK 120
enum { C_BUILT, C_ITEMS, C_STRICT_ITEMS, C_STRICT_ALL, C_COUNT };

static void Foe(struct Pokemon *mon)
{
    MakeMon(mon, SPECIES_SNORLAX, ITEM_NONE, MOVE_TACKLE);
}

static bool32 MovesRun(const BattleEntry *e)
{
    for (u32 m = 0; m < MAX_MON_MOVES; m++)
        if (e->record.moves[m] != MOVE_NONE && e->mon.moves[m].unsupported != 0)
            return FALSE;
    return TRUE;
}

static void Measure(struct Pokemon *mons, u32 *c)
{
    struct FrontierGcExportResult r;
    const struct FrontierGcExportTest t = {.roster = V22, .format = BATTLE_FORMAT_SINGLE, .count = 1, .mons = mons};
    const struct FrontierGcExportTest ti = {.roster = V22, .format = BATTLE_FORMAT_SINGLE, .count = 1,
                                            .strictItems = TRUE, .mons = mons};
    const struct FrontierGcExportTest ts = {.roster = V22, .format = BATTLE_FORMAT_SINGLE, .count = 1,
                                            .strictItems = TRUE, .strictAll = TRUE, .mons = mons};
    FrontierGcBattle_TestExport(&t, &r);
    if (r.built && r.request != NULL)
    {
        c[C_BUILT]++;
        c[C_ITEMS] += r.itemState == FGC_ITEMS_SIMULATED;
    }
    TRY_FREE_AND_SET_NULL(r.request);
    FrontierGcBattle_TestExport(&ti, &r);
    c[C_STRICT_ITEMS] += r.built && r.request != NULL;
    TRY_FREE_AND_SET_NULL(r.request);
    FrontierGcBattle_TestExport(&ts, &r);
    if (r.built && r.request != NULL && r.request->player[0].mon.ability.cls != BACLASS_UNSUPPORTED
     && MovesRun(&r.request->player[0]) && r.request->opponent[0].mon.ability.cls != BACLASS_UNSUPPORTED)
        c[C_STRICT_ALL]++;
    TRY_FREE_AND_SET_NULL(r.request);
}

static bool32 HitStatItem(u16 item)
{
    return item == ITEM_WEAKNESS_POLICY || item == ITEM_KEE_BERRY || item == ITEM_MARANGA_BERRY;
}

TEST("GC Weakness Policy export coverage: Battle Frontier sets in V22, and the B1c-3 holders")
{
    u32 chunk, all[C_COUNT] = {0}, held[C_COUNT] = {0}, cf[C_COUNT] = {0}, sets = 0, holders = 0;
    u16 none = ITEM_NONE;
    struct Pokemon *mons = AllocZeroed(2 * sizeof(struct Pokemon));
    for (chunk = 0; chunk < (NUM_FRONTIER_MONS + COVERAGE_CHUNK - 1) / COVERAGE_CHUNK; chunk++)
        PARAMETRIZE_LABEL("%d", chunk) {}
    chunk = gFunctionTestRunnerState->runParameter;
    for (u32 set = chunk * COVERAGE_CHUNK; set < (chunk + 1) * COVERAGE_CHUNK && set < NUM_FRONTIER_MONS; set++)
    {
        CreateFacilityMon(&gBattleFrontierMons[set], 50, 31, 0x12345678, 0, &mons[0]);
        Foe(&mons[1]);
        sets++;
        Measure(mons, all);
        if (HitStatItem(gBattleFrontierMons[set].heldItem))
        {
            u32 one[C_COUNT] = {0}, two[C_COUNT] = {0};
            holders++;
            Measure(mons, one);
            SetMonData(&mons[0], MON_DATA_HELD_ITEM, &none);
            Measure(mons, two);
            for (u32 i = 0; i < C_COUNT; i++)
                held[i] += one[i], cf[i] += two[i];
            Test_MgbaPrintf("B1C3 set=%d item=%d species=%d ability=%d held=%d/%d/%d/%d cf=%d/%d/%d/%d", set,
                            gBattleFrontierMons[set].heldItem, gBattleFrontierMons[set].species, GetMonAbility(&mons[0]),
                            one[0], one[1], one[2], one[3], two[0], two[1], two[2], two[3]);
            EXPECT_EQ(one[C_ITEMS], 0);         // unsupported today: every item off
            EXPECT_EQ(one[C_STRICT_ITEMS], 0);  // and strict items refuse
        }
    }
    Free(mons);
    Test_MgbaPrintf("COVER22 chunk=%d sets=%d built=%d items=%d strictItems=%d strictAll=%d holders=%d "
                    "held=%d/%d/%d/%d cf=%d/%d/%d/%d", chunk, sets, all[0], all[1], all[2], all[3], holders,
                    held[0], held[1], held[2], held[3], cf[0], cf[1], cf[2], cf[3]);
    EXPECT_LE(all[C_ITEMS], all[C_BUILT]);
    EXPECT_LE(all[C_STRICT_ALL], all[C_STRICT_ITEMS]);
}
