#include "global.h"
#include "test/battle.h"
#include "battle_frontier.h"
#include "frontier_gc_battle.h"
#include "malloc.h"
#include "constants/battle_frontier_mons.h"

// M4-B1c-2b (gba-gc-extension docs/rocky-helmet.md section 12): the V22
// exporter. Rocky Helmet becomes one BITEM_HP record (BITIME_CONTACT_HIT,
// BIHP_DAMAGE_ATTACKER, max HP / 6), and rule B turns every item off (strict
// items: refused) for what the GC cannot follow: the holder's own ability
// copier, and among the Pokemon that can strike it (Single and Rotation: the
// other side; Double and Triple: both sides) Magic Guard, Long Reach, Trace,
// Imposter, Wandering Spirit, plus Receiver and Power of Alchemy wherever a
// partner stands beside them (every format but Single). Both kinds of error
// are tested: a battle turned off that need not be, and one simulated that
// must not be.

#define V21 BATTLE_APP_VERSION_AFTER_MOVE_HEAL
#define V22 BATTLE_APP_VERSION_ON_HIT_ITEMS
#define HOLDER SPECIES_SNORLAX  // Immunity / Thick Fat / Gluttony: none gated
#define FILLER SPECIES_SNORLAX

// The ability slot of `species` that is `ability` (the test fails if none is).
static u8 SlotOf(u16 species, u16 ability)
{
    for (u8 n = 0; n < NUM_ABILITY_SLOTS; n++)
    {
        if (gSpeciesInfo[species].abilities[n] == ability)
            return n;
    }
    Test_MgbaPrintf("RH22 no slot: species %d ability %d", species, ability);
    EXPECT(FALSE);
    return 0;
}

static void MakeMon(struct Pokemon *mon, u16 species, u16 ability, u16 item, u16 move)
{
    u8 num = ability == ABILITY_NONE ? 0 : SlotOf(species, ability);
    CreateMonWithIVs(mon, species, 50, 0x4D0000 + species, OTID_STRUCT_PLAYER_ID, 31);
    SetMonMoveSlot(mon, move, 0);
    SetMonMoveSlot(mon, MOVE_NONE, 1);
    SetMonMoveSlot(mon, MOVE_NONE, 2);
    SetMonMoveSlot(mon, MOVE_NONE, 3);
    SetMonData(mon, MON_DATA_HELD_ITEM, &item);
    SetMonData(mon, MON_DATA_ABILITY_NUM, &num);
}

struct RhMon { u8 index; u16 species, ability, item; };

struct RhCase
{
    const char *name;
    u8 format, count;
    struct RhMon mons[3];  // the holder first (it holds the helmet); the rest of the side fillers
    u16 expect;            // 0: simulated; else the ability or item that turns every item off
};

#define MON(i, sp, ab) {i, SPECIES_##sp, ABILITY_##ab, ITEM_NONE}
#define HELMET(i, sp, ab) {i, SPECIES_##sp, ABILITY_##ab, ITEM_ROCKY_HELMET}
#define NO_MON {0xff, 0, 0, 0}
#define OFF(x) ABILITY_##x

