#include "global.h"
#include "test/test.h"
#include "pokemon.h"
#include "data.h"
#include "move.h"
#include "constants/battle_frontier.h"
#include "constants/characters.h"
#include "battle_frontier.h"
#include "frontier_gc_battle.h"
#include "malloc.h"
#include "random.h"
#include "constants/battle_frontier_mons.h"

// M4-B1d-0c old-output check (gba-gc-extension docs/b1d0-e1-spec.md 9): one
// hash per exported request, to diff a build before E1 (frontier-gc-m4b1d0)
// against the E1 build. It asserts only that enough cases ran; the diff is
// made by tools/e1_compat_diff.py (GC repository). The same file builds on
// both sides: FGC_HAS_EXPORT_GENERATION adds the V23 generation-1 column.
//
// A hash covers the request bytes as the GC receives them (the battle id,
// random outside the Labs, set to 0), whether it was built, the refusal text,
// the item state, its reason and the gimmick-item state.
//   E1H_LAB lab=N det=1 b=.. h=..          every Lab fixture (its own version)
//   E1H_FIX v=V f=F e=E det=1 b=.. h=..    the debug fixtures of FrontierGcBattle_Start
//   E1H set=N e1=bits b=.. i=.. h=..,..    every Frontier set, V11..V23 (then V23 at generation 1)
// det=1: two builds of the same case in one run gave the same hash.

#define V11 BATTLE_APP_VERSION_ABILITIES
#define V23 BATTLE_APP_VERSION_HIT_STAT_ITEMS
#define HASH_CHUNK 120

static u32 Fnv(u32 h, const void *data, u32 length)
{
    const u8 *p = data;
    for (u32 i = 0; i < length; i++)
        h = (h ^ p[i]) * 16777619u;
    return h;
}

