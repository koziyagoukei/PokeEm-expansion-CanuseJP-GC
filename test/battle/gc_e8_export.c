#include "global.h"
#include "test/test.h"
#include "pokemon.h"
#include "data.h"
#include "move.h"
#include "item.h"
#include "config_changes.h"
#include "constants/items.h"
#include "frontier_gc_battle.h"
#include "gc_extension.h"
#include "malloc.h"

// M4-B1i and M4-B1j (gba-gc-extension docs/b1i-e8-first-half.md 6,
// b1j-e8-second-half.md 5): what the exporter sends for the seven recovery and
// sleep moves at request V26 and generation 4, and that nothing else changes:
// battles use generation 4 (M4-B1l), V26 at generation 3 and V25 at generation 4
// build what they built, and Triple and Rotation keep the moves unsupported.
// gc_e8_recovery_reference.c and gc_e8_sleep_reference.c hold what this build's battles do,
// gc_e8_native.c runs the exported requests on the GC core, and
// gc_e8_coverage.c counts the 2,040 sets.

#define V24 BATTLE_APP_VERSION_ACTION_LIMITS
#define V25 BATTLE_APP_VERSION_SWITCH_ORDER
#define V26 BATTLE_APP_VERSION_RECOVERY
#define GEN3 FGC_EXPORT_GENERATION_E7
#define GEN4 FGC_EXPORT_GENERATION_E8

static void Snorlax(struct Pokemon *mon, u16 item, u16 m1, u16 m2, u16 m3, u16 m4)
{
    const u16 moves[MAX_MON_MOVES] = {m1, m2, m3, m4};
    u8 num = 0;  // Immunity, which every GC request runs
    CreateMonWithIVs(mon, SPECIES_SNORLAX, 50, 0x4D0000 + SPECIES_SNORLAX, OTID_STRUCT_PLAYER_ID, 31);
    for (u32 i = 0; i < MAX_MON_MOVES; i++)
        SetMonMoveSlot(mon, moves[i], i);
    SetMonData(mon, MON_DATA_HELD_ITEM, &item);
    SetMonData(mon, MON_DATA_ABILITY_NUM, &num);
}

static void Export(struct FrontierGcExportResult *r, struct Pokemon *mons, u8 count, u8 format, u8 roster,
                   u8 generation, bool8 strict)
{
    const struct FrontierGcExportTest t = {
        .roster = roster, .format = format, .count = count, .strictItems = strict, .strictAll = strict, .mons = mons,
    };
    FrontierGcBattle_TestSetExportGeneration(generation);
    FrontierGcBattle_TestExport(&t, r);
    FrontierGcBattle_TestSetExportGeneration(0);
}

static u8 Support(u16 move, u8 roster, u8 format, u8 generation)
{
    u8 unsupported;
    FrontierGcBattle_TestSetExportGeneration(generation);
    unsupported = FrontierGcBattle_TestMoveSupport(roster, format, move);
    FrontierGcBattle_TestSetExportGeneration(0);
    return unsupported;
}

struct RecoveryCase
{
    u16 move;
    u8 target, accuracy, count;
    BattleEffect effects[2];
};
static const struct RecoveryCase sCases[] = {
    {MOVE_ROOST, BTARGET_SELF, 0, 2,
     {{.kind = BEFF_HEAL, .who = BWHO_USER, .arg0 = 1, .arg2 = 2},
      {.kind = BEFF_ROOST, .who = BWHO_USER, .arg0 = TYPE_FLYING, .arg2 = TYPE_NORMAL}}},
    {MOVE_WISH, BTARGET_SELF, 0, 1, {{.kind = BEFF_WISH, .who = BWHO_USER, .arg0 = 1, .arg1 = 2, .arg2 = 2}}},
    {MOVE_PAIN_SPLIT, BTARGET_SINGLE, 0, 1, {{.kind = BEFF_PAIN_SPLIT, .who = BWHO_TARGET}}},
    {MOVE_STRENGTH_SAP, BTARGET_SINGLE, 100, 2,
     {{.kind = BEFF_STAT_HEAL, .who = BWHO_USER, .arg0 = BSTAT_ATK},
      {.kind = BEFF_STAT, .who = BWHO_TARGET, .arg0 = BSTAT_ATK, .arg1 = -1}}},
    {MOVE_LEECH_SEED, BTARGET_SINGLE, 90, 1, {{.kind = BEFF_SEED, .who = BWHO_TARGET, .arg0 = TYPE_GRASS, .arg2 = 8}}},
    {MOVE_REST, BTARGET_SELF, 0, 1, {{.kind = BEFF_REST, .who = BWHO_USER, .arg2 = 3}}},
    // arg0: the slots it may draw; here Tackle in slot 0
    {MOVE_SLEEP_TALK, BTARGET_SELF, 0, 1, {{.kind = BEFF_SLEEP_TALK, .who = BWHO_USER, .arg0 = 1}}},
};

