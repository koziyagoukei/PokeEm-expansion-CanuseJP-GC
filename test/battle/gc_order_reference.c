#include "global.h"
#include "test/battle.h"

// M4-B1e Expansion references for the later turn-order stage (gba-gc-extension
// docs/b1e-order-design.md): Quick Claw, Lagging Tail and Custap Berry as this
// build plays them. They are the reference specification of the GC's turn
// order work, not general descriptions of the official games. Each case
// states the order (the moves' animations), whether the item's message shows
// (ITEM_POPUP) and, in THEN, whether the item is still held.
// Reading of src/battle_main.c that the cases test:
//   - SetActionsAndBattlersTurnOrder draws RNG_QUICK_CLAW (holdEffectParam,
//     20%) once a turn for each battler that does not switch, before sorting;
//   - TryChangingTurnOrderEffects marks Quick Claw (the draw) and Custap
//     (HasEnoughHpToEatBerry: HP <= max HP / 4, Gluttony <= max HP / 2) as
//     "quick"; Lagging Tail is marked when the move is chosen;
//   - GetWhichBattlerFasterArgs: within one priority, quick before not quick,
//     then slow (Lagging Tail, Stall) after not slow, else Speed (Trick Room
//     reverses only Speed), else the turn's speed-tie order;
//   - CheckChangingTurnOrderEffects shows Quick Claw / eats Custap at the
//     start of the turn for a holder that uses a move (not Focus Punch, not
//     asleep, not Truant's idle turn), whether or not the order changed.
// Everyone is Wobbuffet (Celebrate when no move is given), 999 HP unless set.

// The draw comes before the turn's first action, where the test runner does
// not apply a TURN's WITH_RNG; an unrigged RandomPercentage returns its last
// value (TRUE) there. So the claw always activates in these tests, and the
// cases where it does not are measured with PASSES_RANDOMLY (8 in 10).

ASSUMPTIONS
{
    ASSUME(gItemsInfo[ITEM_QUICK_CLAW].holdEffect == HOLD_EFFECT_QUICK_CLAW);
    ASSUME(gItemsInfo[ITEM_QUICK_CLAW].holdEffectParam == 20);
    ASSUME(gItemsInfo[ITEM_LAGGING_TAIL].holdEffect == HOLD_EFFECT_LAGGING_TAIL);
    ASSUME(gItemsInfo[ITEM_CUSTAP_BERRY].holdEffect == HOLD_EFFECT_CUSTAP_BERRY);
    ASSUME(GetMovePriority(MOVE_QUICK_ATTACK) == 1);
}

// ------------------------------------------------------------ Quick Claw

SINGLE_BATTLE_TEST("GC order reference: Quick Claw activated: the slower holder moves first and keeps the claw")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(1); Item(ITEM_QUICK_CLAW); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(100); }
    } WHEN {
        TURN { MOVE(player, MOVE_SCRATCH); }
        TURN { MOVE(player, MOVE_SCRATCH); }
    } SCENE {
        ITEM_POPUP(player, ITEM_QUICK_CLAW);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_SCRATCH, player);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_CELEBRATE, opponent);
        ITEM_POPUP(player, ITEM_QUICK_CLAW);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_SCRATCH, player);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_CELEBRATE, opponent);
    } THEN {
        EXPECT_EQ(player->item, ITEM_QUICK_CLAW);
    }
}

SINGLE_BATTLE_TEST("GC order reference: Quick Claw not activated: Speed decides, no message")
{
    PASSES_RANDOMLY(8, 10, RNG_QUICK_CLAW);
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(1); Item(ITEM_QUICK_CLAW); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(100); }
    } WHEN {
        TURN { MOVE(player, MOVE_SCRATCH); }
    } SCENE {
        NONE_OF { ITEM_POPUP(player, ITEM_QUICK_CLAW); }
        ANIMATION(ANIM_TYPE_MOVE, MOVE_CELEBRATE, opponent);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_SCRATCH, player);
    } THEN {
        EXPECT_EQ(player->item, ITEM_QUICK_CLAW);
    }
}

SINGLE_BATTLE_TEST("GC order reference: Quick Claw activated on both sides: Speed decides")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(1); Item(ITEM_QUICK_CLAW); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(100); Item(ITEM_QUICK_CLAW); }
    } WHEN {
        TURN { MOVE(player, MOVE_SCRATCH); }
    } SCENE {
        ANIMATION(ANIM_TYPE_MOVE, MOVE_CELEBRATE, opponent);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_SCRATCH, player);
    }
}

