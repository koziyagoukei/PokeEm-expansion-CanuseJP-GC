#include "global.h"
#include "test/test.h"
#include "battle_frontier.h"
#include "event_data.h"
#include "frontier_gc_battle.h"
#include "frontier_gc_rental.h"
#include "gc_extension.h"
#include "item.h"
#include "load_save.h"
#include "malloc.h"
#include "palette.h"
#include "pokemon_storage_system.h"
#include "random.h"
#include "script.h"
#include "string_util.h"
#include "task.h"
#include "constants/battle_frontier_mons.h"
#include "constants/opponents.h"

// M4-B1n (gba-gc-extension docs/b1n-rental-battle.md): the Cube Tester's
// rental battle, by the code the reception runs: FrontierGcRental_Choose's key
// rules, FrontierGcRental_Start's FrontierGcBattle_StartRental, the mode's own
// init, handleApp, onResult and finish, and FrontierGcRental_TakeOutcome.
// The 360 tests print every request; gamecube/battle/battle_b1n.c starts and
// plays each on the GC core (tools/rental-check.sh).
//   B1N_REQ id=1FPQR foe=F picks=P,Q,R built=B len=L   B1N_HEX id=.. off=O hex=..
//   B1N_REFUSAL id=.. text                             B1N_SET (the teams)
// M4-B1p (docs/b1p-rental-double.md): the same for the Double, ids 2FPQR. What
// these tests ask for is Single unless sFormat says otherwise.

#define HEX_BYTES 100
#define V26 BATTLE_APP_VERSION_RECOVERY
#define BATTLE_MONS (2 * GC_RENTAL_TEAM)
#define RENTAL_RULES (RULE_NO_GIMMICKS | RULE_NO_CRITICAL_HITS | RULE_SUPPORTED_MOVES_ONLY \
                      | RULE_STRICT_ABILITIES | RULE_STRICT_MOVES | RULE_STRICT_ITEMS)

void FrontierGcBattle_Start(void);

static void AfterStart(void)
{
    ResetTasks();  // the mode's screen is not opened
    ResetPaletteFadeControl();
    UnlockPlayerFieldControls();
}

static void AskRentalAs(u32 format, u32 p, u32 q, u32 r, u32 foe)
{
    const u8 picks[GC_RENTAL_TEAM] = {p, q, r};
    FrontierGcRental_TestSetFormat(format);
    FrontierGcRental_TestSetTeam(picks, foe);
    FrontierGcRental_SetOutcome(GC_RENTAL_NOT_STARTED);  // as FrontierGcRental_Start
    FrontierGcBattle_StartRental();
    AfterStart();
}

static void AskRental(u32 p, u32 q, u32 r, u32 foe)
{
    AskRentalAs(GC_RENTAL_SINGLE, p, q, r, foe);
}

static void PrintRequest(u32 id, const BattleRequest *request)
{
    const u32 capacity = BATTLE_REQUEST_MAX_BYTES(PARTY_SIZE, NUMBER_OF_MON_TYPES);
    u8 *bytes = AllocZeroed(capacity);
    char *hex = AllocZeroed(2 * HEX_BYTES + 1);
    const u32 length = battle_request_encode(request, bytes, capacity);
    EXPECT_GT(length, 0);
    Test_MgbaPrintf("B1N_REQ id=%d built=1 len=%d", id, length);
    for (u32 off = 0; off < length; off += HEX_BYTES)
    {
        u32 n = 0;
        for (u32 j = off; j < length && j < off + HEX_BYTES; j++)
        {
            hex[n++] = "0123456789abcdef"[bytes[j] >> 4];
            hex[n++] = "0123456789abcdef"[bytes[j] & 15];
        }
        hex[n] = '\0';
        Test_MgbaPrintf("B1N_HEX id=%d off=%d hex=%s", id, off, hex);
    }
    Free(hex);
    Free(bytes);
}

// The record sent is the Pokemon the choice screen showed.
static void ExpectSame(const PokemonRecord *sent, struct Pokemon *shown)
{
    EXPECT_EQ(sent->species, GetMonData(shown, MON_DATA_SPECIES));
    EXPECT_EQ(sent->level, GC_RENTAL_LEVEL);
    EXPECT_EQ(sent->ability, GetMonAbility(shown));
    EXPECT_EQ(sent->held_item, GetMonData(shown, MON_DATA_HELD_ITEM));
    EXPECT_EQ(sent->hp, GetMonData(shown, MON_DATA_MAX_HP));
    EXPECT_EQ(sent->max_hp, GetMonData(shown, MON_DATA_MAX_HP));
    EXPECT_EQ(sent->attack, GetMonData(shown, MON_DATA_ATK));
    EXPECT_EQ(sent->defense, GetMonData(shown, MON_DATA_DEF));
    EXPECT_EQ(sent->sp_attack, GetMonData(shown, MON_DATA_SPATK));
    EXPECT_EQ(sent->sp_defense, GetMonData(shown, MON_DATA_SPDEF));
    EXPECT_EQ(sent->speed, GetMonData(shown, MON_DATA_SPEED));
    for (u32 m = 0; m < MAX_MON_MOVES; m++)
        EXPECT_EQ(sent->moves[m], GetMonData(shown, MON_DATA_MOVE1 + m));
}