TEST("GC E8 export: battles use generation 4 and the latest version is V26")
{
    EXPECT_EQ(FGC_EXPORT_GENERATION, FGC_EXPORT_GENERATION_E8);
    EXPECT_EQ(FGC_EXPORT_GENERATION_E8, 4);
    EXPECT_EQ(FGC_E8_MIN_VERSION, 26);
    EXPECT_EQ(BATTLE_REQUEST_VERSION_LATEST, 26);
    EXPECT_EQ(BATTLE_REQUEST_VERSION_ACCEPTED, 26);  // nothing newer in a test build
    EXPECT_EQ(GcExtension_GetRelease(), 14);
}

TEST("GC E8 export: the seven moves are their measured records at V26 and generation 4")
{
    struct Pokemon *mons = AllocZeroed(4 * sizeof(struct Pokemon));
    u32 compared = 0;
    for (u32 i = 0; i < ARRAY_COUNT(sCases); i++)
        for (u8 format = BATTLE_FORMAT_SINGLE; format <= BATTLE_FORMAT_DOUBLE; format++)
        {
            const struct RecoveryCase *c = &sCases[i];
            struct FrontierGcExportResult r;
            for (u32 k = 0; k < 4; k++)
                Snorlax(&mons[k], ITEM_NONE, MOVE_TACKLE, k == 0 ? c->move : MOVE_NONE, MOVE_NONE, MOVE_NONE);
            Export(&r, mons, 2, format, V26, GEN4, TRUE);
            EXPECT(r.built && r.request != NULL);
            if (r.request != NULL)
            {
                const BattleMove *m = &r.request->player[0].mon.moves[1];
                EXPECT_EQ(r.request->version, 26);
                EXPECT_EQ(m->unsupported, 0);
                EXPECT_EQ(m->category, BCAT_STATUS);
                EXPECT_EQ(m->target, c->target);
                EXPECT_EQ(m->accuracy, c->accuracy);
                EXPECT_EQ(m->priority, 0);
                EXPECT_EQ(m->effect_count, c->count);
                for (u32 k = 0; k < c->count; k++)
                {
                    EXPECT_EQ(memcmp(&m->effects[k], &c->effects[k], sizeof(BattleEffect)), 0);
                    compared++;
                }
            }
            TRY_FREE_AND_SET_NULL(r.request);
        }
    EXPECT_EQ(compared, 18);
    Free(mons);
}

TEST("GC E8 export: with no generation named, V26 has the seven moves and V25 does not")
{
    struct Pokemon *mons = AllocZeroed(2 * sizeof(struct Pokemon));  // one on each side
    for (u32 i = 0; i < ARRAY_COUNT(sCases); i++)
        for (u8 version = V25; version <= V26; version++)
        {
            struct FrontierGcExportResult r;
            for (u32 k = 0; k < 2; k++)
                Snorlax(&mons[k], ITEM_NONE, MOVE_TACKLE, k == 0 ? sCases[i].move : MOVE_NONE, MOVE_NONE, MOVE_NONE);
            Export(&r, mons, 1, BATTLE_FORMAT_SINGLE, version, 0, FALSE);
            EXPECT(r.built && r.request != NULL);
            if (r.request != NULL)
                EXPECT_EQ(r.request->player[0].mon.moves[1].unsupported, version == V26 ? 0 : UNSUP_EFFECT);
            TRY_FREE_AND_SET_NULL(r.request);
        }
    Free(mons);
}

