#include "global.h"
#include "test/battle.h"

// M4-B1g (gba-gc-extension docs/b1g-switch-order.md): the switch Labs that have
// a reference (all of L285-L296 but L286, V24's order, and L295, a Triple),
// played in this build with the Labs' Pokemon, Speeds and plan. SCENE states
// the order; the SWLREF line gives what it leaves behind, for
// tools/switch_lab_expected.py: the weather and terrain, and the Attack stages
// of player left, opponent left, player right, opponent right.

#define LEAD(speed) { Ability(ABILITY_IMMUNITY); Level(50); MaxHP(999); HP(999); Attack(100); Defense(100); \
                      SpAttack(100); SpDefense(100); Speed(speed); }
#define SETTER(ability, speed) { Ability(ability); Level(50); MaxHP(999); HP(999); Attack(100); Defense(100); \
                                 SpAttack(100); SpDefense(100); Speed(speed); }

static void PrintDouble(u32 lab)
{
    Test_MgbaPrintf("SWLREF lab=%d rain=%d sun=%d terrain=%d atk=%d,%d,%d,%d", lab,
                    (gBattleWeather & B_WEATHER_RAIN) != 0, (gBattleWeather & B_WEATHER_SUN) != 0, gFieldTimers.terrain,
                    gBattleMons[0].statStages[STAT_ATK] - DEFAULT_STAT_STAGE, gBattleMons[1].statStages[STAT_ATK] - DEFAULT_STAT_STAGE,
                    gBattleMons[2].statStages[STAT_ATK] - DEFAULT_STAT_STAGE, gBattleMons[3].statStages[STAT_ATK] - DEFAULT_STAT_STAGE);
}

static void PrintSingle(u32 lab)
{
    Test_MgbaPrintf("SWLREF lab=%d rain=%d sun=%d terrain=%d atk=%d,%d,%d,%d", lab,
                    (gBattleWeather & B_WEATHER_RAIN) != 0, (gBattleWeather & B_WEATHER_SUN) != 0, gFieldTimers.terrain,
                    gBattleMons[0].statStages[STAT_ATK] - DEFAULT_STAT_STAGE, gBattleMons[1].statStages[STAT_ATK] - DEFAULT_STAT_STAGE, 0, 0);
}

DOUBLE_BATTLE_TEST("GC switch Lab reference: L285, L287-L290, the player's two switches")
{
    u32 lab = 0, left = 0, right = 0, first = 0, second = 0, firstAbility = 0, secondAbility = 0;
    PARAMETRIZE { lab = 285; left = 50; right = 100; first = SPECIES_POLITOED; second = SPECIES_NINETALES;
                  firstAbility = ABILITY_DRIZZLE; secondAbility = ABILITY_DROUGHT; }
    PARAMETRIZE { lab = 287; left = 100; right = 50; first = SPECIES_POLITOED; second = SPECIES_NINETALES;
                  firstAbility = ABILITY_DRIZZLE; secondAbility = ABILITY_DROUGHT; }
    PARAMETRIZE { lab = 288; left = 50; right = 100; first = SPECIES_TAPU_KOKO; second = SPECIES_TAPU_LELE;
                  firstAbility = ABILITY_ELECTRIC_SURGE; secondAbility = ABILITY_PSYCHIC_SURGE; }
    PARAMETRIZE { lab = 289; left = 50; right = 100; first = SPECIES_GYARADOS; second = SPECIES_GYARADOS;
                  firstAbility = ABILITY_INTIMIDATE; secondAbility = ABILITY_INTIMIDATE; }
    PARAMETRIZE { lab = 290; left = 100; right = 100; first = SPECIES_POLITOED; second = SPECIES_NINETALES;
                  firstAbility = ABILITY_DRIZZLE; secondAbility = ABILITY_DROUGHT; }
    GIVEN {
        PLAYER(SPECIES_SNORLAX) LEAD(left)
        PLAYER(SPECIES_SNORLAX) LEAD(right)
        PLAYER(first) SETTER(firstAbility, 50)
        PLAYER(second) SETTER(secondAbility, 50)
        OPPONENT(SPECIES_SNORLAX) LEAD(40)
        OPPONENT(SPECIES_SNORLAX) LEAD(60)
    } WHEN {
        TURN { SWITCH(playerLeft, 2); SWITCH(playerRight, 3); MOVE(opponentLeft, MOVE_HARDEN); MOVE(opponentRight, MOVE_HARDEN); }
    } SCENE {
        ABILITY_POPUP(playerLeft, firstAbility);
        ABILITY_POPUP(playerRight, secondAbility);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_HARDEN, opponentRight);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_HARDEN, opponentLeft);
    } THEN {
        PrintDouble(lab);
    }
}

DOUBLE_BATTLE_TEST("GC switch Lab reference: L291, one switch whose rain reorders the foes")
{
    GIVEN {
        PLAYER(SPECIES_SNORLAX) LEAD(50)
        PLAYER(SPECIES_SNORLAX) LEAD(30)
        PLAYER(SPECIES_POLITOED) SETTER(ABILITY_DRIZZLE, 50)
        OPPONENT(SPECIES_LUDICOLO) SETTER(ABILITY_SWIFT_SWIM, 40)
        OPPONENT(SPECIES_SNORLAX) LEAD(60)
    } WHEN {
        TURN { SWITCH(playerLeft, 2); MOVE(playerRight, MOVE_HARDEN); MOVE(opponentLeft, MOVE_HARDEN); MOVE(opponentRight, MOVE_HARDEN); }
    } SCENE {
        ABILITY_POPUP(playerLeft, ABILITY_DRIZZLE);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_HARDEN, opponentLeft);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_HARDEN, opponentRight);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_HARDEN, playerRight);
    } THEN {
        PrintDouble(291);
    }
}