// Index: 0 .. count - 1 the player's, count .. 2 count - 1 the opponent's (0 = lead).
static const struct RhCase sCases[] =
{
    // Single, three a side: only the other side strikes; Receiver and Power of Alchemy never act.
    {"Single: nothing gated", BATTLE_FORMAT_SINGLE, 3, {HELMET(0, SNORLAX, IMMUNITY), NO_MON, NO_MON}, 0},
    {"Single: the holder's own Magic Guard", BATTLE_FORMAT_SINGLE, 3, {HELMET(0, CLEFABLE, MAGIC_GUARD), NO_MON, NO_MON}, 0},
    {"Single: the holder's own Long Reach", BATTLE_FORMAT_SINGLE, 3, {HELMET(0, DECIDUEYE, LONG_REACH), NO_MON, NO_MON}, 0},
    {"Single: Magic Guard behind the holder", BATTLE_FORMAT_SINGLE, 3, {HELMET(0, SNORLAX, IMMUNITY), MON(1, CLEFABLE, MAGIC_GUARD), NO_MON}, 0},
    {"Single: Imposter and Trace behind the holder", BATTLE_FORMAT_SINGLE, 3, {HELMET(0, SNORLAX, IMMUNITY), MON(1, DITTO, IMPOSTER), MON(2, PORYGON2, TRACE)}, 0},
    {"Single: the foe's Receiver and Power of Alchemy", BATTLE_FORMAT_SINGLE, 3, {HELMET(0, SNORLAX, IMMUNITY), MON(3, PASSIMIAN, RECEIVER), MON(4, GRIMER_ALOLA, POWER_OF_ALCHEMY)}, 0},
    {"Single: the foe's Mummy and Neutralizing Gas", BATTLE_FORMAT_SINGLE, 3, {HELMET(0, SNORLAX, IMMUNITY), MON(3, COFAGRIGUS, MUMMY), MON(5, WEEZING, NEUTRALIZING_GAS)}, 0},
    {"Single: the foe's lead has Magic Guard", BATTLE_FORMAT_SINGLE, 3, {HELMET(0, SNORLAX, IMMUNITY), MON(3, CLEFABLE, MAGIC_GUARD), NO_MON}, OFF(MAGIC_GUARD)},
    {"Single: the foe's last has Magic Guard", BATTLE_FORMAT_SINGLE, 3, {HELMET(0, SNORLAX, IMMUNITY), MON(5, CLEFABLE, MAGIC_GUARD), NO_MON}, OFF(MAGIC_GUARD)},
    {"Single: the foe's Long Reach", BATTLE_FORMAT_SINGLE, 3, {HELMET(0, SNORLAX, IMMUNITY), MON(4, DECIDUEYE, LONG_REACH), NO_MON}, OFF(LONG_REACH)},
    {"Single: the foe's Trace", BATTLE_FORMAT_SINGLE, 3, {HELMET(0, SNORLAX, IMMUNITY), MON(4, PORYGON2, TRACE), NO_MON}, OFF(TRACE)},
    {"Single: the foe's Imposter", BATTLE_FORMAT_SINGLE, 3, {HELMET(0, SNORLAX, IMMUNITY), MON(4, DITTO, IMPOSTER), NO_MON}, OFF(IMPOSTER)},
    {"Single: the foe's Wandering Spirit", BATTLE_FORMAT_SINGLE, 3, {HELMET(0, SNORLAX, IMMUNITY), MON(5, RUNERIGUS, WANDERING_SPIRIT), NO_MON}, OFF(WANDERING_SPIRIT)},
    {"Single: the holder's Trace", BATTLE_FORMAT_SINGLE, 3, {HELMET(0, PORYGON2, TRACE), NO_MON, NO_MON}, OFF(TRACE)},
    {"Single: the holder's Imposter", BATTLE_FORMAT_SINGLE, 3, {HELMET(0, DITTO, IMPOSTER), NO_MON, NO_MON}, OFF(IMPOSTER)},
    {"Single: the holder's Receiver", BATTLE_FORMAT_SINGLE, 3, {HELMET(0, PASSIMIAN, RECEIVER), NO_MON, NO_MON}, OFF(RECEIVER)},
    {"Single: the holder's Power of Alchemy", BATTLE_FORMAT_SINGLE, 3, {HELMET(0, GRIMER_ALOLA, POWER_OF_ALCHEMY), NO_MON, NO_MON}, OFF(POWER_OF_ALCHEMY)},
    {"Single: the holder's Wandering Spirit", BATTLE_FORMAT_SINGLE, 3, {HELMET(0, RUNERIGUS, WANDERING_SPIRIT), NO_MON, NO_MON}, OFF(WANDERING_SPIRIT)},
    {"Single: an opponent holder, the player's Magic Guard", BATTLE_FORMAT_SINGLE, 3, {HELMET(4, SNORLAX, IMMUNITY), MON(2, CLEFABLE, MAGIC_GUARD), NO_MON}, OFF(MAGIC_GUARD)},
    {"Single: an opponent holder, Magic Guard beside it", BATTLE_FORMAT_SINGLE, 3, {HELMET(4, SNORLAX, IMMUNITY), MON(5, CLEFABLE, MAGIC_GUARD), NO_MON}, 0},
    {"Single: the holder's Klutz (item ability)", BATTLE_FORMAT_SINGLE, 3, {HELMET(0, LOPUNNY, KLUTZ), NO_MON, NO_MON}, OFF(KLUTZ)},
    // Double, three a side: partners strike too (a move that hits every adjacent Pokemon).
    {"Double: nothing gated", BATTLE_FORMAT_DOUBLE, 3, {HELMET(0, SNORLAX, IMMUNITY), NO_MON, NO_MON}, 0},
    {"Double: the holder's own Magic Guard", BATTLE_FORMAT_DOUBLE, 3, {HELMET(1, CLEFABLE, MAGIC_GUARD), NO_MON, NO_MON}, 0},
    {"Double: Mummy and Neutralizing Gas on both sides", BATTLE_FORMAT_DOUBLE, 3, {HELMET(0, SNORLAX, IMMUNITY), MON(1, COFAGRIGUS, MUMMY), MON(3, WEEZING, NEUTRALIZING_GAS)}, 0},
    {"Double: the partner's Magic Guard", BATTLE_FORMAT_DOUBLE, 3, {HELMET(0, SNORLAX, IMMUNITY), MON(1, CLEFABLE, MAGIC_GUARD), NO_MON}, OFF(MAGIC_GUARD)},
    {"Double: Long Reach in the holder's reserve", BATTLE_FORMAT_DOUBLE, 3, {HELMET(0, SNORLAX, IMMUNITY), MON(2, DECIDUEYE, LONG_REACH), NO_MON}, OFF(LONG_REACH)},
    {"Double: the partner's Receiver", BATTLE_FORMAT_DOUBLE, 3, {HELMET(0, SNORLAX, IMMUNITY), MON(1, PASSIMIAN, RECEIVER), NO_MON}, OFF(RECEIVER)},
    {"Double: the foe's Power of Alchemy", BATTLE_FORMAT_DOUBLE, 3, {HELMET(0, SNORLAX, IMMUNITY), MON(5, GRIMER_ALOLA, POWER_OF_ALCHEMY), NO_MON}, OFF(POWER_OF_ALCHEMY)},
    {"Double: the foe's Magic Guard", BATTLE_FORMAT_DOUBLE, 3, {HELMET(0, SNORLAX, IMMUNITY), MON(4, CLEFABLE, MAGIC_GUARD), NO_MON}, OFF(MAGIC_GUARD)},
    // Triple: the same sides as Double, distance aside (a Pokemon may move to the centre).
    {"Triple: nothing gated", BATTLE_FORMAT_TRIPLE, 3, {HELMET(0, SNORLAX, IMMUNITY), NO_MON, NO_MON}, 0},
    {"Triple: Mummy beside the holder", BATTLE_FORMAT_TRIPLE, 3, {HELMET(0, SNORLAX, IMMUNITY), MON(1, COFAGRIGUS, MUMMY), NO_MON}, 0},
    {"Triple: the far foe's Magic Guard", BATTLE_FORMAT_TRIPLE, 3, {HELMET(0, SNORLAX, IMMUNITY), MON(5, CLEFABLE, MAGIC_GUARD), NO_MON}, OFF(MAGIC_GUARD)},
    {"Triple: the partner's Long Reach", BATTLE_FORMAT_TRIPLE, 3, {HELMET(0, SNORLAX, IMMUNITY), MON(2, DECIDUEYE, LONG_REACH), NO_MON}, OFF(LONG_REACH)},
    {"Triple: the foe's Receiver", BATTLE_FORMAT_TRIPLE, 3, {HELMET(0, SNORLAX, IMMUNITY), MON(3, PASSIMIAN, RECEIVER), NO_MON}, OFF(RECEIVER)},
    // Rotation: only the other side strikes (the front); any of its three may rotate in.
    {"Rotation: nothing gated", BATTLE_FORMAT_ROTATION, 3, {HELMET(0, SNORLAX, IMMUNITY), NO_MON, NO_MON}, 0},
    {"Rotation: Magic Guard and Receiver beside the holder", BATTLE_FORMAT_ROTATION, 3, {HELMET(0, SNORLAX, IMMUNITY), MON(1, CLEFABLE, MAGIC_GUARD), MON(2, PASSIMIAN, RECEIVER)}, 0},
    {"Rotation: the foe's third has Magic Guard", BATTLE_FORMAT_ROTATION, 3, {HELMET(0, SNORLAX, IMMUNITY), MON(5, CLEFABLE, MAGIC_GUARD), NO_MON}, OFF(MAGIC_GUARD)},
    {"Rotation: the foe's Receiver", BATTLE_FORMAT_ROTATION, 3, {HELMET(0, SNORLAX, IMMUNITY), MON(4, PASSIMIAN, RECEIVER), NO_MON}, OFF(RECEIVER)},
    {"Rotation: the foe's Long Reach", BATTLE_FORMAT_ROTATION, 3, {HELMET(0, SNORLAX, IMMUNITY), MON(3, DECIDUEYE, LONG_REACH), NO_MON}, OFF(LONG_REACH)},
};