TEST("GC E8 export: other versions, generations and formats keep the seven moves unsupported")
{
    struct Pokemon *mons = AllocZeroed(6 * sizeof(struct Pokemon));
    static const u8 cases[][3] = {  // version, generation, format
        {V24, GEN4, BATTLE_FORMAT_SINGLE}, {V25, GEN4, BATTLE_FORMAT_SINGLE}, {V25, GEN4, BATTLE_FORMAT_DOUBLE},
        {V25, 0, BATTLE_FORMAT_SINGLE},    {V26, FGC_EXPORT_GENERATION_E1, BATTLE_FORMAT_SINGLE}, {V26, GEN3, BATTLE_FORMAT_SINGLE},
        {V26, GEN3, BATTLE_FORMAT_DOUBLE}, {V26, GEN4, BATTLE_FORMAT_TRIPLE}, {V26, GEN4, BATTLE_FORMAT_ROTATION},
        {BATTLE_APP_VERSION_EFFECTS, GEN4, BATTLE_FORMAT_SINGLE},
    };
    for (u32 i = 0; i < ARRAY_COUNT(sCases); i++)
        for (u32 k = 0; k < ARRAY_COUNT(cases); k++)
        {
            struct FrontierGcExportResult r;
            EXPECT_EQ(Support(sCases[i].move, cases[k][0], cases[k][2], cases[k][1]), UNSUP_EFFECT);
            if (cases[k][0] < V24)
                continue;
            for (u32 n = 0; n < 6; n++)
                Snorlax(&mons[n], ITEM_NONE, MOVE_TACKLE, n == 0 ? sCases[i].move : MOVE_NONE, MOVE_NONE, MOVE_NONE);
            Export(&r, mons, 3, cases[k][2], cases[k][0], cases[k][1], FALSE);
            EXPECT(r.built && r.request != NULL);
            if (r.request != NULL)
            {
                EXPECT_EQ(r.request->player[0].mon.moves[1].unsupported, UNSUP_EFFECT);
                for (u32 m = 0; m < MAX_MON_MOVES; m++)
                    for (u32 e = 0; e < r.request->player[0].mon.moves[m].effect_count; e++)
                        EXPECT_LE(r.request->player[0].mon.moves[m].effects[e].kind, BEFF_V24_LAST);
            }
            TRY_FREE_AND_SET_NULL(r.request);
        }
    Free(mons);
}

// GetSleepTalkMove never draws a banned move (Sleep Talk and Metronome among
// them) or one that takes two turns; PP does not matter, and neither does
// whether the GC runs the move.
TEST("GC E8 export: Sleep Talk names every slot the game may draw")
{
    static const struct
    {
        u16 moves[MAX_MON_MOVES];
        u8 noPP, slots, unsupported;
    } cases[] = {
        {{MOVE_SLEEP_TALK, MOVE_NONE, MOVE_NONE, MOVE_NONE}, 0, 0, 0},
        {{MOVE_SLEEP_TALK, MOVE_FLY, MOVE_SOLAR_BEAM, MOVE_NONE}, 0, 0, 0},
        {{MOVE_SLEEP_TALK, MOVE_METRONOME, MOVE_SLEEP_TALK, MOVE_NONE}, 0, 0, 2},
        {{MOVE_HARDEN, MOVE_SLEEP_TALK, MOVE_NONE, MOVE_NONE}, 0, 1, 0},
        {{MOVE_SLEEP_TALK, MOVE_FLY, MOVE_NONE, MOVE_HARDEN}, 0, 8, 0},
        {{MOVE_REST, MOVE_SLEEP_TALK, MOVE_WISH, MOVE_TACKLE}, 0, 13, 0},
        {{MOVE_SLEEP_TALK, MOVE_HARDEN, MOVE_TACKLE, MOVE_PROTECT}, 1 | 2 | 4, 14, 0},
        {{MOVE_SLEEP_TALK, MOVE_SNORE, MOVE_HARDEN, MOVE_METRONOME}, 0, 6, 2 | 8},
    };
    struct Pokemon *mons = AllocZeroed(2 * sizeof(struct Pokemon));
    u32 compared = 0;
    Snorlax(&mons[1], ITEM_NONE, MOVE_TACKLE, MOVE_NONE, MOVE_NONE, MOVE_NONE);
    for (u32 i = 0; i < ARRAY_COUNT(cases); i++)
    {
        const u16 *w = cases[i].moves;
        struct FrontierGcExportResult r;
        Snorlax(&mons[0], ITEM_NONE, w[0], w[1], w[2], w[3]);
        for (u32 k = 0; k < MAX_MON_MOVES; k++)
        {
            u32 none = 0;
            if (cases[i].noPP & (1u << k))
                SetMonData(&mons[0], MON_DATA_PP1 + k, &none);
        }
        Export(&r, mons, 1, BATTLE_FORMAT_SINGLE, V26, GEN4, FALSE);
        EXPECT(r.built && r.request != NULL);
        if (r.request != NULL)
            for (u32 k = 0; k < MAX_MON_MOVES; k++)
            {
                const BattleMove *m = &r.request->player[0].mon.moves[k];
                if (w[k] == MOVE_SLEEP_TALK)
                {
                    EXPECT_EQ(m->unsupported, 0);
                    EXPECT_EQ(m->effects[0].kind, BEFF_SLEEP_TALK);
                    EXPECT_EQ(m->effects[0].arg0, cases[i].slots);
                    compared++;
                }
                else if (w[k] != MOVE_NONE)
                {
                    EXPECT_EQ(m->unsupported != 0, (cases[i].unsupported >> k) & 1);
                }
            }
        TRY_FREE_AND_SET_NULL(r.request);
    }
    EXPECT_EQ(compared, 9);
    Free(mons);
}

