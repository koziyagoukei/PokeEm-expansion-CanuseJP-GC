#include "global.h"
#include "test/battle.h"

// M4-B1g (gba-gc-extension docs/b1g-switch-order.md 1): the order in which this
// build runs several switches chosen in one turn, the reference of the GC's
// request V25. SetActionsAndBattlersTurnOrder puts the switches first, in
// battler order (0 player left, 1 opponent left, 2 player right, 3 opponent
// right). HandleAction_ActionFinished (B_RECALC_TURN_AFTER_ACTIONS) then sorts
// the actions still to come after each action, two switches by the Speed their
// outgoing Pokemon have at that moment. So the first switch is the lowest
// battler's, whatever its Speed; each later one is the fastest of the rest.
// In a Single that is the player, then the opponent.
//
// Every case states the order by the entry abilities' pop-ups: the four
// reserves set four different weathers, and the weather left is the last
// one's. The entering Pokemon's Speeds run against the outgoing ones', so
// that a sort by the wrong Speed shows. SWREF lines print each case that ran.

ASSUMPTIONS
{
    ASSUME(GetConfig(B_RECALC_TURN_AFTER_ACTIONS) >= GEN_8);
}

// In battler order: what each position brings in.
static const u16 sSetter[MAX_BATTLERS_COUNT] = {ABILITY_DRIZZLE, ABILITY_DROUGHT, ABILITY_SAND_STREAM, ABILITY_SNOW_WARNING};
static const u32 sSetterWeather[MAX_BATTLERS_COUNT] = {B_WEATHER_RAIN, B_WEATHER_SUN, B_WEATHER_SANDSTORM, B_WEATHER_ICY_ANY};

#define PLAYER_SETTERS                                                                   \
    PLAYER(SPECIES_POLITOED) { Speed(44); Ability(ABILITY_DRIZZLE); }                    \
    PLAYER(SPECIES_HIPPOWDON) { Speed(22); Ability(ABILITY_SAND_STREAM); }
#define OPPONENT_SETTERS                                                                 \
    OPPONENT(SPECIES_NINETALES) { Speed(33); Ability(ABILITY_DROUGHT); }                 \
    OPPONENT(SPECIES_ABOMASNOW) { Speed(11); Ability(ABILITY_SNOW_WARNING); }

DOUBLE_BATTLE_TEST("GC switch order V25 reference: the first switch by battler, the later ones by Speed [doubles]")
{
    u32 s0 = 0, s1 = 0, s2 = 0, s3 = 0, mask = 0, count = 0;
    u32 o0 = 0, o1 = 0, o2 = 0, o3 = 0;
    // Four switches: battler 0 first even when it is the slowest.
    PARAMETRIZE { s0 = 10; s1 = 20; s2 = 30; s3 = 40; mask = 15; count = 4; o0 = 0; o1 = 3; o2 = 2; o3 = 1; }
    PARAMETRIZE { s0 = 40; s1 = 30; s2 = 20; s3 = 10; mask = 15; count = 4; o0 = 0; o1 = 1; o2 = 2; o3 = 3; }
    PARAMETRIZE { s0 = 10; s1 = 30; s2 = 40; s3 = 20; mask = 15; count = 4; o0 = 0; o1 = 2; o2 = 1; o3 = 3; }
    // Three switches.
    PARAMETRIZE { s0 = 10; s1 = 20; s2 = 30; s3 = 40; mask = 14; count = 3; o0 = 1; o1 = 3; o2 = 2; }
    PARAMETRIZE { s0 = 10; s1 = 20; s2 = 30; s3 = 40; mask = 7; count = 3; o0 = 0; o1 = 2; o2 = 1; }
    // Two switches: battler order only.
    PARAMETRIZE { s0 = 10; s1 = 20; s2 = 30; s3 = 40; mask = 3; count = 2; o0 = 0; o1 = 1; }
    PARAMETRIZE { s0 = 10; s1 = 20; s2 = 30; s3 = 40; mask = 5; count = 2; o0 = 0; o1 = 2; }
    PARAMETRIZE { s0 = 10; s1 = 20; s2 = 30; s3 = 40; mask = 6; count = 2; o0 = 1; o1 = 2; }
    PARAMETRIZE { s0 = 10; s1 = 20; s2 = 30; s3 = 40; mask = 10; count = 2; o0 = 1; o1 = 3; }
    PARAMETRIZE { s0 = 10; s1 = 20; s2 = 30; s3 = 40; mask = 12; count = 2; o0 = 2; o1 = 3; }
    PARAMETRIZE { s0 = 40; s1 = 30; s2 = 20; s3 = 10; mask = 9; count = 2; o0 = 0; o1 = 3; }
    // One switch.
    PARAMETRIZE { s0 = 10; s1 = 20; s2 = 30; s3 = 40; mask = 4; count = 1; o0 = 2; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(s0); }
        PLAYER(SPECIES_WYNAUT) { Speed(s2); }
        PLAYER_SETTERS
        OPPONENT(SPECIES_WOBBUFFET) { Speed(s1); }
        OPPONENT(SPECIES_WYNAUT) { Speed(s3); }
        OPPONENT_SETTERS
    } WHEN {
        TURN {
            if (mask & 1) SWITCH(playerLeft, 2);
            if (mask & 2) SWITCH(opponentLeft, 2);
            if (mask & 4) SWITCH(playerRight, 3);
            if (mask & 8) SWITCH(opponentRight, 3);
        }
    } SCENE {
        struct BattlePokemon *mons[MAX_BATTLERS_COUNT] = {playerLeft, opponentLeft, playerRight, opponentRight};
        ABILITY_POPUP(mons[o0], sSetter[o0]);
        if (count > 1) ABILITY_POPUP(mons[o1], sSetter[o1]);
        if (count > 2) ABILITY_POPUP(mons[o2], sSetter[o2]);
        if (count > 3) ABILITY_POPUP(mons[o3], sSetter[o3]);
    } THEN {
        const u32 last = count == 4 ? o3 : count == 3 ? o2 : count == 2 ? o1 : o0;
        Test_MgbaPrintf("SWREF doubles speeds=%d,%d,%d,%d mask=%d order=%d%d%d%d count=%d", s0, s1, s2, s3, mask,
                        o0, o1, o2, o3, count);
        EXPECT(gBattleWeather & sSetterWeather[last]);
    }
}