static void BuildCase(const struct RhCase *c, struct Pokemon *mons)
{
    for (u32 i = 0; i < 2u * c->count; i++)
        MakeMon(&mons[i], FILLER, ABILITY_IMMUNITY, ITEM_NONE, MOVE_TACKLE);
    for (u32 k = 0; k < ARRAY_COUNT(c->mons); k++)
    {
        if (c->mons[k].index != 0xff)
            MakeMon(&mons[c->mons[k].index], c->mons[k].species, c->mons[k].ability, c->mons[k].item, MOVE_TACKLE);
    }
}

static const BattleEntry *EntryAt(const BattleRequest *q, u8 count, u32 index)
{
    return index < count ? &q->player[index] : &q->opponent[index - count];
}

static bool32 HasHelmetRecord(const BattleItem *it)
{
    return it->cls == BICLASS_RECORDS && it->count == 1 && it->records[0].kind == BITEM_HP
        && it->records[0].hp.timing == BITIME_CONTACT_HIT && it->records[0].hp.op == BIHP_DAMAGE_ATTACKER
        && it->records[0].hp.divisor == 6 && it->records[0].hp.pred.kind == BPRED_NONE && it->records[0].flags == 0;
}

// Every case, either strictness: simulated cases build with the record and
// without RULE_IGNORE_ITEMS (strict too); gated cases build with every item off
// for the expected ability (strict: refused).
TEST("GC Rocky Helmet V22 export: rule B by format, over-normalising and unsafe cases")
{
    u32 simulated = 0, off = 0;
    for (u32 n = 0; n < ARRAY_COUNT(sCases); n++)
    {
        const struct RhCase *c = &sCases[n];
        struct Pokemon *mons = AllocZeroed(2 * c->count * sizeof(struct Pokemon));
        struct FrontierGcExportResult r;
        struct FrontierGcExportTest t = {.roster = V22, .format = c->format, .count = c->count, .mons = mons};
        BuildCase(c, mons);
        FrontierGcBattle_TestExport(&t, &r);
        const bool32 ok = r.built && r.request != NULL
                       && (c->expect == 0 ? r.itemState == FGC_ITEMS_SIMULATED && !(r.request->rules & RULE_IGNORE_ITEMS)
                                            && HasHelmetRecord(&EntryAt(r.request, c->count, c->mons[0].index)->mon.item)
                                          : r.itemState == FGC_ITEMS_OFF_ABILITY && r.itemReason == c->expect
                                            && (r.request->rules & RULE_IGNORE_ITEMS));
        Test_MgbaPrintf("RH22GATE %d built=%d state=%d reason=%d expect=%d %s", n, r.built, r.itemState, r.itemReason,
                        c->expect, ok ? "ok" : "WRONG");
        EXPECT(ok);
        TRY_FREE_AND_SET_NULL(r.request);
        t.strictItems = TRUE;
        FrontierGcBattle_TestExport(&t, &r);
        EXPECT_EQ(r.built, c->expect == 0);
        TRY_FREE_AND_SET_NULL(r.request);
        if (c->expect == 0)
            simulated++;
        else
            off++;
        Free(mons);
    }
    Test_MgbaPrintf("RH22GATE cases=%d simulated=%d off=%d", ARRAY_COUNT(sCases), simulated, off);
}