TEST("GC E8 export: the first half alone keeps Rest and Sleep Talk unsupported")
{
    struct Pokemon *mons = AllocZeroed(2 * sizeof(struct Pokemon));
    struct FrontierGcExportResult r;
    Snorlax(&mons[0], ITEM_NONE, MOVE_REST, MOVE_SLEEP_TALK, MOVE_WISH, MOVE_NONE);
    Snorlax(&mons[1], ITEM_NONE, MOVE_TACKLE, MOVE_NONE, MOVE_NONE, MOVE_NONE);
    FrontierGcBattle_TestSetE8FirstHalf(TRUE);
    Export(&r, mons, 1, BATTLE_FORMAT_SINGLE, V26, GEN4, FALSE);
    FrontierGcBattle_TestSetE8FirstHalf(FALSE);
    EXPECT(r.built && r.request != NULL);
    if (r.request != NULL)
    {
        EXPECT_EQ(r.request->player[0].mon.moves[0].unsupported, UNSUP_EFFECT);
        EXPECT_EQ(r.request->player[0].mon.moves[1].unsupported, UNSUP_EFFECT);
        EXPECT_EQ(r.request->player[0].mon.moves[2].unsupported, 0);
    }
    TRY_FREE_AND_SET_NULL(r.request);
    Free(mons);
}

TEST("GC E8 export: the E7 gate opens for Sleep Talk only where it is sent")
{
    static const struct
    {
        u16 second;
        u8 version, generation, format;
        bool8 firstHalf, sent;
    } cases[] = {
        {MOVE_SLEEP_TALK, V26, GEN4, BATTLE_FORMAT_SINGLE, FALSE, TRUE},
        {MOVE_SLEEP_TALK, V26, GEN4, BATTLE_FORMAT_DOUBLE, FALSE, TRUE},
        {MOVE_REST, V26, GEN4, BATTLE_FORMAT_SINGLE, FALSE, TRUE},
        {MOVE_WISH, V26, GEN4, BATTLE_FORMAT_SINGLE, FALSE, TRUE},
        {MOVE_SLEEP_TALK, V26, GEN4, BATTLE_FORMAT_SINGLE, TRUE, FALSE},
        {MOVE_SLEEP_TALK, V26, GEN4, BATTLE_FORMAT_TRIPLE, FALSE, FALSE},
        {MOVE_SLEEP_TALK, V26, GEN3, BATTLE_FORMAT_SINGLE, FALSE, FALSE},
        {MOVE_SLEEP_TALK, V25, GEN4, BATTLE_FORMAT_SINGLE, FALSE, FALSE},
        {MOVE_SLEEP_TALK, V25, 0, BATTLE_FORMAT_SINGLE, FALSE, FALSE},
        {MOVE_METRONOME, V26, GEN4, BATTLE_FORMAT_SINGLE, FALSE, FALSE},
    };
    struct Pokemon *mons = AllocZeroed(6 * sizeof(struct Pokemon));
    for (u32 i = 0; i < ARRAY_COUNT(cases); i++)
    {
        const u8 count = cases[i].format == BATTLE_FORMAT_SINGLE ? 1 : cases[i].format == BATTLE_FORMAT_DOUBLE ? 2 : 3;
        struct FrontierGcExportResult r;
        for (u32 k = 0; k < 2 * count; k++)
            Snorlax(&mons[k], ITEM_NONE, MOVE_TACKLE, MOVE_NONE, MOVE_NONE, MOVE_NONE);
        Snorlax(&mons[0], ITEM_CHOICE_SCARF, MOVE_TACKLE, MOVE_TAUNT, MOVE_ROOST, MOVE_NONE);
        Snorlax(&mons[count], ITEM_NONE, MOVE_TACKLE, cases[i].second, MOVE_NONE, MOVE_NONE);
        FrontierGcBattle_TestSetE8FirstHalf(cases[i].firstHalf);
        Export(&r, mons, count, cases[i].format, cases[i].version, cases[i].generation, FALSE);
        FrontierGcBattle_TestSetE8FirstHalf(FALSE);
        EXPECT_EQ(r.e7State, cases[i].sent ? FGC_E7_SENT : FGC_E7_OFF_MOVE);
        EXPECT(r.built && r.request != NULL);
        if (r.request != NULL)
        {
            // Roost does not depend on the E7 gate.
            const bool32 e8 = cases[i].version == V26 && cases[i].generation == GEN4 && count <= 2;
            EXPECT_EQ(r.request->player[0].mon.moves[1].unsupported != 0, !cases[i].sent);
            EXPECT_EQ(r.request->player[0].mon.moves[2].unsupported != 0, !e8);
        }
        TRY_FREE_AND_SET_NULL(r.request);
    }
    Free(mons);
}

