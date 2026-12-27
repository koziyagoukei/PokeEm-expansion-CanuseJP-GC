#include "global.h"
#include "test/battle.h"
#include "battle_frontier.h"
#include "frontier_gc_battle.h"
#include "malloc.h"
#include "constants/battle_frontier_mons.h"

// M4-B1g (gba-gc-extension docs/b1g-switch-order.md): the request V25, V24 with
// Expansion's order of several switches chosen in one turn. It has no record of
// its own, so the exporter generation stays 3: a V25 request must be the V24
// request byte for byte but for the version byte. Checked over the debug
// fixtures of every format and all 2,040 Battle Frontier sets; then the switch
// Labs L285-L296.
//   COVER25SET set=N v24=B/I/SI/SA v25=B/I/SI/SA    COVER25 chunk=N sets=120 v24=.. v25=.. same=..
//   SWLAB L.. v= bytes= crc= rules= mons=     SWLABHEX L.. off= hex=..

#define V24 BATTLE_APP_VERSION_ACTION_LIMITS
#define V25 BATTLE_APP_VERSION_SWITCH_ORDER
#define FIRST_SWITCH_LAB 285
#define LAST_SWITCH_LAB 296
#define COVERAGE_CHUNK 120
#define HEX_BYTES 100

enum { CAPACITY = BATTLE_REQUEST_MAX_BYTES(PARTY_SIZE, NUMBER_OF_MON_TYPES) };
enum { C_BUILT, C_ITEMS, C_STRICT_ITEMS, C_STRICT_ALL, C_COUNT };

static u32 Crc32(const u8 *data, u32 length)
{
    u32 crc = 0xFFFFFFFF;
    for (u32 i = 0; i < length; i++)
    {
        crc ^= data[i];
        for (u32 b = 0; b < 8; b++)
            crc = (crc >> 1) ^ (0xEDB88320 & -(crc & 1));
    }
    return ~crc;
}

// Encodes and frees the result's request, battle id 0 (0 if not built).
static u32 TakeBytes(struct FrontierGcExportResult *r, u8 *out)
{
    u32 length = 0;
    if (r->request != NULL)
    {
        r->request->battle_id = 0;
        length = battle_request_encode(r->request, out, CAPACITY);
    }
    TRY_FREE_AND_SET_NULL(r->request);
    return length;
}

TEST("GC V25 export: V25 is the newest version and needs no new exporter generation")
{
    EXPECT_EQ(BATTLE_REQUEST_VERSION_LATEST, 25);
    EXPECT_EQ(BATTLE_REQUEST_VERSION_SWITCH_ORDER, BATTLE_APP_VERSION_SWITCH_ORDER);
    EXPECT_EQ(FGC_EXPORT_GENERATION, FGC_EXPORT_GENERATION_E7);
}

TEST("GC V25 export: every debug fixture is V24's but for the version byte")
{
    static const u8 formats[] = {BATTLE_FORMAT_SINGLE, BATTLE_FORMAT_DOUBLE, BATTLE_FORMAT_TRIPLE, BATTLE_FORMAT_ROTATION};
    u8 *a = AllocZeroed(CAPACITY), *b = AllocZeroed(CAPACITY);
    u32 compared = 0;
    for (u32 f = 0; f < ARRAY_COUNT(formats); f++)
        for (u32 endurance = 0; endurance < 2; endurance++)
        {
            struct FrontierGcExportResult r;
            FrontierGcBattle_TestExportFixture(0, V24, formats[f], endurance, TRAINER_CALVIN_1, &r);
            const u32 before = TakeBytes(&r, a);
            FrontierGcBattle_TestExportFixture(0, V25, formats[f], endurance, TRAINER_CALVIN_1, &r);
            const u32 after = TakeBytes(&r, b);
            EXPECT_GT(before, 0);
            EXPECT_EQ(before, after);
            EXPECT_EQ(a[0], V24);
            EXPECT_EQ(b[0], V25);
            EXPECT_EQ(memcmp(a + 1, b + 1, before - 1), 0);
            compared++;
        }
    EXPECT_EQ(compared, 8);
    Test_MgbaPrintf("SWEXPORT fixtures=%d", compared);
    Free(a);
    Free(b);
}

