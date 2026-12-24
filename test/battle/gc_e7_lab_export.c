#include "global.h"
#include "test/battle.h"
#include "frontier_gc_battle.h"
#include "malloc.h"
#include "string_util.h"

// M4-B1d-c (gba-gc-extension docs/b1d-e7-design.md 18): the E7 Lab fixtures
// L250-L284 as the GBA builds them for the GC (Init, the code a Dolphin run
// takes). Each built request is printed (E7LAB: version, length, CRC-32,
// rules, the E7 state and what closed the gate; E7LABHEX: its bytes;
// E7LABMOVE: every converted move's limit effect) for the comparison with the
// GC's PH9 REQ dump, and checked against what the fixture was designed to
// show. A refusal on the GBA prints its reason (E7LAB ... refused).

#define V23 BATTLE_APP_VERSION_HIT_STAT_ITEMS
#define V24 BATTLE_APP_VERSION_ACTION_LIMITS
#define FIRST_E7_LAB 250
#define LAST_E7_LAB 284
#define HEX_BYTES 100

enum { BUILT, REFUSED_GBA };

static const u8 sStrictItems[] = _("{ENG}Strict items: not simulated: ");
static const u8 sNoMove[] = _("{ENG}Lead has no supported move.");

static const struct
{
    u8 version;
    bool8 strict;
    u8 verdict;
    u8 e7;        // FGC_E7_*
    u16 by;       // what closed the gate
    const u8 *refusal;
} sExpect[LAST_E7_LAB + 1] = {
    [250] = {V24, TRUE, BUILT, FGC_E7_SENT},
    [251] = {V24, TRUE, BUILT, FGC_E7_SENT},
    [252] = {V24, TRUE, BUILT, FGC_E7_SENT},
    [253] = {V24, TRUE, BUILT, FGC_E7_SENT},
    [254] = {V24, TRUE, BUILT, FGC_E7_SENT},
    [255] = {V24, TRUE, BUILT, FGC_E7_SENT},
    [256] = {V24, TRUE, BUILT, FGC_E7_SENT},
    [257] = {V24, TRUE, BUILT, FGC_E7_SENT},
    [258] = {V24, TRUE, BUILT, FGC_E7_SENT},
    [259] = {V24, TRUE, BUILT, FGC_E7_SENT},
    [260] = {V24, TRUE, BUILT, FGC_E7_SENT},
    [261] = {V24, TRUE, BUILT, FGC_E7_SENT},
    [262] = {V24, TRUE, BUILT, FGC_E7_SENT},
    [263] = {V24, TRUE, BUILT, FGC_E7_SENT},
    [264] = {V24, TRUE, BUILT, FGC_E7_SENT},
    [265] = {V24, TRUE, BUILT, FGC_E7_SENT},
    [266] = {V24, TRUE, BUILT, FGC_E7_SENT},
    [267] = {V24, TRUE, BUILT, FGC_E7_SENT},
    [268] = {V24, TRUE, BUILT, FGC_E7_SENT},
    [269] = {V24, TRUE, BUILT, FGC_E7_SENT},
    [270] = {V24, TRUE, BUILT, FGC_E7_SENT},
    // Oblivious closes the gate: Taunt stays unsupported, the GC's strict rule refuses the battle.
    [271] = {V24, TRUE, BUILT, FGC_E7_OFF_ABILITY, ABILITY_OBLIVIOUS},
    [272] = {V24, FALSE, BUILT, FGC_E7_OFF_ABILITY, ABILITY_OBLIVIOUS},
    [273] = {V24, TRUE, BUILT, FGC_E7_OFF_ROTATION},
    [274] = {V24, FALSE, BUILT, FGC_E7_OFF_ROTATION},
    // V23 holds Choice Band as before E7: the strict item rule refuses on the GBA
    // (the reason goes on with the item's name, checked by its prefix here).
    [275] = {V23, TRUE, REFUSED_GBA, FGC_E7_NONE, 0, sStrictItems},
    [276] = {V24, FALSE, REFUSED_GBA, FGC_E7_OFF_ABILITY, ABILITY_OBLIVIOUS,
             sNoMove},
    [277] = {V24, FALSE, BUILT, FGC_E7_OFF_ITEM, ITEM_MENTAL_HERB},
    [278] = {V24, TRUE, BUILT, FGC_E7_SENT},
    [279] = {V24, TRUE, BUILT, FGC_E7_SENT},
    [280] = {V24, TRUE, BUILT, FGC_E7_SENT},
    [281] = {V24, TRUE, BUILT, FGC_E7_SENT},
    [282] = {V24, TRUE, BUILT, FGC_E7_SENT},
    [283] = {V24, TRUE, BUILT, FGC_E7_SENT},
    [284] = {V24, TRUE, BUILT, FGC_E7_SENT},
};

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
        Test_MgbaPrintf("E7LABHEX L%d off=%d hex=%s", lab, off, hex);
    }
    Free(hex);
}

