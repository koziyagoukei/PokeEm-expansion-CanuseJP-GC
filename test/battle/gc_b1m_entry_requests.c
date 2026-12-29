#include "global.h"
#include "test/test.h"
#include "battle_frontier.h"
#include "event_data.h"
#include "frontier_gc_battle.h"
#include "item.h"
#include "malloc.h"
#include "palette.h"
#include "pokemon_storage_system.h"
#include "random.h"
#include "script.h"
#include "task.h"
#include "constants/battle_frontier_mons.h"
#include "constants/flags.h"
#include "constants/opponents.h"

// M4-B1m investigation (gba-gc-extension docs/b1m-v26-migration-design.md).
// What each entry that starts a GC battle sends today, taken through the
// script special it uses (FrontierGcBattle_Start with the script's own
// VAR_0x8004 to 0x8006), and the same Pokemon in the same format as an
// explicit V26 request, plain and strict. Nothing an entry sends is changed.
// gamecube/battle/battle_b1m.c reads the output and plays both on the GC core.
//   B1M_ENTRY id=N name=.. var=N trainer=T asked=P built=B app=V version=V gen=G rules=N policy=P strict=S
//       format=F count=C lead=SLOT items=S
//       (decimal: the test log has no %x)
//   B1M_REQ id=N kind=now|v12|v26|strict of=N built=B len=L gen=G items=S by=ID e7=S
//   B1M_REFUSAL id=N kind=.. text      B1M_HEX id=N kind=.. off=O hex=..

#define HEX_BYTES 100
#define V12 BATTLE_APP_VERSION_ABILITY_HOOKS
#define V26 BATTLE_APP_VERSION_RECOVERY
#define MAX_MONS 12

void Special_SetupFrontierHubState(void);
void FrontierGcBattle_Start(void);

static void PrintBytes(u32 id, const char *kind, const BattleRequest *request)
{
    const u32 capacity = BATTLE_REQUEST_MAX_BYTES(PARTY_SIZE, NUMBER_OF_MON_TYPES);
    u8 *bytes = AllocZeroed(capacity);
    char *hex = AllocZeroed(2 * HEX_BYTES + 1);
    const u32 length = battle_request_encode(request, bytes, capacity);
    for (u32 off = 0; off < length; off += HEX_BYTES)
    {
        u32 n = 0;
        for (u32 j = off; j < length && j < off + HEX_BYTES; j++)
        {
            hex[n++] = "0123456789abcdef"[bytes[j] >> 4];
            hex[n++] = "0123456789abcdef"[bytes[j] & 15];
        }
        hex[n] = '\0';
        Test_MgbaPrintf("B1M_HEX id=%d kind=%s off=%d hex=%s", id, kind, off, hex);
    }
    Free(hex);
    Free(bytes);
}

static void PrintResult(u32 id, const char *kind, const struct FrontierGcExportResult *r)
{
    const bool32 built = r->built && r->request != NULL;
    u32 length = 0;
    if (built)
    {
        const u32 capacity = BATTLE_REQUEST_MAX_BYTES(PARTY_SIZE, NUMBER_OF_MON_TYPES);
        u8 *bytes = AllocZeroed(capacity);
        length = battle_request_encode(r->request, bytes, capacity);
        Free(bytes);
    }
    Test_MgbaPrintf("B1M_REQ id=%d kind=%s built=%d len=%d items=%d by=%d e7=%d e7by=%d", id, kind, built, length,
                    r->itemState, r->itemReason, r->e7State, r->e7GateBy);
    if (!built && r->refusal != NULL)
        Test_MgbaPrintf("B1M_REFUSAL id=%d kind=%s %S", id, kind, r->refusal);
    if (built)
        PrintBytes(id, kind, r->request);
}

static bool32 Explicit(u32 id, const char *kind, struct Pokemon *mons, u8 format, u8 count, u8 version, bool8 strict)
{
    struct FrontierGcExportResult r;
    const struct FrontierGcExportTest t = {
        .roster = version, .format = format, .count = count, .strictItems = strict, .strictAll = strict, .mons = mons,
    };
    bool32 built;
    FrontierGcBattle_TestExport(&t, &r);
    built = r.built && r.request != NULL;
    PrintResult(id, kind, &r);
    TRY_FREE_AND_SET_NULL(r.request);
    return built;
}