// The rest are tied: either may come first, one draw for the turn.
DOUBLE_BATTLE_TEST("GC switch order V25 reference: a Speed tie among the later switches is random [doubles]")
{
    PASSES_RANDOMLY(1, 2, RNG_SPEED_TIE);
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(10); }
        PLAYER(SPECIES_WYNAUT) { Speed(5); }
        PLAYER_SETTERS
        OPPONENT(SPECIES_WOBBUFFET) { Speed(20); }
        OPPONENT(SPECIES_WYNAUT) { Speed(20); }
        OPPONENT_SETTERS
    } WHEN {
        TURN { SWITCH(playerLeft, 2); SWITCH(opponentLeft, 2); SWITCH(opponentRight, 3); }
    } SCENE {
        ABILITY_POPUP(playerLeft, ABILITY_DRIZZLE);
        ABILITY_POPUP(opponentRight, ABILITY_SNOW_WARNING);
        ABILITY_POPUP(opponentLeft, ABILITY_DROUGHT);
    }
}

// The first switch is not decided by a tie.
DOUBLE_BATTLE_TEST("GC switch order V25 reference: a Speed tie does not move the first switch [doubles]")
{
    PASSES_RANDOMLY(1, 1, RNG_SPEED_TIE);
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(20); }
        PLAYER(SPECIES_WYNAUT) { Speed(20); }
        PLAYER_SETTERS
        OPPONENT(SPECIES_WOBBUFFET) { Speed(20); }
        OPPONENT(SPECIES_WYNAUT) { Speed(20); }
        OPPONENT_SETTERS
    } WHEN {
        TURN { SWITCH(playerRight, 3); SWITCH(opponentLeft, 2); }
    } SCENE {
        ABILITY_POPUP(opponentLeft, ABILITY_DROUGHT);
        ABILITY_POPUP(playerRight, ABILITY_SAND_STREAM);
    }
}