// The attacker's items that avoid the helmet are unsupported items: every
// item off for them (the item named), whatever rule B says.
TEST("GC Rocky Helmet V22 export: Protective Pads and Punching Glove turn every item off")
{
    static const u16 items[] = {ITEM_PROTECTIVE_PADS, ITEM_PUNCHING_GLOVE};
    for (u32 k = 0; k < ARRAY_COUNT(items); k++)
    {
        struct Pokemon *mons = AllocZeroed(2 * sizeof(struct Pokemon));
        struct FrontierGcExportResult r;
        MakeMon(&mons[0], HOLDER, ABILITY_IMMUNITY, ITEM_ROCKY_HELMET, MOVE_TACKLE);
        MakeMon(&mons[1], SPECIES_MACHAMP, ABILITY_NONE, items[k], MOVE_MACH_PUNCH);
        struct FrontierGcExportTest t = {.roster = V22, .format = BATTLE_FORMAT_SINGLE, .count = 1, .mons = mons};
        FrontierGcBattle_TestExport(&t, &r);
        EXPECT(r.built);
        EXPECT_EQ(r.itemState, FGC_ITEMS_OFF_ITEM);
        EXPECT_EQ(r.itemReason, items[k]);
        TRY_FREE_AND_SET_NULL(r.request);
        t.strictItems = TRUE;
        FrontierGcBattle_TestExport(&t, &r);
        EXPECT(!r.built);
        TRY_FREE_AND_SET_NULL(r.request);
        Free(mons);
    }
}

