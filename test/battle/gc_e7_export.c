#include "global.h"
#include "test/test.h"
#include "pokemon.h"
#include "data.h"
#include "move.h"
#include "item.h"
#include "battle_main.h"
#include "constants/items.h"
#include "frontier_gc_battle.h"
#include "malloc.h"

// M4-B1d-b (gba-gc-extension docs/b1d-e7-design.md 7 and 14): what the
// exporter sends for the eight E7 elements at request V24 and generation 3,
// that every older version and generation keeps what it sent, and the gate.
// gc_e7_reference.c holds what this build's battles do (the Expansion side);
// gc_e7_native.c runs the exported requests on the GC core; gc_e7_coverage.c
// counts the 2,040 sets and checks the old output.
//   Taunt   -> BEFF_LIMIT(TAUNT, -1, 4)      Encore  -> BEFF_LIMIT(ENCORE, -1, 4)
//   Disable -> BEFF_LIMIT(DISABLE, 0, 4)     Torment -> BEFF_LIMIT(TORMENT, 0, 0)
//   Choice Band / Specs / Scarf, Assault Vest -> MODIFIER(150) + MOVE_LIMIT

#define V23 BATTLE_APP_VERSION_HIT_STAT_ITEMS
#define V24 BATTLE_APP_VERSION_ACTION_LIMITS
#define GEN2 FGC_EXPORT_GENERATION_E1
#define GEN3 FGC_EXPORT_GENERATION_E7

static void MakeMon(struct Pokemon *mon, u16 species, u8 num, u16 item, u16 m1, u16 m2, u16 m3, u16 m4)
{
    const u16 moves[MAX_MON_MOVES] = {m1, m2, m3, m4};
    CreateMonWithIVs(mon, species, 50, 0x4D0000 + species, OTID_STRUCT_PLAYER_ID, 31);
    for (u32 i = 0; i < MAX_MON_MOVES; i++)
        SetMonMoveSlot(mon, moves[i], i);
    SetMonData(mon, MON_DATA_HELD_ITEM, &item);
    SetMonData(mon, MON_DATA_ABILITY_NUM, &num);
}

// Snorlax with Immunity (slot 0), which every GC request runs.
static void Snorlax(struct Pokemon *mon, u16 item, u16 m1, u16 m2, u16 m3, u16 m4)
{
    MakeMon(mon, SPECIES_SNORLAX, 0, item, m1, m2, m3, m4);
}

static bool32 FindAbility(u16 ability, u16 *species, u8 *num)
{
    for (u32 s = 1; s < NUM_SPECIES; s++)
    {
        if (!IsSpeciesEnabled(s) || gSpeciesInfo[s].isMegaEvolution || gSpeciesInfo[s].isGigantamax
         || gSpeciesInfo[s].isTeraForm || gSpeciesInfo[s].isPrimalReversion || gSpeciesInfo[s].isUltraBurst)
            continue;
        for (u32 n = 0; n < NUM_ABILITY_SLOTS; n++)
        {
            if (gSpeciesInfo[s].abilities[n] == ability)
            {
                *species = s;
                *num = n;
                return TRUE;
            }
        }
    }
    return FALSE;
}

static void Export(struct FrontierGcExportResult *r, struct Pokemon *mons, u8 count, u8 format, u8 roster,
                   u8 generation, bool8 strictItems, bool8 strictAll)
{
    const struct FrontierGcExportTest t = {
        .roster = roster, .format = format, .count = count, .strictItems = strictItems, .strictAll = strictAll,
        .mons = mons,
    };
    FrontierGcBattle_TestSetExportGeneration(generation);
    FrontierGcBattle_TestExport(&t, r);
    FrontierGcBattle_TestSetExportGeneration(0);
}

