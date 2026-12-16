#include "global.h"
#include "test/battle.h"
#include "battle_frontier.h"
#include "frontier_gc_battle.h"
#include "malloc.h"
#include "constants/battle_frontier_mons.h"

// Analysis only (gba-gc-extension docs/strict-coverage/README.md): what keeps
// each gBattleFrontierMons set from starting under every strict rule in V23.
// It changes no exporter code and asserts nothing about the exporter's
// choices; it prints, for every set, each element the exporter judges, so
// that every blocker of a set is listed (not only the first refusal).
//
// Set-up of the V23 coverage (gc_hit_stat_v23_export.c): each set as the
// player's lead, level 50, IVs 31, personality 0x12345678, in a Single
// against a plain Snorlax (Immunity, Tackle, no item), request V23.
//
// One SBDB line per set:
//   u=        FrontierGcBattle_TestMoveSupport per move slot (UNSUP_* bits, 0 = runs)
//   acls=     the ability's class (BACLASS_*), FrontierGcBattle_TestResolveAbility
//   built/ist/iwhy/icls   non-strict export: built, FGC_ITEMS_*, the item or
//             ability that turned items off, the lead's item class (BICLASS_*, 9 = not built)
//   si/sa     strict items built; strict everything (as Measure in gc_hit_stat_v23_export.c)
//   n_*       the same set holding nothing (the item's own share)
//   t_*       the same set, held item kept, moves replaced by Tackle alone (item
//             and ability-item gates for the sets whose moves all fail)
// A CHUNK line per chunk; the parser checks that there are 17 of 120 sets.

#define V23 BATTLE_APP_VERSION_HIT_STAT_ITEMS
#define DUMP_CHUNK 120

struct Probe { u8 built, ist, icls, si, sa; u16 iwhy; };

static bool32 MovesRun(const BattleEntry *e)
{
    for (u32 m = 0; m < MAX_MON_MOVES; m++)
        if (e->record.moves[m] != MOVE_NONE && e->mon.moves[m].unsupported != 0)
            return FALSE;
    return TRUE;
}

static void Probe(struct Pokemon *mons, struct Probe *p)
{
    struct FrontierGcExportResult r;
    struct FrontierGcExportTest t = {.roster = V23, .format = BATTLE_FORMAT_SINGLE, .count = 1, .mons = mons};
    memset(p, 0, sizeof(*p));
    p->icls = 9;
    FrontierGcBattle_TestExport(&t, &r);
    p->ist = r.itemState;
    p->iwhy = r.itemReason;
    if (r.built && r.request != NULL)
    {
        p->built = 1;
        p->icls = r.request->player[0].mon.item.cls;
    }
    TRY_FREE_AND_SET_NULL(r.request);
    t.strictItems = TRUE;
    FrontierGcBattle_TestExport(&t, &r);
    p->si = r.built && r.request != NULL;
    TRY_FREE_AND_SET_NULL(r.request);
    t.strictAll = TRUE;
    FrontierGcBattle_TestExport(&t, &r);
    p->sa = r.built && r.request != NULL && r.request->player[0].mon.ability.cls != BACLASS_UNSUPPORTED
         && MovesRun(&r.request->player[0]) && r.request->opponent[0].mon.ability.cls != BACLASS_UNSUPPORTED;
    TRY_FREE_AND_SET_NULL(r.request);
}

static void Foe(struct Pokemon *mon)
{
    u8 slot = 0;  // Immunity
    u16 item = ITEM_NONE;
    CreateMonWithIVs(mon, SPECIES_SNORLAX, 50, 0x4D0000 + SPECIES_SNORLAX, OTID_STRUCT_PLAYER_ID, 31);
    SetMonMoveSlot(mon, MOVE_TACKLE, 0);
    SetMonMoveSlot(mon, MOVE_NONE, 1);
    SetMonMoveSlot(mon, MOVE_NONE, 2);
    SetMonMoveSlot(mon, MOVE_NONE, 3);
    SetMonData(mon, MON_DATA_HELD_ITEM, &item);
    SetMonData(mon, MON_DATA_ABILITY_NUM, &slot);
}

