#include "global.h"
#include "test/battle.h"
#include "battle_setup.h"
#include "constants/map_types.h"
#include "fieldmap.h"
#include "frontier_gc_battle.h"
#include "malloc.h"

// M4-B1f base audit (gba-gc-extension docs/b1f-e8-design.md 2): a Lab export
// in a test starts from a fixed environment, so that its request (and the
// CRC the E7 Lab JSON keeps) does not depend on the overworld state that the
// tests before it leave behind. Before the fix, byte 20 of every Lab request
// was BUILDING in the full make check and PLAIN when the Lab tests ran alone.

static bool32 ExportFixture(u16 lab, u8 roster, u8 format, bool8 endurance, u8 mapType, BattleRequest *out)
{
    struct FrontierGcExportResult r;
    u8 savedType = gMapHeader.mapType;
    bool32 ok;
    gMapHeader.mapType = mapType;
    FrontierGcBattle_TestExportFixture(lab, roster, format, endurance, TRAINER_CALVIN_1, &r);
    gMapHeader.mapType = savedType;
    ok = r.built && r.request != NULL;
    if (ok)
        memcpy(out, r.request, sizeof(*out));
    TRY_FREE_AND_SET_NULL(r.request);
    return ok;
}

static bool32 ExportLab(u16 lab, u8 mapType, BattleRequest *out)
{
    return ExportFixture(lab, 0, 0, FALSE, mapType, out);
}

// Exports one fixture with the map's environment (indoor) and with the fixed
// one: TRUE if both or neither built and, when built, they differ only there.
static bool32 SameButEnvironment(u16 lab, u8 roster, u8 format, bool8 endurance,
                                 BattleRequest *fromMap, BattleRequest *fixed, u32 *built)
{
    bool32 a, b;
    memset(fromMap, 0, sizeof(*fromMap));
    memset(fixed, 0, sizeof(*fixed));
    FrontierGcBattle_TestSetMapEnvironment(TRUE);
    a = ExportFixture(lab, roster, format, endurance, MAP_TYPE_INDOOR, fromMap);
    FrontierGcBattle_TestSetMapEnvironment(FALSE);
    b = ExportFixture(lab, roster, format, endurance, MAP_TYPE_INDOOR, fixed);
    if (a != b)
        return FALSE;
    if (!a)
        return TRUE;
    (*built)++;
    if (fromMap->environment != BATTLE_ENVIRONMENT_BUILDING || fixed->environment != BATTLE_ENVIRONMENT_PLAIN)
        return FALSE;
    fromMap->environment = fixed->environment;
    // A debug fixture (lab 0) draws its battle id (Random32), a Lab does not.
    if (lab == 0)
        fromMap->battle_id = fixed->battle_id;
    return memcmp(fromMap, fixed, sizeof(*fixed)) == 0;
}

TEST("GC test export: a Lab request does not depend on the map the tests leave behind")
{
    BattleRequest *indoor = AllocZeroed(sizeof(*indoor));
    BattleRequest *route = AllocZeroed(sizeof(*route));
    u8 savedType = gMapHeader.mapType;
    u32 lab, compared = 0;

    // The map type alone changes what the overworld gives: the test below is
    // not vacuous.
    gMapHeader.mapType = MAP_TYPE_INDOOR;
    EXPECT_EQ(BattleSetup_GetEnvironmentId(), BATTLE_ENVIRONMENT_BUILDING);
    gMapHeader.mapType = savedType;

    for (lab = 250; lab <= 254; lab++)
    {
        memset(indoor, 0, sizeof(*indoor));
        memset(route, 0, sizeof(*route));
        EXPECT(ExportLab(lab, MAP_TYPE_INDOOR, indoor));
        EXPECT(ExportLab(lab, MAP_TYPE_ROUTE, route));
        EXPECT_EQ(indoor->environment, BATTLE_ENVIRONMENT_PLAIN);
        EXPECT_EQ(route->environment, BATTLE_ENVIRONMENT_PLAIN);
        EXPECT(memcmp(indoor, route, sizeof(*indoor)) == 0);
        compared++;
    }
    EXPECT_EQ(compared, 5);
    Test_MgbaPrintf("ENVFIX labs=%d environment=%d", compared, BATTLE_ENVIRONMENT_PLAIN);
    Free(indoor);
    Free(route);
}

// The fixed environment changes nothing else: every Lab fixture and every
// debug fixture (V11 to V24, every format, with and without endurance),
// exported with the map's environment (indoor, as the full make check left it)
// and with the fixed one, gives the same request apart from the environment.
TEST("GC test export: the fixed environment changes only the environment of every fixture request")
{
    static const u8 formats[] = {BATTLE_FORMAT_SINGLE, BATTLE_FORMAT_DOUBLE, BATTLE_FORMAT_TRIPLE, BATTLE_FORMAT_ROTATION};
    BattleRequest *fromMap = AllocZeroed(sizeof(*fromMap));
    BattleRequest *fixed = AllocZeroed(sizeof(*fixed));
    u32 lab, v, f, e, labs = 0, labsBuilt = 0, fixtures = 0, fixturesBuilt = 0, differ = 0;
    for (lab = 1; lab <= FrontierGcBattle_TestLabCount(); lab++, labs++)
        if (!SameButEnvironment(lab, 0, 0, FALSE, fromMap, fixed, &labsBuilt))
            differ++;
    for (v = BATTLE_APP_VERSION_ABILITIES; v <= BATTLE_APP_VERSION_ACTION_LIMITS; v++)
        for (f = 0; f < ARRAY_COUNT(formats); f++)
            for (e = 0; e < 2; e++, fixtures++)
                if (!SameButEnvironment(0, v, formats[f], e, fromMap, fixed, &fixturesBuilt))
                    differ++;
    Test_MgbaPrintf("ENVFIX fixtures labs=%d built=%d debug=%d built=%d differ=%d",
                    labs, labsBuilt, fixtures, fixturesBuilt, differ);
    EXPECT_EQ(differ, 0);
    EXPECT_GT(labsBuilt, 200);
    EXPECT_GT(fixturesBuilt, 50);
    Free(fromMap);
    Free(fixed);
}