// V21 keeps the M4-B1c-2a behaviour (unsupported: every item off); V22 gives
// the record on either side; the other items keep their V21 records in V22.
TEST("GC Rocky Helmet V22 export: the record from V22 only, either side; Life Orb and Shell Bell kept")
{
    for (u32 side = 0; side < 2; side++)
    {
        for (u8 roster = V21; roster <= V22; roster++)
        {
            struct Pokemon *mons = AllocZeroed(2 * sizeof(struct Pokemon));
            struct FrontierGcExportResult r;
            MakeMon(&mons[side], HOLDER, ABILITY_IMMUNITY, ITEM_ROCKY_HELMET, MOVE_TACKLE);
            MakeMon(&mons[1 - side], SPECIES_MACHAMP, ABILITY_NONE, side ? ITEM_LIFE_ORB : ITEM_SHELL_BELL, MOVE_TACKLE);
            struct FrontierGcExportTest t = {.roster = roster, .format = BATTLE_FORMAT_SINGLE, .count = 1, .mons = mons};
            FrontierGcBattle_TestExport(&t, &r);
            EXPECT(r.built);
            if (r.request != NULL)
            {
                const BattleEntry *holder = side ? &r.request->opponent[0] : &r.request->player[0];
                const BattleEntry *other = side ? &r.request->player[0] : &r.request->opponent[0];
                EXPECT_EQ(r.request->version, roster);
                EXPECT_EQ(holder->record.held_item, ITEM_ROCKY_HELMET);
                if (roster == V21)
                {
                    EXPECT_EQ(r.itemState, FGC_ITEMS_OFF_ITEM);
                    EXPECT_EQ(holder->mon.item.cls, BICLASS_UNSUPPORTED);
                }
                else
                {
                    EXPECT_EQ(r.itemState, FGC_ITEMS_SIMULATED);
                    EXPECT(HasHelmetRecord(&holder->mon.item));
                    EXPECT_EQ(other->mon.item.cls, BICLASS_RECORDS);
                    EXPECT_EQ(other->mon.item.count, side ? 2 : 1);  // Life Orb's two records, Shell Bell's one
                }
            }
            TRY_FREE_AND_SET_NULL(r.request);
            Free(mons);
        }
    }
}