static void CallStart(u16 vars, u16 policy, u16 trainer)
{
    gSpecialVar_0x8004 = policy;
    gSpecialVar_0x8005 = trainer;
    gSpecialVar_0x8006 = vars;
    FrontierGcBattle_Start();
    ResetTasks();  // the mode itself is not opened
    ResetPaletteFadeControl();
    UnlockPlayerFieldControls();
}

// The script special of an entry, then the request the mode builds for it.
static bool32 RunEntry(u32 id, const char *name, u16 vars, u16 policy, u16 trainer)
{
    struct FrontierGcExportResult r;
    struct FrontierGcPendingTest pending;
    struct Pokemon *mons = AllocZeroed(MAX_MONS * sizeof(struct Pokemon));
    bool32 built;
    CallStart(vars, policy, trainer);
    FrontierGcBattle_TestExportPending(&r, &pending, mons);
    built = r.built && r.request != NULL;
    Test_MgbaPrintf("B1M_ENTRY id=%d name=%s var=%d trainer=%d asked=%d built=%d app=%d version=%d gen=%d rules=%d policy=%d strict=%d format=%d count=%d lead=%d items=%d reward=%d",
                    id, name, vars, trainer, policy, built, pending.appVersion, built ? r.request->version : 0,
                    pending.generation, built ? r.request->rules : 0, pending.policy, pending.strictItems,
                    built ? r.request->format : 0, pending.count, pending.leadSlot, r.itemState,
                    built ? r.request->reward_mode : 0);
    PrintResult(id, "now", &r);
    if (built)
    {
        const u8 format = r.request->format;
        EXPECT_EQ(pending.askedPolicy, policy);
        EXPECT_EQ(pending.generation, FGC_EXPORT_GENERATION_E8);
        EXPECT_EQ(pending.policy, 0);  // only the V1 Single can apply its result
        Explicit(id, "v26", mons, format, pending.count, V26, FALSE);
        Explicit(id, "strict", mons, format, pending.count, V26, TRUE);
    }
    TRY_FREE_AND_SET_NULL(r.request);
    Free(mons);
    return built;
}

static void GiveInitialParty(u32 choices)
{
    ClearBag();
    ZeroPlayerPartyMons();
    for (u32 box = 0; box < TOTAL_BOXES_COUNT; box++)
        for (u32 slot = 0; slot < IN_BOX_COUNT; slot++)
            ZeroBoxMonAt(box, slot);
    FlagClear(FLAG_RECEIVED_ULTRA_FRONTIE_HUB_INITIAL_PARTY);
    SET_RNG(RNG_NONE, choices);
    Special_SetupFrontierHubState();
}

TEST("GC B1m entries: the fixture battles as their scripts send them, and as V26")
{
    static const struct { u16 id; const char *name; u16 vars; u16 trainer; } entries[] = {
        // The player's: Cube Tester (data/maps/FrontierCubeTester/scripts.inc).
        {101, "cube_single", 0x8001, TRAINER_CALVIN_1},
        {102, "cube_double", 0x8002, TRAINER_CALVIN_1},
        {103, "cube_triple", 0x8003, TRAINER_CALVIN_1},
        {104, "cube_rotation", 0x8004, TRAINER_CALVIN_1},
        // The debug menu (data/scripts/debug.inc).
        {111, "debug_double", 0x0002, TRAINER_CALVIN_1},
        {112, "debug_triple", 0x0003, TRAINER_CALVIN_1},
        {113, "debug_rotation", 0x0004, TRAINER_CALVIN_1},
        {114, "debug_double_strong", 0x0002, TRAINER_STEVEN},
        {115, "debug_reserve", 0x0102, TRAINER_CALVIN_1},
        {116, "debug_switch", 0x0202, TRAINER_CALVIN_1},
        {117, "debug_struggle", 0x0402, TRAINER_CALVIN_1},
        {118, "debug_drag", 0x0802, TRAINER_CALVIN_1},
        {119, "debug_pivot", 0x1002, TRAINER_CALVIN_1},
        {120, "debug_conditions_single", 0x2001, TRAINER_CALVIN_1},
        {121, "debug_conditions_double", 0x2002, TRAINER_CALVIN_1},
        {122, "debug_conditions_triple", 0x2003, TRAINER_CALVIN_1},
        {123, "debug_conditions_rotation", 0x2004, TRAINER_CALVIN_1},
        {124, "debug_effects_double", 0x4002, TRAINER_CALVIN_1},
        {125, "debug_v9_double", 0x8202, TRAINER_CALVIN_1},
        {126, "debug_v10_endurance", 0x8502, TRAINER_CALVIN_1},
        {127, "debug_v11_endurance", 0x8902, TRAINER_CALVIN_1},
        {128, "debug_v12_endurance", 0x8102, TRAINER_CALVIN_1},
    };
    u32 i = 0;
    for (u32 k = 0; k < ARRAY_COUNT(entries); k++)
        PARAMETRIZE_LABEL("%s", entries[k].name) { i = k; }
    EXPECT(RunEntry(entries[i].id, entries[i].name, entries[i].vars, 0, entries[i].trainer));
}

