#include "global.h"
#include "test/battle.h"

// M4-B1c-3b (gba-gc-extension docs/weakness-policy.md 15): what this build's
// Expansion does in the situations the exporter's V23 gates rest on, and at
// the edges of the "was hit" facts the GC keeps for Kee and Maranga Berry.
// The abilities here are ones the GC does not run. A gate is needed where the
// item itself would then act differently on the same hit: each HG_* line gives
// the measured outcome beside what the GC core would do without the ability
// (`gc`, worked out from the species' own types and the move's own type).

#define STAGE(mon, stat) ((s32)(mon)->statStages[stat] - DEFAULT_STAT_STAGE)

// ---- Weakness Policy: abilities that change the move's type.
SINGLE_BATTLE_TEST("GC hit stat gate reference: attackers whose ability changes the move's type or its matchup")
{
    u32 ability = ABILITY_NORMALIZE, move = MOVE_KARATE_CHOP, holder = SPECIES_SNORLAX;
    bool32 fires = FALSE, gc = TRUE;
    PARAMETRIZE { ability = ABILITY_NORMALIZE;    move = MOVE_KARATE_CHOP; holder = SPECIES_SNORLAX;        fires = FALSE; gc = TRUE; }
    PARAMETRIZE { ability = ABILITY_PIXILATE;     move = MOVE_SCRATCH;     holder = SPECIES_DRATINI;        fires = TRUE;  gc = FALSE; }
    PARAMETRIZE { ability = ABILITY_REFRIGERATE;  move = MOVE_SCRATCH;     holder = SPECIES_DRATINI;        fires = TRUE;  gc = FALSE; }
    PARAMETRIZE { ability = ABILITY_DRAGONIZE;    move = MOVE_SCRATCH;     holder = SPECIES_DRATINI;        fires = TRUE;  gc = FALSE; }
    PARAMETRIZE { ability = ABILITY_AERILATE;     move = MOVE_SCRATCH;     holder = SPECIES_MACHOP;         fires = TRUE;  gc = FALSE; }
    PARAMETRIZE { ability = ABILITY_GALVANIZE;    move = MOVE_SCRATCH;     holder = SPECIES_SQUIRTLE;       fires = TRUE;  gc = FALSE; }
    PARAMETRIZE { ability = ABILITY_LIQUID_VOICE; move = MOVE_HYPER_VOICE; holder = SPECIES_VULPIX;         fires = TRUE;  gc = FALSE; }
    PARAMETRIZE { ability = ABILITY_MINDS_EYE;    move = MOVE_KARATE_CHOP; holder = SPECIES_ZORUA_HISUI;    fires = TRUE;  gc = FALSE; }
    PARAMETRIZE { ability = ABILITY_MEGA_SOL;     move = MOVE_WEATHER_BALL; holder = SPECIES_TANGELA;       fires = TRUE;  gc = FALSE; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Ability(ability); Moves(move); }
        OPPONENT(holder) { Item(ITEM_WEAKNESS_POLICY); MaxHP(999); HP(999); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, move, criticalHit: FALSE); }
    } THEN {
        Test_MgbaPrintf("HG_ATTACKER ability=%d move=%d holder=%d used=%d atk=%d gc=%d", ability, move, holder,
                        opponent->item == ITEM_NONE, STAGE(opponent, STAT_ATK), gc);
        EXPECT_EQ(opponent->item, fires ? ITEM_NONE : ITEM_WEAKNESS_POLICY);
        EXPECT_EQ(STAGE(opponent, STAT_ATK), fires ? 2 : 0);
    }
}

// ---- Weakness Policy: weathers only an ability brings (the GC runs none of
// them) give Weather Ball another type.
SINGLE_BATTLE_TEST("GC hit stat gate reference: Weather Ball in a weather only an ability brings")
{
    u32 ability = ABILITY_PRIMORDIAL_SEA, holder = SPECIES_VULPIX;
    PARAMETRIZE { ability = ABILITY_PRIMORDIAL_SEA;   holder = SPECIES_VULPIX; }
    PARAMETRIZE { ability = ABILITY_DESOLATE_LAND;    holder = SPECIES_TANGELA; }
    PARAMETRIZE { ability = ABILITY_ORICHALCUM_PULSE; holder = SPECIES_TANGELA; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Moves(MOVE_WEATHER_BALL); }
        OPPONENT(holder) { Ability(ability); Item(ITEM_WEAKNESS_POLICY); MaxHP(999); HP(999); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_WEATHER_BALL, criticalHit: FALSE); }
    } THEN {
        Test_MgbaPrintf("HG_WEATHER_BALL ability=%d holder=%d used=%d gc=0", ability, holder, opponent->item == ITEM_NONE);
        EXPECT_EQ(opponent->item, ITEM_NONE);
    }
}