static u32 HashResult(const struct FrontierGcExportResult *r)
{
    u32 h = 2166136261u;
    u8 head[6] = {r->built, r->itemState, r->itemReason & 0xFF, r->itemReason >> 8, r->gimmickState, 0};
    h = Fnv(h, head, sizeof(head));
    if (r->refusal != NULL)
    {
        u32 n;
        for (n = 0; n < 200 && r->refusal[n] != EOS; n++)
            ;
        h = Fnv(h, r->refusal, n);
    }
    if (r->built && r->request != NULL)
    {
        const u32 capacity = BATTLE_REQUEST_MAX_BYTES(PARTY_SIZE, NUMBER_OF_MON_TYPES);
        u8 *bytes = AllocZeroed(capacity);
        BattleRequest *copy = AllocZeroed(sizeof(*copy));
        *copy = *r->request;
        copy->battle_id = 0;
        const u32 length = battle_request_encode(copy, bytes, capacity);
        h = Fnv(h, &length, sizeof(length));
        h = Fnv(h, bytes, length);
        Free(copy);
        Free(bytes);
    }
    return h;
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

// E1 elements of a set: 1 Hidden Power, 2 Return, 4 Frustration, 8 Beast Boost, 16 a critical-hit ability.
static u32 E1Bits(struct Pokemon *mon)
{
    u32 bits = 0;
    for (u32 m = 0; m < MAX_MON_MOVES; m++)
    {
        const u16 move = GetMonData(mon, MON_DATA_MOVE1 + m);
        bits |= move == MOVE_HIDDEN_POWER ? 1 : move == MOVE_RETURN ? 2 : move == MOVE_FRUSTRATION ? 4 : 0;
    }
    switch (GetMonAbility(mon))
    {
    case ABILITY_BEAST_BOOST:
        bits |= 8;
        break;
    case ABILITY_BATTLE_ARMOR:
    case ABILITY_SHELL_ARMOR:
    case ABILITY_SNIPER:
    case ABILITY_SUPER_LUCK:
        bits |= 16;
        break;
    default:
        break;
    }
    return bits;
}

static u32 ExportSet(struct Pokemon *mons, u8 roster, u8 generation, u8 *built, u8 *itemState)
{
    struct FrontierGcExportResult r;
    const struct FrontierGcExportTest t = {.roster = roster, .format = BATTLE_FORMAT_SINGLE, .count = 1, .mons = mons};
#ifdef FGC_HAS_EXPORT_GENERATION
    FrontierGcBattle_TestSetExportGeneration(generation);
#else
    (void)generation;
#endif
    FrontierGcBattle_TestExport(&t, &r);
#ifdef FGC_HAS_EXPORT_GENERATION
    FrontierGcBattle_TestSetExportGeneration(0);
#endif
    const u32 h = HashResult(&r);
    *built = r.built;
    *itemState = r.itemState;
    TRY_FREE_AND_SET_NULL(r.request);
    return h;
}

TEST("GC E1 compat hash: every Frontier set, V11 to V23")
{
    u32 chunk, sets = 0, exports = 0;
    struct Pokemon *mons = AllocZeroed(2 * sizeof(struct Pokemon));
    for (chunk = 0; chunk < (NUM_FRONTIER_MONS + HASH_CHUNK - 1) / HASH_CHUNK; chunk++)
        PARAMETRIZE_LABEL("%d", chunk) {}
    chunk = gFunctionTestRunnerState->runParameter;
    for (u32 set = chunk * HASH_CHUNK; set < (chunk + 1) * HASH_CHUNK && set < NUM_FRONTIER_MONS; set++)
    {
        u32 h[V23 - V11 + 2];
        u8 b[V23 - V11 + 3] = {0}, ist[V23 - V11 + 3] = {0};
        u32 n = 0;
        SeedRng(0x4E310000 + set);  // CreateFacilityMon draws the personality: the same on both builds
        CreateFacilityMon(&gBattleFrontierMons[set], 50, 31, 0x12345678, 0, &mons[0]);
        Foe(&mons[1]);
        for (u32 v = V11; v <= V23; v++, n++)
        {
            h[n] = ExportSet(mons, v, 0, &b[n], &ist[n]);
            b[n] += '0', ist[n] += '0';
            exports++;
        }
#ifdef FGC_HAS_EXPORT_GENERATION
        h[n] = ExportSet(mons, V23, FGC_EXPORT_GENERATION_BASE, &b[n], &ist[n]);
        b[n] += '0', ist[n] += '0';
        n++;
        exports++;
#endif
        b[n] = ist[n] = 0;
        sets++;
        Test_MgbaPrintf("E1H set=%d e1=%d n=%d b=%s i=%s h=%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d", set, E1Bits(&mons[0]), n,
                        (const char *)b, (const char *)ist, h[0], h[1], h[2], h[3], h[4], h[5], h[6], h[7], h[8], h[9], h[10],
                        h[11], h[12]);
#ifdef FGC_HAS_EXPORT_GENERATION
        Test_MgbaPrintf("E1H_G1 set=%d h=%d", set, h[13]);
#endif
    }
    Free(mons);
    Test_MgbaPrintf("E1H_CHUNK chunk=%d sets=%d exports=%d", chunk, sets, exports);
    EXPECT_EQ(sets, HASH_CHUNK);
}

static u32 HashFixture(u16 lab, u8 roster, u8 format, bool8 endurance, u8 generation, u8 *built)
{
    struct FrontierGcExportResult r;
#ifdef FGC_HAS_EXPORT_GENERATION
    FrontierGcBattle_TestSetExportGeneration(generation);
#else
    (void)generation;
#endif
    FrontierGcBattle_TestExportFixture(lab, roster, format, endurance, TRAINER_CALVIN_1, &r);
#ifdef FGC_HAS_EXPORT_GENERATION
    FrontierGcBattle_TestSetExportGeneration(0);
#endif
    const u32 h = HashResult(&r);
    *built = r.built;
    TRY_FREE_AND_SET_NULL(r.request);
    return h;
}

TEST("GC E1 compat hash: every Lab fixture")
{
    u32 labs = 0;
    for (u32 lab = 1; lab <= FrontierGcBattle_TestLabCount(); lab++)
    {
        u8 b, b2;
        const u32 h = HashFixture(lab, 0, 0, FALSE, 0, &b);
        const u32 h2 = HashFixture(lab, 0, 0, FALSE, 0, &b2);
        labs++;
#ifdef FGC_HAS_EXPORT_GENERATION
        u8 b1;
        const u32 g1 = HashFixture(lab, 0, 0, FALSE, FGC_EXPORT_GENERATION_BASE, &b1);
        Test_MgbaPrintf("E1H_LAB lab=%d det=%d b=%d h=%d g1=%d", lab, h == h2, b, h, g1);
#else
        Test_MgbaPrintf("E1H_LAB lab=%d det=%d b=%d h=%d", lab, h == h2, b, h);
#endif
    }
    Test_MgbaPrintf("E1H_LABS count=%d", labs);
    EXPECT_GE(labs, 193);
}

TEST("GC E1 compat hash: the debug fixtures, V11 to V23, every format")
{
    static const u8 formats[] = {BATTLE_FORMAT_SINGLE, BATTLE_FORMAT_DOUBLE, BATTLE_FORMAT_TRIPLE, BATTLE_FORMAT_ROTATION};
    u32 cases = 0;
    for (u32 v = V11; v <= V23; v++)
    {
        for (u32 f = 0; f < ARRAY_COUNT(formats); f++)
        {
            for (u32 e = 0; e < 2; e++)
            {
                u8 b, b2;
                const u32 h = HashFixture(0, v, formats[f], e, 0, &b);
                const u32 h2 = HashFixture(0, v, formats[f], e, 0, &b2);
                cases++;
                Test_MgbaPrintf("E1H_FIX v=%d f=%d e=%d det=%d b=%d h=%d", v, formats[f], e, h == h2, b, h);
            }
        }
    }
    Test_MgbaPrintf("E1H_FIXES count=%d", cases);
    EXPECT_EQ(cases, (V23 - V11 + 1) * 4 * 2);
}