// The V1 Single takes the player's own party. The party is the one the game
// gives at the start (frontier_creator.c), in its two extreme choices. A test
// build has no trainer data (data.c: !TESTING), so the script special is
// checked up to that point and the foe is the trainer's first Pokemon built by
// hand from src/data/trainers.party; its nature and gender are not the game's.
static void BuildLegacyFoe(struct Pokemon *mon, u16 trainer)
{
    static const enum Move steven[MAX_MON_MOVES] = {MOVE_TOXIC, MOVE_AERIAL_ACE, MOVE_SPIKES, MOVE_STEEL_WING};
    if (trainer == TRAINER_STEVEN)
    {
        CreateMonWithIVs(mon, SPECIES_SKARMORY, 77, 0x4D0000 + SPECIES_SKARMORY, OTID_STRUCT_PLAYER_ID, 31);
        for (u32 m = 0; m < MAX_MON_MOVES; m++)
            SetMonMoveSlot(mon, steven[m], m);
    }
    else
    {
        CreateMonWithIVs(mon, SPECIES_POOCHYENA, 5, 0x4D0000 + SPECIES_POOCHYENA, OTID_STRUCT_PLAYER_ID, 0);
        GiveMonInitialMoveset(mon);
    }
}

TEST("GC B1m entries: the legacy Single with the party the game gives, and as V26")
{
    static const struct { u16 id; const char *name; u16 policy, trainer, choices; } entries[] = {
        {131, "debug_show", 0, TRAINER_CALVIN_1, 0},
        {132, "debug_apply", 1, TRAINER_CALVIN_1, 0},
        {133, "debug_steven", 0, TRAINER_STEVEN, 0},
        {134, "debug_steven_apply", 1, TRAINER_STEVEN, 0},
        {135, "debug_show_b", 0, TRAINER_CALVIN_1, 15},
        {136, "debug_apply_b", 1, TRAINER_CALVIN_1, 15},
        {137, "debug_steven_b", 0, TRAINER_STEVEN, 15},
        {138, "debug_steven_apply_b", 1, TRAINER_STEVEN, 15},
    };
    struct FrontierGcExportResult r;
    struct FrontierGcPendingTest pending;
    struct Pokemon *mons = AllocZeroed(MAX_MONS * sizeof(struct Pokemon));
    u32 i = 0, lead;
    for (u32 k = 0; k < ARRAY_COUNT(entries); k++)
        PARAMETRIZE_LABEL("%s", entries[k].name) { i = k; }
    GiveInitialParty(entries[i].choices);
    EXPECT_EQ(gPartiesCount[B_TRAINER_PLAYER], 5);
    CallStart(0, entries[i].policy, entries[i].trainer);
    FrontierGcBattle_TestExportPending(&r, &pending, mons);
    EXPECT(!r.built);  // no trainer data here
    EXPECT_EQ(pending.appVersion, BATTLE_APP_VERSION);
    EXPECT_EQ(pending.askedPolicy, entries[i].policy);
    EXPECT(!pending.strictItems);
    // FindLead: the first Pokemon with a move the V1 Single can run.
    BuildLegacyFoe(&mons[1], entries[i].trainer);
    for (lead = 0; lead < 5; lead++)
    {
        const struct FrontierGcExportTest t = {.roster = 0, .format = BATTLE_FORMAT_SINGLE, .count = 1, .mons = mons};
        bool32 built;
        mons[0] = gParties[B_TRAINER_PLAYER][lead];
        FrontierGcBattle_TestExport(&t, &r);
        built = r.built && r.request != NULL;
        TRY_FREE_AND_SET_NULL(r.request);
        if (built)
            break;
    }
    Test_MgbaPrintf("B1M_LEGACY id=%d name=%s app=%d asked=%d lead=%d", entries[i].id, entries[i].name,
                    pending.appVersion, pending.askedPolicy, lead);
    if (lead < 5)
    {
        EXPECT(Explicit(entries[i].id, "now", mons, BATTLE_FORMAT_SINGLE, 1, 0, FALSE));
        Explicit(entries[i].id, "v26", mons, BATTLE_FORMAT_SINGLE, 1, V26, FALSE);
        Explicit(entries[i].id, "strict", mons, BATTLE_FORMAT_SINGLE, 1, V26, TRUE);
    }
    Free(mons);
}