static bool32 IsLimit(const BattleMove *m, u8 kind, s8 unacted, u8 turns)
{
    return m->unsupported == 0 && m->category == BCAT_STATUS && m->effect_count == 1
        && m->effects[0].kind == BEFF_LIMIT && m->effects[0].who == BWHO_TARGET && m->effects[0].chance == 0
        && m->effects[0].arg0 == kind && m->effects[0].arg1 == unacted && m->effects[0].arg2 == turns
        && m->effects[0].flags == 0 && (m->target & BTARGET_CLASS_MASK) == BTARGET_SINGLE;
}

// ------------------------------------------------------------------ moves

TEST("GC E7 export: Taunt, Encore, Disable and Torment are BEFF_LIMIT at V24, generation 3")
{
    struct FrontierGcExportResult r;
    struct Pokemon *mons = AllocZeroed(2 * sizeof(struct Pokemon));
    Snorlax(&mons[0], ITEM_NONE, MOVE_TAUNT, MOVE_ENCORE, MOVE_DISABLE, MOVE_TORMENT);
    Snorlax(&mons[1], ITEM_NONE, MOVE_TACKLE, MOVE_NONE, MOVE_NONE, MOVE_NONE);
    Export(&r, mons, 1, BATTLE_FORMAT_SINGLE, V24, 0, FALSE, TRUE);
    EXPECT(r.built && r.request != NULL);
    EXPECT_EQ(r.e7State, FGC_E7_SENT);
    if (r.request != NULL)
    {
        const BattleMove *m = r.request->player[0].mon.moves;
        EXPECT(IsLimit(&m[0], BLIMIT_TAUNT, -1, 4));
        EXPECT(IsLimit(&m[1], BLIMIT_ENCORE, -1, 4));
        EXPECT(IsLimit(&m[2], BLIMIT_DISABLE, 0, 4));
        EXPECT(IsLimit(&m[3], BLIMIT_TORMENT, 0, 0));
        // Encore is itself encore-banned (IsMoveEncoreBanned): bit 7, only with an Encore in the battle.
        EXPECT(m[1].move_flags & BMF_NO_ENCORE);
        EXPECT(!(m[0].move_flags & BMF_NO_ENCORE) && !(m[2].move_flags & BMF_NO_ENCORE) && !(m[3].move_flags & BMF_NO_ENCORE));
        EXPECT_EQ(r.request->version, V24);
    }
    TRY_FREE_AND_SET_NULL(r.request);
    Free(mons);
}

TEST("GC E7 export: the four moves stay unsupported before V24 and before generation 3")
{
    static const u8 cases[][2] = {{V23, 0}, {V23, GEN3}, {V24, GEN2}, {V24, FGC_EXPORT_GENERATION_BASE}};
    struct Pokemon *mons = AllocZeroed(2 * sizeof(struct Pokemon));
    Snorlax(&mons[0], ITEM_NONE, MOVE_TAUNT, MOVE_ENCORE, MOVE_DISABLE, MOVE_TORMENT);
    Snorlax(&mons[1], ITEM_NONE, MOVE_TACKLE, MOVE_NONE, MOVE_NONE, MOVE_NONE);
    for (u32 c = 0; c < ARRAY_COUNT(cases); c++)
    {
        struct FrontierGcExportResult r;
        Export(&r, mons, 1, BATTLE_FORMAT_SINGLE, cases[c][0], cases[c][1], FALSE, FALSE);
        EXPECT_EQ(r.e7State, FGC_E7_NONE);
        // Every move unsupported: the lead has no move the GC runs.
        EXPECT(!r.built);
        TRY_FREE_AND_SET_NULL(r.request);
        for (u32 m = 0; m < MAX_MON_MOVES; m++)
        {
            BattleMove out;
            FrontierGcBattle_TestSetExportGeneration(cases[c][1]);
            FrontierGcBattle_TestResolveMonMove(cases[c][0], BATTLE_FORMAT_SINGLE, &mons[0],
                                                GetMonData(&mons[0], MON_DATA_MOVE1 + m), &out);
            FrontierGcBattle_TestSetExportGeneration(0);
            EXPECT_EQ(out.unsupported, UNSUP_EFFECT);
        }
    }
    Free(mons);
}

// ------------------------------------------------------------------ items

