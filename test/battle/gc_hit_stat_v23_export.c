#include "global.h"
#include "test/battle.h"
#include "battle_frontier.h"
#include "frontier_gc_battle.h"
#include "malloc.h"
#include "constants/battle_frontier_mons.h"

// M4-B1c-3b (gba-gc-extension docs/weakness-policy.md section 15): the V23
// exporter. Weakness Policy, Kee Berry and Maranga Berry become one
// BITEM_STAGE record each, and HitStatGate turns every item off (strict items:
// refused) for the abilities the GC cannot follow, item by item and by who
// can strike the holder. sGates below states those rules on its own, apart
// from the exporter's code; every ability of the game is checked against it,
// so both errors show: a battle turned off that need not be, and one
// simulated that must not be.

#define V22 BATTLE_APP_VERSION_ON_HIT_ITEMS
#define V23 BATTLE_APP_VERSION_HIT_STAT_ITEMS

static const u16 sItems[] = {ITEM_WEAKNESS_POLICY, ITEM_KEE_BERRY, ITEM_MARANGA_BERRY};
enum { P = 1 << 0, K = 1 << 1, M = 1 << 2, BERRIES = K | M, EVERY = P | K | M };

// holder: the holder has it. striker: a Pokemon that can strike the holder has
// it (PARTNERS: only where a partner stands beside it, every format but
// Single). any: any Pokemon of the battle has it.
struct Gate { u16 ability; u8 holder, striker, any; bool8 partners; };
static const struct Gate sGates[] =
{
    {ABILITY_CONTRARY, EVERY}, {ABILITY_SIMPLE, EVERY},
    {ABILITY_TRACE, EVERY, EVERY}, {ABILITY_IMPOSTER, EVERY, EVERY}, {ABILITY_WANDERING_SPIRIT, EVERY, EVERY},
    {ABILITY_RECEIVER, EVERY, EVERY, 0, TRUE}, {ABILITY_POWER_OF_ALCHEMY, EVERY, EVERY, 0, TRUE},
    // Weakness Policy
    {ABILITY_DISGUISE, P}, {ABILITY_ICE_FACE, P}, {ABILITY_COLOR_CHANGE, P}, {ABILITY_PROTEAN, P}, {ABILITY_LIBERO, P},
    {ABILITY_FORECAST, P}, {ABILITY_MIMICRY, P}, {ABILITY_ZEN_MODE, P}, {ABILITY_TERA_SHELL, P}, {ABILITY_TERA_SHIFT, P},
    {ABILITY_NORMALIZE, 0, P}, {ABILITY_AERILATE, 0, P}, {ABILITY_PIXILATE, 0, P}, {ABILITY_REFRIGERATE, 0, P},
    {ABILITY_GALVANIZE, 0, P}, {ABILITY_DRAGONIZE, 0, P}, {ABILITY_LIQUID_VOICE, 0, P}, {ABILITY_MINDS_EYE, 0, P},
    {ABILITY_DELTA_STREAM, 0, 0, P},
    // Kee and Maranga Berry
    {ABILITY_WEAK_ARMOR, K}, {ABILITY_STAMINA, K}, {ABILITY_WATER_COMPACTION, K}, {ABILITY_ANGER_SHELL, BERRIES},
    {ABILITY_SHEER_FORCE, 0, BERRIES},
    // Every version: the item abilities, on any Pokemon once an item is held.
    {ABILITY_KLUTZ, 0, 0, EVERY}, {ABILITY_PICKPOCKET, 0, 0, EVERY}, {ABILITY_MAGICIAN, 0, 0, EVERY},
    {ABILITY_STICKY_HOLD, 0, 0, EVERY}, {ABILITY_FRISK, 0, 0, EVERY}, {ABILITY_UNBURDEN, 0, 0, EVERY},
    {ABILITY_SYMBIOSIS, 0, 0, EVERY}, {ABILITY_HARVEST, 0, 0, EVERY}, {ABILITY_GLUTTONY, 0, 0, EVERY},
    {ABILITY_CHEEK_POUCH, 0, 0, EVERY}, {ABILITY_RIPEN, 0, 0, EVERY}, {ABILITY_UNNERVE, 0, 0, EVERY},
    {ABILITY_AS_ONE_ICE_RIDER, 0, 0, EVERY}, {ABILITY_AS_ONE_SHADOW_RIDER, 0, 0, EVERY},
    {ABILITY_MULTITYPE, 0, 0, EVERY}, {ABILITY_RKS_SYSTEM, 0, 0, EVERY}, {ABILITY_PICKUP, 0, 0, EVERY},
    {ABILITY_BALL_FETCH, 0, 0, EVERY},
    {ABILITY_CUD_CHEW, BERRIES},  // the holder's berry only
};

