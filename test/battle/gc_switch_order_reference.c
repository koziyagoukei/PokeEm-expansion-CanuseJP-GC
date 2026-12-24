#include "global.h"
#include "test/battle.h"

// M4-B1f-0 measurements for the same-turn switch mismatch (gba-gc-extension
// docs/b1f-e8-design.md 3, the GC side: tools/switch_order_probe.c). In this
// build SetActionsAndBattlersTurnOrder puts the switches first in battler
// order. In a Single that is the whole order (with three or four switches in a
// Double the later ones are sorted by Speed after each action:
// gc_switch_order_v25_reference.c, M4-B1g); replacements after faints
// enter together and their entry abilities run in Speed order
// (battle_switch_in.c). Each case prints ORDREF lines (the weather left,
// which shows whose entry ability came last); the voluntary cases also state
// the order of the ability pop-ups.

ASSUMPTIONS
{
    ASSUME(GetSpeciesAbility(SPECIES_POLITOED, 2) == ABILITY_DRIZZLE);
    ASSUME(GetSpeciesAbility(SPECIES_NINETALES, 2) == ABILITY_DROUGHT);
}

static void PrintWeather(const char *what, u32 playerSpeed)
{
    Test_MgbaPrintf("ORDREF %s playerSpeed=%d rain=%d sun=%d", what, playerSpeed,
                    (gBattleWeather & B_WEATHER_RAIN) != 0, (gBattleWeather & B_WEATHER_SUN) != 0);
}

SINGLE_BATTLE_TEST("GC switch order reference: both switch in one turn, two weather setters")
{
    u32 playerSpeed = 0;
    PARAMETRIZE { playerSpeed = 100; }
    PARAMETRIZE { playerSpeed = 50; }  // the same Speed as the foe
    PARAMETRIZE { playerSpeed = 1; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(playerSpeed); }
        PLAYER(SPECIES_POLITOED) { Speed(playerSpeed); Ability(ABILITY_DRIZZLE); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(50); }
        OPPONENT(SPECIES_NINETALES) { Speed(50); Ability(ABILITY_DROUGHT); }
    } WHEN {
        TURN { SWITCH(player, 1); SWITCH(opponent, 1); }
        TURN {}
    } SCENE {
        ABILITY_POPUP(player, ABILITY_DRIZZLE);
        ABILITY_POPUP(opponent, ABILITY_DROUGHT);
    } THEN {
        PrintWeather("voluntary", playerSpeed);
        EXPECT(gBattleWeather & B_WEATHER_SUN);
    }
}

SINGLE_BATTLE_TEST("GC switch order reference: both switch in one turn, two Intimidates (the player slower)")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(1); }
        PLAYER(SPECIES_GYARADOS) { Speed(1); Ability(ABILITY_INTIMIDATE); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(50); }
        OPPONENT(SPECIES_GYARADOS) { Speed(50); Ability(ABILITY_INTIMIDATE); }
    } WHEN {
        TURN { SWITCH(player, 1); SWITCH(opponent, 1); }
    } SCENE {
        ABILITY_POPUP(player, ABILITY_INTIMIDATE);
        ABILITY_POPUP(opponent, ABILITY_INTIMIDATE);
    } THEN {
        // Each switch runs to its end (entry ability included) before the
        // next: the player's Intimidate lowers the opponent's Wobbuffet, which
        // then leaves (its stages go with it); the opponent's Gyarados comes in
        // and lowers the player's Gyarados. Measured on the device: 5 vs 6.
        Test_MgbaPrintf("ORDREF intimidate player=%d opponent=%d", player->statStages[STAT_ATK],
                        opponent->statStages[STAT_ATK]);
        EXPECT_EQ(player->statStages[STAT_ATK], DEFAULT_STAT_STAGE - 1);
        EXPECT_EQ(opponent->statStages[STAT_ATK], DEFAULT_STAT_STAGE);
    }
}

// Both leads faint in one turn (poisoned at 1 HP); the replacements are two
// weather setters. Printed only: the order of their entry abilities.
SINGLE_BATTLE_TEST("GC switch order reference: both replacements after faints, two weather setters (measured)")
{
    u32 playerSpeed = 0;
    PARAMETRIZE { playerSpeed = 100; }
    PARAMETRIZE { playerSpeed = 1; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(playerSpeed); HP(1); Status1(STATUS1_POISON); }
        PLAYER(SPECIES_POLITOED) { Speed(playerSpeed); Ability(ABILITY_DRIZZLE); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(50); HP(1); Status1(STATUS1_POISON); }
        OPPONENT(SPECIES_NINETALES) { Speed(50); Ability(ABILITY_DROUGHT); }
    } WHEN {
        TURN { SEND_OUT(player, 1); SEND_OUT(opponent, 1); }
        TURN {}
    } THEN {
        PrintWeather("replacements", playerSpeed);
    }
}

// One side switches by choice, the other is dragged in by Roar in the same
// turn (the player's lead is slower and roars after the foe's switch).
SINGLE_BATTLE_TEST("GC switch order reference: a switch and a Roar in one turn (measured)")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(1); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(50); }
        OPPONENT(SPECIES_NINETALES) { Speed(50); Ability(ABILITY_DROUGHT); }
        OPPONENT(SPECIES_POLITOED) { Speed(50); Ability(ABILITY_DRIZZLE); }
    } WHEN {
        TURN { SWITCH(opponent, 1); MOVE(player, MOVE_ROAR); }
    } THEN {
        PrintWeather("switch+roar", 1);
        Test_MgbaPrintf("ORDREF switch+roar foeParty=%d", gBattlerPartyIndexes[B_BATTLER_1]);
    }
}
