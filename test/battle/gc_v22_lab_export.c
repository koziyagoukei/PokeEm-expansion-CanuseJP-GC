#include "global.h"
#include "test/battle.h"
#include "frontier_gc_battle.h"
#include "item.h"
#include "malloc.h"
#include "string_util.h"

// M4-B1c-2c (gba-gc-extension docs/rocky-helmet.md section 13): the Lab
// fixtures L99-L125 as the GBA builds them for the GC (Init, the code a
// Dolphin run takes): Rocky Helmet in request V22 (strict items, accepted),
// the gates of rule B in every format (strict items refused on the GBA,
// otherwise every item off), Protective Pads, and the V21 controls. Each
// built request's length and CRC-32 are printed (C2CLAB) with its bytes
// (C2CLABHEX) for the comparison with the GC's PH9 REQ dump.

#define V21 BATTLE_APP_VERSION_AFTER_MOVE_HEAL
#define V22 BATTLE_APP_VERSION_ON_HIT_ITEMS
#define FIRST_C2C_LAB 99
#define LAST_C2C_LAB 125

enum { REFUSED_ABILITY, REFUSED_ITEM, OFF_ABILITY, OFF_ITEM, SIMULATED };

static const struct { u8 version; u8 verdict; u16 reason; u8 holders; } sExpect[LAST_C2C_LAB + 1] = {
    [99]  = {V22, SIMULATED, 0, 2},
    [100] = {V22, SIMULATED, 0, 1},
    [101] = {V22, SIMULATED, 0, 1},
    [102] = {V22, SIMULATED, 0, 1},
    [103] = {V22, SIMULATED, 0, 1},
    [104] = {V22, SIMULATED, 0, 1},
    [105] = {V22, SIMULATED, 0, 1},
    [106] = {V22, SIMULATED, 0, 1},
    [107] = {V22, SIMULATED, 0, 2},
    [108] = {V22, SIMULATED, 0, 3},
    [109] = {V22, SIMULATED, 0, 3},
    [110] = {V22, SIMULATED, 0, 1},
    [111] = {V22, SIMULATED, 0, 1},
    [112] = {V22, OFF_ABILITY, ABILITY_MAGIC_GUARD, 1},
    [113] = {V22, REFUSED_ABILITY, ABILITY_LONG_REACH},
    [114] = {V22, OFF_ITEM, ITEM_PROTECTIVE_PADS, 1},
    [115] = {V22, SIMULATED, 0, 1},
    [116] = {V22, REFUSED_ABILITY, ABILITY_MAGIC_GUARD},
    [117] = {V22, OFF_ABILITY, ABILITY_IMPOSTER, 1},
    [118] = {V22, SIMULATED, 0, 2},
    [119] = {V22, REFUSED_ABILITY, ABILITY_TRACE},
    [120] = {V22, OFF_ABILITY, ABILITY_LONG_REACH, 1},
    [121] = {V22, SIMULATED, 0, 1},
    [122] = {V22, OFF_ABILITY, ABILITY_RECEIVER, 1},
    [123] = {V22, REFUSED_ABILITY, ABILITY_MAGIC_GUARD},
    [124] = {V21, OFF_ITEM, ITEM_ROCKY_HELMET, 1},
    [125] = {V21, REFUSED_ITEM, ITEM_ROCKY_HELMET},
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

// The refusal text ends with the ability's or the item's name, as the GBA shows it.
static bool32 EndsWith(const u8 *text, const u8 *name)
{
    const u32 n = text ? StringLength(text) : 0, k = StringLength(name);
    if (text == NULL || n < k)
        return FALSE;
    for (u32 i = 0; i < k; i++)
        if (text[n - k + i] != name[i])
            return FALSE;
    return TRUE;
}

TEST("GC V22 Lab export: fixtures L99-L125 (Rocky Helmet, rule B in four formats, V21 controls)")
{
    enum { CAPACITY = BATTLE_REQUEST_MAX_BYTES(PARTY_SIZE, NUMBER_OF_MON_TYPES) };
    struct FrontierGcExportResult r;
    u32 lab;
    EXPECT_EQ(FrontierGcBattle_TestLabCount(), LAST_C2C_LAB);
    for (lab = FIRST_C2C_LAB; lab <= LAST_C2C_LAB; lab++)
        PARAMETRIZE_LABEL("L%d", lab) {}
    lab = FIRST_C2C_LAB + gFunctionTestRunnerState->runParameter;
    FrontierGcBattle_TestExportFixture(lab, 0, 0, FALSE, TRAINER_CALVIN_1, &r);
    if (sExpect[lab].verdict == REFUSED_ABILITY || sExpect[lab].verdict == REFUSED_ITEM)
    {
        // Strict items: refused on the GBA before any request is sent.
        EXPECT(!r.built);
        EXPECT(r.request == NULL);
        EXPECT(EndsWith(r.refusal, sExpect[lab].verdict == REFUSED_ITEM ? GetItemName(sExpect[lab].reason)
                                                                        : gAbilitiesInfo[sExpect[lab].reason].name));
        Test_MgbaPrintf("C2CLAB L%d refused", lab);
        return;
    }
    EXPECT(r.built);
    EXPECT(r.request != NULL);
    if (r.request == NULL)
        return;
    {
        u8 *bytes = AllocZeroed(CAPACITY);
        const u32 length = battle_request_encode(r.request, bytes, CAPACITY);
        u32 helmets = 0, records = 0;
        EXPECT_EQ(r.request->version, sExpect[lab].version);
        EXPECT(r.request->rules & RULE_FIXED_SEED);
        EXPECT_EQ(r.request->battle_id, 0x4C414200u | lab);
        Test_MgbaPrintf("C2CLAB L%d v=%d bytes=%d crc=%d items=%d reason=%d rules=%d", lab, r.request->version, length,
                        Crc32(bytes, length), r.itemState, r.itemReason, r.request->rules);
        for (u32 at = 0; at < length; at += 16)
        {
            u32 w[4] = {0};
            for (u32 k = 0; k < 16 && at + k < length; k++)
                w[k / 4] |= (u32)bytes[at + k] << (8 * (3 - k % 4));
            Test_MgbaPrintf("C2CLABHEX L%d %d %d %d %d %d", lab, at, w[0], w[1], w[2], w[3]);
        }
        for (u32 side = 0; side < 2; side++)
        {
            const BattleEntry *e = side ? r.request->opponent : r.request->player;
            const u32 count = side ? r.request->opponent_count : r.request->player_count;
            for (u32 i = 0; i < count; i++)
            {
                const BattleItem *it = &e[i].mon.item;
                const u16 held = e[i].record.held_item;
                EXPECT_EQ(it->source, held);  // the id is kept with its block
                for (u32 m = 0; m < MAX_MON_MOVES; m++)
                    if (e[i].record.moves[m] != MOVE_NONE)
                        EXPECT_EQ(e[i].mon.moves[m].unsupported, 0);
                if (held != ITEM_ROCKY_HELMET)
                    continue;
                helmets++;
                // V22: the record travels even when every item is off; V21: unsupported.
                if (sExpect[lab].version >= V22)
                {
                    EXPECT(it->cls == BICLASS_RECORDS && it->count == 1);
                    EXPECT(it->records[0].kind == BITEM_HP && it->records[0].hp.timing == BITIME_CONTACT_HIT
                           && it->records[0].hp.op == BIHP_DAMAGE_ATTACKER && it->records[0].hp.divisor == 6
                           && it->records[0].hp.pred.kind == BPRED_NONE && !(it->records[0].flags & BIREC_CONSUMED));
                    records++;
                }
                else
                {
                    EXPECT_EQ(it->cls, BICLASS_UNSUPPORTED);
                }
            }
        }
        EXPECT_EQ(helmets, sExpect[lab].holders);
        switch (sExpect[lab].verdict)
        {
        case OFF_ABILITY:
            EXPECT_EQ(r.itemState, FGC_ITEMS_OFF_ABILITY);
            EXPECT_EQ(r.itemReason, sExpect[lab].reason);
            EXPECT(r.request->rules & RULE_IGNORE_ITEMS);
            EXPECT(!(r.request->rules & RULE_STRICT_ITEMS));
            break;
        case OFF_ITEM:
            EXPECT_EQ(r.itemState, FGC_ITEMS_OFF_ITEM);
            EXPECT_EQ(r.itemReason, sExpect[lab].reason);
            EXPECT(r.request->rules & RULE_IGNORE_ITEMS);
            EXPECT(!(r.request->rules & RULE_STRICT_ITEMS));
            break;
        case SIMULATED:
            EXPECT_EQ(r.itemState, FGC_ITEMS_SIMULATED);
            EXPECT(r.request->rules & RULE_STRICT_ITEMS);
            EXPECT(!(r.request->rules & RULE_IGNORE_ITEMS));
            EXPECT_EQ(records, helmets);
            break;
        }
        Free(bytes);
    }
    TRY_FREE_AND_SET_NULL(r.request);
}
