#include "global.h"
#include "test/battle.h"
#include "frontier_gc_battle.h"
#include "item.h"
#include "malloc.h"
#include "string_util.h"

// M4-B1c-3c (gba-gc-extension docs/weakness-policy.md section 16): the Lab
// fixtures L126-L193 as the GBA builds them for the GC (Init, the code a
// Dolphin run takes): Weakness Policy, Kee Berry and Maranga Berry in request
// V23 (strict items, accepted), abilities that gate another item only, the
// gates (strict items refused on the GBA, otherwise every item off) and the
// V22 controls. Each built request's length and CRC-32 are printed (C3CLAB)
// with its bytes (C3CLABHEX) for the comparison with the GC's PH9 REQ dump.

#define V22 BATTLE_APP_VERSION_ON_HIT_ITEMS
#define V23 BATTLE_APP_VERSION_HIT_STAT_ITEMS
#define FIRST_C3C_LAB 126
#define LAST_C3C_LAB 193

enum { REFUSED_ABILITY, REFUSED_ITEM, OFF_ABILITY, OFF_ITEM, SIMULATED };

static const struct { u8 version; u8 verdict; u16 reason; u8 holders; } sExpect[LAST_C3C_LAB + 1] = {
    [126] = {V23, SIMULATED, 0, 1},
    [127] = {V23, SIMULATED, 0, 1},
    [128] = {V23, SIMULATED, 0, 1},
    [129] = {V23, SIMULATED, 0, 1},
    [130] = {V23, SIMULATED, 0, 1},
    [131] = {V23, SIMULATED, 0, 1},
    [132] = {V23, SIMULATED, 0, 1},
    [133] = {V23, SIMULATED, 0, 1},
    [134] = {V23, SIMULATED, 0, 1},
    [135] = {V23, SIMULATED, 0, 1},
    [136] = {V23, SIMULATED, 0, 1},
    [137] = {V23, SIMULATED, 0, 1},
    [138] = {V23, SIMULATED, 0, 1},
    [139] = {V23, SIMULATED, 0, 1},
    [140] = {V23, SIMULATED, 0, 1},
    [141] = {V23, SIMULATED, 0, 1},
    [142] = {V23, SIMULATED, 0, 1},
    [143] = {V23, SIMULATED, 0, 1},
    [144] = {V23, SIMULATED, 0, 1},
    [145] = {V23, SIMULATED, 0, 1},
    [146] = {V23, SIMULATED, 0, 1},
    [147] = {V23, SIMULATED, 0, 1},
    [148] = {V23, SIMULATED, 0, 1},
    [149] = {V23, SIMULATED, 0, 1},
    [150] = {V23, SIMULATED, 0, 1},
    [151] = {V23, SIMULATED, 0, 2},
    [152] = {V23, SIMULATED, 0, 1},
    [153] = {V23, SIMULATED, 0, 1},
    [154] = {V23, SIMULATED, 0, 3},
    [155] = {V23, SIMULATED, 0, 3},
    [156] = {V23, SIMULATED, 0, 3},
    [157] = {V23, SIMULATED, 0, 1},
    [158] = {V23, SIMULATED, 0, 3},
    [159] = {V23, SIMULATED, 0, 4},
    [160] = {V23, SIMULATED, 0, 5},
    [161] = {V23, SIMULATED, 0, 3},
    [162] = {V23, SIMULATED, 0, 3},
    [163] = {V22, OFF_ITEM, ITEM_WEAKNESS_POLICY, 1},
    [164] = {V22, REFUSED_ITEM, ITEM_KEE_BERRY, 0},
    [165] = {V23, SIMULATED, 0, 1},
    [166] = {V23, SIMULATED, 0, 1},
    [167] = {V23, SIMULATED, 0, 1},
    [168] = {V23, SIMULATED, 0, 1},
    [169] = {V23, OFF_ABILITY, ABILITY_CONTRARY, 1},
    [170] = {V23, REFUSED_ABILITY, ABILITY_SIMPLE, 0},
    [171] = {V23, OFF_ABILITY, ABILITY_TRACE, 1},
    [172] = {V23, REFUSED_ABILITY, ABILITY_IMPOSTER, 0},
    [173] = {V23, REFUSED_ABILITY, ABILITY_COLOR_CHANGE, 0},
    [174] = {V23, OFF_ABILITY, ABILITY_PROTEAN, 1},
    [175] = {V23, OFF_ABILITY, ABILITY_PIXILATE, 1},
    [176] = {V23, REFUSED_ABILITY, ABILITY_REFRIGERATE, 0},
    [177] = {V23, REFUSED_ABILITY, ABILITY_DELTA_STREAM, 0},
    [178] = {V23, OFF_ABILITY, ABILITY_DELTA_STREAM, 1},
    [179] = {V23, REFUSED_ABILITY, ABILITY_ORICHALCUM_PULSE, 0},
    [180] = {V23, OFF_ABILITY, ABILITY_PRIMORDIAL_SEA, 1},
    [181] = {V23, OFF_ABILITY, ABILITY_SHEER_FORCE, 1},
    [182] = {V23, REFUSED_ABILITY, ABILITY_SHEER_FORCE, 0},
    [183] = {V23, OFF_ABILITY, ABILITY_WEAK_ARMOR, 1},
    [184] = {V23, REFUSED_ABILITY, ABILITY_STAMINA, 0},
    [185] = {V23, OFF_ABILITY, ABILITY_WATER_COMPACTION, 1},
    [186] = {V23, REFUSED_ABILITY, ABILITY_ANGER_SHELL, 0},
    [187] = {V23, REFUSED_ABILITY, ABILITY_UNNERVE, 0},
    [188] = {V23, OFF_ABILITY, ABILITY_HARVEST, 1},
    [189] = {V23, REFUSED_ABILITY, ABILITY_DISGUISE, 0},
    [190] = {V23, OFF_ABILITY, ABILITY_RECEIVER, 1},
    [191] = {V23, OFF_ABILITY, ABILITY_PIXILATE, 1},
    [192] = {V23, SIMULATED, 0, 3},
    [193] = {V23, SIMULATED, 0, 3},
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

TEST("GC V23 Lab export: fixtures L126-L193 (Weakness Policy, Kee and Maranga Berry, their gates, V22 controls)")
{
    enum { CAPACITY = BATTLE_REQUEST_MAX_BYTES(PARTY_SIZE, NUMBER_OF_MON_TYPES) };
    struct FrontierGcExportResult r;
    u32 lab;
    EXPECT_GE(FrontierGcBattle_TestLabCount(), LAST_C3C_LAB);  // M4-B1d-0d adds L194-
    for (lab = FIRST_C3C_LAB; lab <= LAST_C3C_LAB; lab++)
        PARAMETRIZE_LABEL("L%d", lab) {}
    lab = FIRST_C3C_LAB + gFunctionTestRunnerState->runParameter;
    FrontierGcBattle_TestExportFixture(lab, 0, 0, FALSE, TRAINER_CALVIN_1, &r);
    if (sExpect[lab].verdict == REFUSED_ABILITY || sExpect[lab].verdict == REFUSED_ITEM)
    {
        // Strict items: refused on the GBA before any request is sent.
        EXPECT(!r.built);
        EXPECT(r.request == NULL);
        EXPECT(EndsWith(r.refusal, sExpect[lab].verdict == REFUSED_ITEM ? GetItemName(sExpect[lab].reason)
                                                                        : gAbilitiesInfo[sExpect[lab].reason].name));
        Test_MgbaPrintf("C3CLAB L%d refused", lab);
        return;
    }
    EXPECT(r.built);
    EXPECT(r.request != NULL);
    if (r.request == NULL)
        return;
    {
        u8 *bytes = AllocZeroed(CAPACITY);
        const u32 length = battle_request_encode(r.request, bytes, CAPACITY);
        u32 holders = 0, records = 0;
        EXPECT_EQ(r.request->version, sExpect[lab].version);
        EXPECT(r.request->rules & RULE_FIXED_SEED);
        EXPECT_EQ(r.request->battle_id, 0x4C414200u | lab);
        Test_MgbaPrintf("C3CLAB L%d v=%d bytes=%d crc=%d items=%d reason=%d rules=%d", lab, r.request->version, length,
                        Crc32(bytes, length), r.itemState, r.itemReason, r.request->rules);
        for (u32 at = 0; at < length; at += 16)
        {
            u32 w[4] = {0};
            for (u32 k = 0; k < 16 && at + k < length; k++)
                w[k / 4] |= (u32)bytes[at + k] << (8 * (3 - k % 4));
            Test_MgbaPrintf("C3CLABHEX L%d %d %d %d %d %d", lab, at, w[0], w[1], w[2], w[3]);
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
                if (held != ITEM_WEAKNESS_POLICY && held != ITEM_KEE_BERRY && held != ITEM_MARANGA_BERRY)
                    continue;
                holders++;
                // V23: the record travels even when every item is off; V22: unsupported.
                if (sExpect[lab].version >= V23)
                {
                    const BattleItemRecord *x = &it->records[0];
                    const bool32 policy = held == ITEM_WEAKNESS_POLICY, kee = held == ITEM_KEE_BERRY;
                    EXPECT(it->cls == BICLASS_RECORDS && it->count == 1 && x->kind == BITEM_STAGE && x->flags == BIREC_CONSUMED);
                    EXPECT_EQ(x->stage.timing, policy ? BITIME_TARGET_HIT : BITIME_MOVE_DAMAGED);
                    EXPECT_EQ(x->stage.condition, policy ? BISTG_SUPER_EFFECTIVE : BISTG_MOVE_CATEGORY);
                    EXPECT_EQ(x->stage.arg, policy ? 0 : kee ? BCAT_PHYSICAL : BCAT_SPECIAL);
                    EXPECT_EQ(x->stage.stats, policy ? 1 << BSTAT_ATK | 1 << BSTAT_SPA : 1 << (kee ? BSTAT_DEF : BSTAT_SPD));
                    EXPECT_EQ(x->stage.delta, policy ? 2 : 1);
                    EXPECT_EQ(x->stage.rule, policy ? BISTG_ALWAYS : BISTG_NEEDS_ROOM);
                    records++;
                }
                else
                {
                    EXPECT_EQ(it->cls, BICLASS_UNSUPPORTED);
                }
            }
        }
        EXPECT_EQ(holders, sExpect[lab].holders);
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
            EXPECT_EQ(records, holders);
            break;
        }
        Free(bytes);
    }
    TRY_FREE_AND_SET_NULL(r.request);
}
