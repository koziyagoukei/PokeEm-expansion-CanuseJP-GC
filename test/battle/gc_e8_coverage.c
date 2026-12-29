#include "global.h"
#include "test/battle.h"
#include "battle_frontier.h"
#include "frontier_gc_battle.h"
#include "malloc.h"
#include "constants/battle_frontier_mons.h"

// M4-B1i and M4-B1j (gba-gc-extension docs/b1i-e8-first-half.md 8,
// b1j-e8-second-half.md 8): every gBattleFrontierMons set at request V25
// (generation 3, what battles used before M4-B1l), at V26 with the first half of E8 (as
// M4-B1i measured it) and at V26 with both (generation 4), under the
// coverage set-up of gc_e7_coverage.c: the set is the player's lead (level 50,
// IVs 31, personality 0x12345678) in a Single against a plain Snorlax. Four
// indicators: B built (non-strict), I items simulated, SI strict items built,
// SA strict everything built with every move and both abilities run.
//
// Also the old output: V26 at generation 3 is V25 relabelled for every set,
// and V26 at generation 4 for every set without one of the seven moves.
//   COVER26SET set=N e8=bits v25=B/I/SI/SA v26a=B/I/SI/SA v26=B/I/SI/SA um=a,b,c,d ab=N it=N
//     e8 bits: 1 Roost, 2 Wish, 4 Pain Split, 8 Strength Sap, 16 Leech Seed, 32 Rest, 64 Sleep Talk
//     um: the moves V26 still does not run (0: none), by slot; ab: the ability
//     if it is not simulated (else 0); it: the item or ability that turns the items off (else 0)
//   COVER26 chunk=N sets=120 v25=B/I/SI/SA v26a=B/I/SI/SA v26=B/I/SI/SA e8sets=.. relabelled=..
//   COVER26ABILITY set=N slot=K ability=N v25=.. v26a=.. v26=..
//     each ability the game may give a set that names none
//   COVER26ALL sets=.. v25=.. v26a=.. v26=..
//     of those sets: strict everything with every ability they may have

// Six sets name no ability (114-116 Gengar, 174-176 Eevee): the game draws one
// of the two regular ones each time, and so did the older coverage tests (set
// 114 is strict with Levitate, not with Cursed Body). Here it is always the
// second one, so the count does not depend on the random numbers used before;
// the second test measures both.

#define V25 BATTLE_APP_VERSION_SWITCH_ORDER
#define V26 BATTLE_APP_VERSION_RECOVERY
#define E8_MOVES 127  // e8 bits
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
    u32 chunk, sets = 0, v25[C_COUNT] = {0}, v26a[C_COUNT] = {0}, v26[C_COUNT] = {0}, e8Sets = 0, relabelled = 0;
    const u32 capacity = BATTLE_REQUEST_MAX_BYTES(PARTY_SIZE, NUMBER_OF_MON_TYPES);
    u8 *a = AllocZeroed(capacity), *b = AllocZeroed(capacity);
    struct Pokemon *mons = AllocZeroed(2 * sizeof(struct Pokemon));
    for (chunk = 0; chunk < (NUM_FRONTIER_MONS + COVERAGE_CHUNK - 1) / COVERAGE_CHUNK; chunk++)
        PARAMETRIZE_LABEL("%d", chunk) {}
    chunk = gFunctionTestRunnerState->runParameter;
    for (u32 set = chunk * COVERAGE_CHUNK; set < (chunk + 1) * COVERAGE_CHUNK && set < NUM_FRONTIER_MONS; set++)
    {
        struct Measured m25, m26g3, m26a, m26;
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
        FrontierGcBattle_TestSetE8FirstHalf(TRUE);
        Measure(mons, V26, FGC_EXPORT_GENERATION_E8, &m26a, b, capacity);
        FrontierGcBattle_TestSetE8FirstHalf(FALSE);
        if (!(bits & FIRST_HALF))
            ExpectSame(&m25, &m26a, a, b);
        Measure(mons, V26, FGC_EXPORT_GENERATION_E8, &m26, b, capacity);
        sets++;
        if (!(bits & E8_MOVES))
        {
            ExpectSame(&m25, &m26, a, b);
            relabelled += m25.c[C_BUILT];
        }
        else
        {
            e8Sets++;
            EXPECT_EQ(m26.len, 0);  // a V26 record: no V25 request can say it
        }
        if (bits & E8_MOVES & ~FIRST_HALF)
            EXPECT_EQ(m26a.c[C_STRICT_ALL], 0);  // the first half never accepted Rest and Sleep Talk
        for (u32 i = 0; i < C_COUNT; i++)
        {
            v25[i] += m25.c[i], v26a[i] += m26a.c[i], v26[i] += m26.c[i];
            EXPECT_GE(m26a.c[i], m25.c[i]);  // no set gets worse
            EXPECT_GE(m26.c[i], m26a.c[i]);
        }
        Test_MgbaPrintf("COVER26SET set=%d e8=%d v25=%d/%d/%d/%d v26a=%d/%d/%d/%d v26=%d/%d/%d/%d um=%d,%d,%d,%d ab=%d it=%d", set, bits,
                        m25.c[0], m25.c[1], m25.c[2], m25.c[3], m26a.c[0], m26a.c[1],
                        m26a.c[2], m26a.c[3], m26.c[0], m26.c[1], m26.c[2], m26.c[3],
                        m26.um[0], m26.um[1], m26.um[2], m26.um[3], m26.ability, m26.c[C_ITEMS] ? 0 : m26.itemBy);
    }
    Free(mons);
    Free(a);
    Free(b);
    Test_MgbaPrintf("COVER26 chunk=%d sets=%d v25=%d/%d/%d/%d v26a=%d/%d/%d/%d v26=%d/%d/%d/%d e8sets=%d relabelled=%d", chunk, sets,
                    v25[0], v25[1], v25[2], v25[3], v26a[0], v26a[1], v26a[2], v26a[3], v26[0], v26[1], v26[2], v26[3], e8Sets, relabelled);
    EXPECT_EQ(sets, COVERAGE_CHUNK);
}

