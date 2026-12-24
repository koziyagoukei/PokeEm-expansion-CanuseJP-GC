#include "global.h"
#include "test/battle.h"

// M4-B1f Expansion references for E8 (gba-gc-extension docs/b1f-e8-design.md):
// the numbers of the self-recovery and sleep moves as this build plays them,
// for the cases the Expansion move tests leave open (Pain Split has none, the
// Rest sleep length is not counted, Leech Seed and Strength Sap amounts with
// rounding). They are the reference specification of the GC's E8 work. This
// build's battle messages are Japanese, so the cases read HP, animations and
// status in THEN instead of message text. Each case prints an E8REF line.

ASSUMPTIONS
{
    ASSUME(GetMoveEffect(MOVE_PAIN_SPLIT) == EFFECT_PAIN_SPLIT);
    ASSUME(GetMoveEffect(MOVE_REST) == EFFECT_REST);
    ASSUME(GetMoveEffect(MOVE_LEECH_SEED) == EFFECT_LEECH_SEED);
    ASSUME(GetMoveEffect(MOVE_STRENGTH_SAP) == EFFECT_STRENGTH_SAP);
}

// Cmd_painsplitdmgcalc: both get (user HP + target HP) / 2, rounded down.
SINGLE_BATTLE_TEST("GC E8 reference: Pain Split averages the HP, rounded down")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { HP(101); MaxHP(300); Moves(MOVE_PAIN_SPLIT); }
        OPPONENT(SPECIES_WYNAUT) { HP(50); MaxHP(300); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_PAIN_SPLIT); }
    } SCENE {
        ANIMATION(ANIM_TYPE_MOVE, MOVE_PAIN_SPLIT, player);
    } THEN {
        Test_MgbaPrintf("E8REF painsplit user=%d target=%d", player->hp, opponent->hp);
        EXPECT_EQ(player->hp, 75);
        EXPECT_EQ(opponent->hp, 75);
    }
}

// Cmd_trysetrest: STATUS1_SLEEP_TURN(3), whatever B_SLEEP_TURNS gives, and
// full HP. CancelerAsleepOrFrozen takes one off before each move: the user
// sleeps through two turns and acts on the third after Rest.
SINGLE_BATTLE_TEST("GC E8 reference: Rest sleeps through two turns and acts on the third")
{
    u32 turns;
    PARAMETRIZE { turns = 0; }
    PARAMETRIZE { turns = 1; }
    PARAMETRIZE { turns = 2; }
    PARAMETRIZE { turns = 3; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { HP(100); MaxHP(300); Moves(MOVE_REST, MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WYNAUT) { Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_REST); }
        if (turns >= 1) TURN { MOVE(player, MOVE_CELEBRATE); }
        if (turns >= 2) TURN { MOVE(player, MOVE_CELEBRATE); }
        if (turns >= 3) TURN { MOVE(player, MOVE_CELEBRATE); }
    } SCENE {
        ANIMATION(ANIM_TYPE_MOVE, MOVE_REST, player);
        if (turns >= 3)
            ANIMATION(ANIM_TYPE_MOVE, MOVE_CELEBRATE, player);
        else
            NOT ANIMATION(ANIM_TYPE_MOVE, MOVE_CELEBRATE, player);
    } THEN {
        Test_MgbaPrintf("E8REF rest turns=%d hp=%d sleep=%d", turns, player->hp, player->status1 & STATUS1_SLEEP);
        EXPECT_EQ(player->hp, 300);
        EXPECT_EQ(player->status1 & STATUS1_SLEEP, turns >= 3 ? 0 : 3 - turns);
    }
}

// HandleEndTurnLeechSeed: max HP / 8 (rounded down) from the seeded Pokemon
// at the end of the turn it was seeded, and the same amount to the seeder.
SINGLE_BATTLE_TEST("GC E8 reference: Leech Seed drains max HP / 8 at the end of the turn it lands")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { HP(100); MaxHP(300); Moves(MOVE_LEECH_SEED); }
        OPPONENT(SPECIES_WYNAUT) { HP(205); MaxHP(205); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_LEECH_SEED); }
    } SCENE {
        ANIMATION(ANIM_TYPE_MOVE, MOVE_LEECH_SEED, player);
        HP_BAR(opponent, damage: 25);
        HP_BAR(player, damage: -25);
    } THEN {
        Test_MgbaPrintf("E8REF leechseed seeded=%d seeder=%d", opponent->hp, player->hp);
        EXPECT_EQ(opponent->hp, 180);
        EXPECT_EQ(player->hp, 125);
    }
}

// The seeder gets the computed amount even when the seeded Pokemon had less
// HP left (measured: the GC must give the same).
SINGLE_BATTLE_TEST("GC E8 reference: Leech Seed heals the computed amount when the seeded Pokemon has less HP")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { HP(100); MaxHP(300); Moves(MOVE_LEECH_SEED); }
        OPPONENT(SPECIES_WYNAUT) { HP(10); MaxHP(205); Moves(MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WYNAUT);
    } WHEN {
        TURN { MOVE(player, MOVE_LEECH_SEED); SEND_OUT(opponent, 1); }
    } SCENE {
        ANIMATION(ANIM_TYPE_MOVE, MOVE_LEECH_SEED, player);
        HP_BAR(opponent);
    } THEN {
        Test_MgbaPrintf("E8REF leechseed_low seeder=%d", player->hp);
        EXPECT(player->hp == 110 || player->hp == 125);
    }
}

// SetStrengthSapHealing: the target's Attack with its stage, before the drop.
SINGLE_BATTLE_TEST("GC E8 reference: Strength Sap heals the target's staged Attack before the drop")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { HP(1); MaxHP(300); Moves(MOVE_STRENGTH_SAP); }
        OPPONENT(SPECIES_WYNAUT) { Attack(100); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_STRENGTH_SAP); }
        TURN { MOVE(player, MOVE_STRENGTH_SAP); }
    } SCENE {
        ANIMATION(ANIM_TYPE_MOVE, MOVE_STRENGTH_SAP, player);
        HP_BAR(player, damage: -100);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_STRENGTH_SAP, player);
        HP_BAR(player, damage: -66);
    } THEN {
        Test_MgbaPrintf("E8REF strengthsap hp=%d stage=%d", player->hp, opponent->statStages[STAT_ATK]);
        EXPECT_EQ(player->hp, 167);
        EXPECT_EQ(opponent->statStages[STAT_ATK], DEFAULT_STAT_STAGE - 2);
    }
}
