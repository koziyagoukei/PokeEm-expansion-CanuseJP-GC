#include "global.h"
#include "test/battle.h"
#include "frontier_gc_battle.h"
#include "malloc.h"
#include "string_util.h"

// M4-B1d-0d (gba-gc-extension docs/b1d0-e1-spec.md section 10): the E1 Lab
// fixtures L194-L249 as the GBA builds them for the GC (Init, the code a
// Dolphin run takes). Each built request is printed (E1LAB: version, length,
// CRC-32, rules; E1LABHEX: its bytes; E1LABENT: every entry as converted) for
// the comparison with the GC's PH9 REQ dump, and checked against what the
// fixture was designed to show (the expected values do not come from this
// output: docs/verification/e1-lab-expected.json is written from the fixture
// and the Expansion references, gc_e1_lab_reference.c).

#define V22 BATTLE_APP_VERSION_ON_HIT_ITEMS
#define V23 BATTLE_APP_VERSION_HIT_STAT_ITEMS
#define FIRST_E1_LAB 194
#define LAST_E1_LAB 249
#define HEX_BYTES 100

enum { BUILT, REFUSED_GBA };
enum { NO_CHECK, HP, RF, BB, GATE, CRIT_LEAD, CRIT_FOE, FROST, GENS, VEEVEE, SET_HP, SET_RF, SET_BB, SET_CRIT, SET_BUILT };