static const struct Gate *GateOf(u16 ability)
{
    for (u32 i = 0; i < ARRAY_COUNT(sGates); i++)
        if (sGates[i].ability == ability)
            return &sGates[i];
    return NULL;
}

// A species with `ability` and its slot; FALSE if none has it.
static bool32 FindSpecies(u16 ability, u16 *species, u8 *slot)
{
    for (u32 s = 1; s < NUM_SPECIES; s++)
        for (u32 n = 0; n < NUM_ABILITY_SLOTS; n++)
            if (gSpeciesInfo[s].abilities[n] == ability)
            {
                *species = s;
                *slot = n;
                return TRUE;
            }
    return FALSE;
}

static void MakeSlot(struct Pokemon *mon, u16 species, u8 slot, u16 item, u16 move)
{
    CreateMonWithIVs(mon, species, 50, 0x4D0000 + species, OTID_STRUCT_PLAYER_ID, 31);
    SetMonMoveSlot(mon, move, 0);
    SetMonMoveSlot(mon, MOVE_NONE, 1);
    SetMonMoveSlot(mon, MOVE_NONE, 2);
    SetMonMoveSlot(mon, MOVE_NONE, 3);
    SetMonData(mon, MON_DATA_HELD_ITEM, &item);
    SetMonData(mon, MON_DATA_ABILITY_NUM, &slot);
}

static void MakeMon(struct Pokemon *mon, u16 ability, u16 item, u16 move)
{
    u16 species = SPECIES_SNORLAX;
    u8 slot = 0;  // Immunity
    if (ability != ABILITY_NONE)
        EXPECT(FindSpecies(ability, &species, &slot));
    MakeSlot(mon, species, slot, item, move);
}

static bool32 IsStageRecord(const BattleItem *it, u16 item)
{
    const BattleItemRecord *x = &it->records[0];
    if (it->cls != BICLASS_RECORDS || it->count != 1 || it->source != item || x->kind != BITEM_STAGE
     || x->flags != BIREC_CONSUMED)
        return FALSE;
    if (item == ITEM_WEAKNESS_POLICY)
        return x->stage.timing == 7 && x->stage.condition == 1 && x->stage.arg == 0 && x->stage.stats == 0x05
            && x->stage.delta == 2 && x->stage.rule == 0;
    return x->stage.timing == 8 && x->stage.condition == 2 && x->stage.arg == (item == ITEM_KEE_BERRY ? 1 : 2)
        && x->stage.stats == (item == ITEM_KEE_BERRY ? 0x02 : 0x08) && x->stage.delta == 1 && x->stage.rule == 1;
}

// Where the ability stands beside the holder (the lead of `side`): the holder
// itself, its partner, the third of its side, the other side's lead and third.
enum { R_HOLDER, R_PARTNER, R_OWN_THIRD, R_FOE_LEAD, R_FOE_THIRD, R_COUNT };

static bool32 Expected(const struct Gate *g, u32 item, u8 format, u32 role)
{
    const bool32 ownSide = format == BATTLE_FORMAT_DOUBLE || format == BATTLE_FORMAT_TRIPLE;
    if (g == NULL)
        return FALSE;
    if (g->any & (1 << item))
        return TRUE;
    if (role == R_HOLDER)
        return (g->holder & (1 << item)) != 0;
    if (!(g->striker & (1 << item)) || (g->partners && format == BATTLE_FORMAT_SINGLE))
        return FALSE;
    return role >= R_FOE_LEAD || ownSide;
}

// One battle, three a side; TRUE if the exporter did as `off` says.
static bool32 Check(struct Pokemon *mons, u8 format, u32 holder, u16 item, u16 ability, bool32 off, bool32 strictToo)
{
    struct FrontierGcExportResult r;
    struct FrontierGcExportTest t = {.roster = V23, .format = format, .count = 3, .mons = mons};
    bool32 ok = FALSE;
    FrontierGcBattle_TestExport(&t, &r);
    if (r.built && r.request != NULL)
    {
        const BattleEntry *e = holder < 3 ? &r.request->player[holder] : &r.request->opponent[holder - 3];
        ok = r.request->version == V23 && IsStageRecord(&e->mon.item, item)
          && (off ? r.itemState == FGC_ITEMS_OFF_ABILITY && r.itemReason == ability && (r.request->rules & RULE_IGNORE_ITEMS)
                  : r.itemState == FGC_ITEMS_SIMULATED && !(r.request->rules & RULE_IGNORE_ITEMS));
    }
    TRY_FREE_AND_SET_NULL(r.request);
    if (strictToo)
    {
        t.strictItems = TRUE;
        FrontierGcBattle_TestExport(&t, &r);
        ok = ok && (r.built != 0) == !off;
        TRY_FREE_AND_SET_NULL(r.request);
    }
    return ok;
}