// Every move of every entry: its id, whether the GC runs it, and its first
// effect (a limit move: BEFF_LIMIT and the BLIMIT_* kind); the held item.
static void PrintMoves(u32 lab, const BattleRequest *q)
{
    for (u32 side = 0; side < 2; side++)
    {
        const BattleEntry *e = side ? q->opponent : q->player;
        for (u32 i = 0; i < (side ? q->opponent_count : q->player_count); i++)
        {
            Test_MgbaPrintf("E7LABENT L%d side=%d i=%d species=%d item=%d", lab, side, i, e[i].record.species,
                            e[i].record.held_item);
            for (u32 m = 0; m < MAX_MON_MOVES; m++)
                if (e[i].record.moves[m] != MOVE_NONE)
                    Test_MgbaPrintf("E7LABMOVE L%d side=%d i=%d slot=%d move=%d pp=%d u=%d effects=%d e0=%d arg0=%d",
                                    lab, side, i, m, e[i].record.moves[m], e[i].record.pp[m],
                                    e[i].mon.moves[m].unsupported, e[i].mon.moves[m].effect_count,
                                    e[i].mon.moves[m].effects[0].kind, e[i].mon.moves[m].effects[0].arg0);
        }
    }
}

TEST("GC E7 Lab export: fixtures L250-L284 (the eight elements, their combinations, the gate, Rotation, Frontier sets)")
{
    enum { CAPACITY = BATTLE_REQUEST_MAX_BYTES(PARTY_SIZE, NUMBER_OF_MON_TYPES) };
    struct FrontierGcExportResult r;
    u32 lab;
    EXPECT_GE(FrontierGcBattle_TestLabCount(), LAST_E7_LAB);  // M4-B1g adds L285-
    for (lab = FIRST_E7_LAB; lab <= LAST_E7_LAB; lab++)
        PARAMETRIZE_LABEL("L%d", lab) {}
    lab = FIRST_E7_LAB + gFunctionTestRunnerState->runParameter;
    FrontierGcBattle_TestExportFixture(lab, 0, 0, FALSE, TRAINER_CALVIN_1, &r);
    if (sExpect[lab].verdict == REFUSED_GBA)
    {
        // Refused on the GBA, with the reason its screen shows: nothing is sent to the GC.
        EXPECT(!r.built);
        EXPECT(r.request == NULL);
        EXPECT(r.refusal != NULL
               && StringCompareN(r.refusal, sExpect[lab].refusal, StringLength(sExpect[lab].refusal)) == 0);
        Test_MgbaPrintf("E7LAB L%d refused %S", lab, r.refusal);
        TRY_FREE_AND_SET_NULL(r.request);
        return;
    }
    EXPECT(r.built);
    EXPECT(r.request != NULL);
    if (r.request == NULL)
        return;
    {
        const BattleRequest *q = r.request;
        u8 *bytes = AllocZeroed(CAPACITY);
        const u32 length = battle_request_encode(q, bytes, CAPACITY);
        EXPECT_EQ(q->version, sExpect[lab].version);
        EXPECT(q->rules & RULE_FIXED_SEED);
        EXPECT(q->rules & RULE_NO_CRITICAL_HITS);
        EXPECT(q->rules & RULE_NO_GIMMICKS);
        EXPECT_EQ((q->rules & RULE_STRICT_ABILITIES) != 0, sExpect[lab].strict);
        EXPECT_EQ(q->battle_id, 0x4C414200u + lab);  // past 255: the Lab is added, not OR-ed
        EXPECT_EQ(r.e7State, sExpect[lab].e7);
        EXPECT_EQ(r.e7GateBy, sExpect[lab].by);
        Test_MgbaPrintf("E7LAB L%d v=%d bytes=%d crc=%d rules=%d items=%d e7=%d by=%d", lab, q->version, length,
                        Crc32(bytes, length), q->rules, r.itemState, r.e7State, r.e7GateBy);
        PrintHex(lab, bytes, length);
        PrintMoves(lab, q);
        Free(bytes);
    }
    TRY_FREE_AND_SET_NULL(r.request);
}

// The battle id of a Lab past 255 does not reach any older Lab's id.
TEST("GC E7 Lab export: Lab ids stay distinct past 255")
{
    struct FrontierGcExportResult a, b;
    FrontierGcBattle_TestExportFixture(250, 0, 0, FALSE, TRAINER_CALVIN_1, &a);
    FrontierGcBattle_TestExportFixture(194, 0, 0, FALSE, TRAINER_CALVIN_1, &b);
    EXPECT(a.request != NULL && b.request != NULL);
    if (a.request != NULL && b.request != NULL)
    {
        EXPECT_EQ(a.request->battle_id, 0x4C4142FAu);
        EXPECT_EQ(b.request->battle_id, 0x4C4142C2u);
    }
    TRY_FREE_AND_SET_NULL(a.request);
    TRY_FREE_AND_SET_NULL(b.request);
}