static const struct
{
    u8 version;
    bool8 strict;
    u8 verdict;
    u8 kind;
    u8 slot;    // the E1 move's slot (HP, RF)
    u16 move;   // RF: Return or Frustration
    u8 value;   // HP: its type; RF: its power; BB: its stat; GATE: FGC_BEAST_BOOST_*
    u16 by;     // GATE: the move or ability that closes it
} sExpect[LAST_E1_LAB + 1] = {
    [194] = {V23, TRUE, BUILT, HP, 0, 0, TYPE_FIRE},
    [195] = {V23, TRUE, BUILT, HP, 0, 0, TYPE_FIGHTING},
    [196] = {V23, TRUE, BUILT, HP, 0, 0, TYPE_FIRE},
    [197] = {V23, TRUE, BUILT, HP, 0, 0, TYPE_FIRE},
    [198] = {V23, TRUE, BUILT, HP, 0, 0, TYPE_GHOST},
    [199] = {V23, TRUE, BUILT, HP, 0, 0, TYPE_DARK},
    [200] = {V23, TRUE, BUILT, HP, 0, 0, TYPE_FIRE},
    [201] = {V23, FALSE, BUILT, HP, 0, 0, TYPE_FIRE},
    [202] = {V23, TRUE, BUILT, RF, 0, MOVE_RETURN, 102},
    [203] = {V23, TRUE, BUILT, RF, 0, MOVE_RETURN, 1},
    [204] = {V23, TRUE, BUILT, RF, 0, MOVE_FRUSTRATION, 102},
    [205] = {V23, TRUE, BUILT, RF, 0, MOVE_FRUSTRATION, 1},
    [206] = {V23, TRUE, BUILT, RF, 0, MOVE_RETURN, 50},
    [207] = {V23, TRUE, BUILT, RF, 0, MOVE_FRUSTRATION, 80},
    [208] = {V23, TRUE, BUILT, RF, 0, MOVE_RETURN, 1},
    [209] = {V23, TRUE, BUILT, RF, 0, MOVE_RETURN, 102},
    [210] = {V23, TRUE, BUILT, BB, 0, 0, BSTAT_ATK},
    [211] = {V23, TRUE, BUILT, BB, 0, 0, BSTAT_DEF},
    [212] = {V23, TRUE, BUILT, BB, 0, 0, BSTAT_SPA},
    [213] = {V23, TRUE, BUILT, BB, 0, 0, BSTAT_ATK},
    [214] = {V23, TRUE, BUILT, BB, 0, 0, BSTAT_SPE},
    [215] = {V23, TRUE, BUILT, BB, 0, 0, BSTAT_SPD},
    [216] = {V23, TRUE, BUILT, BB, 0, 0, BSTAT_SPA},
    [217] = {V23, TRUE, BUILT, BB, 0, 0, BSTAT_ATK},
    [218] = {V23, TRUE, BUILT, BB, 0, 0, BSTAT_ATK},
    [219] = {V23, TRUE, BUILT, BB, 0, 0, BSTAT_ATK},
    [220] = {V23, TRUE, BUILT, BB, 0, 0, BSTAT_ATK},
    [221] = {V23, TRUE, BUILT, GATE, 0, 0, FGC_BEAST_BOOST_OFF_MOVE, MOVE_SKILL_SWAP},
    [222] = {V23, FALSE, BUILT, GATE, 0, 0, FGC_BEAST_BOOST_OFF_MOVE, MOVE_SKILL_SWAP},
    [223] = {V23, FALSE, BUILT, GATE, 0, 0, FGC_BEAST_BOOST_OFF_MOVE, MOVE_POWER_TRICK},
    [224] = {V23, FALSE, BUILT, GATE, 0, 0, FGC_BEAST_BOOST_OFF_ABILITY, ABILITY_TRACE},
    [225] = {V23, FALSE, BUILT, GATE, 0, 0, FGC_BEAST_BOOST_OFF_ABILITY, ABILITY_NEUTRALIZING_GAS},
    [226] = {V23, FALSE, BUILT, GATE, 0, 0, FGC_BEAST_BOOST_OFF_MOVE, MOVE_SKILL_SWAP},
    [227] = {V23, TRUE, BUILT, GATE, 0, 0, FGC_BEAST_BOOST_OFF_ABILITY, ABILITY_TRACE},
    [228] = {V23, TRUE, BUILT, CRIT_LEAD},
    [229] = {V23, TRUE, BUILT, CRIT_LEAD},
    [230] = {V23, TRUE, BUILT, CRIT_FOE},
    [231] = {V23, TRUE, BUILT, CRIT_FOE},
    [232] = {V23, TRUE, BUILT, FROST},
    [233] = {V23, FALSE, BUILT, FROST},
    [234] = {V22, FALSE, BUILT, GENS, 0, 0, FALSE},
    [235] = {V23, FALSE, BUILT, GENS, 0, 0, FALSE},
    [236] = {V23, FALSE, BUILT, GENS, 0, 0, TRUE},
    [237] = {V22, TRUE, BUILT, GENS, 0, 0, FALSE},
    [238] = {V23, FALSE, BUILT, VEEVEE},
    [239] = {V23, TRUE, BUILT, SET_HP, 3, 0, TYPE_FIRE},  // TRAINER_PARTY_IVS(31, 30, 31, 30, 30, 31): HP Atk Def Spe SpA SpD
    [240] = {V23, TRUE, BUILT, SET_RF, 3, MOVE_RETURN, 102},
    [241] = {V23, TRUE, BUILT, SET_RF, 3, MOVE_FRUSTRATION, 102},  // the Factory turns Return into Frustration, friendship 0
    [242] = {V23, TRUE, BUILT, SET_BB},
    [243] = {V23, TRUE, BUILT, SET_CRIT},
    [244] = {V23, TRUE, BUILT, SET_RF, 1, MOVE_RETURN, 102},  // and Battle Armor
    [245] = {V23, FALSE, BUILT, SET_RF, 0, MOVE_FRUSTRATION, 102},
    [246] = {V23, FALSE, BUILT, SET_RF, 0, MOVE_RETURN, 102},
    [247] = {V23, TRUE, BUILT, SET_BUILT},
    [248] = {V22, FALSE, REFUSED_GBA},
    [249] = {V22, FALSE, REFUSED_GBA},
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

// Beast Boost's stat from the record's raw stats, written out again here:
// Attack, Defense, Sp. Atk, Sp. Def in that order on a tie, Speed only if higher.
static u8 HighestRawStat(const PokemonRecord *r)
{
    const u16 stats[] = {r->attack, r->defense, r->sp_attack, r->sp_defense};
    static const u8 ids[] = {BSTAT_ATK, BSTAT_DEF, BSTAT_SPA, BSTAT_SPD};
    u32 best = 0;
    for (u32 k = 1; k < ARRAY_COUNT(stats); k++)
        if (stats[k] > stats[best])
            best = k;
    return r->speed > stats[best] ? BSTAT_SPE : ids[best];
}

static void ExpectPlainHit(const BattleMove *m, u8 type, u16 power, u8 category, bool32 contact)
{
    EXPECT_EQ(m->unsupported, 0);
    EXPECT_EQ(m->type, type);
    EXPECT_EQ(m->power, power);
    EXPECT_EQ(m->category, category);
    EXPECT_EQ(m->effect_count, 1);  // the damage descriptor only
    EXPECT_EQ((m->move_flags & BMF_CONTACT) != 0, contact);
}

static void ExpectKoStat(const BattleAbility *a, u8 stat)
{
    EXPECT_EQ(a->source, ABILITY_BEAST_BOOST);
    EXPECT_EQ(a->cls, BACLASS_HOOKS);
    EXPECT_EQ(a->count, 1);
    EXPECT_EQ(a->hooks[0].kind, BABIL_KO_STAT);
    EXPECT_EQ(a->hooks[0].arg0, stat);
    EXPECT_EQ(a->hooks[0].arg1, 1);
    EXPECT_EQ(a->hooks[0].arg2, 0);
}

static void PrintEntries(u32 lab, const BattleRequest *q)
{
    for (u32 side = 0; side < 2; side++)
    {
        const BattleEntry *e = side ? q->opponent : q->player;
        for (u32 i = 0; i < (side ? q->opponent_count : q->player_count); i++)
        {
            const BattleAbility *a = &e[i].mon.ability;
            Test_MgbaPrintf("E1LABENT L%d side=%d i=%d species=%d ability=%d cls=%d hooks=%d kind=%d arg0=%d arg1=%d "
                            "friendship=%d stats=%d,%d,%d,%d,%d,%d", lab, side, i, e[i].record.species, a->source, a->cls,
                            a->count, a->count ? a->hooks[0].kind : 0, a->count ? a->hooks[0].arg0 : 0,
                            a->count ? a->hooks[0].arg1 : 0, e[i].record.friendship, e[i].record.max_hp,
                            e[i].record.attack, e[i].record.defense, e[i].record.sp_attack, e[i].record.sp_defense,
                            e[i].record.speed);
            for (u32 m = 0; m < MAX_MON_MOVES; m++)
                if (e[i].record.moves[m] != MOVE_NONE)
                    Test_MgbaPrintf("E1LABMOVE L%d side=%d i=%d slot=%d move=%d type=%d power=%d cat=%d u=%d flags=%d",
                                    lab, side, i, m, e[i].record.moves[m], e[i].mon.moves[m].type,
                                    e[i].mon.moves[m].power, e[i].mon.moves[m].category, e[i].mon.moves[m].unsupported,
                                    e[i].mon.moves[m].move_flags);
        }
    }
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
        Test_MgbaPrintf("E1LABHEX L%d off=%d hex=%s", lab, off, hex);
    }
    Free(hex);
}