TEST("GC E8 export: another Wish rule keeps Wish unsupported")
{
    EXPECT_EQ(Support(MOVE_WISH, V26, BATTLE_FORMAT_SINGLE, GEN4), 0);
    SetConfig(CONFIG_B_WISH_HP_SOURCE, GEN_4);
    EXPECT_EQ(Support(MOVE_WISH, V26, BATTLE_FORMAT_SINGLE, GEN4), UNSUP_EFFECT);
    SetConfig(CONFIG_B_WISH_HP_SOURCE, GEN_5);
    EXPECT_EQ(Support(MOVE_WISH, V26, BATTLE_FORMAT_SINGLE, GEN4), 0);
}

static u32 Encode(const BattleRequest *request, u8 *bytes, u32 capacity)
{
    BattleRequest *copy = AllocZeroed(sizeof(*copy));
    *copy = *request;
    copy->version = V25;
    copy->battle_id = 0;
    const u32 n = battle_request_encode(copy, bytes, capacity);
    Free(copy);
    return n;
}

TEST("GC E8 export: without a recovery move V26 is V25 relabelled")
{
    static const u16 leads[][5] = {
        {ITEM_LEFTOVERS, MOVE_TACKLE, MOVE_HIDDEN_POWER, MOVE_TRANSFORM, MOVE_PROTECT},
        {ITEM_CHOICE_BAND, MOVE_TACKLE, MOVE_RETURN, MOVE_NONE, MOVE_NONE},
        {ITEM_SITRUS_BERRY, MOVE_TAUNT, MOVE_ENCORE, MOVE_TACKLE, MOVE_REST},         // generation 3 only
        {ITEM_NONE, MOVE_TACKLE, MOVE_WISH, MOVE_NONE, MOVE_NONE},  // generation 3 only
    };
    const u32 capacity = BATTLE_REQUEST_MAX_BYTES(PARTY_SIZE, NUMBER_OF_MON_TYPES);
    u8 *a = AllocZeroed(capacity), *b = AllocZeroed(capacity);
    struct Pokemon *mons = AllocZeroed(6 * sizeof(struct Pokemon));
    u32 compared = 0;
    for (u32 i = 0; i < ARRAY_COUNT(leads); i++)
        for (u8 generation = GEN3; generation <= GEN4; generation++)
            for (u8 format = BATTLE_FORMAT_SINGLE; format <= BATTLE_FORMAT_ROTATION; format++)
            {
                struct FrontierGcExportResult r25, r26;
                if (i >= 2 && generation == GEN4 && format <= BATTLE_FORMAT_DOUBLE)
                    continue;
                for (u32 k = 0; k < 6; k++)
                    Snorlax(&mons[k], k ? ITEM_NONE : leads[i][0], leads[i][1], leads[i][2], leads[i][3], leads[i][4]);
                Export(&r25, mons, 3, format, V25, 0, FALSE);
                Export(&r26, mons, 3, format, V26, generation, FALSE);
                EXPECT(r25.built && r26.built && r25.request != NULL && r26.request != NULL);
                if (r25.request != NULL && r26.request != NULL)
                {
                    const u32 na = Encode(r25.request, a, capacity), nb = Encode(r26.request, b, capacity);
                    EXPECT(na != 0 && na == nb);
                    EXPECT_EQ(memcmp(a, b, na), 0);
                    EXPECT_EQ(r25.itemState, r26.itemState);
                    EXPECT_EQ(r25.e7State, r26.e7State);
                    compared++;
                }
                TRY_FREE_AND_SET_NULL(r25.request);
                TRY_FREE_AND_SET_NULL(r26.request);
            }
    EXPECT_EQ(compared, 28);
    Free(mons);
    Free(a);
    Free(b);
}