static u32 RoleIndex(u32 role, u32 side)
{
    static const u8 at[R_COUNT] = {0, 1, 2, 3, 5};
    return side == 0 ? at[role] : (at[role] + 3) % 6;
}

// Every rule of sGates and some abilities that must not be gated, in every
// place, the four formats, the holder on either side, strict and not.
TEST("GC hit stat V23 export: the gate by item, place and format")
{
    static const u16 free[] = {
        ABILITY_SCRAPPY, ABILITY_OPPORTUNIST, ABILITY_JUSTIFIED, ABILITY_WONDER_GUARD, ABILITY_LEVITATE, ABILITY_MAGIC_GUARD,
        ABILITY_LONG_REACH, ABILITY_MEGA_SOL, ABILITY_PRIMORDIAL_SEA, ABILITY_DESOLATE_LAND, ABILITY_ORICHALCUM_PULSE,
        ABILITY_SAND_SPIT, ABILITY_STURDY, ABILITY_ROUGH_SKIN, ABILITY_SOLID_ROCK, ABILITY_MOLD_BREAKER, ABILITY_DEFIANT,
        ABILITY_DRIZZLE,
    };
    u32 format = BATTLE_FORMAT_SINGLE, side = 0, item, checks = 0, off = 0, wrong = 0;
    for (u32 f = BATTLE_FORMAT_SINGLE; f <= BATTLE_FORMAT_ROTATION; f++)
        for (u32 s = 0; s < 2; s++)
            PARAMETRIZE_LABEL("%d %d", f, s) { format = f; side = s; }
    struct Pokemon *mons = AllocZeroed(6 * sizeof(struct Pokemon));
    for (u32 i = 0; i < 6; i++)
        MakeMon(&mons[i], ABILITY_NONE, ITEM_NONE, MOVE_TACKLE);
    for (u32 k = 0; k < ARRAY_COUNT(sGates) + ARRAY_COUNT(free); k++)
    {
        const struct Gate *g = k < ARRAY_COUNT(sGates) ? &sGates[k] : NULL;
        const u16 ability = g != NULL ? g->ability : free[k - ARRAY_COUNT(sGates)];
        u16 species = SPECIES_SNORLAX;
        u8 slot = 0;
        EXPECT(FindSpecies(ability, &species, &slot));
        for (u32 role = 0; role < R_COUNT; role++)
        {
            const u32 at = RoleIndex(role, side), holder = RoleIndex(R_HOLDER, side);
            for (item = 0; item < ARRAY_COUNT(sItems); item++)
            {
                const bool32 expect = Expected(g, item, format, role);
                u16 none = ITEM_NONE;
                if (item == 0)
                    MakeSlot(&mons[at], species, slot, ITEM_NONE, MOVE_TACKLE);
                SetMonData(&mons[holder], MON_DATA_HELD_ITEM, &sItems[item]);
                const bool32 ok = Check(mons, format, holder, sItems[item], ability, expect, side == 0);
                checks++;
                off += expect;
                if (!ok)
                {
                    wrong++;
                    Test_MgbaPrintf("HS23GATE WRONG format=%d side=%d ability=%d role=%d item=%d expect_off=%d", format, side,
                                    ability, role, sItems[item], expect);
                }
                SetMonData(&mons[holder], MON_DATA_HELD_ITEM, &none);
            }
            MakeMon(&mons[at], ABILITY_NONE, ITEM_NONE, MOVE_TACKLE);
        }
    }
    Free(mons);
    Test_MgbaPrintf("HS23GATE format=%d side=%d checks=%d off=%d wrong=%d", format, side, checks, off, wrong);
    EXPECT_EQ(wrong, 0);
}