// The Speed read for the later switches is the one after the switches before:
// the rain battler 0 brings doubles the Swift Swim Ludicolo's.
DOUBLE_BATTLE_TEST("GC switch order V25 reference: a switch changes the Speed of the later ones [doubles]")
{
    bool32 rain = FALSE;
    PARAMETRIZE { rain = TRUE; }
    PARAMETRIZE { rain = FALSE; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(10); }
        PLAYER(SPECIES_WYNAUT) { Speed(5); }
        PLAYER_SETTERS
        PLAYER(SPECIES_WOBBUFFET) { Speed(1); }
        OPPONENT(SPECIES_LUDICOLO) { Speed(20); Ability(ABILITY_SWIFT_SWIM); }
        OPPONENT(SPECIES_WYNAUT) { Speed(30); }
        OPPONENT_SETTERS
    } WHEN {
        TURN { SWITCH(playerLeft, rain ? 2 : 4); SWITCH(opponentLeft, 2); SWITCH(opponentRight, 3); }
    } SCENE {
        if (rain)
        {
            ABILITY_POPUP(playerLeft, ABILITY_DRIZZLE);
            ABILITY_POPUP(opponentLeft, ABILITY_DROUGHT);
            ABILITY_POPUP(opponentRight, ABILITY_SNOW_WARNING);
        }
        else
        {
            ABILITY_POPUP(opponentRight, ABILITY_SNOW_WARNING);
            ABILITY_POPUP(opponentLeft, ABILITY_DROUGHT);
        }
    } THEN {
        Test_MgbaPrintf("SWREF swiftswim rain=%d", rain);
    }
}

// Items and conditions count in that Speed: the Choice Scarf (20 x1.5 = 30)
// and paralysis (40 halved = 20) against 25.
DOUBLE_BATTLE_TEST("GC switch order V25 reference: Choice Scarf and paralysis count for the later switches [doubles]")
{
    u32 speed = 0, status = 0, item = 0;
    bool32 leftFirst = FALSE;
    PARAMETRIZE { speed = 20; item = ITEM_NONE; status = STATUS1_NONE; leftFirst = FALSE; }
    PARAMETRIZE { speed = 20; item = ITEM_CHOICE_SCARF; status = STATUS1_NONE; leftFirst = TRUE; }
    PARAMETRIZE { speed = 40; item = ITEM_NONE; status = STATUS1_NONE; leftFirst = TRUE; }
    PARAMETRIZE { speed = 40; item = ITEM_NONE; status = STATUS1_PARALYSIS; leftFirst = FALSE; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(10); }
        PLAYER(SPECIES_WYNAUT) { Speed(5); }
        PLAYER_SETTERS
        OPPONENT(SPECIES_WOBBUFFET) { Speed(speed); Item(item); Status1(status); }
        OPPONENT(SPECIES_WYNAUT) { Speed(25); }
        OPPONENT_SETTERS
    } WHEN {
        TURN { SWITCH(playerLeft, 2); SWITCH(opponentLeft, 2); SWITCH(opponentRight, 3); }
    } SCENE {
        ABILITY_POPUP(playerLeft, ABILITY_DRIZZLE);
        if (leftFirst)
        {
            ABILITY_POPUP(opponentLeft, ABILITY_DROUGHT);
            ABILITY_POPUP(opponentRight, ABILITY_SNOW_WARNING);
        }
        else
        {
            ABILITY_POPUP(opponentRight, ABILITY_SNOW_WARNING);
            ABILITY_POPUP(opponentLeft, ABILITY_DROUGHT);
        }
    } THEN {
        Test_MgbaPrintf("SWREF speedmods speed=%d item=%d status=%d leftFirst=%d", speed, item, status, leftFirst);
    }
}

// Each switch runs to its end, entry ability included, before the next one:
// an Intimidate also hits a Pokemon about to leave, which takes the drop away
// with it. Order 0, 3, 2, 1 (outgoing Speeds 10, 20, 30, 40).
DOUBLE_BATTLE_TEST("GC switch order V25 reference: four Intimidates [doubles]")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(10); }
        PLAYER(SPECIES_WYNAUT) { Speed(30); }
        PLAYER(SPECIES_GYARADOS) { Speed(1); Ability(ABILITY_INTIMIDATE); }
        PLAYER(SPECIES_GYARADOS) { Speed(1); Ability(ABILITY_INTIMIDATE); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(20); }
        OPPONENT(SPECIES_WYNAUT) { Speed(40); }
        OPPONENT(SPECIES_GYARADOS) { Speed(1); Ability(ABILITY_INTIMIDATE); }
        OPPONENT(SPECIES_GYARADOS) { Speed(1); Ability(ABILITY_INTIMIDATE); }
    } WHEN {
        TURN { SWITCH(playerLeft, 2); SWITCH(opponentLeft, 2); SWITCH(playerRight, 3); SWITCH(opponentRight, 3); }
    } SCENE {
        ABILITY_POPUP(playerLeft, ABILITY_INTIMIDATE);
        ABILITY_POPUP(opponentRight, ABILITY_INTIMIDATE);
        ABILITY_POPUP(playerRight, ABILITY_INTIMIDATE);
        ABILITY_POPUP(opponentLeft, ABILITY_INTIMIDATE);
    } THEN {
        Test_MgbaPrintf("SWREF intimidate4 stages=%d,%d,%d,%d", playerLeft->statStages[STAT_ATK],
                        opponentLeft->statStages[STAT_ATK], playerRight->statStages[STAT_ATK],
                        opponentRight->statStages[STAT_ATK]);
        EXPECT_EQ(playerLeft->statStages[STAT_ATK], DEFAULT_STAT_STAGE - 2);
        EXPECT_EQ(opponentLeft->statStages[STAT_ATK], DEFAULT_STAT_STAGE);
        EXPECT_EQ(playerRight->statStages[STAT_ATK], DEFAULT_STAT_STAGE - 1);
        EXPECT_EQ(opponentRight->statStages[STAT_ATK], DEFAULT_STAT_STAGE - 1);
    }
}