TEST("GC E7 export: Choice Band, Specs, Scarf and Assault Vest are their two records at V24")
{
    static const u16 items[] = {ITEM_CHOICE_BAND, ITEM_CHOICE_SPECS, ITEM_CHOICE_SCARF, ITEM_ASSAULT_VEST};
    static const u8 stages[] = {
        BATTLE_MODIFIER_STAGE(BMOD_ATTACK, BCAT_PHYSICAL), BATTLE_MODIFIER_STAGE(BMOD_ATTACK, BCAT_SPECIAL),
        BATTLE_MODIFIER_STAGE(BMOD_SPEED, 0), BATTLE_MODIFIER_STAGE(BMOD_DEFENSE, BCAT_SPECIAL) | BMODF_DEFENDER,
    };
    struct Pokemon *mons = AllocZeroed(2 * sizeof(struct Pokemon));
    for (u32 i = 0; i < ARRAY_COUNT(items); i++)
    {
        struct FrontierGcExportResult r;
        Snorlax(&mons[0], items[i], MOVE_TACKLE, MOVE_NONE, MOVE_NONE, MOVE_NONE);
        Snorlax(&mons[1], ITEM_NONE, MOVE_TACKLE, MOVE_NONE, MOVE_NONE, MOVE_NONE);
        Export(&r, mons, 1, BATTLE_FORMAT_SINGLE, V24, 0, TRUE, TRUE);
        EXPECT(r.built && r.request != NULL);
        EXPECT_EQ(r.itemState, FGC_ITEMS_SIMULATED);
        EXPECT_EQ(r.e7State, FGC_E7_SENT);
        if (r.request != NULL)
        {
            const BattleItem *it = &r.request->player[0].mon.item;
            EXPECT_EQ(it->cls, BICLASS_RECORDS);
            EXPECT_EQ(it->source, items[i]);
            EXPECT_EQ(it->count, 2);
            EXPECT_EQ(it->records[0].kind, BITEM_MODIFIER);
            EXPECT_EQ(it->records[0].mod.stage, stages[i]);
            EXPECT_EQ(it->records[0].mod.percent, 150);
            EXPECT_EQ(it->records[0].mod.pred[0].kind, 0);
            EXPECT_EQ(it->records[0].mod.pred[1].kind, 0);
            EXPECT_EQ(it->records[1].kind, BITEM_MOVE_LIMIT);
            EXPECT_EQ(it->records[1].arg0, items[i] == ITEM_ASSAULT_VEST ? BIML_NO_STATUS_MOVES : BIML_CHOICE_LOCK);
            // No Encore in the battle: no move gets bit 7.
            EXPECT(!(r.request->player[0].mon.moves[0].move_flags & BMF_NO_ENCORE));
        }
        TRY_FREE_AND_SET_NULL(r.request);
        // V23 (any generation) and V24 at generation 2: not simulated, so every item is off
        // (strict items: refused).
        Export(&r, mons, 1, BATTLE_FORMAT_SINGLE, V23, 0, FALSE, FALSE);
        EXPECT(r.built);
        EXPECT_EQ(r.itemState, FGC_ITEMS_OFF_ITEM);
        EXPECT_EQ(r.itemReason, items[i]);
        TRY_FREE_AND_SET_NULL(r.request);
        Export(&r, mons, 1, BATTLE_FORMAT_SINGLE, V24, GEN2, TRUE, FALSE);
        EXPECT(!r.built);
        EXPECT_EQ(r.itemState, FGC_ITEMS_OFF_ITEM);
        TRY_FREE_AND_SET_NULL(r.request);
    }
    Free(mons);
}

// --------------------------------------------------------------- the gate