SINGLE_BATTLE_TEST("GC order reference: Quick Claw does not beat a higher priority, its message still shows")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(100); Item(ITEM_QUICK_CLAW); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(1); }
    } WHEN {
        TURN { MOVE(player, MOVE_SCRATCH); MOVE(opponent, MOVE_QUICK_ATTACK); }
    } SCENE {
        ITEM_POPUP(player, ITEM_QUICK_CLAW);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_QUICK_ATTACK, opponent);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_SCRATCH, player);
    }
}

SINGLE_BATTLE_TEST("GC order reference: Quick Claw within the same priority bracket (+1) moves first")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(1); Item(ITEM_QUICK_CLAW); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(100); }
    } WHEN {
        TURN { MOVE(player, MOVE_QUICK_ATTACK); MOVE(opponent, MOVE_QUICK_ATTACK); }
    } SCENE {
        ITEM_POPUP(player, ITEM_QUICK_CLAW);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_QUICK_ATTACK, player);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_QUICK_ATTACK, opponent);
    }
}

SINGLE_BATTLE_TEST("GC order reference: Quick Claw under Trick Room: the faster holder moves first")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(100); Item(ITEM_QUICK_CLAW); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(1); }
    } WHEN {
        TURN { MOVE(player, MOVE_SCRATCH); MOVE(opponent, MOVE_TRICK_ROOM); }
        TURN { MOVE(player, MOVE_SCRATCH); }
    } SCENE {
        ANIMATION(ANIM_TYPE_MOVE, MOVE_SCRATCH, player);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_TRICK_ROOM, opponent);
        ITEM_POPUP(player, ITEM_QUICK_CLAW);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_SCRATCH, player);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_CELEBRATE, opponent);
    }
}

SINGLE_BATTLE_TEST("GC order reference: Quick Claw does nothing for a Klutz holder")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(1); Ability(ABILITY_KLUTZ); Item(ITEM_QUICK_CLAW); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(100); }
    } WHEN {
        TURN { MOVE(player, MOVE_SCRATCH); }
    } SCENE {
        NONE_OF { ITEM_POPUP(player, ITEM_QUICK_CLAW); }
        ANIMATION(ANIM_TYPE_MOVE, MOVE_CELEBRATE, opponent);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_SCRATCH, player);
    }
}

SINGLE_BATTLE_TEST("GC order reference: Quick Claw holder that switches: no message, the claw stays")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(1); Item(ITEM_QUICK_CLAW); }
        PLAYER(SPECIES_WYNAUT) { Speed(1); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(100); }
    } WHEN {
        TURN { SWITCH(player, 1); MOVE(opponent, MOVE_CELEBRATE); }
    } SCENE {
        NONE_OF { ITEM_POPUP(player, ITEM_QUICK_CLAW); }
        ANIMATION(ANIM_TYPE_MOVE, MOVE_CELEBRATE, opponent);
    } THEN {
        EXPECT_EQ(GetMonData(&gParties[B_TRAINER_PLAYER][0], MON_DATA_HELD_ITEM), ITEM_QUICK_CLAW);
    }
}

// The draw: 20% (2 in 10), once a turn for the holder.
SINGLE_BATTLE_TEST("GC order reference: Quick Claw activates 20% of the turns")
{
    PASSES_RANDOMLY(2, 10, RNG_QUICK_CLAW);
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(1); Item(ITEM_QUICK_CLAW); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(100); }
    } WHEN {
        TURN { MOVE(player, MOVE_SCRATCH); }
    } SCENE {
        ANIMATION(ANIM_TYPE_MOVE, MOVE_SCRATCH, player);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_CELEBRATE, opponent);
    }
}

// ------------------------------------------------------------ Lagging Tail

SINGLE_BATTLE_TEST("GC order reference: Lagging Tail: the faster holder moves last, no message, kept")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(100); Item(ITEM_LAGGING_TAIL); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(1); }
    } WHEN {
        TURN { MOVE(player, MOVE_SCRATCH); }
        TURN { MOVE(player, MOVE_SCRATCH); }
    } SCENE {
        NONE_OF { ITEM_POPUP(player, ITEM_LAGGING_TAIL); }
        ANIMATION(ANIM_TYPE_MOVE, MOVE_CELEBRATE, opponent);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_SCRATCH, player);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_CELEBRATE, opponent);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_SCRATCH, player);
    } THEN {
        EXPECT_EQ(player->item, ITEM_LAGGING_TAIL);
    }
}

SINGLE_BATTLE_TEST("GC order reference: Lagging Tail on both sides: Speed decides")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(100); Item(ITEM_LAGGING_TAIL); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(1); Item(ITEM_LAGGING_TAIL); }
    } WHEN {
        TURN { MOVE(player, MOVE_SCRATCH); }
    } SCENE {
        ANIMATION(ANIM_TYPE_MOVE, MOVE_SCRATCH, player);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_CELEBRATE, opponent);
    }
}

