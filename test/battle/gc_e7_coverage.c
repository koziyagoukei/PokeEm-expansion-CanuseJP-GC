#include "global.h"
#include "test/battle.h"
#include "battle_frontier.h"
#include "frontier_gc_battle.h"
#include "malloc.h"
#include "constants/battle_frontier_mons.h"

// M4-B1d-b (gba-gc-extension docs/b1d-e7-design.md 10 and 16.1): every
// gBattleFrontierMons set at request V23 (generation 2, as before E7) and at
// V24 (generation 3), under the coverage set-up of gc_hit_stat_v23_export.c:
// the set is the player's lead (level 50, IVs 31, personality 0x12345678) in
// a Single against a plain Snorlax (Immunity, Tackle, no item). Four
// indicators: B built (non-strict), I items simulated, SI strict items built,
// SA strict everything (items, abilities, moves) built with every move and
// both abilities run. The fixed foe has no gate element: what a real line-up
// changes (a foe with Oblivious, Knock Off ...) is counted apart (gate=).
//
// Also the old output: V24 at generation 2 must be V23 relabelled (the bytes
// after the version byte) for every set, and V24 at generation 3 too for every
// set without an E7 element; a set with one may change only in its E7 parts.
//   COVER24SET set=N e7=bits gate=G v23=B/I/SI/SA v24=B/I/SI/SA
//     e7 bits: 1 Band, 2 Specs, 4 Scarf, 8 Vest, 16 Taunt, 32 Encore, 64 Disable, 128 Torment
//     gate: 1 if the set itself has an E7 gate element (it closes the gate of its battle)
//   COVER24 chunk=N sets=120 v23=B/I/SI/SA v24=B/I/SI/SA e7sets=.. e7changed=.. relabelled=.. gatesets=..

#define V23 BATTLE_APP_VERSION_HIT_STAT_ITEMS
#define V24 BATTLE_APP_VERSION_ACTION_LIMITS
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

static bool32 MovesRun(const BattleEntry *e)
{
    for (u32 m = 0; m < MAX_MON_MOVES; m++)
        if (e->record.moves[m] != MOVE_NONE && e->mon.moves[m].unsupported != 0)
            return FALSE;
    return TRUE;
}

static u32 E7Bits(struct Pokemon *mon)
{
    u32 bits = 0;
    switch (GetMonData(mon, MON_DATA_HELD_ITEM))
    {
    case ITEM_CHOICE_BAND: bits |= 1; break;
    case ITEM_CHOICE_SPECS: bits |= 2; break;
    case ITEM_CHOICE_SCARF: bits |= 4; break;
    case ITEM_ASSAULT_VEST: bits |= 8; break;
    default: break;
    }
    for (u32 m = 0; m < MAX_MON_MOVES; m++)
    {
        switch (GetMoveEffect(GetMonData(mon, MON_DATA_MOVE1 + m)))
        {
        case EFFECT_TAUNT: bits |= 16; break;
        case EFFECT_ENCORE: bits |= 32; break;
        case EFFECT_DISABLE: bits |= 64; break;
        case EFFECT_TORMENT: bits |= 128; break;
        default: break;
        }
    }
    return bits;
}

// The request bytes after the version byte, battle id 0 (0 if not built).
static u32 Bytes(const struct FrontierGcExportResult *r, u8 *out, u32 capacity)
{
    if (!r->built || r->request == NULL)
        return 0;
    BattleRequest *copy = AllocZeroed(sizeof(*copy));
    *copy = *r->request;
    copy->battle_id = 0;
    if (copy->version == V24)
        copy->version = V23;  // relabelled (a V24-only record makes the encoder refuse: 0)
    const u32 n = battle_request_encode(copy, out, capacity);
    Free(copy);
    return n;
}

struct Measured { u32 c[C_COUNT]; u32 len; u8 itemState; u8 e7State; };

static void Measure(struct Pokemon *mons, u8 roster, u8 generation, struct Measured *m, u8 *bytes, u32 capacity)
{
    struct FrontierGcExportResult r;
    struct FrontierGcExportTest t = {.roster = roster, .format = BATTLE_FORMAT_SINGLE, .count = 1, .mons = mons};
    memset(m, 0, sizeof(*m));
    FrontierGcBattle_TestSetExportGeneration(generation);
    FrontierGcBattle_TestExport(&t, &r);
    m->itemState = r.itemState;
    m->e7State = r.e7State;
    if (r.built && r.request != NULL)
    {
        m->c[C_BUILT] = 1;
        m->c[C_ITEMS] = r.itemState == FGC_ITEMS_SIMULATED;
        m->len = Bytes(&r, bytes, capacity);
    }
    TRY_FREE_AND_SET_NULL(r.request);
    t.strictItems = TRUE;
    FrontierGcBattle_TestExport(&t, &r);
    m->c[C_STRICT_ITEMS] = r.built && r.request != NULL;
    TRY_FREE_AND_SET_NULL(r.request);
    t.strictAll = TRUE;
    FrontierGcBattle_TestExport(&t, &r);
    m->c[C_STRICT_ALL] = r.built && r.request != NULL && r.request->player[0].mon.ability.cls != BACLASS_UNSUPPORTED
                      && MovesRun(&r.request->player[0]) && r.request->opponent[0].mon.ability.cls != BACLASS_UNSUPPORTED;
    TRY_FREE_AND_SET_NULL(r.request);
    FrontierGcBattle_TestSetExportGeneration(0);
}