// Sand Spit: the sandstorm starts when its holder is hit; Weather Ball is Rock
// afterwards.
SINGLE_BATTLE_TEST("GC hit stat gate reference: Weather Ball after Sand Spit")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Moves(MOVE_SCRATCH, MOVE_WEATHER_BALL); }
        OPPONENT(SPECIES_VULPIX) { Ability(ABILITY_SAND_SPIT); Item(ITEM_WEAKNESS_POLICY); MaxHP(999); HP(999); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_SCRATCH, criticalHit: FALSE); }
        TURN { MOVE(player, MOVE_WEATHER_BALL, criticalHit: FALSE); }
    } THEN {
        Test_MgbaPrintf("HG_SAND_SPIT used=%d gc=0", opponent->item == ITEM_NONE);
        EXPECT_EQ(opponent->item, ITEM_NONE);
    }
}

// ---- Weakness Policy: holders whose types or matchup change.
SINGLE_BATTLE_TEST("GC hit stat gate reference: Tera Shift enters as the form with Tera Shell")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Moves(MOVE_KARATE_CHOP); }
        OPPONENT(SPECIES_TERAPAGOS_NORMAL) { Ability(ABILITY_TERA_SHIFT); Item(ITEM_WEAKNESS_POLICY); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_KARATE_CHOP, criticalHit: FALSE); }
    } THEN {
        Test_MgbaPrintf("HG_TERA_SHIFT species=%d ability=%d used=%d gc=1", opponent->species, opponent->ability,
                        opponent->item == ITEM_NONE);
        EXPECT_EQ(opponent->item, ITEM_WEAKNESS_POLICY);
    }
}

SINGLE_BATTLE_TEST("GC hit stat gate reference: Tera Shell at full HP keeps the policy")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Moves(MOVE_KARATE_CHOP); }
        OPPONENT(SPECIES_TERAPAGOS_TERASTAL) { Ability(ABILITY_TERA_SHELL); Item(ITEM_WEAKNESS_POLICY); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_KARATE_CHOP, criticalHit: FALSE); }
    } THEN {
        Test_MgbaPrintf("HG_TERA_SHELL used=%d gc=1", opponent->item == ITEM_NONE);
        EXPECT_EQ(opponent->item, ITEM_WEAKNESS_POLICY);
    }
}

SINGLE_BATTLE_TEST("GC hit stat gate reference: Color Change, Protean and Libero holders change type first")
{
    u32 ability = ABILITY_COLOR_CHANGE, first = MOVE_WATER_GUN, own = MOVE_CELEBRATE;
    // A Normal holder becomes Water: by the foe's Water Gun, or by its own.
    PARAMETRIZE { ability = ABILITY_COLOR_CHANGE; first = MOVE_WATER_GUN; own = MOVE_CELEBRATE; }
    PARAMETRIZE { ability = ABILITY_PROTEAN;      first = MOVE_CELEBRATE; own = MOVE_WATER_GUN; }
    PARAMETRIZE { ability = ABILITY_LIBERO;       first = MOVE_CELEBRATE; own = MOVE_WATER_GUN; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Moves(first, MOVE_THUNDER_SHOCK); }
        OPPONENT(SPECIES_SNORLAX) { Ability(ability); Item(ITEM_WEAKNESS_POLICY); MaxHP(999); HP(999); Moves(own, MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, first); MOVE(opponent, own); }
        TURN { MOVE(player, MOVE_THUNDER_SHOCK, criticalHit: FALSE); MOVE(opponent, MOVE_CELEBRATE); }
    } THEN {
        Test_MgbaPrintf("HG_TYPE_CHANGE ability=%d used=%d gc=0", ability, opponent->item == ITEM_NONE);
        EXPECT_EQ(opponent->item, ITEM_NONE);
    }
}