// One gate element on the foe's bench, against a Taunt user that holds a Choice Scarf.
struct GateCase { u16 ability, move, item; u8 state; };
static const struct GateCase sGateCases[] = {
    {ABILITY_OBLIVIOUS, 0, 0, FGC_E7_OFF_ABILITY},
    {ABILITY_AROMA_VEIL, 0, 0, FGC_E7_OFF_ABILITY},
    {ABILITY_MAGIC_BOUNCE, 0, 0, FGC_E7_OFF_ABILITY},
    {ABILITY_PRANKSTER, 0, 0, FGC_E7_OFF_ABILITY},
    {ABILITY_CURSED_BODY, 0, 0, FGC_E7_OFF_ABILITY},
    {ABILITY_GORILLA_TACTICS, 0, 0, FGC_E7_OFF_ABILITY},
    {ABILITY_DANCER, 0, 0, FGC_E7_OFF_ABILITY},
    {ABILITY_PRESSURE, 0, 0, FGC_E7_OFF_ABILITY},
    {ABILITY_TRACE, 0, 0, FGC_E7_OFF_ABILITY},
    {0, MOVE_TRICK, 0, FGC_E7_OFF_MOVE},
    {0, MOVE_SWITCHEROO, 0, FGC_E7_OFF_MOVE},
    {0, MOVE_KNOCK_OFF, 0, FGC_E7_OFF_MOVE},
    {0, MOVE_THIEF, 0, FGC_E7_OFF_MOVE},
    {0, MOVE_COVET, 0, FGC_E7_OFF_MOVE},
    {0, MOVE_MAGIC_ROOM, 0, FGC_E7_OFF_MOVE},
    {0, MOVE_EMBARGO, 0, FGC_E7_OFF_MOVE},
    {0, MOVE_MAGIC_COAT, 0, FGC_E7_OFF_MOVE},
    {0, MOVE_SLEEP_TALK, 0, FGC_E7_OFF_MOVE},
    {0, MOVE_METRONOME, 0, FGC_E7_OFF_MOVE},
    {0, MOVE_MIRROR_MOVE, 0, FGC_E7_OFF_MOVE},
    {0, MOVE_COPYCAT, 0, FGC_E7_OFF_MOVE},
    {0, MOVE_INSTRUCT, 0, FGC_E7_OFF_MOVE},
    {0, MOVE_SUCKER_PUNCH, 0, FGC_E7_OFF_MOVE},
    {0, MOVE_SPITE, 0, FGC_E7_OFF_MOVE},
    {0, MOVE_SKILL_SWAP, 0, FGC_E7_OFF_MOVE},
    {0, MOVE_TRANSFORM, 0, FGC_E7_OFF_MOVE},
    {0, 0, ITEM_MENTAL_HERB, FGC_E7_OFF_ITEM},
};

