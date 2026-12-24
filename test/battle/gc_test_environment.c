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

static bool32 ExportLab(u16 lab, u8 mapType, BattleRequest *out)
{
    struct FrontierGcExportResult r;
    u8 savedType = gMapHeader.mapType;
    bool32 ok;
    gMapHeader.mapType = mapType;
    FrontierGcBattle_TestExportFixture(lab, 0, 0, FALSE, TRAINER_CALVIN_1, &r);
    gMapHeader.mapType = savedType;
    ok = r.built && r.request != NULL;
    if (ok)
        memcpy(out, r.request, sizeof(*out));
    TRY_FREE_AND_SET_NULL(r.request);
    return ok;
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