SINGLE_BATTLE_TEST("GC hit stat gate reference: a Forecast Castform in sun takes a super-effective Water Gun")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Moves(MOVE_SUNNY_DAY, MOVE_WATER_GUN); }
        OPPONENT(SPECIES_CASTFORM_NORMAL) { Ability(ABILITY_FORECAST); Item(ITEM_WEAKNESS_POLICY); MaxHP(999); HP(999);
                                            Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_SUNNY_DAY); }
        TURN { MOVE(player, MOVE_WATER_GUN, criticalHit: FALSE); }
    } THEN {
        Test_MgbaPrintf("HG_FORECAST used=%d gc=0", opponent->item == ITEM_NONE);
        EXPECT_EQ(opponent->item, ITEM_NONE);
    }
}

SINGLE_BATTLE_TEST("GC hit stat gate reference: a Mimicry holder on Electric Terrain is no longer weak to Fighting")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Moves(MOVE_ELECTRIC_TERRAIN, MOVE_KARATE_CHOP); }
        OPPONENT(SPECIES_STUNFISK_GALAR) { Ability(ABILITY_MIMICRY); Item(ITEM_WEAKNESS_POLICY); MaxHP(999); HP(999);
                                           Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_ELECTRIC_TERRAIN); }
        TURN { MOVE(player, MOVE_KARATE_CHOP, criticalHit: FALSE); }
    } THEN {
        Test_MgbaPrintf("HG_MIMICRY used=%d gc=1", opponent->item == ITEM_NONE);
        EXPECT_EQ(opponent->item, ITEM_WEAKNESS_POLICY);
    }
}

SINGLE_BATTLE_TEST("GC hit stat gate reference: Galarian Zen Mode adds the Fire type")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Moves(MOVE_CELEBRATE, MOVE_MUD_SLAP); }
        OPPONENT(SPECIES_DARMANITAN_GALAR_STANDARD) { Ability(ABILITY_ZEN_MODE); Item(ITEM_WEAKNESS_POLICY); MaxHP(999); HP(400);
                                                      Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_CELEBRATE); }
        TURN { MOVE(player, MOVE_MUD_SLAP, criticalHit: FALSE); }
    } THEN {
        Test_MgbaPrintf("HG_ZEN_MODE species=%d used=%d gc=0", opponent->species, opponent->item == ITEM_NONE);
        EXPECT_EQ(opponent->item, ITEM_NONE);
    }
}

// Delta Stream from any battler: the holder, its partner, the attacker, the attacker's partner.
DOUBLE_BATTLE_TEST("GC hit stat gate reference: Delta Stream from any battler keeps a Flying holder's policy")
{
    u32 who = 0;
    PARAMETRIZE { who = 0; }
    PARAMETRIZE { who = 1; }
    PARAMETRIZE { who = 2; }
    PARAMETRIZE { who = 3; }
    PARAMETRIZE { who = 4; }  // none: the policy is used
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Ability(who == 0 ? ABILITY_DELTA_STREAM : ABILITY_SHADOW_TAG); Moves(MOVE_THUNDER_SHOCK); }
        PLAYER(SPECIES_WOBBUFFET) { Ability(who == 1 ? ABILITY_DELTA_STREAM : ABILITY_SHADOW_TAG); Moves(MOVE_CELEBRATE); }
        OPPONENT(SPECIES_TORNADUS) { Ability(who == 2 ? ABILITY_DELTA_STREAM : ABILITY_PRANKSTER); Item(ITEM_WEAKNESS_POLICY);
                                     MaxHP(999); HP(999); Moves(MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WOBBUFFET) { Ability(who == 3 ? ABILITY_DELTA_STREAM : ABILITY_SHADOW_TAG); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(playerLeft, MOVE_THUNDER_SHOCK, target: opponentLeft, criticalHit: FALSE); }
    } THEN {
        Test_MgbaPrintf("HG_DELTA_STREAM who=%d used=%d gc=1", who, opponentLeft->item == ITEM_NONE);
        EXPECT_EQ(opponentLeft->item, who == 4 ? ITEM_NONE : ITEM_WEAKNESS_POLICY);
    }
}

