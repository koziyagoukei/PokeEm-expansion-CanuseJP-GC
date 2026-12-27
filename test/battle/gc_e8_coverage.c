#include "global.h"
#include "test/battle.h"
#include "battle_frontier.h"
#include "frontier_gc_battle.h"
#include "malloc.h"
#include "constants/battle_frontier_mons.h"

// M4-B1i (gba-gc-extension docs/b1i-e8-first-half.md 8): every
// gBattleFrontierMons set at request V25 (generation 3, what battles use) and
// at V26 (generation 4, in development: the first half of E8), under the
// coverage set-up of gc_e7_coverage.c: the set is the player's lead (level 50,
// IVs 31, personality 0x12345678) in a Single against a plain Snorlax. Four
// indicators: B built (non-strict), I items simulated, SI strict items built,
// SA strict everything built with every move and both abilities run.
//
// Also the old output: V26 at generation 3 is V25 relabelled for every set,
// and V26 at generation 4 for every set without one of the five moves.
//   COVER26SET set=N e8=bits v25=B/I/SI/SA v26=B/I/SI/SA um=a,b,c,d ab=N it=N
//     e8 bits: 1 Roost, 2 Wish, 4 Pain Split, 8 Strength Sap, 16 Leech Seed, 32 Rest, 64 Sleep Talk
//     um: the moves V26 still does not run (0: none), by slot; ab: the ability
//     if it is not simulated (else 0); it: the item or ability that turns the items off (else 0)
//   COVER26 chunk=N sets=120 v25=B/I/SI/SA v26=B/I/SI/SA e8sets=.. relabelled=..

// Six sets name no ability (114-116 Gengar, 174-176 Eevee): the game draws one
// of the two regular ones each time, and so did the older coverage tests (set
// 114 is strict with Levitate, not with Cursed Body). Here it is always the
// second one, so the count does not depend on the random numbers used before.

#define V25 BATTLE_APP_VERSION_SWITCH_ORDER
#define V26 BATTLE_APP_VERSION_RECOVERY
#define FIRST_HALF 31
#define COVERAGE_CHUNK 120

enum { C_BUILT, C_ITEMS, C_STRICT_ITEMS, C_STRICT_ALL, C_COUNT };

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

static u32 E8Bits(struct Pokemon *mon)
{
    u32 bits = 0;
    for (u32 m = 0; m < MAX_MON_MOVES; m++)
    {
        switch (GetMonData(mon, MON_DATA_MOVE1 + m))
        {
        case MOVE_ROOST: bits |= 1; break;
        case MOVE_WISH: bits |= 2; break;
        case MOVE_PAIN_SPLIT: bits |= 4; break;
        case MOVE_STRENGTH_SAP: bits |= 8; break;
        case MOVE_LEECH_SEED: bits |= 16; break;
        case MOVE_REST: bits |= 32; break;
        case MOVE_SLEEP_TALK: bits |= 64; break;
        default: break;
        }
    }
    return bits;
}

struct Measured { u32 c[C_COUNT]; u32 len; u16 um[MAX_MON_MOVES]; u16 ability, itemBy; };

// The request as V25 bytes, battle id 0 (0 if not built, or if it has a V26 record).
static u32 Bytes(const struct FrontierGcExportResult *r, u8 *out, u32 capacity)
{
    BattleRequest *copy = AllocZeroed(sizeof(*copy));
    *copy = *r->request;
    copy->battle_id = 0;
    copy->version = V25;
    const u32 n = battle_request_encode(copy, out, capacity);
    Free(copy);
    return n;
}

static void Measure(struct Pokemon *mons, u8 roster, u8 generation, struct Measured *m, u8 *bytes, u32 capacity)
{
    struct FrontierGcExportResult r;
    struct FrontierGcExportTest t = {.roster = roster, .format = BATTLE_FORMAT_SINGLE, .count = 1, .mons = mons};
    bool32 run = TRUE;
    memset(m, 0, sizeof(*m));
    FrontierGcBattle_TestSetExportGeneration(generation);
    FrontierGcBattle_TestExport(&t, &r);
    if (r.built && r.request != NULL)
    {
        const BattleEntry *e = &r.request->player[0];
        m->c[C_BUILT] = 1;
        m->c[C_ITEMS] = r.itemState == FGC_ITEMS_SIMULATED;
        m->itemBy = r.itemReason;
        m->len = Bytes(&r, bytes, capacity);
        for (u32 k = 0; k < MAX_MON_MOVES; k++)
            m->um[k] = e->record.moves[k] != MOVE_NONE && e->mon.moves[k].unsupported != 0 ? e->record.moves[k] : MOVE_NONE;
        m->ability = e->mon.ability.cls == BACLASS_UNSUPPORTED ? e->record.ability : 0;
    }
    TRY_FREE_AND_SET_NULL(r.request);
    t.strictItems = TRUE;
    FrontierGcBattle_TestExport(&t, &r);
    m->c[C_STRICT_ITEMS] = r.built && r.request != NULL;
    TRY_FREE_AND_SET_NULL(r.request);
    t.strictAll = TRUE;
    FrontierGcBattle_TestExport(&t, &r);
    if (r.built && r.request != NULL)
    {
        const BattleEntry *e = &r.request->player[0];
        for (u32 k = 0; k < MAX_MON_MOVES; k++)
            run &= e->record.moves[k] == MOVE_NONE || e->mon.moves[k].unsupported == 0;
        m->c[C_STRICT_ALL] = run && e->mon.ability.cls != BACLASS_UNSUPPORTED
                          && r.request->opponent[0].mon.ability.cls != BACLASS_UNSUPPORTED;
    }
    TRY_FREE_AND_SET_NULL(r.request);
    FrontierGcBattle_TestSetExportGeneration(0);
}