// Every ordered choice led by `lead`, against `foe`: 20 battles.
static void AllChoices(u32 format, u32 foe, u32 lead)
{
    struct Pokemon *shown = AllocZeroed(GC_RENTAL_CHOICES * sizeof(struct Pokemon));
    struct Pokemon *mons = AllocZeroed(BATTLE_MONS * sizeof(struct Pokemon));
    u32 battles = 0;
    FrontierGcRental_TestSetFormat(format);
    for (u32 i = 0; i < GC_RENTAL_CHOICES; i++)
        FrontierGcRental_TestCreateChoice(i, &shown[i]);
    for (u32 q = 0; q < GC_RENTAL_CHOICES; q++)
        for (u32 r = 0; r < GC_RENTAL_CHOICES; r++)
        {
            struct FrontierGcExportResult result;
            struct FrontierGcPendingTest pending;
            const u32 id = 10000 * (1 + format) + foe * 1000 + lead * 100 + q * 10 + r;
            const u32 picks[GC_RENTAL_TEAM] = {lead, q, r};
            if (q == lead || r == lead || r == q)
                continue;
            AskRentalAs(format, lead, q, r, foe);
            FrontierGcBattle_TestExportPending(&result, &pending, mons);
            if (!result.built || result.request == NULL)
            {
                Test_MgbaPrintf("B1N_REQ id=%d built=0 len=0", id);
                if (result.refusal != NULL)
                    Test_MgbaPrintf("B1N_REFUSAL id=%d %S", id, result.refusal);
                continue;  // counted below
            }
            EXPECT_EQ(pending.appVersion, V26);
            EXPECT_EQ(pending.generation, FGC_EXPORT_GENERATION_E8);
            EXPECT_EQ(result.request->version, V26);
            EXPECT_EQ(result.request->format, format == GC_RENTAL_DOUBLE ? BATTLE_FORMAT_DOUBLE : BATTLE_FORMAT_SINGLE);
            EXPECT_EQ(result.request->active_per_side, format == GC_RENTAL_DOUBLE ? 2 : 1);
            EXPECT_EQ(result.request->rules, RENTAL_RULES);
            EXPECT_EQ(result.request->reward_mode, 0);
            EXPECT_EQ(result.request->player_count, GC_RENTAL_TEAM);
            EXPECT_EQ(result.request->opponent_count, GC_RENTAL_TEAM);
            EXPECT_EQ(result.itemState, FGC_ITEMS_SIMULATED);
            EXPECT_EQ(result.e7State, FGC_E7_SENT);
            for (u32 i = 0; i < GC_RENTAL_TEAM; i++)
            {
                ExpectSame(&result.request->player[i].record, &shown[picks[i]]);
                EXPECT_EQ(result.request->opponent[i].record.species,
                          gBattleFrontierMons[FrontierGcRental_TestSet(TRUE, foe, i)].species);
                EXPECT_EQ(result.request->opponent[i].record.level, GC_RENTAL_LEVEL);
            }
            PrintRequest(id, result.request);
            TRY_FREE_AND_SET_NULL(result.request);
            battles++;
        }
    Free(mons);
    Free(shown);
    FrontierGcRental_TestSetFormat(GC_RENTAL_SINGLE);
    Test_MgbaPrintf("B1N_LEAD format=%d foe=%d lead=%d built=%d", format, foe, lead, battles);
    EXPECT_EQ(battles, 20);
}

TEST("GC rental: every choice against team A")
{
    u32 lead = 0;
    for (u32 k = 0; k < GC_RENTAL_CHOICES; k++)
        PARAMETRIZE { lead = k; }
    AllChoices(GC_RENTAL_SINGLE, 0, lead);
}

TEST("GC rental: every choice against team B")
{
    u32 lead = 0;
    for (u32 k = 0; k < GC_RENTAL_CHOICES; k++)
        PARAMETRIZE { lead = k; }
    AllChoices(GC_RENTAL_SINGLE, 1, lead);
}

TEST("GC rental: every choice against team C")
{
    u32 lead = 0;
    for (u32 k = 0; k < GC_RENTAL_CHOICES; k++)
        PARAMETRIZE { lead = k; }
    AllChoices(GC_RENTAL_SINGLE, 2, lead);
}