SINGLE_BATTLE_TEST("GC switch order V25 reference: both switch, two terrain setters")
{
    u32 speed = 0;
    PARAMETRIZE { speed = 100; }
    PARAMETRIZE { speed = 50; }
    PARAMETRIZE { speed = 1; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(speed); }
        PLAYER(SPECIES_TAPU_KOKO) { Speed(speed); Ability(ABILITY_ELECTRIC_SURGE); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(50); }
        OPPONENT(SPECIES_TAPU_LELE) { Speed(50); Ability(ABILITY_PSYCHIC_SURGE); }
    } WHEN {
        TURN { SWITCH(player, 1); SWITCH(opponent, 1); }
    } SCENE {
        ABILITY_POPUP(player, ABILITY_ELECTRIC_SURGE);
        ABILITY_POPUP(opponent, ABILITY_PSYCHIC_SURGE);
    } THEN {
        Test_MgbaPrintf("SWREF terrain playerSpeed=%d terrain=%d", speed, gFieldTimers.terrain);
        EXPECT_EQ(gFieldTimers.terrain, B_TERRAIN_PSYCHIC);
    }
}

// The player faster than the foe: the same order as slower
// (gc_switch_order_reference.c holds the slower one).
SINGLE_BATTLE_TEST("GC switch order V25 reference: both switch, two Intimidates, the player faster or slower")
{
    u32 speed = 0;
    PARAMETRIZE { speed = 100; }
    PARAMETRIZE { speed = 1; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(speed); }
        PLAYER(SPECIES_GYARADOS) { Speed(speed); Ability(ABILITY_INTIMIDATE); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(50); }
        OPPONENT(SPECIES_GYARADOS) { Speed(50); Ability(ABILITY_INTIMIDATE); }
    } WHEN {
        TURN { SWITCH(player, 1); SWITCH(opponent, 1); }
    } THEN {
        Test_MgbaPrintf("SWREF intimidate2 playerSpeed=%d stages=%d,%d", speed, player->statStages[STAT_ATK],
                        opponent->statStages[STAT_ATK]);
        EXPECT_EQ(player->statStages[STAT_ATK], DEFAULT_STAT_STAGE - 1);
        EXPECT_EQ(opponent->statStages[STAT_ATK], DEFAULT_STAT_STAGE);
    }
}

// One side switches, the other moves: the switch comes before any move,
// a priority move of a faster Pokemon included, and the move hits the entrant.
SINGLE_BATTLE_TEST("GC switch order V25 reference: a switch comes before a priority move, for either side")
{
    bool32 playerSwitches = FALSE;
    PARAMETRIZE { playerSwitches = TRUE; }
    PARAMETRIZE { playerSwitches = FALSE; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(playerSwitches ? 1 : 100); }
        PLAYER(SPECIES_POLITOED) { Speed(1); Ability(ABILITY_DRIZZLE); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(playerSwitches ? 100 : 1); }
        OPPONENT(SPECIES_POLITOED) { Speed(1); Ability(ABILITY_DRIZZLE); }
    } WHEN {
        if (playerSwitches)
            TURN { SWITCH(player, 1); MOVE(opponent, MOVE_QUICK_ATTACK); }
        else
            TURN { SWITCH(opponent, 1); MOVE(player, MOVE_QUICK_ATTACK); }
    } SCENE {
        if (playerSwitches)
        {
            ABILITY_POPUP(player, ABILITY_DRIZZLE);
            ANIMATION(ANIM_TYPE_MOVE, MOVE_QUICK_ATTACK, opponent);
            HP_BAR(player);
        }
        else
        {
            ABILITY_POPUP(opponent, ABILITY_DRIZZLE);
            ANIMATION(ANIM_TYPE_MOVE, MOVE_QUICK_ATTACK, player);
            HP_BAR(opponent);
        }
    }
}