// Every ability of the game in a Double, on the holder and on a foe: only
// those of sGates turn the items off.
#define SCAN_CHUNK 32
TEST("GC hit stat V23 export: every ability, on the holder and on a foe")
{
    u32 chunk, checks = 0, absent = 0, wrong = 0;
    for (chunk = 0; chunk < (ABILITIES_COUNT + SCAN_CHUNK - 1) / SCAN_CHUNK; chunk++)
        PARAMETRIZE_LABEL("%d", chunk) {}
    chunk = gFunctionTestRunnerState->runParameter;
    struct Pokemon *mons = AllocZeroed(6 * sizeof(struct Pokemon));
    for (u32 i = 0; i < 6; i++)
        MakeMon(&mons[i], ABILITY_NONE, ITEM_NONE, MOVE_TACKLE);
    for (u32 ability = chunk * SCAN_CHUNK; ability < (chunk + 1) * SCAN_CHUNK && ability < ABILITIES_COUNT; ability++)
    {
        u16 species = SPECIES_SNORLAX;
        u8 slot = 0;
        if (ability == ABILITY_NONE || !FindSpecies(ability, &species, &slot))
        {
            absent++;
            continue;
        }
        for (u32 role = R_HOLDER; role <= R_FOE_LEAD; role += R_FOE_LEAD)
        {
            MakeSlot(&mons[RoleIndex(role, 0)], species, slot, ITEM_NONE, MOVE_TACKLE);
            for (u32 item = 0; item < ARRAY_COUNT(sItems); item++)
            {
                u16 none = ITEM_NONE;
                const bool32 expect = Expected(GateOf(ability), item, BATTLE_FORMAT_DOUBLE, role);
                SetMonData(&mons[0], MON_DATA_HELD_ITEM, &sItems[item]);
                checks++;
                if (!Check(mons, BATTLE_FORMAT_DOUBLE, 0, sItems[item], ability, expect, FALSE))
                {
                    wrong++;
                    Test_MgbaPrintf("HS23SCAN WRONG ability=%d species=%d role=%d item=%d expect_off=%d", ability, species,
                                    role, sItems[item], expect);
                }
                SetMonData(&mons[0], MON_DATA_HELD_ITEM, &none);
            }
            MakeMon(&mons[RoleIndex(role, 0)], ABILITY_NONE, ITEM_NONE, MOVE_TACKLE);
        }
    }
    Free(mons);
    Test_MgbaPrintf("HS23SCAN chunk=%d checks=%d absent=%d wrong=%d", chunk, checks, absent, wrong);
    EXPECT_EQ(wrong, 0);
}

// Weather Ball: the weathers the GC does not run, on any Pokemon, matter to a
// Weakness Policy only if a Pokemon that can strike its holder knows the move;
// Mega Sol only on the Pokemon that knows it.
TEST("GC hit stat V23 export: Weather Ball beside the weathers the GC does not run")
{
    static const u16 weathers[] = {ABILITY_PRIMORDIAL_SEA, ABILITY_DESOLATE_LAND, ABILITY_ORICHALCUM_PULSE,
                                   ABILITY_SAND_SPIT, ABILITY_DROUGHT, ABILITY_MEGA_SOL};
    u32 checks = 0, off = 0;
    struct Pokemon *mons = AllocZeroed(6 * sizeof(struct Pokemon));
    for (u32 format = BATTLE_FORMAT_SINGLE; format <= BATTLE_FORMAT_ROTATION; format++)
    {
        const bool32 ownSide = format == BATTLE_FORMAT_DOUBLE || format == BATTLE_FORMAT_TRIPLE;
        EXPECT_EQ(FrontierGcBattle_TestMoveSupport(V23, format, MOVE_WEATHER_BALL), 0);
        for (u32 w = 0; w < ARRAY_COUNT(weathers); w++)
            for (u32 setter = 1; setter < R_COUNT; setter++)
                for (u32 ball = 0; ball < R_COUNT; ball++)
                    for (u32 item = 0; item < 2; item++)  // the policy; Kee: never
                    {
                        const bool32 strikes = ball >= R_FOE_LEAD || (ball != R_HOLDER && ownSide);
                        const bool32 expect = item == 0 && weathers[w] != ABILITY_DROUGHT && strikes
                                           && (weathers[w] != ABILITY_MEGA_SOL || ball == setter);
                        // The Kee Berry never reads the weather: one place of the ball is enough.
                        if (item == 1 && ball != R_FOE_LEAD)
                            continue;
                        for (u32 role = 0; role < R_COUNT; role++)
                            MakeMon(&mons[RoleIndex(role, 0)], role == setter ? weathers[w] : ABILITY_NONE,
                                    role == R_HOLDER ? sItems[item] : ITEM_NONE, role == ball ? MOVE_WEATHER_BALL : MOVE_TACKLE);
                        MakeMon(&mons[4], ABILITY_NONE, ITEM_NONE, MOVE_TACKLE);
                        const bool32 ok = Check(mons, format, 0, sItems[item], weathers[w], expect, FALSE);
                        if (!ok)
                            Test_MgbaPrintf("HS23BALL WRONG format=%d weather=%d setter=%d ball=%d item=%d expect_off=%d",
                                            format, weathers[w], setter, ball, sItems[item], expect);
                        EXPECT(ok);
                        checks++;
                        off += expect;
                    }
    }
    Free(mons);
    Test_MgbaPrintf("HS23BALL checks=%d off=%d", checks, off);
}