TEST("GC rental: every Double choice against team A")
{
    u32 lead = 0;
    for (u32 k = 0; k < GC_RENTAL_CHOICES; k++)
        PARAMETRIZE { lead = k; }
    AllChoices(GC_RENTAL_DOUBLE, 0, lead);
}

TEST("GC rental: every Double choice against team B")
{
    u32 lead = 0;
    for (u32 k = 0; k < GC_RENTAL_CHOICES; k++)
        PARAMETRIZE { lead = k; }
    AllChoices(GC_RENTAL_DOUBLE, 1, lead);
}

TEST("GC rental: every Double choice against team C")
{
    u32 lead = 0;
    for (u32 k = 0; k < GC_RENTAL_CHOICES; k++)
        PARAMETRIZE { lead = k; }
    AllChoices(GC_RENTAL_DOUBLE, 2, lead);
}

static void PrintTeams(u32 format)
{
    struct Pokemon *mon = AllocZeroed(BATTLE_MONS * sizeof(struct Pokemon));
    for (u32 k = 0; k < GC_RENTAL_CHOICES + GC_RENTAL_FOES * GC_RENTAL_TEAM; k++)
    {
        static const u16 atPartner[] = {MOVE_PAIN_SPLIT, MOVE_STRENGTH_SAP, MOVE_LEECH_SEED};
        const bool32 foe = k >= GC_RENTAL_CHOICES;
        const u32 team = foe ? (k - GC_RENTAL_CHOICES) / GC_RENTAL_TEAM : 0;
        const u32 index = foe ? (k - GC_RENTAL_CHOICES) % GC_RENTAL_TEAM : k;
        struct Pokemon *m = mon;
        FrontierGcRental_TestSetFormat(format);
        if (foe)
        {
            const u8 picks[GC_RENTAL_TEAM] = {0, 1, 2};
            FrontierGcRental_TestSetTeam(picks, team);
            FrontierGcRental_CreateBattleMon(1, index, m);
        }
        else
        {
            FrontierGcRental_TestCreateChoice(k, m);
        }
        Test_MgbaPrintf("B1N_SET format=%d foe=%d team=%d index=%d set=%d species=%d ability=%d item=%d nature=%d stats=%d,%d,%d,%d,%d,%d moves=%d,%d,%d,%d",
                        format, foe, team, index, FrontierGcRental_TestSet(foe, team, index), GetMonData(m, MON_DATA_SPECIES),
                        GetMonAbility(m), GetMonData(m, MON_DATA_HELD_ITEM), GetNature(m), GetMonData(m, MON_DATA_MAX_HP),
                        GetMonData(m, MON_DATA_ATK), GetMonData(m, MON_DATA_DEF), GetMonData(m, MON_DATA_SPATK),
                        GetMonData(m, MON_DATA_SPDEF), GetMonData(m, MON_DATA_SPEED), GetMonData(m, MON_DATA_MOVE1),
                        GetMonData(m, MON_DATA_MOVE2), GetMonData(m, MON_DATA_MOVE3), GetMonData(m, MON_DATA_MOVE4));
        EXPECT_EQ(GetMonData(m, MON_DATA_LEVEL), GC_RENTAL_LEVEL);
        EXPECT_EQ(GetNature(m), gBattleFrontierMons[FrontierGcRental_TestSet(foe, team, index)].nature);
        // In the game these can be aimed at the partner, here they cannot.
        for (u32 m = 0; m < MAX_MON_MOVES && format == GC_RENTAL_DOUBLE; m++)
            for (u32 n = 0; n < ARRAY_COUNT(atPartner); n++)
                EXPECT_NE(GetMonData(mon, MON_DATA_MOVE1 + m), atPartner[n]);
    }
    FrontierGcRental_TestSetFormat(GC_RENTAL_SINGLE);
    Free(mon);
}

TEST("GC rental: the teams, for the record")
{
    PrintTeams(GC_RENTAL_SINGLE);
}

TEST("GC rental: the Double teams, for the record: no Pain Split, Strength Sap or Leech Seed")
{
    PrintTeams(GC_RENTAL_DOUBLE);
}

TEST("GC rental: the same Pokemon whatever the RNG, which is left as it was")
{
    struct Pokemon *mons = AllocZeroed(2 * sizeof(struct Pokemon));
    for (u32 k = 0; k < GC_RENTAL_CHOICES; k++)
    {
        rng_value_t before;
        SeedRng(1);
        FrontierGcRental_TestCreateChoice(k, &mons[0]);
        SeedRng(12345 + k);
        before = gRngValue;
        FrontierGcRental_TestCreateChoice(k, &mons[1]);
        EXPECT(memcmp(&before, &gRngValue, sizeof(before)) == 0);
        EXPECT(memcmp(&mons[0], &mons[1], sizeof(struct Pokemon)) == 0);
    }
    Free(mons);
}