TEST("GC E7 export: a gate element anywhere in the battle keeps every E7 element as before")
{
    u32 i;
    struct Pokemon *mons = AllocZeroed(4 * sizeof(struct Pokemon));
    for (i = 0; i < ARRAY_COUNT(sGateCases); i++)
        PARAMETRIZE_LABEL("%d", i) {}
    i = gFunctionTestRunnerState->runParameter;
    const struct GateCase *g = &sGateCases[i];
    struct FrontierGcExportResult r;
    Snorlax(&mons[0], ITEM_CHOICE_SCARF, MOVE_TACKLE, MOVE_TAUNT, MOVE_NONE, MOVE_NONE);
    Snorlax(&mons[1], ITEM_NONE, MOVE_TACKLE, MOVE_NONE, MOVE_NONE, MOVE_NONE);
    Snorlax(&mons[2], ITEM_NONE, MOVE_TACKLE, MOVE_NONE, MOVE_NONE, MOVE_NONE);
    if (g->ability)
    {
        u16 species = SPECIES_WOBBUFFET;
        u8 num = 0;
        ASSUME(FindAbility(g->ability, &species, &num));
        MakeMon(&mons[3], species, num, ITEM_NONE, MOVE_TACKLE, MOVE_NONE, MOVE_NONE, MOVE_NONE);
        ASSUME(GetMonAbility(&mons[3]) == g->ability);
    }
    else
    {
        Snorlax(&mons[3], g->item, MOVE_TACKLE, g->move, MOVE_NONE, MOVE_NONE);
    }
    // Without the element: sent.
    {
        struct Pokemon plain;
        plain = mons[3];
        Snorlax(&mons[3], ITEM_NONE, MOVE_TACKLE, MOVE_NONE, MOVE_NONE, MOVE_NONE);
        Export(&r, mons, 2, BATTLE_FORMAT_SINGLE, V24, 0, FALSE, FALSE);
        EXPECT_EQ(r.e7State, FGC_E7_SENT);
        TRY_FREE_AND_SET_NULL(r.request);
        mons[3] = plain;
    }
    Export(&r, mons, 2, BATTLE_FORMAT_SINGLE, V24, 0, FALSE, FALSE);
    EXPECT_EQ(r.e7State, g->state);
    EXPECT_EQ(r.e7GateBy, g->ability ? g->ability : g->move ? g->move : g->item);
    EXPECT(r.built && r.request != NULL);
    if (r.request != NULL)
    {
        const BattleEntry *e = &r.request->player[0];
        EXPECT_EQ(e->mon.moves[1].unsupported, UNSUP_EFFECT);  // Taunt as at generation 2
        EXPECT_EQ(e->mon.item.cls, BICLASS_UNSUPPORTED);         // the Scarf too
        EXPECT_NE(r.itemState, FGC_ITEMS_SIMULATED);             // so every item is off
        for (u32 side = 0; side < 2; side++)
            for (u32 k = 0; k < 2; k++)
                for (u32 m = 0; m < MAX_MON_MOVES; m++)
                    EXPECT(!((side ? r.request->opponent : r.request->player)[k].mon.moves[m].move_flags & BMF_NO_ENCORE));
    }
    TRY_FREE_AND_SET_NULL(r.request);
    // Strict items: refused (the Scarf is not simulated then).
    Export(&r, mons, 2, BATTLE_FORMAT_SINGLE, V24, 0, TRUE, FALSE);
    EXPECT(!r.built);
    TRY_FREE_AND_SET_NULL(r.request);
    Free(mons);
}

TEST("GC E7 export: Rotation keeps every E7 element as before")
{
    struct FrontierGcExportResult r;
    struct Pokemon *mons = AllocZeroed(6 * sizeof(struct Pokemon));
    for (u32 i = 0; i < 6; i++)
        Snorlax(&mons[i], ITEM_NONE, MOVE_TACKLE, MOVE_NONE, MOVE_NONE, MOVE_NONE);
    Snorlax(&mons[0], ITEM_CHOICE_BAND, MOVE_TACKLE, MOVE_TAUNT, MOVE_ENCORE, MOVE_NONE);
    Export(&r, mons, 3, BATTLE_FORMAT_ROTATION, V24, 0, FALSE, FALSE);
    EXPECT_EQ(r.e7State, FGC_E7_OFF_ROTATION);
    EXPECT(r.built && r.request != NULL);
    if (r.request != NULL)
    {
        EXPECT_EQ(r.request->player[0].mon.moves[1].unsupported, UNSUP_EFFECT);
        EXPECT_EQ(r.request->player[0].mon.moves[2].unsupported, UNSUP_EFFECT);
        EXPECT_EQ(r.request->player[0].mon.item.cls, BICLASS_UNSUPPORTED);
        EXPECT_EQ(r.itemState, FGC_ITEMS_OFF_ITEM);
    }
    TRY_FREE_AND_SET_NULL(r.request);
    Export(&r, mons, 3, BATTLE_FORMAT_ROTATION, V24, 0, TRUE, FALSE);
    EXPECT(!r.built);  // strict items
    TRY_FREE_AND_SET_NULL(r.request);
    // Doubles and Triples send them.
    for (u8 f = BATTLE_FORMAT_DOUBLE; f <= BATTLE_FORMAT_TRIPLE; f++)
    {
        Export(&r, mons, 3, f, V24, 0, FALSE, FALSE);
        EXPECT_EQ(r.e7State, FGC_E7_SENT);
        TRY_FREE_AND_SET_NULL(r.request);
    }
    Free(mons);
}