// The exporter's own bytes for the GC Native run (docs/rocky-helmet.md 12.6):
// Ferrothorn (Iron Barbs, Rocky Helmet) struck by Machamp's Tackle, and a
// Double where Machamp's Breaking Swipe (contact, both foes) meets two holders.
static void PrintHex(const char *tag, const BattleRequest *q)
{
    u8 *bytes = AllocZeroed(4096);
    const u32 length = battle_request_encode(q, bytes, 4096);
    EXPECT(length > 0);
    Test_MgbaPrintf("RH22REQ %s v=%d bytes=%d", tag, q->version, length);
    for (u32 at = 0; at < length; at += 16)
    {
        u32 w[4] = {0};
        for (u32 k = 0; k < 16 && at + k < length; k++)
            w[k / 4] |= (u32)bytes[at + k] << (8 * (3 - k % 4));
        Test_MgbaPrintf("RH22HEX %s %d %d %d %d %d", tag, at, w[0], w[1], w[2], w[3]);
    }
    Free(bytes);
}

TEST("GC Rocky Helmet V22 export: the bytes of two battles for the GC Native run")
{
    struct FrontierGcExportResult r;
    struct Pokemon *mons = AllocZeroed(4 * sizeof(struct Pokemon));
    MakeMon(&mons[0], SPECIES_MACHAMP, ABILITY_NONE, ITEM_NONE, MOVE_TACKLE);
    MakeMon(&mons[1], SPECIES_FERROTHORN, ABILITY_IRON_BARBS, ITEM_ROCKY_HELMET, MOVE_TACKLE);
    struct FrontierGcExportTest t = {.roster = V22, .format = BATTLE_FORMAT_SINGLE, .count = 1, .mons = mons};
    FrontierGcBattle_TestExport(&t, &r);
    EXPECT(r.built && r.itemState == FGC_ITEMS_SIMULATED);
    if (r.request != NULL)
        PrintHex("single", r.request);
    TRY_FREE_AND_SET_NULL(r.request);
    MakeMon(&mons[0], SPECIES_MACHAMP, ABILITY_NONE, ITEM_NONE, MOVE_BREAKING_SWIPE);
    MakeMon(&mons[1], SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, MOVE_TACKLE);
    MakeMon(&mons[2], SPECIES_FERROTHORN, ABILITY_IRON_BARBS, ITEM_ROCKY_HELMET, MOVE_TACKLE);
    MakeMon(&mons[3], SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_ROCKY_HELMET, MOVE_TACKLE);
    t.format = BATTLE_FORMAT_DOUBLE;
    t.count = 2;
    FrontierGcBattle_TestExport(&t, &r);
    EXPECT(r.built && r.itemState == FGC_ITEMS_SIMULATED);
    if (r.request != NULL)
        PrintHex("double", r.request);
    TRY_FREE_AND_SET_NULL(r.request);
    Free(mons);
}

// The moves that change abilities stay unsupported in V22 (rule B needs only
// the abilities the Pokemon start with). Shell Side Arm makes contact only as
// a physical move (IsMoveMakingContact), which the request's fixed contact flag
// cannot say: printed for the record (docs/rocky-helmet.md 12.5).
TEST("GC Rocky Helmet V22 export: ability-changing moves unsupported; Shell Side Arm")
{
    static const u16 moves[] = {MOVE_TRANSFORM, MOVE_SKILL_SWAP, MOVE_ROLE_PLAY, MOVE_ENTRAINMENT, MOVE_DOODLE,
                                MOVE_GASTRO_ACID, MOVE_SIMPLE_BEAM, MOVE_WORRY_SEED, MOVE_CORE_ENFORCER};
    for (u32 i = 0; i < ARRAY_COUNT(moves); i++)
        for (u8 format = BATTLE_FORMAT_SINGLE; format <= BATTLE_FORMAT_ROTATION; format++)
            EXPECT_NE(FrontierGcBattle_TestMoveSupport(V22, format, moves[i]), 0);
    for (u8 format = BATTLE_FORMAT_SINGLE; format <= BATTLE_FORMAT_ROTATION; format++)
    {
        const u8 why = FrontierGcBattle_TestMoveSupport(V22, format, MOVE_SHELL_SIDE_ARM);
        Test_MgbaPrintf("RH22SSA format=%d unsupported=%d", format, why);
        EXPECT_NE(why, 0);
    }
}