// ---------------------------------------------------------------- the choice

TEST("GC rental: the choice takes three different ones in order, and B takes back one")
{
    const u8 *picks = FrontierGcRental_TestPicks();
    FrontierGcRental_TestOpenChoice();
    EXPECT_EQ(FrontierGcRental_TestPickCount(), 0);
    EXPECT_EQ(FrontierGcRental_TestChoiceKey(DPAD_UP), GC_RENTAL_KEY_STAY);  // to the last one
    EXPECT_EQ(FrontierGcRental_TestChoiceKey(A_BUTTON), GC_RENTAL_KEY_STAY);
    EXPECT_EQ(picks[0], 5);
    EXPECT_EQ(FrontierGcRental_TestChoiceKey(A_BUTTON), GC_RENTAL_KEY_FAIL);  // the same one again
    EXPECT_EQ(FrontierGcRental_TestPickCount(), 1);
    FrontierGcRental_TestChoiceKey(DPAD_DOWN);  // round to the first one
    FrontierGcRental_TestChoiceKey(A_BUTTON);
    FrontierGcRental_TestChoiceKey(DPAD_DOWN);
    FrontierGcRental_TestChoiceKey(DPAD_DOWN);
    EXPECT_EQ(FrontierGcRental_TestChoiceKey(A_BUTTON), GC_RENTAL_KEY_STAY);
    EXPECT_EQ(FrontierGcRental_TestPickCount(), 3);
    EXPECT_EQ(picks[1], 0);
    EXPECT_EQ(picks[2], 2);
    // The confirmation: B back to two, another third one, then A.
    EXPECT_EQ(FrontierGcRental_TestChoiceKey(DPAD_DOWN), GC_RENTAL_KEY_STAY);
    EXPECT_EQ(FrontierGcRental_TestChoiceKey(B_BUTTON), GC_RENTAL_KEY_STAY);
    EXPECT_EQ(FrontierGcRental_TestPickCount(), 2);
    FrontierGcRental_TestChoiceKey(DPAD_DOWN);  // from the one taken back
    FrontierGcRental_TestChoiceKey(A_BUTTON);
    EXPECT_EQ(FrontierGcRental_TestPickCount(), 3);
    EXPECT_EQ(picks[0], 5);
    EXPECT_EQ(picks[1], 0);
    EXPECT_EQ(picks[2], 3);
    EXPECT_EQ(FrontierGcRental_TestChoiceKey(A_BUTTON), GC_RENTAL_KEY_CONFIRMED);
    // All the way back, then out.
    EXPECT_EQ(FrontierGcRental_TestChoiceKey(B_BUTTON), GC_RENTAL_KEY_STAY);
    EXPECT_EQ(FrontierGcRental_TestChoiceKey(B_BUTTON), GC_RENTAL_KEY_STAY);
    EXPECT_EQ(FrontierGcRental_TestChoiceKey(B_BUTTON), GC_RENTAL_KEY_STAY);
    EXPECT_EQ(FrontierGcRental_TestPickCount(), 0);
    EXPECT_EQ(FrontierGcRental_TestChoiceKey(B_BUTTON), GC_RENTAL_KEY_LEFT);
    // Opened again: nothing of before.
    FrontierGcRental_TestChoiceKey(A_BUTTON);
    FrontierGcRental_TestOpenChoice();
    EXPECT_EQ(FrontierGcRental_TestPickCount(), 0);
    EXPECT_EQ(picks[0], 0);
    EXPECT_EQ(FrontierGcRental_TakeOutcome(), GC_RENTAL_NONE);
}

// --------------------------------------------------------------- the outcome

static EWRAM_DATA u32 sFormat = GC_RENTAL_SINGLE;  // of PlayOutcome