SINGLE_BATTLE_TEST("GC order reference: Lagging Tail does not undo a higher priority")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(1); Item(ITEM_LAGGING_TAIL); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(100); }
    } WHEN {
        TURN { MOVE(player, MOVE_QUICK_ATTACK); MOVE(opponent, MOVE_SCRATCH); }
    } SCENE {
        ANIMATION(ANIM_TYPE_MOVE, MOVE_QUICK_ATTACK, player);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_SCRATCH, opponent);
    }
}

SINGLE_BATTLE_TEST("GC order reference: Lagging Tail under Trick Room: the slower holder still moves last")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(1); Item(ITEM_LAGGING_TAIL); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(100); }
    } WHEN {
        TURN { MOVE(opponent, MOVE_TRICK_ROOM); }
        TURN { MOVE(player, MOVE_SCRATCH); }
    } SCENE {
        // Turn 1: Trick Room has priority -7.
        ANIMATION(ANIM_TYPE_MOVE, MOVE_CELEBRATE, player);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_TRICK_ROOM, opponent);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_CELEBRATE, opponent);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_SCRATCH, player);
    }
}

SINGLE_BATTLE_TEST("GC order reference: Lagging Tail against an activated Quick Claw: the claw first")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(100); Item(ITEM_LAGGING_TAIL); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(1); Item(ITEM_QUICK_CLAW); }
    } WHEN {
        TURN { MOVE(player, MOVE_SCRATCH); }
    } SCENE {
        ITEM_POPUP(opponent, ITEM_QUICK_CLAW);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_CELEBRATE, opponent);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_SCRATCH, player);
    }
}

// ------------------------------------------------------------ Custap Berry

SINGLE_BATTLE_TEST("GC order reference: Custap at HP 249 of 999 (1/4, rounded down): first, eaten")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(1); MaxHP(999); HP(249); Item(ITEM_CUSTAP_BERRY); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(100); }
    } WHEN {
        TURN { MOVE(player, MOVE_SCRATCH); }
        TURN { MOVE(player, MOVE_SCRATCH); }
    } SCENE {
        ITEM_POPUP(player, ITEM_CUSTAP_BERRY);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_SCRATCH, player);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_CELEBRATE, opponent);
        // Turn 2: eaten, Speed decides.
        ANIMATION(ANIM_TYPE_MOVE, MOVE_CELEBRATE, opponent);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_SCRATCH, player);
    } THEN {
        EXPECT_EQ(player->item, ITEM_NONE);
    }
}

SINGLE_BATTLE_TEST("GC order reference: Custap at HP 250 of 999: not eaten, Speed decides")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(1); MaxHP(999); HP(250); Item(ITEM_CUSTAP_BERRY); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(100); }
    } WHEN {
        TURN { MOVE(player, MOVE_SCRATCH); }
    } SCENE {
        NONE_OF { ITEM_POPUP(player, ITEM_CUSTAP_BERRY); }
        ANIMATION(ANIM_TYPE_MOVE, MOVE_CELEBRATE, opponent);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_SCRATCH, player);
    } THEN {
        EXPECT_EQ(player->item, ITEM_CUSTAP_BERRY);
    }
}

SINGLE_BATTLE_TEST("GC order reference: Custap with Gluttony at HP 499 of 999 (1/2): first, eaten")
{
    GIVEN {
        PLAYER(SPECIES_BELLSPROUT) { Speed(1); MaxHP(999); HP(499); Ability(ABILITY_GLUTTONY); Item(ITEM_CUSTAP_BERRY); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(100); }
    } WHEN {
        TURN { MOVE(player, MOVE_SCRATCH); }
    } SCENE {
        ITEM_POPUP(player, ITEM_CUSTAP_BERRY);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_SCRATCH, player);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_CELEBRATE, opponent);
    } THEN {
        EXPECT_EQ(player->item, ITEM_NONE);
    }
}

SINGLE_BATTLE_TEST("GC order reference: Custap with Gluttony at HP 500 of 999: not eaten")
{
    GIVEN {
        PLAYER(SPECIES_BELLSPROUT) { Speed(1); MaxHP(999); HP(500); Ability(ABILITY_GLUTTONY); Item(ITEM_CUSTAP_BERRY); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(100); }
    } WHEN {
        TURN { MOVE(player, MOVE_SCRATCH); }
    } SCENE {
        NONE_OF { ITEM_POPUP(player, ITEM_CUSTAP_BERRY); }
        ANIMATION(ANIM_TYPE_MOVE, MOVE_CELEBRATE, opponent);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_SCRATCH, player);
    } THEN {
        EXPECT_EQ(player->item, ITEM_CUSTAP_BERRY);
    }
}