// A route with the player's own party would need V26 for it: each of the nine
// Pokemon the game can give, alone against a plain foe, and a team of three.
TEST("GC B1m party: the Pokemon the game gives, as V26 and strict V26")
{
    struct Pokemon *mons = AllocZeroed(MAX_MONS * sizeof(struct Pokemon));
    u32 choices = 0, printed = 0;
    PARAMETRIZE { choices = 0; }
    PARAMETRIZE { choices = 15; }
    GiveInitialParty(choices);
    EXPECT_EQ(gPartiesCount[B_TRAINER_PLAYER], 5);
    for (u32 k = 0; k < 5; k++, printed++)
    {
        const u32 id = 200 + (choices ? 10 : 0) + k;
        mons[0] = gParties[B_TRAINER_PLAYER][k];
        CreateMonWithIVs(&mons[1], SPECIES_SNORLAX, 100, 0x4D0000 + SPECIES_SNORLAX, OTID_STRUCT_PLAYER_ID, 31);
        SetMonMoveSlot(&mons[1], MOVE_TACKLE, 0);
        for (u32 m = 1; m < MAX_MON_MOVES; m++)
            SetMonMoveSlot(&mons[1], MOVE_NONE, m);
        Explicit(id, "v26", mons, BATTLE_FORMAT_SINGLE, 1, V26, FALSE);
        Explicit(id, "strict", mons, BATTLE_FORMAT_SINGLE, 1, V26, TRUE);
    }
    for (u32 k = 0; k < 3; k++)
        mons[k] = mons[3 + k] = gParties[B_TRAINER_PLAYER][k];
    Explicit(choices ? 219 : 209, "v26", mons, BATTLE_FORMAT_SINGLE, 3, V26, FALSE);
    Explicit(choices ? 219 : 209, "strict", mons, BATTLE_FORMAT_SINGLE, 3, V26, TRUE);
    EXPECT_EQ(printed, 5);
    Free(mons);
}

static bool32 StrictAlone(struct Pokemon *mon)
{
    struct FrontierGcExportResult r;
    struct Pokemon *mons = AllocZeroed(2 * sizeof(struct Pokemon));
    const struct FrontierGcExportTest t = {
        .roster = V26, .format = BATTLE_FORMAT_SINGLE, .count = 1, .strictItems = TRUE, .strictAll = TRUE, .mons = mons,
    };
    bool32 run;
    mons[0] = mons[1] = *mon;
    FrontierGcBattle_TestExport(&t, &r);
    run = r.built && r.request != NULL && r.request->player[0].mon.ability.cls != BACLASS_UNSUPPORTED;
    for (u32 m = 0; run && m < MAX_MON_MOVES; m++)
        run = r.request->player[0].record.moves[m] == MOVE_NONE || r.request->player[0].mon.moves[m].unsupported == 0;
    TRY_FREE_AND_SET_NULL(r.request);
    Free(mons);
    return run;
}