static void Foe(struct Pokemon *mon)  // as in gc_e7_coverage.c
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

static bool32 RunsWhole(const BattleRequest *q)
{
    for (u32 m = 0; m < MAX_MON_MOVES; m++)
        if (q->player[0].record.moves[m] != MOVE_NONE && q->player[0].mon.moves[m].unsupported != 0)
            return FALSE;
    return q->player[0].mon.ability.cls != BACLASS_UNSUPPORTED && q->opponent[0].mon.ability.cls != BACLASS_UNSUPPORTED;
}

static u32 Measure(struct Pokemon *mons, u8 roster, u32 *c, u8 *bytes)
{
    struct FrontierGcExportResult r;
    struct FrontierGcExportTest t = {.roster = roster, .format = BATTLE_FORMAT_SINGLE, .count = 1, .mons = mons};
    u32 length;
    FrontierGcBattle_TestExport(&t, &r);
    c[C_BUILT] = r.request != NULL;
    c[C_ITEMS] = r.request != NULL && r.itemState == FGC_ITEMS_SIMULATED;
    length = TakeBytes(&r, bytes);
    t.strictItems = TRUE;
    FrontierGcBattle_TestExport(&t, &r);
    c[C_STRICT_ITEMS] = r.request != NULL;
    TRY_FREE_AND_SET_NULL(r.request);
    t.strictAll = TRUE;
    FrontierGcBattle_TestExport(&t, &r);
    c[C_STRICT_ALL] = r.request != NULL && RunsWhole(r.request);
    TRY_FREE_AND_SET_NULL(r.request);
    return length;
}

TEST("GC V25 coverage: Battle Frontier sets in V24 and V25")
{
    u32 chunk, sets = 0, same = 0, v24[C_COUNT] = {0}, v25[C_COUNT] = {0};
    u8 *a = AllocZeroed(CAPACITY), *b = AllocZeroed(CAPACITY);
    struct Pokemon *mons = AllocZeroed(2 * sizeof(struct Pokemon));
    for (chunk = 0; chunk < (NUM_FRONTIER_MONS + COVERAGE_CHUNK - 1) / COVERAGE_CHUNK; chunk++)
        PARAMETRIZE_LABEL("%d", chunk) {}
    chunk = gFunctionTestRunnerState->runParameter;
    for (u32 set = chunk * COVERAGE_CHUNK; set < (chunk + 1) * COVERAGE_CHUNK && set < NUM_FRONTIER_MONS; set++)
    {
        u32 c24[C_COUNT], c25[C_COUNT];
        CreateFacilityMon(&gBattleFrontierMons[set], 50, 31, 0x12345678, 0, &mons[0]);
        Foe(&mons[1]);
        const u32 n24 = Measure(mons, V24, c24, a), n25 = Measure(mons, V25, c25, b);
        const bool32 equal = n24 == n25 && memcmp(c24, c25, sizeof(c24)) == 0
                          && (n24 == 0 || (a[0] == V24 && b[0] == V25 && memcmp(a + 1, b + 1, n24 - 1) == 0));
        EXPECT(equal);
        same += equal;
        sets++;
        for (u32 i = 0; i < C_COUNT; i++)
            v24[i] += c24[i], v25[i] += c25[i];
        Test_MgbaPrintf("COVER25SET set=%d v24=%d/%d/%d/%d v25=%d/%d/%d/%d", set, c24[0], c24[1], c24[2], c24[3],
                        c25[0], c25[1], c25[2], c25[3]);
        if (c25[C_STRICT_ALL])
            Test_MgbaPrintf("SWSET set=%d species=%d ability=%d item=%d", set, GetMonData(&mons[0], MON_DATA_SPECIES),
                            GetMonAbility(&mons[0]), GetMonData(&mons[0], MON_DATA_HELD_ITEM));
    }
    Free(mons);
    Free(a);
    Free(b);
    Test_MgbaPrintf("COVER25 chunk=%d sets=%d v24=%d/%d/%d/%d v25=%d/%d/%d/%d same=%d", chunk, sets, v24[0], v24[1], v24[2],
                    v24[3], v25[0], v25[1], v25[2], v25[3], same);
    EXPECT_EQ(sets, COVERAGE_CHUNK);
    EXPECT_EQ(same, COVERAGE_CHUNK);
}