// V22 keeps sending the three as unsupported (every item off); V23 gives each
// its one record, on either side; the records of the older items are the same
// in both, and an unsupported item beside them still turns every item off.
TEST("GC hit stat V23 export: the records from V23 only; older items kept; unsupported items beside them")
{
    static const u16 older[] = {ITEM_LEFTOVERS, ITEM_SITRUS_BERRY, ITEM_LUM_BERRY, ITEM_FOCUS_SASH, ITEM_LIFE_ORB,
                                ITEM_SHELL_BELL, ITEM_ROCKY_HELMET, ITEM_MUSCLE_BAND};
    struct Pokemon *mons = AllocZeroed(2 * sizeof(struct Pokemon));
    struct FrontierGcExportResult r;
    for (u32 k = 0; k < ARRAY_COUNT(sItems); k++)
        for (u32 side = 0; side < 2; side++)
            for (u8 roster = V22; roster <= V23; roster++)
            {
                const struct FrontierGcExportTest t = {.roster = roster, .format = BATTLE_FORMAT_SINGLE, .count = 1, .mons = mons};
                MakeMon(&mons[side], ABILITY_NONE, sItems[k], MOVE_TACKLE);
                MakeMon(&mons[1 - side], ABILITY_NONE, ITEM_LIFE_ORB, MOVE_TACKLE);
                FrontierGcBattle_TestExport(&t, &r);
                EXPECT(r.built && r.request != NULL);
                const BattleItem *it = side ? &r.request->opponent[0].mon.item : &r.request->player[0].mon.item;
                EXPECT_EQ(r.request->version, roster);
                EXPECT_EQ(r.itemState, roster == V22 ? FGC_ITEMS_OFF_ITEM : FGC_ITEMS_SIMULATED);
                if (roster == V22)
                    EXPECT_EQ(it->cls, BICLASS_UNSUPPORTED);
                else
                    EXPECT(IsStageRecord(it, sItems[k]));
                TRY_FREE_AND_SET_NULL(r.request);
            }
    for (u32 k = 0; k < ARRAY_COUNT(older); k++)
    {
        BattleItem was = {0};
        for (u8 roster = V22; roster <= V23; roster++)
        {
            const struct FrontierGcExportTest t = {.roster = roster, .format = BATTLE_FORMAT_SINGLE, .count = 1, .mons = mons};
            MakeMon(&mons[0], ABILITY_NONE, older[k], MOVE_TACKLE);
            MakeMon(&mons[1], ABILITY_NONE, ITEM_NONE, MOVE_TACKLE);
            FrontierGcBattle_TestExport(&t, &r);
            EXPECT(r.built && r.request != NULL);
            EXPECT_EQ(r.itemState, FGC_ITEMS_SIMULATED);
            if (roster == V22)
                was = r.request->player[0].mon.item;
            else
                EXPECT_EQ(memcmp(&was, &r.request->player[0].mon.item, sizeof(was)), 0);
            TRY_FREE_AND_SET_NULL(r.request);
        }
    }
    // The four type-reaction items and the pinch berries stay unsupported.
    static const u16 off[] = {ITEM_ABSORB_BULB, ITEM_CELL_BATTERY, ITEM_LUMINOUS_MOSS, ITEM_SNOWBALL, ITEM_LIECHI_BERRY,
                              ITEM_JABOCA_BERRY, ITEM_ROWAP_BERRY, ITEM_ENIGMA_BERRY, ITEM_WHITE_HERB, ITEM_UTILITY_UMBRELLA,
                              ITEM_RING_TARGET, ITEM_IRON_BALL};
    for (u32 k = 0; k < ARRAY_COUNT(off); k++)
    {
        const struct FrontierGcExportTest t = {.roster = V23, .format = BATTLE_FORMAT_SINGLE, .count = 1, .mons = mons};
        MakeMon(&mons[0], ABILITY_NONE, ITEM_WEAKNESS_POLICY, MOVE_TACKLE);
        MakeMon(&mons[1], ABILITY_NONE, off[k], MOVE_TACKLE);
        FrontierGcBattle_TestExport(&t, &r);
        EXPECT(r.built && r.request != NULL);
        EXPECT_EQ(r.itemState, FGC_ITEMS_OFF_ITEM);
        EXPECT_EQ(r.itemReason, off[k]);
        TRY_FREE_AND_SET_NULL(r.request);
    }
    Free(mons);
}