static void ExpectSame(const struct Measured *x, const struct Measured *y, const u8 *a, const u8 *b)
{
    EXPECT_EQ(memcmp(x->c, y->c, sizeof(x->c)), 0);
    EXPECT_EQ(x->len, y->len);
    EXPECT_EQ(memcmp(a, b, x->len), 0);
}

TEST("GC E8 coverage: Battle Frontier sets in V25 and V26")
{
    u32 chunk, sets = 0, v25[C_COUNT] = {0}, v26[C_COUNT] = {0}, e8Sets = 0, relabelled = 0;
    const u32 capacity = BATTLE_REQUEST_MAX_BYTES(PARTY_SIZE, NUMBER_OF_MON_TYPES);
    u8 *a = AllocZeroed(capacity), *b = AllocZeroed(capacity);
    struct Pokemon *mons = AllocZeroed(2 * sizeof(struct Pokemon));
    for (chunk = 0; chunk < (NUM_FRONTIER_MONS + COVERAGE_CHUNK - 1) / COVERAGE_CHUNK; chunk++)
        PARAMETRIZE_LABEL("%d", chunk) {}
    chunk = gFunctionTestRunnerState->runParameter;
    for (u32 set = chunk * COVERAGE_CHUNK; set < (chunk + 1) * COVERAGE_CHUNK && set < NUM_FRONTIER_MONS; set++)
    {
        struct Measured m25, m26g3, m26;
        CreateFacilityMon(&gBattleFrontierMons[set], 50, 31, 0x12345678, 0, &mons[0]);
        if (gBattleFrontierMons[set].ability == ABILITY_NONE)
        {
            const u8 second = 1;
            SetMonData(&mons[0], MON_DATA_ABILITY_NUM, &second);
        }
        Foe(&mons[1]);
        const u32 bits = E8Bits(&mons[0]);
        Measure(mons, V25, 0, &m25, a, capacity);
        Measure(mons, V26, FGC_EXPORT_GENERATION_E7, &m26g3, b, capacity);
        ExpectSame(&m25, &m26g3, a, b);
        Measure(mons, V26, FGC_EXPORT_GENERATION_E8, &m26, b, capacity);
        sets++;
        if (!(bits & FIRST_HALF))
        {
            ExpectSame(&m25, &m26, a, b);
            relabelled += m25.c[C_BUILT];
        }
        else
        {
            e8Sets++;
            EXPECT_EQ(m26.len, 0);  // a V26 record: no V25 request can say it
        }
        if (bits & 96)
            EXPECT_EQ(m26.c[C_STRICT_ALL], 0);  // Rest and Sleep Talk are never accepted
        for (u32 i = 0; i < C_COUNT; i++)
        {
            v25[i] += m25.c[i], v26[i] += m26.c[i];
            EXPECT_GE(m26.c[i], m25.c[i]);  // no set gets worse
        }
        Test_MgbaPrintf("COVER26SET set=%d e8=%d v25=%d/%d/%d/%d v26=%d/%d/%d/%d um=%d,%d,%d,%d ab=%d it=%d", set, bits,
                        m25.c[0], m25.c[1], m25.c[2], m25.c[3], m26.c[0], m26.c[1], m26.c[2], m26.c[3],
                        m26.um[0], m26.um[1], m26.um[2], m26.um[3], m26.ability, m26.c[C_ITEMS] ? 0 : m26.itemBy);
    }
    Free(mons);
    Free(a);
    Free(b);
    Test_MgbaPrintf("COVER26 chunk=%d sets=%d v25=%d/%d/%d/%d v26=%d/%d/%d/%d e8sets=%d relabelled=%d", chunk, sets,
                    v25[0], v25[1], v25[2], v25[3], v26[0], v26[1], v26[2], v26[3], e8Sets, relabelled);
    EXPECT_EQ(sets, COVERAGE_CHUNK);
}