SINGLE_BATTLE_TEST("GC order reference: Custap is eaten by a holder that is faster anyway")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(100); MaxHP(999); HP(100); Item(ITEM_CUSTAP_BERRY); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(1); }
    } WHEN {
        TURN { MOVE(player, MOVE_SCRATCH); }
    } SCENE {
        ITEM_POPUP(player, ITEM_CUSTAP_BERRY);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_SCRATCH, player);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_CELEBRATE, opponent);
    } THEN {
        EXPECT_EQ(player->item, ITEM_NONE);
    }
}

SINGLE_BATTLE_TEST("GC order reference: Custap is eaten although the foe's higher priority still moves first")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(100); MaxHP(999); HP(100); Item(ITEM_CUSTAP_BERRY); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(1); }
    } WHEN {
        TURN { MOVE(player, MOVE_SCRATCH); MOVE(opponent, MOVE_QUICK_ATTACK); }
    } SCENE {
        ITEM_POPUP(player, ITEM_CUSTAP_BERRY);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_QUICK_ATTACK, opponent);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_SCRATCH, player);
    } THEN {
        EXPECT_EQ(player->item, ITEM_NONE);
    }
}

SINGLE_BATTLE_TEST("GC order reference: Custap under Trick Room: the faster holder moves first")
{
    // The holder comes in by a switch (not eaten then) after the foe set Trick Room.
    GIVEN {
        PLAYER(SPECIES_WYNAUT) { Speed(50); }
        PLAYER(SPECIES_WOBBUFFET) { Speed(100); MaxHP(999); HP(100); Item(ITEM_CUSTAP_BERRY); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(1); }
    } WHEN {
        TURN { MOVE(opponent, MOVE_TRICK_ROOM); }
        TURN { SWITCH(player, 1); }
        TURN { MOVE(player, MOVE_SCRATCH); }
    } SCENE {
        ANIMATION(ANIM_TYPE_MOVE, MOVE_TRICK_ROOM, opponent);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_CELEBRATE, opponent);
        ITEM_POPUP(player, ITEM_CUSTAP_BERRY);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_SCRATCH, player);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_CELEBRATE, opponent);
    } THEN {
        EXPECT_EQ(player->item, ITEM_NONE);
    }
}

SINGLE_BATTLE_TEST("GC order reference: Custap holder asleep: not eaten at the turn's start")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(1); MaxHP(999); HP(100); Status1(STATUS1_SLEEP_TURN(3));
                                    Item(ITEM_CUSTAP_BERRY); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(100); }
    } WHEN {
        TURN { MOVE(player, MOVE_SCRATCH); }
    } SCENE {
        NONE_OF { ITEM_POPUP(player, ITEM_CUSTAP_BERRY); }
        ANIMATION(ANIM_TYPE_MOVE, MOVE_CELEBRATE, opponent);
    } THEN {
        EXPECT_EQ(player->item, ITEM_CUSTAP_BERRY);
    }
}

SINGLE_BATTLE_TEST("GC order reference: Custap holder that switches: not eaten")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(1); MaxHP(999); HP(100); Item(ITEM_CUSTAP_BERRY); }
        PLAYER(SPECIES_WYNAUT) { Speed(1); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(100); }
    } WHEN {
        TURN { SWITCH(player, 1); }
    } SCENE {
        NONE_OF { ITEM_POPUP(player, ITEM_CUSTAP_BERRY); }
        ANIMATION(ANIM_TYPE_MOVE, MOVE_CELEBRATE, opponent);
    } THEN {
        EXPECT_EQ(GetMonData(&gParties[B_TRAINER_PLAYER][0], MON_DATA_HELD_ITEM), ITEM_CUSTAP_BERRY);
    }
}

SINGLE_BATTLE_TEST("GC order reference: Custap beside a foe with Unnerve (this build does not check Unnerve)")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(1); MaxHP(999); HP(100); Item(ITEM_CUSTAP_BERRY); }
        OPPONENT(SPECIES_MEOWTH) { Speed(100); Ability(ABILITY_UNNERVE); }
    } WHEN {
        TURN { MOVE(player, MOVE_SCRATCH); }
    } SCENE {
        ITEM_POPUP(player, ITEM_CUSTAP_BERRY);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_SCRATCH, player);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_CELEBRATE, opponent);
    }
}