// The moves that would change a type, a matchup or a category behind the
// record's back are unsupported in V23, as are those that change abilities.
TEST("GC hit stat V23 export: type, matchup, category and ability changing moves are unsupported")
{
    static const u16 moves[] = {
        MOVE_SOAK, MOVE_MAGIC_POWDER, MOVE_FORESTS_CURSE, MOVE_TRICK_OR_TREAT, MOVE_CONVERSION, MOVE_CONVERSION_2,
        MOVE_CAMOUFLAGE, MOVE_REFLECT_TYPE, MOVE_BURN_UP, MOVE_DOUBLE_SHOCK, MOVE_ROOST, MOVE_ELECTRIFY, MOVE_ION_DELUGE,
        MOVE_TAR_SHOT, MOVE_FORESIGHT, MOVE_ODOR_SLEUTH, MOVE_MIRACLE_EYE, MOVE_GRAVITY, MOVE_SMACK_DOWN, MOVE_THOUSAND_ARROWS,
        MOVE_FREEZE_DRY, MOVE_FLYING_PRESS, MOVE_TERRAIN_PULSE, MOVE_JUDGMENT, MOVE_MULTI_ATTACK, MOVE_TECHNO_BLAST,
        MOVE_REVELATION_DANCE, MOVE_RAGING_BULL, MOVE_IVY_CUDGEL, MOVE_AURA_WHEEL, MOVE_NATURAL_GIFT, MOVE_NATURE_POWER,
        MOVE_TERA_BLAST, MOVE_TERA_STARSTORM, MOVE_PHOTON_GEYSER, MOVE_SHELL_SIDE_ARM, MOVE_WONDER_ROOM,
        MOVE_TRANSFORM, MOVE_SKILL_SWAP, MOVE_ROLE_PLAY, MOVE_ENTRAINMENT, MOVE_DOODLE, MOVE_GASTRO_ACID, MOVE_SIMPLE_BEAM,
        MOVE_WORRY_SEED, MOVE_CORE_ENFORCER, MOVE_SEISMIC_TOSS, MOVE_SUPER_FANG, MOVE_COUNTER, MOVE_FUTURE_SIGHT,
        MOVE_TOPSY_TURVY, MOVE_HAZE, MOVE_HEAL_BLOCK, MOVE_EMBARGO, MOVE_MAGIC_ROOM, MOVE_KNOCK_OFF, MOVE_TRICK,
    };
    u32 supported = 0;
    for (u32 i = 0; i < ARRAY_COUNT(moves); i++)
        for (u8 format = BATTLE_FORMAT_SINGLE; format <= BATTLE_FORMAT_ROTATION; format++)
            if (FrontierGcBattle_TestMoveSupport(V23, format, moves[i]) == 0)
            {
                supported++;
                Test_MgbaPrintf("HS23MOVE supported format=%d move=%d effect=%d", format, moves[i], GetMoveEffect(moves[i]));
            }
    Test_MgbaPrintf("HS23MOVE moves=%d supported=%d", ARRAY_COUNT(moves), supported);
    EXPECT_EQ(supported, 0);
}

// The exporter's own bytes for the GC Native run (docs/weakness-policy.md 15.7).
static void PrintHex(const char *tag, const BattleRequest *q)
{
    u8 *bytes = AllocZeroed(4096);
    const u32 length = battle_request_encode(q, bytes, 4096);
    EXPECT(length > 0);
    Test_MgbaPrintf("HS23REQ %s v=%d bytes=%d", tag, q->version, length);
    for (u32 at = 0; at < length; at += 16)
    {
        u32 w[4] = {0};
        for (u32 k = 0; k < 16 && at + k < length; k++)
            w[k / 4] |= (u32)bytes[at + k] << (8 * (3 - k % 4));
        Test_MgbaPrintf("HS23HEX %s %d %d %d %d %d", tag, at, w[0], w[1], w[2], w[3]);
    }
    Free(bytes);
}