// CreateFacilityMon gives a set that names no ability one of the species' two
// regular ones. Which one is random in a battle, so a set is strict only if it is with both.
TEST("GC E8 coverage: sets without a named ability, with each ability they may have")
{
    static const struct { u8 roster, generation; bool8 firstHalf; } runs[] = {
        {V25, 0, FALSE}, {V26, FGC_EXPORT_GENERATION_E8, TRUE}, {V26, FGC_EXPORT_GENERATION_E8, FALSE},
    };
    const u32 capacity = BATTLE_REQUEST_MAX_BYTES(PARTY_SIZE, NUMBER_OF_MON_TYPES);
    u8 *a = AllocZeroed(capacity);
    struct Pokemon *mons = AllocZeroed(2 * sizeof(struct Pokemon));
    u32 sets = 0, all[ARRAY_COUNT(runs)] = {0};
    Foe(&mons[1]);
    for (u32 set = 0; set < NUM_FRONTIER_MONS; set++)
    {
        u32 strict[ARRAY_COUNT(runs)] = {0}, abilities = 0;
        if (gBattleFrontierMons[set].ability != ABILITY_NONE)
            continue;
        sets++;
        for (u8 slot = 0; slot < 2; slot++)
        {
            struct Measured m[ARRAY_COUNT(runs)];
            CreateFacilityMon(&gBattleFrontierMons[set], 50, 31, 0x12345678, 0, &mons[0]);
            SetMonData(&mons[0], MON_DATA_ABILITY_NUM, &slot);
            if (GetSpeciesAbility(gBattleFrontierMons[set].species, slot) == ABILITY_NONE)
                continue;
            abilities++;
            for (u32 k = 0; k < ARRAY_COUNT(runs); k++)
            {
                FrontierGcBattle_TestSetE8FirstHalf(runs[k].firstHalf);
                Measure(mons, runs[k].roster, runs[k].generation, &m[k], a, capacity);
                FrontierGcBattle_TestSetE8FirstHalf(FALSE);
                strict[k] += m[k].c[C_STRICT_ALL];
            }
            Test_MgbaPrintf("COVER26ABILITY set=%d slot=%d ability=%d v25=%d/%d/%d/%d v26a=%d/%d/%d/%d v26=%d/%d/%d/%d", set,
                            slot, GetMonAbility(&mons[0]), m[0].c[0], m[0].c[1], m[0].c[2], m[0].c[3], m[1].c[0], m[1].c[1],
                            m[1].c[2], m[1].c[3], m[2].c[0], m[2].c[1], m[2].c[2], m[2].c[3]);
        }
        EXPECT_GT(abilities, 0);
        for (u32 k = 0; k < ARRAY_COUNT(runs); k++)
            all[k] += strict[k] == abilities;
    }
    Free(mons);
    Free(a);
    Test_MgbaPrintf("COVER26ALL sets=%d v25=%d v26a=%d v26=%d", sets, all[0], all[1], all[2]);
    EXPECT_EQ(sets, 6);
}