// The first state of the battle, as the GC sends it (V9 and later).
static u16 SendState(const struct GcModeHandler *mode, u8 phase, u8 outcome)
{
    const u32 active = sFormat == GC_RENTAL_DOUBLE ? 2 : 1;
    BattleRosterState *s = AllocZeroed(sizeof(*s));
    u8 *bytes = AllocZeroed(BATTLE_VOLATILE_STATE_BYTES);
    u8 out[16];
    u16 outLength = 0, status;
    u32 length;
    s->field_state.phase = phase;
    s->field_state.turn = 1;
    s->field_state.outcome = outcome;
    s->field_state.token = 1;
    for (u32 side = 0; side < 2; side++)
        for (u32 pos = 0; pos < BATTLE_FIELD_SLOTS; pos++)
            s->field_state.field[side][pos] = (BattleFieldMon){
                pos < active ? GC_EXTRA_SLOT_BASE + side * GC_RENTAL_TEAM + pos : BATTLE_SLOT_NONE, pos < active ? 100 : 0, pos < active ? 100 : 0};
    for (u32 i = 0; i < BATTLE_MAX_PER_SIDE; i++)
        s->player[i] = (BattleFieldMon){i < GC_RENTAL_TEAM ? GC_EXTRA_SLOT_BASE + i : BATTLE_SLOT_NONE,
                                        i < GC_RENTAL_TEAM ? 100 : 0, i < GC_RENTAL_TEAM ? 100 : 0};
    length = battle_volatile_state_encode(s, bytes);
    status = mode->handleApp(BATTLE_OP_STATE_ROSTER, bytes, length, out, &outLength);
    Free(bytes);
    Free(s);
    return status;
}

static u16 SendResult(const struct GcModeHandler *mode, u32 battleId, u8 outcome)
{
    BattleResult *r = AllocZeroed(sizeof(*r));
    u8 *bytes = AllocZeroed(128);
    u16 status;
    r->outcome = outcome;
    r->turns = 5;
    r->player_count = r->opponent_count = GC_RENTAL_TEAM;
    r->battle_id = battleId;
    for (u32 i = 0; i < GC_RENTAL_TEAM; i++)
        r->player[i].slot = GC_EXTRA_SLOT_BASE + i;
    status = mode->onResult(BATTLE_RESULT_VERSION, bytes, battle_result_encode(r, bytes));
    Free(bytes);
    Free(r);
    return status;
}

// The mode's init, `state` and `result` as they come, finish, free: what the
// reception is then told, once. result 0: none arrives.
static u32 PlayOutcome(bool32 state, u8 stateOutcome, u8 result)
{
    const struct GcModeHandler *mode;
    const u8 *reason = NULL;
    bool8 changed = FALSE;
    u32 told;
    AskRentalAs(sFormat, 1, 0, 2, 0);
    mode = FrontierGcBattle_TestMode();
    EXPECT(mode->init(&reason));
    if (state)
        EXPECT_EQ(SendState(mode, stateOutcome ? BPHASE_ENDED : BPHASE_CHOOSE, stateOutcome), APP_OK);
    if (result)
    {
        EXPECT_EQ(SendResult(mode, FrontierGcBattle_TestBattleId() + 1, OUTCOME_LOSE), RESULT_REJECTED);  // of another battle
        EXPECT_EQ(SendResult(mode, FrontierGcBattle_TestBattleId(), result), RESULT_ACCEPTED);
    }
    mode->finish(&changed);
    EXPECT_EQ(changed, FALSE);
    mode->free();
    GcExtension_SetExtraMons(NULL, 0);
    told = FrontierGcRental_TakeOutcome();
    EXPECT_EQ(FrontierGcRental_TakeOutcome(), GC_RENTAL_NONE);
    EXPECT_EQ(FrontierGcRental_TestPickCount(), 0);
    return told;
}

static void SevenOutcomes(void)
{
    EXPECT_EQ(PlayOutcome(TRUE, OUTCOME_NONE, OUTCOME_WIN), GC_RENTAL_WIN);
    EXPECT_EQ(PlayOutcome(TRUE, OUTCOME_NONE, OUTCOME_LOSE), GC_RENTAL_LOSE);
    EXPECT_EQ(PlayOutcome(TRUE, OUTCOME_NONE, OUTCOME_DRAW), GC_RENTAL_DRAW);
    EXPECT_EQ(PlayOutcome(TRUE, OUTCOME_NONE, OUTCOME_CANCELLED), GC_RENTAL_CANCELLED);
    EXPECT_EQ(PlayOutcome(TRUE, OUTCOME_NONE, 0), GC_RENTAL_NO_RESULT);              // the link was lost for good
    EXPECT_EQ(PlayOutcome(TRUE, OUTCOME_WIN, 0), GC_RENTAL_NO_RESULT);               // the end was shown, no result came
    EXPECT_EQ(PlayOutcome(FALSE, OUTCOME_NONE, 0), GC_RENTAL_NOT_STARTED);           // left while waiting, other version
    EXPECT_EQ(PlayOutcome(TRUE, OUTCOME_UNSUPPORTED, 0), GC_RENTAL_NOT_STARTED);     // refused by the GameCube
    EXPECT_EQ(PlayOutcome(TRUE, OUTCOME_UNSUPPORTED, OUTCOME_UNSUPPORTED), GC_RENTAL_NOT_STARTED);
}