TEST("GC E1 Lab export: fixtures L194-L249 (Hidden Power, Return, Frustration, Beast Boost, critical-hit abilities, Frontier sets)")
{
    enum { CAPACITY = BATTLE_REQUEST_MAX_BYTES(PARTY_SIZE, NUMBER_OF_MON_TYPES) };
    struct FrontierGcExportResult r;
    u32 lab;
    EXPECT_GE(FrontierGcBattle_TestLabCount(), LAST_E1_LAB);  // M4-B1d-c adds L250-
    for (lab = FIRST_E1_LAB; lab <= LAST_E1_LAB; lab++)
        PARAMETRIZE_LABEL("L%d", lab) {}
    lab = FIRST_E1_LAB + gFunctionTestRunnerState->runParameter;
    FrontierGcBattle_TestExportFixture(lab, 0, 0, FALSE, TRAINER_CALVIN_1, &r);
    if (sExpect[lab].verdict == REFUSED_GBA)
    {
        // No move the GC can run (V22: the E1 moves are unsupported): refused on the GBA, nothing sent.
        EXPECT(!r.built);
        EXPECT(r.request == NULL);
        EXPECT(r.refusal != NULL && StringCompare(r.refusal, COMPOUND_STRING("{ENG}Lead has no supported move.")) == 0);
        Test_MgbaPrintf("E1LAB L%d refused %S", lab, r.refusal);
        return;
    }
    EXPECT(r.built);
    EXPECT(r.request != NULL);
    if (r.request == NULL)
        return;
    {
        const BattleRequest *q = r.request;
        const BattleEntry *lead = &q->player[0];
        u8 *bytes = AllocZeroed(CAPACITY);
        const u32 length = battle_request_encode(q, bytes, CAPACITY);
        EXPECT_EQ(q->version, sExpect[lab].version);
        EXPECT(q->rules & RULE_FIXED_SEED);
        EXPECT(q->rules & RULE_NO_CRITICAL_HITS);
        EXPECT(q->rules & RULE_NO_GIMMICKS);
        EXPECT_EQ((q->rules & RULE_STRICT_ABILITIES) != 0, sExpect[lab].strict);
        EXPECT_EQ(q->battle_id, 0x4C414200u | lab);
        Test_MgbaPrintf("E1LAB L%d v=%d bytes=%d crc=%d rules=%d items=%d gate=%d by=%d", lab, q->version, length,
                        Crc32(bytes, length), q->rules, r.itemState, r.beastBoostGate, r.beastBoostGateBy);
        PrintHex(lab, bytes, length);
        PrintEntries(lab, q);
        switch (sExpect[lab].kind)
        {
        case HP:
        case SET_HP:
            EXPECT_EQ(lead->record.moves[sExpect[lab].slot], MOVE_HIDDEN_POWER);
            ExpectPlainHit(&lead->mon.moves[sExpect[lab].slot], sExpect[lab].value, 60, BCAT_SPECIAL, FALSE);
            if (lab == 200 || lab == 201)
                EXPECT_EQ(lead->mon.ability.cls, BACLASS_UNSUPPORTED);  // Normalize, as before E1
            break;
        case RF:
        case SET_RF:
            EXPECT_EQ(lead->record.moves[sExpect[lab].slot], sExpect[lab].move);
            ExpectPlainHit(&lead->mon.moves[sExpect[lab].slot], TYPE_NORMAL, sExpect[lab].value, BCAT_PHYSICAL, TRUE);
            if (lab == 241 || lab == 245)
                EXPECT_EQ(lead->record.friendship, 0);
            else if (sExpect[lab].kind == SET_RF)
                EXPECT_EQ(lead->record.friendship, MAX_FRIENDSHIP);
            if (lab == 244)
                EXPECT_EQ(lead->mon.ability.cls, BACLASS_NONE);  // Battle Armor
            break;
        case BB:
            ExpectKoStat(&lead->mon.ability, sExpect[lab].value);
            EXPECT_EQ(HighestRawStat(&lead->record), sExpect[lab].value);
            EXPECT_EQ(r.beastBoostGate, FGC_BEAST_BOOST_SENT);
            break;
        case SET_BB:
            ExpectKoStat(&lead->mon.ability, HighestRawStat(&lead->record));
            EXPECT_EQ(r.beastBoostGate, FGC_BEAST_BOOST_SENT);
            break;
        case GATE:
            EXPECT_EQ(lead->mon.ability.source, ABILITY_BEAST_BOOST);
            EXPECT_EQ(lead->mon.ability.cls, BACLASS_UNSUPPORTED);
            EXPECT_EQ(r.beastBoostGate, sExpect[lab].value);
            EXPECT_EQ(r.beastBoostGateBy, sExpect[lab].by);
            break;
        case CRIT_LEAD:
        case SET_CRIT:
            EXPECT_EQ(lead->mon.ability.cls, BACLASS_NONE);
            EXPECT_EQ(lead->mon.ability.count, 0);
            break;
        case CRIT_FOE:
            EXPECT_EQ(q->opponent[0].mon.ability.cls, BACLASS_NONE);
            EXPECT_EQ(q->opponent[0].mon.ability.count, 0);
            break;
        case FROST:
            EXPECT_EQ(lead->mon.ability.cls, BACLASS_NONE);  // Sniper
            EXPECT_EQ(lead->record.moves[1], MOVE_FROST_BREATH);
            EXPECT_NE(lead->mon.moves[1].unsupported, 0);
            EXPECT_EQ(lead->mon.moves[0].unsupported, 0);
            break;
        case GENS:
            EXPECT_EQ(lead->record.moves[0], MOVE_HIDDEN_POWER);
            if (sExpect[lab].value)  // E1 on
            {
                ExpectPlainHit(&lead->mon.moves[0], TYPE_FIRE, 60, BCAT_SPECIAL, FALSE);
                EXPECT_EQ(lead->mon.ability.cls, BACLASS_NONE);  // Super Luck
                ExpectKoStat(&q->opponent[0].mon.ability, BSTAT_ATK);
            }
            else
            {
                EXPECT_NE(lead->mon.moves[0].unsupported, 0);
                EXPECT_EQ(lead->mon.ability.cls, BACLASS_UNSUPPORTED);
                EXPECT_EQ(q->opponent[0].mon.ability.cls, BACLASS_UNSUPPORTED);
                EXPECT_EQ(r.beastBoostGate, FGC_BEAST_BOOST_OFF_E1);
            }
            break;
        case VEEVEE:
            EXPECT_NE(lead->mon.moves[0].unsupported, 0);
            EXPECT_NE(lead->mon.moves[1].unsupported, 0);
            EXPECT_EQ(lead->mon.moves[2].unsupported, 0);
            break;
        default:
            break;
        }
        Free(bytes);
    }
    TRY_FREE_AND_SET_NULL(r.request);
}