// Teams of three as a reception would make them: from every Battle Frontier
// set, and only from sets that are strict alone. The second kind may still be
// refused as a battle (the gates look at all six Pokemon).
#define TEAMS 4  // per kind and chunk: with 6 the output passes the runner's 1 MiB limit
TEST("GC B1m teams: three against three from the Battle Frontier sets")
{
    struct Pokemon *mons = AllocZeroed(MAX_MONS * sizeof(struct Pokemon));
    u32 chunk, state, any[2] = {0}, strict[3] = {0};
    for (chunk = 0; chunk < 8; chunk++)
        PARAMETRIZE_LABEL("%d", chunk) {}
    chunk = gFunctionTestRunnerState->runParameter;
    state = 0xB1A0 + chunk * 7919;
    for (u32 kind = 0; kind < 2; kind++)
        for (u32 team = 0; team < TEAMS; team++)
        {
            const u32 id = 1000 + 1000 * kind + 100 * chunk + team;
            u32 n = 0, used[6] = {0};
            for (u32 tries = 0; n < 6 && tries < 400; tries++)
            {
                u32 set, k;
                state = state * 1103515245 + 24691;
                set = (state >> 8) % NUM_FRONTIER_MONS;
                CreateFacilityMon(&gBattleFrontierMons[set], 50, 31, 0x12345678, 0, &mons[n]);
                for (k = 0; k < n; k++)
                    if (GetMonData(&mons[k], MON_DATA_SPECIES) == GetMonData(&mons[n], MON_DATA_SPECIES))
                        break;
                if (k < n || (kind == 1 && !StrictAlone(&mons[n])))
                    continue;
                used[n++] = set;
            }
            EXPECT_EQ(n, 6);
            Test_MgbaPrintf("B1M_TEAM id=%d strict=%d sets=%d,%d,%d,%d,%d,%d", id, kind, used[0], used[1], used[2],
                            used[3], used[4], used[5]);
            Explicit(id, "v12", mons, BATTLE_FORMAT_SINGLE, 3, V12, FALSE);
            if (kind == 0)
            {
                any[0] += Explicit(id, "v26", mons, BATTLE_FORMAT_SINGLE, 3, V26, FALSE);
                any[1] += Explicit(id, "strict", mons, BATTLE_FORMAT_SINGLE, 3, V26, TRUE);
            }
            else
            {
                strict[0] += Explicit(id, "v26", mons, BATTLE_FORMAT_SINGLE, 3, V26, FALSE);
                strict[1] += Explicit(id, "strict", mons, BATTLE_FORMAT_SINGLE, 3, V26, TRUE);
                strict[2] += Explicit(id + 5000, "strict", mons, BATTLE_FORMAT_DOUBLE, 3, V26, TRUE);
            }
        }
    Test_MgbaPrintf("B1M_TEAMS chunk=%d teams=%d any=%d/%d strictsets=%d/%d double=%d", chunk, TEAMS, any[0], any[1],
                    strict[0], strict[1], strict[2]);
    Free(mons);
}

// From which request version on a Cube Tester battle differs from what it is
// today (V12): the same Pokemon at every version from V13 to V26, each beside
// the V12 request (kind v12; the version under test has kind v26).
//   id = 9000 + 100 x format + version
// Run it alone (its output is long).
TEST("GC B1m versions: the Cube Tester battles at every request version")
{
    struct FrontierGcExportResult r;
    struct FrontierGcPendingTest pending;
    struct Pokemon *mons = AllocZeroed(MAX_MONS * sizeof(struct Pokemon));
    u32 format = 0, built = 0;
    PARAMETRIZE { format = BATTLE_FORMAT_SINGLE; }
    PARAMETRIZE { format = BATTLE_FORMAT_DOUBLE; }
    PARAMETRIZE { format = BATTLE_FORMAT_TRIPLE; }
    PARAMETRIZE { format = BATTLE_FORMAT_ROTATION; }
    CallStart(0x8000 | format, 0, TRAINER_CALVIN_1);
    FrontierGcBattle_TestExportPending(&r, &pending, mons);
    EXPECT(r.built && r.request != NULL);
    TRY_FREE_AND_SET_NULL(r.request);
    for (u32 version = V12 + 1; version <= V26; version++)
    {
        const u32 id = 9000 + 100 * format + version;
        built += Explicit(id, "v12", mons, format, pending.count, V12, FALSE);
        built += Explicit(id, "v26", mons, format, pending.count, version, FALSE);
    }
    EXPECT_EQ(built, 2 * (V26 - V12));
    Free(mons);
}