TEST("GC rental: the seven outcomes are told apart, each once")
{
    SevenOutcomes();
}

TEST("GC rental: the seven outcomes of a Double are told apart, each once, and the next battle is Single again")
{
    struct FrontierGcExportResult result;
    struct FrontierGcPendingTest pending;
    struct Pokemon *mons = AllocZeroed(BATTLE_MONS * sizeof(struct Pokemon));
    const u8 picks[GC_RENTAL_TEAM] = {0, 1, 2};
    sFormat = GC_RENTAL_DOUBLE;
    SevenOutcomes();
    sFormat = GC_RENTAL_SINGLE;
    // No format is asked for here: what TakeOutcome left.
    EXPECT(!FrontierGcRental_IsDouble());
    FrontierGcRental_TestSetTeam(picks, 0);
    FrontierGcBattle_StartRental();
    AfterStart();
    FrontierGcBattle_TestExportPending(&result, &pending, mons);
    EXPECT(result.built && result.request != NULL);
    EXPECT_EQ(result.request->format, BATTLE_FORMAT_SINGLE);
    EXPECT_EQ(result.request->player[0].record.species, SPECIES_TALONFLAME);
    TRY_FREE_AND_SET_NULL(result.request);
    Free(mons);
    FrontierGcRental_TakeOutcome();
}

TEST("GC rental: a late result of the battle before is refused, and nothing of it stays")
{
    const struct GcModeHandler *mode;
    const u8 *reason = NULL;
    bool8 changed;
    u32 first, second;
    AskRental(0, 1, 2, 0);
    mode = FrontierGcBattle_TestMode();
    EXPECT(mode->init(&reason));
    first = FrontierGcBattle_TestBattleId();
    EXPECT_EQ(SendResult(mode, first, OUTCOME_WIN), RESULT_ACCEPTED);
    mode->finish(&changed);
    mode->free();
    EXPECT_EQ(FrontierGcRental_TakeOutcome(), GC_RENTAL_WIN);

    AskRental(5, 4, 3, 1);
    mode = FrontierGcBattle_TestMode();
    EXPECT(mode->init(&reason));
    second = FrontierGcBattle_TestBattleId();
    EXPECT_NE(first, second);
    EXPECT_EQ(SendState(mode, BPHASE_CHOOSE, OUTCOME_NONE), APP_OK);
    EXPECT_EQ(SendResult(mode, first, OUTCOME_WIN), RESULT_REJECTED);
    mode->finish(&changed);
    mode->free();
    GcExtension_SetExtraMons(NULL, 0);
    EXPECT_EQ(FrontierGcRental_TakeOutcome(), GC_RENTAL_NO_RESULT);
}

// -------------------------------------------------------------- the refusals

// One thing the strict battle cannot take, in the place of one rental's.
enum { MIX_NONE, MIX_MOVE, MIX_ABILITY, MIX_ITEM, MIX_E7_ITEM, MIX_E7_MOVE, MIX_E7_ABILITY };

static const struct { u8 what; bool8 foe; } sMixes[] = {
    {MIX_NONE, FALSE}, {MIX_NONE, TRUE},
    {MIX_MOVE, FALSE}, {MIX_MOVE, TRUE},
    {MIX_ABILITY, FALSE}, {MIX_ABILITY, TRUE},
    {MIX_ITEM, FALSE}, {MIX_ITEM, TRUE},
    {MIX_E7_ITEM, FALSE}, {MIX_E7_ITEM, TRUE},
    {MIX_E7_MOVE, FALSE}, {MIX_E7_MOVE, TRUE},
    {MIX_E7_ABILITY, FALSE}, {MIX_E7_ABILITY, TRUE},
};