DOUBLE_BATTLE_TEST("GC switch Lab reference: L292, two replacements by their own Speed")
{
    GIVEN {
        PLAYER(SPECIES_MAGIKARP) { Ability(ABILITY_SWIFT_SWIM); Level(50); MaxHP(999); HP(9); Speed(50); Status1(STATUS1_POISON); }
        PLAYER(SPECIES_MAGIKARP) { Ability(ABILITY_SWIFT_SWIM); Level(50); MaxHP(999); HP(9); Speed(100); Status1(STATUS1_POISON); }
        PLAYER(SPECIES_POLITOED) SETTER(ABILITY_DRIZZLE, 60)
        PLAYER(SPECIES_NINETALES) SETTER(ABILITY_DROUGHT, 90)
        OPPONENT(SPECIES_SNORLAX) LEAD(40)
        OPPONENT(SPECIES_SNORLAX) LEAD(60)
    } WHEN {
        TURN { MOVE(playerLeft, MOVE_HARDEN); MOVE(playerRight, MOVE_HARDEN); MOVE(opponentLeft, MOVE_HARDEN);
               MOVE(opponentRight, MOVE_HARDEN); SEND_OUT(playerLeft, 2); SEND_OUT(playerRight, 3); }
        TURN {}
    } SCENE {
        ABILITY_POPUP(playerRight, ABILITY_DROUGHT);
        ABILITY_POPUP(playerLeft, ABILITY_DRIZZLE);
    } THEN {
        PrintDouble(292);
    }
}

SINGLE_BATTLE_TEST("GC switch Lab reference: L293, a pivot move")
{
    GIVEN {
        PLAYER(SPECIES_SNORLAX) LEAD(100)
        PLAYER(SPECIES_POLITOED) SETTER(ABILITY_DRIZZLE, 50)
        OPPONENT(SPECIES_SNORLAX) LEAD(50)
    } WHEN {
        TURN { MOVE(player, MOVE_U_TURN); SEND_OUT(player, 1); MOVE(opponent, MOVE_HARDEN); }
    } SCENE {
        ANIMATION(ANIM_TYPE_MOVE, MOVE_U_TURN, player);
        ABILITY_POPUP(player, ABILITY_DRIZZLE);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_HARDEN, opponent);
    } THEN {
        PrintSingle(293);
    }
}

SINGLE_BATTLE_TEST("GC switch Lab reference: L294, a switch and then Roar")
{
    GIVEN {
        PLAYER(SPECIES_SNORLAX) LEAD(50)
        PLAYER(SPECIES_POLITOED) SETTER(ABILITY_DRIZZLE, 50)
        PLAYER(SPECIES_SNORLAX) LEAD(50)
        OPPONENT(SPECIES_SNORLAX) LEAD(100)
    } WHEN {
        TURN { SWITCH(player, 1); MOVE(opponent, MOVE_ROAR); }
    } SCENE {
        ABILITY_POPUP(player, ABILITY_DRIZZLE);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_ROAR, opponent);
    } THEN {
        EXPECT_NE(gBattlerPartyIndexes[B_BATTLER_0], 1);
        PrintSingle(294);
    }
}

DOUBLE_BATTLE_TEST("GC switch Lab reference: L296, a Choice Scarf holder leaves with its partner and comes back")
{
    GIVEN {
        PLAYER(SPECIES_SNORLAX) { Ability(ABILITY_IMMUNITY); Level(50); MaxHP(999); HP(999); Attack(100); Defense(100);
                                  SpAttack(100); SpDefense(100); Speed(50); Item(ITEM_CHOICE_SCARF);
                                  Moves(MOVE_SCRATCH, MOVE_GROWL); }
        PLAYER(SPECIES_SNORLAX) LEAD(100)
        PLAYER(SPECIES_POLITOED) SETTER(ABILITY_DRIZZLE, 50)
        PLAYER(SPECIES_NINETALES) SETTER(ABILITY_DROUGHT, 50)
        OPPONENT(SPECIES_SNORLAX) LEAD(40)
        OPPONENT(SPECIES_SNORLAX) LEAD(60)
    } WHEN {
        TURN { MOVE(playerLeft, MOVE_SCRATCH, target: opponentLeft); }
        TURN { SWITCH(playerLeft, 2); SWITCH(playerRight, 3); }
        TURN { SWITCH(playerLeft, 0); }
        TURN { MOVE(playerLeft, MOVE_GROWL); }  // Scratch's lock is gone
    } SCENE {
        ANIMATION(ANIM_TYPE_MOVE, MOVE_SCRATCH, playerLeft);
        ABILITY_POPUP(playerLeft, ABILITY_DRIZZLE);
        ABILITY_POPUP(playerRight, ABILITY_DROUGHT);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_GROWL, playerLeft);
    } THEN {
        PrintDouble(296);
    }
}