// Whether the set's lead closes the E7 gate of its battle (the exporter's own
// judgement: a Taunt user against it, generation 3, V24).
static bool32 ClosesGate(struct Pokemon *mons)
{
    struct FrontierGcExportResult r;
    struct Pokemon *two = AllocZeroed(2 * sizeof(struct Pokemon));
    const struct FrontierGcExportTest t = {.roster = V24, .format = BATTLE_FORMAT_SINGLE, .count = 1, .mons = two};
    u16 none = ITEM_NONE;
    bool32 closes;
    two[0] = mons[1];
    SetMonMoveSlot(&two[0], MOVE_TAUNT, 1);
    SetMonData(&two[0], MON_DATA_HELD_ITEM, &none);
    two[1] = mons[0];
    FrontierGcBattle_TestExport(&t, &r);
    closes = r.e7State != FGC_E7_SENT;
    TRY_FREE_AND_SET_NULL(r.request);
    Free(two);
    return closes;
}

TEST("GC E7 coverage: Battle Frontier sets in V23 and V24")
{
    u32 chunk, sets = 0, v23[C_COUNT] = {0}, v24[C_COUNT] = {0}, e7Sets = 0, e7Changed = 0, relabelled = 0, gateSets = 0;
    const u32 capacity = BATTLE_REQUEST_MAX_BYTES(PARTY_SIZE, NUMBER_OF_MON_TYPES);
    u8 *a = AllocZeroed(capacity), *b = AllocZeroed(capacity), *c = AllocZeroed(capacity);
    struct Pokemon *mons = AllocZeroed(2 * sizeof(struct Pokemon));
    for (chunk = 0; chunk < (NUM_FRONTIER_MONS + COVERAGE_CHUNK - 1) / COVERAGE_CHUNK; chunk++)
        PARAMETRIZE_LABEL("%d", chunk) {}
    chunk = gFunctionTestRunnerState->runParameter;
    for (u32 set = chunk * COVERAGE_CHUNK; set < (chunk + 1) * COVERAGE_CHUNK && set < NUM_FRONTIER_MONS; set++)
    {
        struct Measured m23, m24g2, m24;
        CreateFacilityMon(&gBattleFrontierMons[set], 50, 31, 0x12345678, 0, &mons[0]);
        Foe(&mons[1]);
        const u32 bits = E7Bits(&mons[0]);
        const bool32 gate = ClosesGate(mons);
        Measure(mons, V23, FGC_EXPORT_GENERATION_E1, &m23, a, capacity);
        Measure(mons, V24, FGC_EXPORT_GENERATION_E1, &m24g2, b, capacity);
        Measure(mons, V24, 0, &m24, c, capacity);
        sets++;
        gateSets += gate;
        // V24 at generation 2 is V23 relabelled, for every set.
        EXPECT_EQ(memcmp(m23.c, m24g2.c, sizeof(m23.c)), 0);
        EXPECT_EQ(m23.len, m24g2.len);
        EXPECT_EQ(memcmp(a + 1, b + 1, m23.len > 1 ? m23.len - 1 : 0), 0);
        EXPECT_EQ(m24g2.e7State, FGC_E7_NONE);
        if (bits == 0)
        {
            // Without an E7 element generation 3 is the same request.
            EXPECT_EQ(memcmp(m23.c, m24.c, sizeof(m23.c)), 0);
            EXPECT_EQ(m23.len, m24.len);
            EXPECT_EQ(memcmp(a + 1, c + 1, m23.len > 1 ? m23.len - 1 : 0), 0);
            EXPECT_EQ(m24.e7State, FGC_E7_NONE);
            relabelled += m23.c[C_BUILT];
        }
        else
        {
            e7Sets++;
            e7Changed += memcmp(m23.c, m24.c, sizeof(m23.c)) != 0;
        }
        for (u32 i = 0; i < C_COUNT; i++)
        {
            v23[i] += m23.c[i], v24[i] += m24.c[i];
            EXPECT_GE(m24.c[i], m23.c[i]);  // E7 makes no set worse here
        }
        Test_MgbaPrintf("COVER24SET set=%d e7=%d gate=%d st=%d v23=%d/%d/%d/%d v24=%d/%d/%d/%d", set, bits, gate, m24.e7State,
                        m23.c[0], m23.c[1], m23.c[2], m23.c[3], m24.c[0], m24.c[1], m24.c[2], m24.c[3]);
    }
    Free(mons);
    Free(a);
    Free(b);
    Free(c);
    Test_MgbaPrintf("COVER24 chunk=%d sets=%d v23=%d/%d/%d/%d v24=%d/%d/%d/%d e7sets=%d e7changed=%d relabelled=%d gatesets=%d",
                    chunk, sets, v23[0], v23[1], v23[2], v23[3], v24[0], v24[1], v24[2], v24[3], e7Sets, e7Changed,
                    relabelled, gateSets);
    EXPECT_EQ(sets, COVERAGE_CHUNK);
}