// L235 and L236 hold the same Pokemon: generation 1 is the request V23 sent
// before E1 (only the converted moves and abilities differ at generation 2).
TEST("GC E1 Lab export: L235 (generation 1) differs from L236 (generation 2) only in the E1 blocks")
{
    struct FrontierGcExportResult a, b;
    FrontierGcBattle_TestExportFixture(235, 0, 0, FALSE, TRAINER_CALVIN_1, &a);
    FrontierGcBattle_TestExportFixture(236, 0, 0, FALSE, TRAINER_CALVIN_1, &b);
    EXPECT(a.request != NULL && b.request != NULL);
    if (a.request != NULL && b.request != NULL)
    {
        EXPECT_EQ(a.request->rules, b.request->rules);
        EXPECT_EQ(memcmp(&a.request->player[0].record, &b.request->player[0].record, sizeof(PokemonRecord)), 0);
        EXPECT_EQ(memcmp(&a.request->player[1], &b.request->player[1], sizeof(BattleEntry)), 0);
        EXPECT_EQ(memcmp(&a.request->opponent[1], &b.request->opponent[1], sizeof(BattleEntry)), 0);
        EXPECT_EQ(memcmp(&a.request->player[0].mon.moves[1], &b.request->player[0].mon.moves[1], sizeof(BattleMove)), 0);
    }
    TRY_FREE_AND_SET_NULL(a.request);
    TRY_FREE_AND_SET_NULL(b.request);
}