#define TALLY_CHUNK 120

// Every Battle Frontier Rocky Helmet set (as built for a facility battle)
// against a plain Snorlax, Single, V21 and V22: built, simulated, the request
// sizes; and how many of the 2,040 sets rule B gates as a striker.
TEST("GC Rocky Helmet V22 export tally: the Frontier holders in V22")
{
    u32 chunk, sets = 0, holders = 0, built21 = 0, built22 = 0, sim22 = 0, off22 = 0, strict22 = 0, gatedStriker = 0;
    u32 size21 = 0, size22 = 0;
    struct Pokemon *mons = AllocZeroed(2 * sizeof(struct Pokemon));
    for (chunk = 0; chunk < (NUM_FRONTIER_MONS + TALLY_CHUNK - 1) / TALLY_CHUNK; chunk++)
        PARAMETRIZE_LABEL("%d", chunk) {}
    chunk = gFunctionTestRunnerState->runParameter;
    for (u32 set = chunk * TALLY_CHUNK; set < (chunk + 1) * TALLY_CHUNK && set < NUM_FRONTIER_MONS; set++)
    {
        CreateFacilityMon(&gBattleFrontierMons[set], 50, 31, 0x12345678, 0, &mons[0]);
        const u16 ability = GetMonAbility(&mons[0]);
        sets++;
        gatedStriker += ability == ABILITY_MAGIC_GUARD || ability == ABILITY_LONG_REACH || ability == ABILITY_TRACE
                     || ability == ABILITY_IMPOSTER || ability == ABILITY_WANDERING_SPIRIT;
        if (gBattleFrontierMons[set].heldItem != ITEM_ROCKY_HELMET)
            continue;
        holders++;
        MakeMon(&mons[1], SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, MOVE_TACKLE);
        for (u8 roster = V21; roster <= V22; roster++)
        {
            struct FrontierGcExportResult r;
            struct FrontierGcExportTest t = {.roster = roster, .format = BATTLE_FORMAT_SINGLE, .count = 1, .mons = mons};
            FrontierGcBattle_TestExport(&t, &r);
            if (r.built && r.request != NULL)
            {
                const u32 size = battle_request_size(r.request);
                if (roster == V21)
                {
                    built21++;
                    size21 = size > size21 ? size : size21;
                }
                else
                {
                    built22++;
                    size22 = size > size22 ? size : size22;
                    sim22 += r.itemState == FGC_ITEMS_SIMULATED;
                    off22 += r.itemState != FGC_ITEMS_SIMULATED;
                    if (r.itemState != FGC_ITEMS_SIMULATED)
                        Test_MgbaPrintf("RH22TALLY off set=%d state=%d reason=%d", set, r.itemState, r.itemReason);
                }
            }
            TRY_FREE_AND_SET_NULL(r.request);
            if (roster == V22)
            {
                t.strictItems = TRUE;
                FrontierGcBattle_TestExport(&t, &r);
                strict22 += r.built;
                TRY_FREE_AND_SET_NULL(r.request);
            }
        }
    }
    Free(mons);
    Test_MgbaPrintf("RH22TALLY chunk=%d sets=%d holders=%d built21=%d built22=%d simulated22=%d off22=%d "
                    "strictItems22=%d gatedStriker=%d maxSize21=%d maxSize22=%d",
                    chunk, sets, holders, built21, built22, sim22, off22, strict22, gatedStriker, size21, size22);
}