// The weather a switch brings counts for the order of the moves after it.
DOUBLE_BATTLE_TEST("GC switch order V25 reference: a switch's weather reorders the moves of the turn [doubles]")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(10); }
        PLAYER(SPECIES_WYNAUT) { Speed(5); }
        PLAYER_SETTERS
        OPPONENT(SPECIES_LUDICOLO) { Speed(20); Ability(ABILITY_SWIFT_SWIM); }
        OPPONENT(SPECIES_WYNAUT) { Speed(30); }
    } WHEN {
        TURN { SWITCH(playerLeft, 2); MOVE(opponentLeft, MOVE_HARDEN); MOVE(opponentRight, MOVE_HARDEN);
               MOVE(playerRight, MOVE_HARDEN); }
    } SCENE {
        ABILITY_POPUP(playerLeft, ABILITY_DRIZZLE);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_HARDEN, opponentLeft);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_HARDEN, opponentRight);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_HARDEN, playerRight);
    }
}

// Not a chosen switch: a pivot move is a move. The slower opponent's switch
// comes first and the pivot's entrant sets the last weather.
SINGLE_BATTLE_TEST("GC switch order V25 reference: a pivot move comes after a chosen switch")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(100); }
        PLAYER(SPECIES_POLITOED) { Speed(100); Ability(ABILITY_DRIZZLE); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(1); }
        OPPONENT(SPECIES_NINETALES) { Speed(1); Ability(ABILITY_DROUGHT); }
    } WHEN {
        TURN { SWITCH(opponent, 1); MOVE(player, MOVE_U_TURN); SEND_OUT(player, 1); }
    } SCENE {
        ABILITY_POPUP(opponent, ABILITY_DROUGHT);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_U_TURN, player);
        ABILITY_POPUP(player, ABILITY_DRIZZLE);
    } THEN {
        EXPECT(gBattleWeather & B_WEATHER_RAIN);
    }
}

// Replacements after faints: all enter, then their entry abilities run by the
// entrants' own Speeds, fastest first. Battler order plays no part.
DOUBLE_BATTLE_TEST("GC switch order V25 reference: replacements after faints run by the entrants' Speed [doubles]")
{
    bool32 rising = FALSE;
    PARAMETRIZE { rising = TRUE; }
    PARAMETRIZE { rising = FALSE; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(5); HP(1); Status1(STATUS1_POISON); }
        PLAYER(SPECIES_WYNAUT) { Speed(5); HP(1); Status1(STATUS1_POISON); }
        PLAYER(SPECIES_POLITOED) { Speed(rising ? 10 : 40); Ability(ABILITY_DRIZZLE); }
        PLAYER(SPECIES_HIPPOWDON) { Speed(rising ? 30 : 20); Ability(ABILITY_SAND_STREAM); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(5); HP(1); Status1(STATUS1_POISON); }
        OPPONENT(SPECIES_WYNAUT) { Speed(5); HP(1); Status1(STATUS1_POISON); }
        OPPONENT(SPECIES_NINETALES) { Speed(rising ? 20 : 30); Ability(ABILITY_DROUGHT); }
        OPPONENT(SPECIES_ABOMASNOW) { Speed(rising ? 40 : 10); Ability(ABILITY_SNOW_WARNING); }
    } WHEN {
        TURN { SEND_OUT(playerLeft, 2); SEND_OUT(opponentLeft, 2); SEND_OUT(playerRight, 3); SEND_OUT(opponentRight, 3); }
        TURN {}
    } SCENE {
        if (rising)
        {
            ABILITY_POPUP(opponentRight, ABILITY_SNOW_WARNING);
            ABILITY_POPUP(playerRight, ABILITY_SAND_STREAM);
            ABILITY_POPUP(opponentLeft, ABILITY_DROUGHT);
            ABILITY_POPUP(playerLeft, ABILITY_DRIZZLE);
        }
        else
        {
            ABILITY_POPUP(playerLeft, ABILITY_DRIZZLE);
            ABILITY_POPUP(opponentLeft, ABILITY_DROUGHT);
            ABILITY_POPUP(playerRight, ABILITY_SAND_STREAM);
            ABILITY_POPUP(opponentRight, ABILITY_SNOW_WARNING);
        }
    } THEN {
        Test_MgbaPrintf("SWREF replacements4 rising=%d", rising);
    }
}