static void RefuseOne(u32 format, u32 i)
{
    static const u8 abilityText[] = _("{ENG}Strict: ability not simulated"), moveText[] = _("{ENG}Strict: move not simulated"),
                    itemText[] = _("{ENG}Strict items");
    struct Pokemon *mons = AllocZeroed(BATTLE_MONS * sizeof(struct Pokemon));
    const u8 *reason = NULL;
    bool32 built;
    AskRentalAs(format, 1, 0, 3, 0);  // team A knows Taunt, so the E7 gate matters
    for (u32 side = 0; side < 2; side++)
        for (u32 k = 0; k < GC_RENTAL_TEAM; k++)
            FrontierGcRental_CreateBattleMon(side, k, &mons[side * GC_RENTAL_TEAM + k]);
    {
        struct Pokemon *mon = &mons[sMixes[i].foe ? 2 * GC_RENTAL_TEAM - 1 : GC_RENTAL_TEAM - 1];
        u16 item = ITEM_QUICK_CLAW, herb = ITEM_MENTAL_HERB;
        switch (sMixes[i].what)
        {
        case MIX_MOVE:
            SetMonMoveSlot(mon, MOVE_METRONOME, 3);
            break;
        case MIX_ABILITY:     // Blissey's Natural Cure: only the ability is not simulated
        case MIX_E7_ABILITY:  // Ditto's Imposter also closes the E7 gate, so Taunt is found first
            {
                const bool32 ditto = sMixes[i].what == MIX_E7_ABILITY;
                u16 none = ITEM_NONE;
                u8 slot = ditto ? 2 : 0;
                CreateMonWithIVs(mon, ditto ? SPECIES_DITTO : SPECIES_BLISSEY, GC_RENTAL_LEVEL, 0x4D0000, OTID_STRUCT_PLAYER_ID, 31);
                SetMonData(mon, MON_DATA_ABILITY_NUM, &slot);
                SetMonMoveSlot(mon, MOVE_TACKLE, 0);
                for (u32 m = 1; m < MAX_MON_MOVES; m++)
                    SetMonMoveSlot(mon, MOVE_NONE, m);
                SetMonData(mon, MON_DATA_HELD_ITEM, &none);
                EXPECT_EQ(GetMonAbility(mon), ditto ? ABILITY_IMPOSTER : ABILITY_NATURAL_CURE);
            }
            break;
        case MIX_ITEM:
            SetMonData(mon, MON_DATA_HELD_ITEM, &item);
            break;
        case MIX_E7_ITEM:
            SetMonData(mon, MON_DATA_HELD_ITEM, &herb);
            break;
        case MIX_E7_MOVE:
            SetMonMoveSlot(mon, MOVE_SUCKER_PUNCH, 3);
            break;
        }
    }
    built = FrontierGcBattle_TestRentalRefusal(mons, &reason);
    Test_MgbaPrintf("B1N_MIX format=%d what=%d foe=%d built=%d", format, sMixes[i].what, sMixes[i].foe, built);
    if (reason != NULL)
        Test_MgbaPrintf("B1N_REFUSAL id=0 %S", reason);
    GcExtension_SetExtraMons(NULL, 0);
    Free(mons);
    EXPECT_EQ(built, sMixes[i].what == MIX_NONE);
    EXPECT_EQ(reason == NULL, sMixes[i].what == MIX_NONE);
    if (reason != NULL)
    {
        // The Double's own side has no Taunt, so Ditto itself is the first one found there.
        const bool32 ditto = format == GC_RENTAL_DOUBLE && sMixes[i].what == MIX_E7_ABILITY && !sMixes[i].foe;
        const u8 *want = sMixes[i].what == MIX_ABILITY || ditto ? abilityText : sMixes[i].what == MIX_ITEM ? itemText : moveText;
        EXPECT(memcmp(reason, want, StringLength(want)) == 0);
    }
    // The reception hears that nothing began.
    EXPECT_EQ(FrontierGcRental_TakeOutcome(), GC_RENTAL_NOT_STARTED);
}

TEST("GC rental: one thing the GameCube cannot run refuses the battle before the link")
{
    u32 c = 0;
    for (u32 k = 0; k < ARRAY_COUNT(sMixes); k++)
        PARAMETRIZE { c = k; }
    RefuseOne(GC_RENTAL_SINGLE, c);
}

TEST("GC rental: one thing the GameCube cannot run refuses the Double before the link")
{
    u32 c = 0;
    for (u32 k = 0; k < ARRAY_COUNT(sMixes); k++)
        PARAMETRIZE { c = k; }
    RefuseOne(GC_RENTAL_DOUBLE, c);
}

// Two teams of the M4-B1m investigation (its ids 2601 and 2602): every set is
// strict alone, the battle of six is not, for one held Z-Crystal. They stay
// refused: a control that sets are not to be judged one by one.
TEST("GC rental: two battles of sets that are strict alone stay refused")
{
    static const struct { u16 item; u16 sets[BATTLE_MONS]; } teams[] = {
        {ITEM_LYCANIUM_Z, {930, 1084, 1852, 256, 882, 1895}},
        {ITEM_WATERIUM_Z, {386, 1972, 536, 1458, 343, 257}},
    };
    static const u8 itemText[] = _("{ENG}Strict items");
    u32 i = 0, holders = 0;
    bool32 built;
    struct Pokemon *mons = AllocZeroed(BATTLE_MONS * sizeof(struct Pokemon));
    const u8 *reason = NULL;
    for (u32 k = 0; k < ARRAY_COUNT(teams); k++)
        PARAMETRIZE { i = k; }
    SeedRng(0x4231004D);
    for (u32 k = 0; k < BATTLE_MONS; k++)
    {
        CreateFacilityMon(&gBattleFrontierMons[teams[i].sets[k]], 50, 31, 0x12345678, 0, &mons[k]);
        holders += GetMonData(&mons[k], MON_DATA_HELD_ITEM) == teams[i].item;
    }
    EXPECT_EQ(holders, 1);
    AskRental(0, 1, 2, 0);
    built = FrontierGcBattle_TestRentalRefusal(mons, &reason);
    GcExtension_SetExtraMons(NULL, 0);
    Free(mons);
    FrontierGcRental_TakeOutcome();
    EXPECT(!built);
    EXPECT(reason != NULL && memcmp(reason, itemText, StringLength(itemText)) == 0);
}