TEST("GC hit stat V23 export: the bytes of five battles for the GC Native run")
{
    static const struct { const char *tag; u8 format, count; u16 striker, move, holder, item; } cases[] = {
        {"policy", BATTLE_FORMAT_SINGLE, 1, SPECIES_MACHAMP, MOVE_KARATE_CHOP, SPECIES_SNORLAX, ITEM_WEAKNESS_POLICY},
        {"policy_neutral", BATTLE_FORMAT_SINGLE, 1, SPECIES_MACHAMP, MOVE_TACKLE, SPECIES_SNORLAX, ITEM_WEAKNESS_POLICY},
        {"kee", BATTLE_FORMAT_SINGLE, 1, SPECIES_MACHAMP, MOVE_TACKLE, SPECIES_SNORLAX, ITEM_KEE_BERRY},
        {"maranga", BATTLE_FORMAT_SINGLE, 1, SPECIES_ALAKAZAM, MOVE_PSYBEAM, SPECIES_SNORLAX, ITEM_MARANGA_BERRY},
        {"spread", BATTLE_FORMAT_DOUBLE, 2, SPECIES_GOLEM, MOVE_ROCK_SLIDE, SPECIES_CHARIZARD, ITEM_WEAKNESS_POLICY},
    };
    struct Pokemon *mons = AllocZeroed(4 * sizeof(struct Pokemon));
    for (u32 i = 0; i < ARRAY_COUNT(cases); i++)
    {
        struct FrontierGcExportResult r;
        const u32 n = cases[i].count;
        MakeSlot(&mons[0], cases[i].striker, 0, ITEM_NONE, cases[i].move);
        if (n == 2)
        {
            MakeSlot(&mons[1], SPECIES_SNORLAX, 0, ITEM_NONE, MOVE_TACKLE);
            MakeSlot(&mons[3], SPECIES_SNORLAX, 0, ITEM_KEE_BERRY, MOVE_TACKLE);  // beside the policy's holder
        }
        MakeSlot(&mons[n], cases[i].holder, 0, cases[i].item, MOVE_TACKLE);
        const struct FrontierGcExportTest t = {.roster = V23, .format = cases[i].format, .count = n, .mons = mons};
        FrontierGcBattle_TestExport(&t, &r);
        EXPECT(r.built && r.itemState == FGC_ITEMS_SIMULATED);
        if (r.request != NULL)
            PrintHex(cases[i].tag, r.request);
        TRY_FREE_AND_SET_NULL(r.request);
    }
    Free(mons);
}

// The V23 coverage, the set-up of the V22 one (gc_weakness_policy_export.c):
// every gBattleFrontierMons set as the player's lead (level 50, IVs 31,
// personality 0x12345678) in a Single against a plain Snorlax (Immunity,
// Tackle, no item), in V22 and V23.
#define COVERAGE_CHUNK 120
enum { C_BUILT, C_ITEMS, C_STRICT_ITEMS, C_STRICT_ALL, C_COUNT };

static bool32 MovesRun(const BattleEntry *e)
{
    for (u32 m = 0; m < MAX_MON_MOVES; m++)
        if (e->record.moves[m] != MOVE_NONE && e->mon.moves[m].unsupported != 0)
            return FALSE;
    return TRUE;
}

static void Measure(struct Pokemon *mons, u8 roster, u32 *c, u16 *why, u32 *size)
{
    struct FrontierGcExportResult r;
    struct FrontierGcExportTest t = {.roster = roster, .format = BATTLE_FORMAT_SINGLE, .count = 1, .mons = mons};
    FrontierGcBattle_TestExport(&t, &r);
    *why = r.itemReason;
    if (r.built && r.request != NULL)
    {
        c[C_BUILT]++;
        c[C_ITEMS] += r.itemState == FGC_ITEMS_SIMULATED;
        *size = battle_request_size(r.request);
    }
    TRY_FREE_AND_SET_NULL(r.request);
    t.strictItems = TRUE;
    FrontierGcBattle_TestExport(&t, &r);
    c[C_STRICT_ITEMS] += r.built && r.request != NULL;
    TRY_FREE_AND_SET_NULL(r.request);
    t.strictAll = TRUE;
    FrontierGcBattle_TestExport(&t, &r);
    if (r.built && r.request != NULL && r.request->player[0].mon.ability.cls != BACLASS_UNSUPPORTED
     && MovesRun(&r.request->player[0]) && r.request->opponent[0].mon.ability.cls != BACLASS_UNSUPPORTED)
        c[C_STRICT_ALL]++;
    TRY_FREE_AND_SET_NULL(r.request);
}

// M4-B1d-0c: V23 is measured at exporter generation 1 (the B1c-3 contract
// this test pins: only the three items change V23), and again at the
// generation battles use (v23e1=), where a set may change only if it has an
// E1 element (Hidden Power, Return, Frustration, Beast Boost, a critical-hit
// ability; gc_e1_export.c).
static bool32 HasE1Element(struct Pokemon *mon)
{
    for (u32 m = 0; m < MAX_MON_MOVES; m++)
    {
        const u16 move = GetMonData(mon, MON_DATA_MOVE1 + m);
        if (move == MOVE_HIDDEN_POWER || move == MOVE_RETURN || move == MOVE_FRUSTRATION)
            return TRUE;
    }
    switch (GetMonAbility(mon))
    {
    case ABILITY_BEAST_BOOST:
    case ABILITY_BATTLE_ARMOR:
    case ABILITY_SHELL_ARMOR:
    case ABILITY_SNIPER:
    case ABILITY_SUPER_LUCK:
        return TRUE;
    default:
        return FALSE;
    }
}