TEST("GC strict blockers dump: every Battle Frontier set in V23")
{
    u32 chunk, sets = 0, sum[5] = {0};
    struct Pokemon *mons = AllocZeroed(2 * sizeof(struct Pokemon));
    for (chunk = 0; chunk < (NUM_FRONTIER_MONS + DUMP_CHUNK - 1) / DUMP_CHUNK; chunk++)
        PARAMETRIZE_LABEL("%d", chunk) {}
    chunk = gFunctionTestRunnerState->runParameter;
    for (u32 set = chunk * DUMP_CHUNK; set < (chunk + 1) * DUMP_CHUNK && set < NUM_FRONTIER_MONS; set++)
    {
        struct Probe a, n, t;
        BattleAbility ab;
        u16 none = ITEM_NONE, moves[MAX_MON_MOVES];
        u8 u[MAX_MON_MOVES];
        CreateFacilityMon(&gBattleFrontierMons[set], 50, 31, 0x12345678, 0, &mons[0]);
        Foe(&mons[1]);
        const u16 item = GetMonData(&mons[0], MON_DATA_HELD_ITEM);
        const u16 ability = GetMonAbility(&mons[0]);
        for (u32 m = 0; m < MAX_MON_MOVES; m++)
        {
            moves[m] = GetMonData(&mons[0], MON_DATA_MOVE1 + m);
            u[m] = FrontierGcBattle_TestMoveSupport(V23, BATTLE_FORMAT_SINGLE, moves[m]);
        }
        FrontierGcBattle_TestResolveAbility(V23, ability, &ab);
        Probe(mons, &a);
        SetMonData(&mons[0], MON_DATA_HELD_ITEM, &none);
        Probe(mons, &n);
        SetMonData(&mons[0], MON_DATA_HELD_ITEM, &item);
        SetMonMoveSlot(&mons[0], MOVE_TACKLE, 0);
        SetMonMoveSlot(&mons[0], MOVE_NONE, 1);
        SetMonMoveSlot(&mons[0], MOVE_NONE, 2);
        SetMonMoveSlot(&mons[0], MOVE_NONE, 3);
        Probe(mons, &t);
        sets++;
        sum[0] += a.built, sum[1] += a.built && a.ist == FGC_ITEMS_SIMULATED, sum[2] += a.si, sum[3] += a.sa;
        sum[4] += t.built;
        Test_MgbaPrintf("SBDB set=%d sp=%d ab=%d it=%d m=%d,%d,%d,%d u=%d,%d,%d,%d acls=%d "
                        "built=%d ist=%d iwhy=%d icls=%d si=%d sa=%d "
                        "n_built=%d n_ist=%d n_si=%d n_sa=%d t_built=%d t_ist=%d t_iwhy=%d t_icls=%d t_si=%d",
                        set, gBattleFrontierMons[set].species, ability, item, moves[0], moves[1], moves[2], moves[3],
                        u[0], u[1], u[2], u[3], ab.cls, a.built, a.ist, a.iwhy, a.icls, a.si, a.sa,
                        n.built, n.ist, n.si, n.sa, t.built, t.ist, t.iwhy, t.icls, t.si);
    }
    Free(mons);
    Test_MgbaPrintf("SBDB_CHUNK chunk=%d sets=%d built=%d items=%d strictItems=%d strictAll=%d tackleBuilt=%d", chunk, sets,
                    sum[0], sum[1], sum[2], sum[3], sum[4]);
    EXPECT_EQ(sets, DUMP_CHUNK);
    EXPECT_EQ(sum[4], sets);  // with Tackle every set builds: the item and gate columns are always measured
}

// Every move and ability of the 2,040 sets, once, with what the exporter
// makes of it in each format (moves) and the effect the game gives it.
TEST("GC strict blockers dump: the moves and abilities of the sets")
{
    static const u8 formats[] = {BATTLE_FORMAT_SINGLE, BATTLE_FORMAT_DOUBLE, BATTLE_FORMAT_TRIPLE, BATTLE_FORMAT_ROTATION};
    u8 *seen = AllocZeroed(MOVES_COUNT_ALL);
    u8 *seenAbility = AllocZeroed(ABILITIES_COUNT);
    u32 moves = 0, abilities = 0;
    struct Pokemon *mon = AllocZeroed(sizeof(struct Pokemon));
    for (u32 set = 0; set < NUM_FRONTIER_MONS; set++)
    {
        for (u32 m = 0; m < MAX_MON_MOVES; m++)
        {
            const u16 move = gBattleFrontierMons[set].moves[m];
            if (move == MOVE_NONE || move >= MOVES_COUNT_ALL || seen[move])
                continue;
            seen[move] = 1;
            moves++;
            Test_MgbaPrintf("SBDB_MOVE move=%d effect=%d u=%d,%d,%d,%d", move, GetMoveEffect(move),
                            FrontierGcBattle_TestMoveSupport(V23, formats[0], move),
                            FrontierGcBattle_TestMoveSupport(V23, formats[1], move),
                            FrontierGcBattle_TestMoveSupport(V23, formats[2], move),
                            FrontierGcBattle_TestMoveSupport(V23, formats[3], move));
        }
        CreateFacilityMon(&gBattleFrontierMons[set], 50, 31, 0x12345678, 0, mon);
        const u16 ability = GetMonAbility(mon);
        if (ability < ABILITIES_COUNT && !seenAbility[ability])
        {
            BattleAbility ab;
            seenAbility[ability] = 1;
            abilities++;
            FrontierGcBattle_TestResolveAbility(V23, ability, &ab);
            Test_MgbaPrintf("SBDB_ABILITY ability=%d cls=%d hooks=%d", ability, ab.cls, ab.count);
        }
    }
    Test_MgbaPrintf("SBDB_TABLES moves=%d abilities=%d", moves, abilities);
    Free(mon);
    Free(seen);
    Free(seenAbility);
    EXPECT_GT(moves, 0);
    EXPECT_GT(abilities, 0);
}