SINGLE_BATTLE_TEST("GC order reference: Custap on both sides: Speed decides, both eaten")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(1); MaxHP(999); HP(100); Item(ITEM_CUSTAP_BERRY); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(100); MaxHP(999); HP(100); Item(ITEM_CUSTAP_BERRY); }
    } WHEN {
        TURN { MOVE(player, MOVE_SCRATCH); }
    } SCENE {
        ANIMATION(ANIM_TYPE_MOVE, MOVE_CELEBRATE, opponent);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_SCRATCH, player);
    } THEN {
        EXPECT_EQ(player->item, ITEM_NONE);
        EXPECT_EQ(opponent->item, ITEM_NONE);
    }
}

SINGLE_BATTLE_TEST("GC order reference: Custap against Lagging Tail and Quick Claw")
{
    u32 foeItem = ITEM_NONE;
    PARAMETRIZE { foeItem = ITEM_LAGGING_TAIL; }
    PARAMETRIZE { foeItem = ITEM_QUICK_CLAW; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(1); MaxHP(999); HP(100); Item(ITEM_CUSTAP_BERRY); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(100); Item(foeItem); }
    } WHEN {
        TURN { MOVE(player, MOVE_SCRATCH); }
    } SCENE {
        if (foeItem == ITEM_LAGGING_TAIL)
        {
            ANIMATION(ANIM_TYPE_MOVE, MOVE_SCRATCH, player);
            ANIMATION(ANIM_TYPE_MOVE, MOVE_CELEBRATE, opponent);
        }
        else  // both quick: Speed decides
        {
            ANIMATION(ANIM_TYPE_MOVE, MOVE_CELEBRATE, opponent);
            ANIMATION(ANIM_TYPE_MOVE, MOVE_SCRATCH, player);
        }
    }
}

// ------------------------------------------------------------ Doubles

DOUBLE_BATTLE_TEST("GC order reference: Double: an activated Quick Claw on the slowest moves first, the rest by Speed")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(1); Item(ITEM_QUICK_CLAW); }
        PLAYER(SPECIES_WYNAUT) { Speed(40); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(30); }
        OPPONENT(SPECIES_WYNAUT) { Speed(20); }
    } WHEN {
        TURN { MOVE(playerLeft, MOVE_CELEBRATE); }
    } SCENE {
        ITEM_POPUP(playerLeft, ITEM_QUICK_CLAW);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_CELEBRATE, playerLeft);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_CELEBRATE, playerRight);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_CELEBRATE, opponentLeft);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_CELEBRATE, opponentRight);
    }
}

DOUBLE_BATTLE_TEST("GC order reference: Double: Lagging Tail on the fastest and Custap on the slowest")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(40); Item(ITEM_LAGGING_TAIL); }
        PLAYER(SPECIES_WYNAUT) { Speed(30); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(20); }
        OPPONENT(SPECIES_WYNAUT) { Speed(1); MaxHP(999); HP(100); Item(ITEM_CUSTAP_BERRY); }
    } WHEN {
        TURN {}
    } SCENE {
        ITEM_POPUP(opponentRight, ITEM_CUSTAP_BERRY);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_CELEBRATE, opponentRight);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_CELEBRATE, playerRight);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_CELEBRATE, opponentLeft);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_CELEBRATE, playerLeft);
    } THEN {
        EXPECT_EQ(opponentRight->item, ITEM_NONE);
    }
}

// ------------------------------------------------------------ measured only

// Both sides switch in the same turn. SetActionsAndBattlersTurnOrder puts the
// switches first in battler order (the player's, then the foe's) and never
// sorts two switches by Speed; the GC sorts them by Speed. The weather left
// after Drizzle and Drought come in shows which entered last. Printed
// (ORDREF), not asserted: a measurement for docs/b1e-order-design.md.
SINGLE_BATTLE_TEST("GC order reference: both sides switch in the same turn (measured)")
{
    u32 playerSpeed = 0;
    PARAMETRIZE { playerSpeed = 100; }
    PARAMETRIZE { playerSpeed = 1; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(playerSpeed); }
        PLAYER(SPECIES_POLITOED) { Speed(playerSpeed); Ability(ABILITY_DRIZZLE); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(50); }
        OPPONENT(SPECIES_NINETALES) { Speed(50); Ability(ABILITY_DROUGHT); }
    } WHEN {
        TURN { SWITCH(player, 1); SWITCH(opponent, 1); }
    } THEN {
        Test_MgbaPrintf("ORDREF switch playerSpeed=%d rain=%d sun=%d", playerSpeed,
                        (gBattleWeather & B_WEATHER_RAIN) != 0, (gBattleWeather & B_WEATHER_SUN) != 0);
    }
}