// ---- Kee / Maranga: abilities that move the berry's stat on the same hit.
SINGLE_BATTLE_TEST("GC hit stat gate reference: Water Compaction reaching +6 first keeps the Kee Berry")
{
    GIVEN {
        ASSUME(GetMoveCategory(MOVE_WATERFALL) == DAMAGE_CATEGORY_PHYSICAL);
        PLAYER(SPECIES_WOBBUFFET) { Moves(MOVE_CELEBRATE, MOVE_WATERFALL); }
        OPPONENT(SPECIES_SNORLAX) { Ability(ABILITY_WATER_COMPACTION); Item(ITEM_KEE_BERRY); MaxHP(999); HP(999);
                                    Moves(MOVE_IRON_DEFENSE, MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(opponent, MOVE_IRON_DEFENSE); MOVE(player, MOVE_CELEBRATE); }
        TURN { MOVE(opponent, MOVE_IRON_DEFENSE); MOVE(player, MOVE_CELEBRATE); }
        TURN { MOVE(opponent, MOVE_CELEBRATE); MOVE(player, MOVE_WATERFALL, criticalHit: FALSE); }
    } THEN {
        Test_MgbaPrintf("HG_WATER_COMPACTION def=%d used=%d gc=1", STAGE(opponent, STAT_DEF), opponent->item == ITEM_NONE);
        EXPECT_EQ(STAGE(opponent, STAT_DEF), 6);
        EXPECT_EQ(opponent->item, ITEM_KEE_BERRY);
    }
}

SINGLE_BATTLE_TEST("GC hit stat gate reference: Anger Shell leaving +6 first lets either berry be eaten")
{
    u32 item = ITEM_KEE_BERRY, setup = MOVE_IRON_DEFENSE, move = MOVE_SCRATCH, stat = STAT_DEF;
    PARAMETRIZE { item = ITEM_KEE_BERRY;     setup = MOVE_IRON_DEFENSE; move = MOVE_SCRATCH;   stat = STAT_DEF; }
    PARAMETRIZE { item = ITEM_MARANGA_BERRY; setup = MOVE_AMNESIA;      move = MOVE_WATER_GUN; stat = STAT_SPDEF; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Moves(MOVE_CELEBRATE, move); }
        OPPONENT(SPECIES_SNORLAX) { Ability(ABILITY_ANGER_SHELL); Item(item); MaxHP(998); HP(500); Moves(setup, MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(opponent, setup); MOVE(player, MOVE_CELEBRATE); }
        TURN { MOVE(opponent, setup); MOVE(player, MOVE_CELEBRATE); }
        TURN { MOVE(opponent, setup); MOVE(player, MOVE_CELEBRATE); }
        TURN { MOVE(opponent, MOVE_CELEBRATE); MOVE(player, move, criticalHit: FALSE); }
    } THEN {
        Test_MgbaPrintf("HG_ANGER_SHELL item=%d stage=%d used=%d hp=%d gc=0", item, STAGE(opponent, stat),
                        opponent->item == ITEM_NONE, opponent->hp);
        EXPECT_EQ(opponent->item, ITEM_NONE);
    }
}

// ---- The facts of a hit the GC keeps for the berries.

// A strike that takes no HP is still a hit: Sturdy at a max HP of 1.
SINGLE_BATTLE_TEST("GC hit stat gate reference: a Sturdy holder with 1 max HP loses nothing and still uses its item")
{
    u32 item = ITEM_KEE_BERRY, move = MOVE_KARATE_CHOP;
    PARAMETRIZE { item = ITEM_KEE_BERRY;       move = MOVE_KARATE_CHOP; }
    PARAMETRIZE { item = ITEM_MARANGA_BERRY;   move = MOVE_WATER_GUN; }
    PARAMETRIZE { item = ITEM_WEAKNESS_POLICY; move = MOVE_KARATE_CHOP; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Moves(move); }
        OPPONENT(SPECIES_SNORLAX) { Ability(ABILITY_STURDY); Item(item); MaxHP(1); HP(1); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, move, criticalHit: FALSE); }
    } THEN {
        Test_MgbaPrintf("HG_NO_HP_LOST item=%d hp=%d used=%d", item, opponent->hp, opponent->item == ITEM_NONE);
        EXPECT_EQ(opponent->hp, 1);
        EXPECT_EQ(opponent->item, ITEM_NONE);
    }
}