static void PrintHex(u32 lab, const u8 *bytes, u32 length)
{
    char *hex = AllocZeroed(2 * HEX_BYTES + 1);
    for (u32 off = 0; off < length; off += HEX_BYTES)
    {
        u32 n = 0;
        for (u32 j = off; j < length && j < off + HEX_BYTES; j++)
        {
            hex[n++] = "0123456789abcdef"[bytes[j] >> 4];
            hex[n++] = "0123456789abcdef"[bytes[j] & 15];
        }
        hex[n] = '\0';
        Test_MgbaPrintf("SWLABHEX L%d off=%d hex=%s", lab, off, hex);
    }
    Free(hex);
}

TEST("GC switch Lab export: fixtures L285-L296")
{
    static const u8 mons[] = {4, 4, 4, 4, 4, 4, 4, 4, 2, 3, 5, 4};
    struct FrontierGcExportResult r;
    u32 lab;
    EXPECT_GE(FrontierGcBattle_TestLabCount(), LAST_SWITCH_LAB);  // M4-B1k adds L297-
    for (lab = FIRST_SWITCH_LAB; lab <= LAST_SWITCH_LAB; lab++)
        PARAMETRIZE_LABEL("L%d", lab) {}
    lab = FIRST_SWITCH_LAB + gFunctionTestRunnerState->runParameter;
    FrontierGcBattle_TestExportFixture(lab, 0, 0, FALSE, TRAINER_CALVIN_1, &r);
    EXPECT(r.request != NULL);
    if (r.request != NULL)
    {
        const BattleRequest *q = r.request;
        u8 *bytes = AllocZeroed(CAPACITY);
        const u32 length = battle_request_encode(q, bytes, CAPACITY);
        EXPECT_GT(length, 0);
        EXPECT_EQ(q->version, lab == 286 ? V24 : V25);
        EXPECT_EQ(q->battle_id, 0x4C414200u + lab);
        EXPECT_EQ(q->player_count, mons[lab - FIRST_SWITCH_LAB]);
        EXPECT_EQ(q->opponent_count, mons[lab - FIRST_SWITCH_LAB]);
        EXPECT(q->rules & RULE_STRICT_ABILITIES);
        EXPECT(q->rules & RULE_FIXED_SEED);
        for (u32 side = 0; side < 2; side++)
            for (u32 i = 0; i < q->player_count; i++)
            {
                const BattleEntry *e = side ? &q->opponent[i] : &q->player[i];
                EXPECT_EQ(e->record.max_hp, 999);
                EXPECT_NE(e->mon.ability.cls, BACLASS_UNSUPPORTED);
                for (u32 m = 0; m < MAX_MON_MOVES; m++)
                    if (e->record.moves[m] != MOVE_NONE)
                        EXPECT_EQ(e->mon.moves[m].unsupported, 0);
            }
        Test_MgbaPrintf("SWLAB L%d v=%d bytes=%d crc=%d rules=%d mons=%d", lab, q->version, length, Crc32(bytes, length),
                        q->rules, q->player_count);
        PrintHex(lab, bytes, length);
        Free(bytes);
    }
    TRY_FREE_AND_SET_NULL(r.request);
}

TEST("GC switch Lab export: L285 and L286 differ in the version and the battle id only")
{
    struct FrontierGcExportResult r;
    u8 *a = AllocZeroed(CAPACITY), *b = AllocZeroed(CAPACITY);
    FrontierGcBattle_TestExportFixture(285, 0, 0, FALSE, TRAINER_CALVIN_1, &r);
    const u32 n = TakeBytes(&r, a);
    FrontierGcBattle_TestExportFixture(286, 0, 0, FALSE, TRAINER_CALVIN_1, &r);
    EXPECT_EQ(n, TakeBytes(&r, b));
    EXPECT_GT(n, 0);
    EXPECT_EQ(memcmp(a + 1, b + 1, n - 1), 0);
    Free(a);
    Free(b);
}
