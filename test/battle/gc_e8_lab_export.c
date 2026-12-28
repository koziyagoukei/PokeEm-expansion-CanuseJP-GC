#include "global.h"
#include "test/battle.h"
#include "battle_frontier.h"
#include "frontier_gc_battle.h"
#include "malloc.h"

// M4-B1k (gba-gc-extension docs/b1k-v26-dolphin.md): the requests of the E8 Labs
// L297-L329, as the GBA builds them for Dolphin, for tools/e8_lab_expected.py:
//   E8LAB L.. v= bytes= crc= rules= mons= unsup=     E8LABHEX L.. off= hex=..
// unsup: the moves the GC does not run (Snore in L324 and L327 only).

#define FIRST_E8_LAB 297
#define LAST_E8_LAB 329
#define HEX_BYTES 100

enum { CAPACITY = BATTLE_REQUEST_MAX_BYTES(PARTY_SIZE, NUMBER_OF_MON_TYPES) };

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
        Test_MgbaPrintf("E8LABHEX L%d off=%d hex=%s", lab, off, hex);
    }
    Free(hex);
}

TEST("GC E8 Lab export: fixtures L297-L329")
{
    struct FrontierGcExportResult r;
    u32 lab, unsupported = 0;
    EXPECT_EQ(FrontierGcBattle_TestLabCount(), LAST_E8_LAB);
    for (lab = FIRST_E8_LAB; lab <= LAST_E8_LAB; lab++)
        PARAMETRIZE_LABEL("L%d", lab) {}
    lab = FIRST_E8_LAB + gFunctionTestRunnerState->runParameter;
    FrontierGcBattle_TestExportFixture(lab, 0, 0, FALSE, TRAINER_CALVIN_1, &r);
    EXPECT(r.request != NULL);
    if (r.request != NULL)
    {
        const BattleRequest *q = r.request;
        u8 *bytes = AllocZeroed(CAPACITY);
        const u32 length = battle_request_encode(q, bytes, CAPACITY);
        EXPECT_GT(length, 0);
        EXPECT_EQ(q->version, BATTLE_APP_VERSION_RECOVERY);
        EXPECT_EQ(q->battle_id, 0x4C414200u + lab);
        EXPECT_EQ((q->rules & RULE_STRICT_MOVES) != 0, lab != 327);
        EXPECT_EQ((q->rules & RULE_STRICT_ITEMS) != 0, lab != 327);
        EXPECT(q->rules & RULE_FIXED_SEED);
        for (u32 side = 0; side < 2; side++)
            for (u32 i = 0; i < q->player_count; i++)
            {
                const BattleEntry *e = side ? &q->opponent[i] : &q->player[i];
                EXPECT_NE(e->mon.ability.cls, BACLASS_UNSUPPORTED);
                for (u32 m = 0; m < MAX_MON_MOVES; m++)
                    if (e->record.moves[m] != MOVE_NONE && e->mon.moves[m].unsupported)
                    {
                        EXPECT_EQ(e->record.moves[m], MOVE_SNORE);
                        unsupported++;
                    }
            }
        EXPECT_EQ(unsupported, lab == 324 ? 1 : lab == 327 ? 2 : 0);
        Test_MgbaPrintf("E8LAB L%d v=%d bytes=%d crc=%d rules=%d mons=%d unsup=%d", lab, q->version, length,
                        Crc32(bytes, length), q->rules, q->player_count, unsupported);
        PrintHex(lab, bytes, length);
        Free(bytes);
    }
    TRY_FREE_AND_SET_NULL(r.request);
}

// L326 is L296 (V25) but for the version and the battle id: E8 adds nothing to a
// battle without its moves.
TEST("GC E8 Lab export: L326 is L296 at V26")
{
    struct FrontierGcExportResult r;
    u8 *a = AllocZeroed(CAPACITY), *b = AllocZeroed(CAPACITY);
    u32 n[2] = {0, 0};
    for (u32 k = 0; k < 2; k++)
    {
        FrontierGcBattle_TestExportFixture(k ? 326 : 296, 0, 0, FALSE, TRAINER_CALVIN_1, &r);
        EXPECT(r.request != NULL);
        if (r.request != NULL)
        {
            r.request->battle_id = 0;
            n[k] = battle_request_encode(r.request, k ? b : a, CAPACITY);
        }
        TRY_FREE_AND_SET_NULL(r.request);
    }
    EXPECT_GT(n[0], 0);
    EXPECT_EQ(n[0], n[1]);
    EXPECT_EQ(a[0], BATTLE_APP_VERSION_SWITCH_ORDER);
    EXPECT_EQ(b[0], BATTLE_APP_VERSION_RECOVERY);
    EXPECT_EQ(memcmp(a + 1, b + 1, n[0] - 1), 0);
    Free(a);
    Free(b);
}