TEST("GC hit stat V23 export coverage: Battle Frontier sets in V22 and V23")
{
    u32 chunk, v22[C_COUNT] = {0}, v23[C_COUNT] = {0}, v23e1[C_COUNT] = {0}, sets = 0, holders = 0, strikers[3] = {0}, maxSize = 0;
    u32 e1Sets = 0, e1Changed = 0;
    struct Pokemon *mons = AllocZeroed(2 * sizeof(struct Pokemon));
    for (chunk = 0; chunk < (NUM_FRONTIER_MONS + COVERAGE_CHUNK - 1) / COVERAGE_CHUNK; chunk++)
        PARAMETRIZE_LABEL("%d", chunk) {}
    chunk = gFunctionTestRunnerState->runParameter;
    for (u32 set = chunk * COVERAGE_CHUNK; set < (chunk + 1) * COVERAGE_CHUNK && set < NUM_FRONTIER_MONS; set++)
    {
        u32 a[C_COUNT] = {0}, b[C_COUNT] = {0}, c[C_COUNT] = {0}, sizeA = 0, sizeB = 0, sizeC = 0;
        u16 whyA, whyB, whyC;
        CreateFacilityMon(&gBattleFrontierMons[set], 50, 31, 0x12345678, 0, &mons[0]);
        MakeMon(&mons[1], ABILITY_NONE, ITEM_NONE, MOVE_TACKLE);
        const u16 item = gBattleFrontierMons[set].heldItem;
        sets++;
        Measure(mons, V22, a, &whyA, &sizeA);
        FrontierGcBattle_TestSetExportGeneration(FGC_EXPORT_GENERATION_BASE);
        Measure(mons, V23, b, &whyB, &sizeB);
        FrontierGcBattle_TestSetExportGeneration(0);
        Measure(mons, V23, c, &whyC, &sizeC);
        if (HasE1Element(&mons[0]))
        {
            e1Sets++;
            e1Changed += memcmp(b, c, sizeof(b)) != 0 || sizeB != sizeC;
        }
        else
        {
            EXPECT_EQ(memcmp(b, c, sizeof(b)), 0);  // E1 changes only the sets that have an E1 element
            EXPECT_EQ(sizeB, sizeC);
            EXPECT_EQ(whyB, whyC);
        }
        const struct Gate *g = GateOf(GetMonAbility(&mons[0]));
        for (u32 i = 0; i < 3; i++)
            strikers[i] += Expected(g, i, BATTLE_FORMAT_SINGLE, R_FOE_LEAD);  // sets that turn such a holder's battle off
        for (u32 i = 0; i < C_COUNT; i++)
            v22[i] += a[i], v23[i] += b[i], v23e1[i] += c[i];
        maxSize = sizeB > maxSize ? sizeB : maxSize;
        if (item == ITEM_WEAKNESS_POLICY || item == ITEM_KEE_BERRY || item == ITEM_MARANGA_BERRY)
        {
            holders++;
            Test_MgbaPrintf("HS23SET set=%d item=%d species=%d ability=%d v22=%d/%d/%d/%d v23=%d/%d/%d/%d why=%d bytes=%d/%d", set,
                            item, gBattleFrontierMons[set].species, GetMonAbility(&mons[0]), a[0], a[1], a[2], a[3], b[0], b[1],
                            b[2], b[3], whyB, sizeA, sizeB);
        }
        else
        {
            EXPECT_EQ(memcmp(a, b, sizeof(a)), 0);  // no other set changes
            EXPECT_EQ(sizeA, sizeB);
        }
    }
    Free(mons);
    Test_MgbaPrintf("COVER23 chunk=%d sets=%d v22=%d/%d/%d/%d v23=%d/%d/%d/%d holders=%d strikers=%d/%d/%d maxBytes=%d", chunk,
                    sets, v22[0], v22[1], v22[2], v22[3], v23[0], v23[1], v23[2], v23[3], holders, strikers[0], strikers[1],
                    strikers[2], maxSize);
    Test_MgbaPrintf("COVER23E1 chunk=%d sets=%d v23e1=%d/%d/%d/%d e1sets=%d e1changed=%d", chunk, sets, v23e1[0], v23e1[1],
                    v23e1[2], v23e1[3], e1Sets, e1Changed);
}