TEST("GC E7 export: a Pokemon left with only E7 moves behind a closed gate refuses the battle")
{
    struct FrontierGcExportResult r;
    struct Pokemon *mons = AllocZeroed(2 * sizeof(struct Pokemon));
    Snorlax(&mons[0], ITEM_NONE, MOVE_TAUNT, MOVE_NONE, MOVE_NONE, MOVE_NONE);
    Snorlax(&mons[1], ITEM_MENTAL_HERB, MOVE_TACKLE, MOVE_NONE, MOVE_NONE, MOVE_NONE);
    Export(&r, mons, 1, BATTLE_FORMAT_SINGLE, V24, 0, FALSE, FALSE);
    EXPECT_EQ(r.e7State, FGC_E7_OFF_ITEM);
    EXPECT(!r.built);
    TRY_FREE_AND_SET_NULL(r.request);
    Free(mons);
}

// ------------------------------------------------------ compatibility (bytes)

static u32 Encode(const BattleRequest *request, u8 version, u8 *bytes, u32 capacity)
{
    BattleRequest *copy = AllocZeroed(sizeof(*copy));
    *copy = *request;
    copy->version = version;
    copy->battle_id = 0;
    const u32 n = battle_request_encode(copy, bytes, capacity);
    Free(copy);
    return n;
}

// A battle with no E7 element at V24 generation 3 (and any battle at V24 generation 2)
// is the V23 request, relabelled: the same bytes after the version byte.
TEST("GC E7 export: without an E7 element V24 is V23 relabelled")
{
    static const u16 leads[][5] = {
        {ITEM_LEFTOVERS, MOVE_TACKLE, MOVE_HIDDEN_POWER, MOVE_TRANSFORM, MOVE_PROTECT},
        {ITEM_LIFE_ORB, MOVE_SURF, MOVE_RETURN, MOVE_NONE, MOVE_NONE},
        {ITEM_CHOICE_BAND, MOVE_TACKLE, MOVE_TAUNT, MOVE_NONE, MOVE_NONE},  // generation 2 only
    };
    const u32 capacity = BATTLE_REQUEST_MAX_BYTES(PARTY_SIZE, NUMBER_OF_MON_TYPES);
    u8 *a = AllocZeroed(capacity), *b = AllocZeroed(capacity);
    struct Pokemon *mons = AllocZeroed(2 * sizeof(struct Pokemon));
    u32 compared = 0;
    for (u32 i = 0; i < ARRAY_COUNT(leads); i++)
    {
        Snorlax(&mons[0], leads[i][0], leads[i][1], leads[i][2], leads[i][3], leads[i][4]);
        Snorlax(&mons[1], ITEM_NONE, MOVE_TACKLE, MOVE_NONE, MOVE_NONE, MOVE_NONE);
        for (u32 gen = GEN2; gen <= GEN3; gen++)
        {
            struct FrontierGcExportResult r23, r24;
            if (i == 2 && gen == GEN3)
                continue;
            Export(&r23, mons, 1, BATTLE_FORMAT_SINGLE, V23, gen, FALSE, FALSE);
            Export(&r24, mons, 1, BATTLE_FORMAT_SINGLE, V24, gen, FALSE, FALSE);
            EXPECT(r23.built && r24.built && r23.request != NULL && r24.request != NULL);
            EXPECT_EQ(r24.e7State, FGC_E7_NONE);
            if (r23.request != NULL && r24.request != NULL)
            {
                const u32 na = Encode(r23.request, V23, a, capacity), nb = Encode(r24.request, V23, b, capacity);
                EXPECT(na != 0 && na == nb);
                EXPECT_EQ(memcmp(a + 1, b + 1, na - 1), 0);
                EXPECT_EQ(r23.itemState, r24.itemState);
                compared++;
            }
            TRY_FREE_AND_SET_NULL(r23.request);
            TRY_FREE_AND_SET_NULL(r24.request);
        }
    }
    EXPECT_EQ(compared, 5);
    Free(mons);
    Free(a);
    Free(b);
}