// The substitute broken by the first strike, the holder hit by the second.
SINGLE_BATTLE_TEST("GC hit stat gate reference: a strike after the substitute breaks is a hit for the Kee Berry")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Level(100); Moves(MOVE_CELEBRATE, MOVE_DOUBLE_HIT); }
        OPPONENT(SPECIES_SNORLAX) { Item(ITEM_KEE_BERRY); MaxHP(200); HP(200); Defense(30); Moves(MOVE_SUBSTITUTE, MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(opponent, MOVE_SUBSTITUTE); MOVE(player, MOVE_CELEBRATE); }
        TURN { MOVE(opponent, MOVE_CELEBRATE); MOVE(player, MOVE_DOUBLE_HIT, criticalHit: FALSE); }
    } THEN {
        Test_MgbaPrintf("HG_SUB_THEN_BODY hp=%d def=%d used=%d", opponent->hp, STAGE(opponent, STAT_DEF), opponent->item == ITEM_NONE);
        EXPECT_LT(opponent->hp, 150);
        EXPECT_GT(opponent->hp, 0);
        EXPECT_EQ(opponent->item, ITEM_NONE);
    }
}

// Dragon Tail (physical) forces the holder out before the berry's stage: the
// one that left keeps its berry, the one that came in was not hit.
SINGLE_BATTLE_TEST("GC hit stat gate reference: a forced switch before the berry's stage: neither Pokemon eats")
{
    GIVEN {
        ASSUME(GetMoveEffect(MOVE_DRAGON_TAIL) == EFFECT_HIT_SWITCH_TARGET);
        ASSUME(GetMoveCategory(MOVE_DRAGON_TAIL) == DAMAGE_CATEGORY_PHYSICAL);
        PLAYER(SPECIES_WOBBUFFET) { Moves(MOVE_DRAGON_TAIL); }
        OPPONENT(SPECIES_SNORLAX) { Item(ITEM_KEE_BERRY); MaxHP(999); HP(999); Moves(MOVE_CELEBRATE); }
        OPPONENT(SPECIES_CHANSEY) { Item(ITEM_KEE_BERRY); MaxHP(999); HP(999); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_DRAGON_TAIL, criticalHit: FALSE, WITH_RNG(RNG_ACCURACY, TRUE)); }
    } THEN {
        Test_MgbaPrintf("HG_DRAGGED in=%d in_item=%d def=%d out_item=%d", opponent->species, opponent->item,
                        STAGE(opponent, STAT_DEF), GetMonData(&OPPONENT_PARTY[0], MON_DATA_HELD_ITEM));
        EXPECT_EQ(opponent->species, SPECIES_CHANSEY);
        EXPECT_EQ(opponent->item, ITEM_KEE_BERRY);
        EXPECT_EQ(STAGE(opponent, STAT_DEF), 0);
        EXPECT_EQ(GetMonData(&OPPONENT_PARTY[0], MON_DATA_HELD_ITEM), ITEM_KEE_BERRY);
    }
}

// The same move's own Defense drop comes before the berry: at +6 it makes room.
SINGLE_BATTLE_TEST("GC hit stat gate reference: the move's own Defense drop at +6 makes room for the Kee Berry")
{
    GIVEN {
        ASSUME(GetMoveCategory(MOVE_CRUNCH) == DAMAGE_CATEGORY_PHYSICAL);
        PLAYER(SPECIES_WOBBUFFET) { Moves(MOVE_CELEBRATE, MOVE_CRUNCH); }
        OPPONENT(SPECIES_SNORLAX) { Item(ITEM_KEE_BERRY); MaxHP(999); HP(999); Moves(MOVE_IRON_DEFENSE, MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(opponent, MOVE_IRON_DEFENSE); MOVE(player, MOVE_CELEBRATE); }
        TURN { MOVE(opponent, MOVE_IRON_DEFENSE); MOVE(player, MOVE_CELEBRATE); }
        TURN { MOVE(opponent, MOVE_IRON_DEFENSE); MOVE(player, MOVE_CELEBRATE); }
        TURN { MOVE(opponent, MOVE_CELEBRATE); MOVE(player, MOVE_CRUNCH, criticalHit: FALSE, secondaryEffect: TRUE); }
    } THEN {
        Test_MgbaPrintf("HG_MOVE_DROP def=%d used=%d", STAGE(opponent, STAT_DEF), opponent->item == ITEM_NONE);
        EXPECT_EQ(STAGE(opponent, STAT_DEF), 6);
        EXPECT_EQ(opponent->item, ITEM_NONE);
    }
}