// ------------------------------------------------------- the save, and the rest

static u32 Hash(u32 h, const void *data, u32 size)
{
    const u8 *p = data;
    for (u32 k = 0; k < size; k++)
        h = (h ^ p[k]) * 16777619u;
    return h;
}

struct SaveHash { u32 block1, block2, storage, party; };

static void HashSave(struct SaveHash *h)
{
    h->block1 = Hash(2166136261u, gSaveBlock1Ptr, sizeof(*gSaveBlock1Ptr));
    h->block2 = Hash(2166136261u, gSaveBlock2Ptr, sizeof(*gSaveBlock2Ptr));
    h->storage = Hash(2166136261u, gPokemonStoragePtr, sizeof(*gPokemonStoragePtr));
    h->party = Hash(2166136261u, gParties, sizeof(gParties));
}

static void SaveStays(void)
{
    struct SaveHash before, after;
    CreateMonWithIVs(&gParties[B_TRAINER_PLAYER][0], SPECIES_WOBBUFFET, 33, 0x4D0001, OTID_STRUCT_PLAYER_ID, 7);
    gPokemonStoragePtr->boxes[3][4] = gParties[B_TRAINER_PLAYER][0].box;
    HashSave(&before);
    // The hash sees a change.
    gSaveBlock2Ptr->playerName[0] ^= 1;
    HashSave(&after);
    EXPECT_NE(before.block2, after.block2);
    gSaveBlock2Ptr->playerName[0] ^= 1;

    PlayOutcome(TRUE, OUTCOME_NONE, OUTCOME_WIN);
    PlayOutcome(TRUE, OUTCOME_NONE, OUTCOME_LOSE);
    PlayOutcome(TRUE, OUTCOME_NONE, OUTCOME_CANCELLED);
    PlayOutcome(TRUE, OUTCOME_NONE, 0);
    PlayOutcome(FALSE, OUTCOME_NONE, 0);
    HashSave(&after);
    EXPECT_EQ(before.block1, after.block1);
    EXPECT_EQ(before.block2, after.block2);
    EXPECT_EQ(before.storage, after.storage);
    EXPECT_EQ(before.party, after.party);
    ZeroPlayerPartyMons();
}

TEST("GC rental: SaveBlock1, SaveBlock2, the boxes and the parties stay as they were")
{
    SaveStays();
}

TEST("GC rental: SaveBlock1, SaveBlock2, the boxes and the parties stay as they were after Doubles")
{
    sFormat = GC_RENTAL_DOUBLE;
    SaveStays();
    sFormat = GC_RENTAL_SINGLE;
}

TEST("GC rental: the four older battles after a rental are theirs, V12 and not strict")
{
    struct Pokemon *mons = AllocZeroed(BATTLE_MONS * sizeof(struct Pokemon));
    for (u32 format = 1; format <= 4; format++)
    {
        struct FrontierGcExportResult result;
        struct FrontierGcPendingTest pending;
        AskRental(3, 4, 5, 2);
        if (format & 1)
            PlayOutcome(TRUE, OUTCOME_NONE, OUTCOME_WIN);  // else: asked for, never begun
        gSpecialVar_0x8004 = 0;
        gSpecialVar_0x8005 = TRAINER_CALVIN_1;
        gSpecialVar_0x8006 = 0x8000 | format;  // data/maps/FrontierCubeTester/scripts.inc
        FrontierGcBattle_Start();
        AfterStart();
        FrontierGcBattle_TestExportPending(&result, &pending, mons);
        EXPECT(result.built && result.request != NULL);
        EXPECT_EQ(result.request->version, BATTLE_APP_VERSION_ABILITY_HOOKS);
        EXPECT_EQ(result.request->rules & (RULE_STRICT_ABILITIES | RULE_STRICT_MOVES | RULE_STRICT_ITEMS), 0);
        EXPECT_NE(result.request->player[0].record.level, GC_RENTAL_LEVEL);
        TRY_FREE_AND_SET_NULL(result.request);
    }
    Free(mons);
    FrontierGcRental_TakeOutcome();
}
