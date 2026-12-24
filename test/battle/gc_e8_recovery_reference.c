#include "global.h"
#include "test/battle.h"

// M4-B1h (gba-gc-extension docs/b1h-e8-reference.md): the 43 planned Expansion
// references of the first half of E8: Roost (R1-R10), Wish (W1-W9), Pain Split
// (P1-P7), Strength Sap (S1-S6), Leech Seed (L1-L11). The row id is the first
// word after "GC E8" in a test's name; a row may take several tests. The five
// cases of gc_e8_reference.c are not among the 43.
//
// Messages are Japanese in this build, so a case is decided by HP, status,
// types and animations. Each prints "E8ROW <row> ..." before its EXPECTs, so
// the measured value is in the log whether or not the prediction held. A value
// marked "measured" was not predicted from the source.

#define P_ gBattleMons[0]
#define O_ gBattleMons[1]

// ------------------------------------------------------------------- Roost

// R1: the Flying half is gone for the rest of the turn: Ground hits, at the
// other type's effectiveness (Steel x2, Normal x1).
SINGLE_BATTLE_TEST("GC E8 R1 Roost: Ground hits a Flying dual type later in the turn, on the type left", s16 damage)
{
    enum Species species = SPECIES_NONE;
    PARAMETRIZE { species = SPECIES_PIDGEOT; }
    PARAMETRIZE { species = SPECIES_SKARMORY; }
    GIVEN {
        PLAYER(species) { HP(300); MaxHP(600); Defense(100); Speed(100); Moves(MOVE_ROOST, MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WOBBUFFET) { Attack(100); Speed(10); Moves(MOVE_EARTHQUAKE); }
    } WHEN {
        TURN { MOVE(player, MOVE_ROOST); MOVE(opponent, MOVE_EARTHQUAKE); }
    } SCENE {
        ANIMATION(ANIM_TYPE_MOVE, MOVE_ROOST, player);
        HP_BAR(player, damage: -300);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_EARTHQUAKE, opponent);
        HP_BAR(player, captureDamage: &results[i].damage);
    } THEN {
        Test_MgbaPrintf("E8ROW R1 species=%d damage=%d types=%d,%d", species, results[i].damage, P_.types[0], P_.types[1]);
    } FINALLY {
        EXPECT(results[0].damage > 0);
        EXPECT_MUL_EQ(results[0].damage, UQ_4_12(2.0), results[1].damage);
    }
}

// R2: a pure Flying type is Normal: Fighting x2 (x0.5 without Roost), Ghost
// none, Ground x1.
SINGLE_BATTLE_TEST("GC E8 R2 Roost: a pure Flying type is Normal for the turn")
{
    enum Move used = MOVE_NONE, hit = MOVE_NONE;
    PARAMETRIZE { used = MOVE_ROOST;     hit = MOVE_BRICK_BREAK; }
    PARAMETRIZE { used = MOVE_CELEBRATE; hit = MOVE_BRICK_BREAK; }
    PARAMETRIZE { used = MOVE_ROOST;     hit = MOVE_SHADOW_BALL; }
    PARAMETRIZE { used = MOVE_CELEBRATE; hit = MOVE_SHADOW_BALL; }
    PARAMETRIZE { used = MOVE_ROOST;     hit = MOVE_EARTHQUAKE; }
    PARAMETRIZE { used = MOVE_CELEBRATE; hit = MOVE_EARTHQUAKE; }
    GIVEN {
        ASSUME(GetSpeciesType(SPECIES_TORNADUS, 0) == TYPE_FLYING && GetSpeciesType(SPECIES_TORNADUS, 1) == TYPE_FLYING);
        PLAYER(SPECIES_TORNADUS) { HP(300); MaxHP(600); Defense(100); SpDefense(100); Speed(100); Moves(MOVE_ROOST, MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WOBBUFFET) { Attack(100); SpAttack(100); Speed(10); Moves(hit); }
    } WHEN {
        TURN { MOVE(player, used); MOVE(opponent, hit); }
    } THEN {
        const u32 taken = (used == MOVE_ROOST ? 600 : 300) - player->hp;
        Test_MgbaPrintf("E8ROW R2 roost=%d move=%d taken=%d", used == MOVE_ROOST, hit, taken);
        if ((used == MOVE_ROOST && hit == MOVE_SHADOW_BALL) || (used != MOVE_ROOST && hit == MOVE_EARTHQUAKE))
            EXPECT_EQ(taken, 0);
        else
            EXPECT(taken > 0);
    }
}

// R3: the type is back at the end of the turn; a slower Roost changes nothing
// for a hit that came first.
SINGLE_BATTLE_TEST("GC E8 R3 Roost: Flying again after the turn, and before a slower Roost")
{
    u32 speed = 0;
    PARAMETRIZE { speed = 100; }
    PARAMETRIZE { speed = 1; }
    GIVEN {
        PLAYER(SPECIES_PIDGEOT) { HP(100); MaxHP(600); Speed(speed); Moves(MOVE_ROOST, MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(10); Moves(MOVE_EARTHQUAKE, MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_ROOST); MOVE(opponent, speed == 100 ? MOVE_CELEBRATE : MOVE_EARTHQUAKE); }
        TURN { MOVE(player, MOVE_CELEBRATE); MOVE(opponent, MOVE_EARTHQUAKE); }
    } SCENE {
        ANIMATION(ANIM_TYPE_MOVE, MOVE_ROOST, player);
        NOT ANIMATION(ANIM_TYPE_MOVE, MOVE_EARTHQUAKE, opponent);
    } THEN {
        Test_MgbaPrintf("E8ROW R3 speed=%d hp=%d roost=%d", speed, player->hp, player->volatiles.roostActive);
        EXPECT_EQ(player->hp, 400);
        EXPECT(!player->volatiles.roostActive);
    }
}

// R4: at full HP Roost fails and the type stays. The PP is spent.
SINGLE_BATTLE_TEST("GC E8 R4 Roost: fails at full HP and keeps the Flying type")
{
    GIVEN {
        PLAYER(SPECIES_PIDGEOT) { HP(300); MaxHP(300); Speed(100); MovesWithPP({MOVE_ROOST, 5}, {MOVE_CELEBRATE, 10}); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(10); Moves(MOVE_EARTHQUAKE); }
    } WHEN {
        TURN { MOVE(player, MOVE_ROOST); MOVE(opponent, MOVE_EARTHQUAKE); }
    } SCENE {
        NONE_OF {
            ANIMATION(ANIM_TYPE_MOVE, MOVE_ROOST, player);
            ANIMATION(ANIM_TYPE_MOVE, MOVE_EARTHQUAKE, opponent);
        }
    } THEN {
        Test_MgbaPrintf("E8ROW R4 hp=%d pp=%d", player->hp, player->pp[0]);
        EXPECT_EQ(player->hp, 300);
        EXPECT_EQ(player->pp[0], 4);
    }
}

// R5: Levitate is not touched.
SINGLE_BATTLE_TEST("GC E8 R5 Roost: a Levitate user stays off the ground")
{
    GIVEN {
        PLAYER(SPECIES_FLYGON) { HP(100); MaxHP(600); Speed(100); Ability(ABILITY_LEVITATE); Moves(MOVE_ROOST); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(10); Moves(MOVE_EARTHQUAKE); }
    } WHEN {
        TURN { MOVE(player, MOVE_ROOST); MOVE(opponent, MOVE_EARTHQUAKE); }
    } THEN {
        Test_MgbaPrintf("E8ROW R5 hp=%d", player->hp);
        EXPECT_EQ(player->hp, 400);
    }
}

// R6: Grassy Terrain heals the grounded user at the end of the Roost turn, and
// no longer on the next one.
SINGLE_BATTLE_TEST("GC E8 R6 Roost: Grassy Terrain heals the user on that turn only")
{
    u32 turns = 0;
    PARAMETRIZE { turns = 1; }
    PARAMETRIZE { turns = 2; }
    GIVEN {
        PLAYER(SPECIES_PIDGEOT) { HP(100); MaxHP(640); Speed(1); Moves(MOVE_ROOST, MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(10); Moves(MOVE_GRASSY_TERRAIN, MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(opponent, MOVE_GRASSY_TERRAIN); MOVE(player, MOVE_ROOST); }
        if (turns == 2)
            TURN { MOVE(opponent, MOVE_CELEBRATE); MOVE(player, MOVE_CELEBRATE); }
    } THEN {
        Test_MgbaPrintf("E8ROW R6 turns=%d hp=%d", turns, player->hp);
        EXPECT_EQ(player->hp, 100 + 320 + 40);
    }
}

// R7: the grounded effects of the other terrains reach the user that turn:
// Electric stops a sleep move, Misty halves a Dragon move.
DOUBLE_BATTLE_TEST("GC E8 R7 Roost: the user is grounded for Electric and Misty Terrain")
{
    enum Move terrain = MOVE_NONE, used = MOVE_NONE, hit = MOVE_NONE;
    PARAMETRIZE { terrain = MOVE_ELECTRIC_TERRAIN; used = MOVE_ROOST;     hit = MOVE_SPORE; }
    PARAMETRIZE { terrain = MOVE_ELECTRIC_TERRAIN; used = MOVE_CELEBRATE; hit = MOVE_SPORE; }
    PARAMETRIZE { terrain = MOVE_MISTY_TERRAIN;    used = MOVE_ROOST;     hit = MOVE_DRAGON_CLAW; }
    PARAMETRIZE { terrain = MOVE_MISTY_TERRAIN;    used = MOVE_CELEBRATE; hit = MOVE_DRAGON_CLAW; }
    GIVEN {
        PLAYER(SPECIES_PIDGEOT) { HP(300); MaxHP(600); Defense(100); Speed(50); Moves(MOVE_ROOST, MOVE_CELEBRATE); }
        PLAYER(SPECIES_WYNAUT) { Speed(100); Moves(terrain); }
        OPPONENT(SPECIES_WOBBUFFET) { Attack(100); Speed(10); Moves(hit); }
        OPPONENT(SPECIES_WYNAUT) { Speed(5); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(playerRight, terrain); MOVE(playerLeft, used); MOVE(opponentLeft, hit, target: playerLeft); }
    } THEN {
        const u32 taken = (used == MOVE_ROOST ? 600 : 300) - playerLeft->hp;
        Test_MgbaPrintf("E8ROW R7 terrain=%d roost=%d taken=%d status=%d", terrain, used == MOVE_ROOST, taken, playerLeft->status1);
        if (hit == MOVE_SPORE)
            EXPECT_EQ((playerLeft->status1 & STATUS1_SLEEP) != 0, used != MOVE_ROOST);
        else
            EXPECT(taken > 0);
    }
}

// Psychic Terrain on the Roost turn itself cannot matter: a priority move has
// already run when Roost (priority 0) does. What can be seen is that the user
// is off the ground again on the next turn.
SINGLE_BATTLE_TEST("GC E8 R7 Roost: after the turn the user is off the ground again (Psychic Terrain)")
{
    GIVEN {
        PLAYER(SPECIES_PIDGEOT) { HP(300); MaxHP(600); Speed(5); Moves(MOVE_ROOST, MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(10); Moves(MOVE_PSYCHIC_TERRAIN, MOVE_QUICK_ATTACK); }
    } WHEN {
        TURN { MOVE(opponent, MOVE_PSYCHIC_TERRAIN); MOVE(player, MOVE_ROOST); }
        TURN { MOVE(opponent, MOVE_QUICK_ATTACK); MOVE(player, MOVE_CELEBRATE); }
    } THEN {
        Test_MgbaPrintf("E8ROW R7 psychic hp=%d", player->hp);
        EXPECT(player->hp < 600);
    }
}

// R8: weather damage reads the type left. Steel stays immune to sand, Normal
// (pure Flying) is not.
SINGLE_BATTLE_TEST("GC E8 R8 Roost: sandstorm damage at the end of the turn reads the remaining type")
{
    enum Species species = SPECIES_NONE;
    PARAMETRIZE { species = SPECIES_SKARMORY; }
    PARAMETRIZE { species = SPECIES_AERODACTYL; }
    PARAMETRIZE { species = SPECIES_PIDGEOT; }
    GIVEN {
        PLAYER(species) { HP(100); MaxHP(640); Speed(1); Moves(MOVE_ROOST); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(10); Moves(MOVE_SANDSTORM); }
    } WHEN {
        TURN { MOVE(opponent, MOVE_SANDSTORM); MOVE(player, MOVE_ROOST); }
    } THEN {
        Test_MgbaPrintf("E8ROW R8 species=%d hp=%d", species, player->hp);
        EXPECT_EQ(player->hp, species == SPECIES_PIDGEOT ? 380 : 420);
    }
}

// R9: the state leaves with the Pokemon: the one Roar brings in, and the user
// when it comes back, are Flying.
SINGLE_BATTLE_TEST("GC E8 R9 Roost: the state does not outlive a switch")
{
    u32 back = 0;
    PARAMETRIZE { back = 0; }
    PARAMETRIZE { back = 1; }
    GIVEN {
        PLAYER(SPECIES_PIDGEOT) { HP(300); MaxHP(600); Speed(100); Moves(MOVE_ROOST, MOVE_CELEBRATE); }
        PLAYER(SPECIES_PIDGEOT) { HP(500); MaxHP(500); Speed(100); Moves(MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(10); Moves(MOVE_ROAR, MOVE_EARTHQUAKE); }
    } WHEN {
        TURN { MOVE(player, MOVE_ROOST); MOVE(opponent, MOVE_ROAR); }
        if (back)
            TURN { SWITCH(player, 0); MOVE(opponent, MOVE_EARTHQUAKE); }
        else
            TURN { MOVE(player, MOVE_CELEBRATE); MOVE(opponent, MOVE_EARTHQUAKE); }
    } SCENE {
        ANIMATION(ANIM_TYPE_MOVE, MOVE_ROOST, player);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_ROAR, opponent);
        NOT ANIMATION(ANIM_TYPE_MOVE, MOVE_EARTHQUAKE, opponent);
    } THEN {
        Test_MgbaPrintf("E8ROW R9 back=%d hp=%d", back, player->hp);
        EXPECT_EQ(player->hp, back ? 600 : 500);
    }
}

// R10: max HP / 2 rounded down, capped at max HP.
SINGLE_BATTLE_TEST("GC E8 R10 Roost: half of an odd max HP rounds down, and the heal stops at max HP")
{
    u32 hp = 0, maxHp = 0, want = 0;
    PARAMETRIZE { hp = 100; maxHp = 301; want = 250; }
    PARAMETRIZE { hp = 200; maxHp = 301; want = 301; }
    PARAMETRIZE { hp = 300; maxHp = 301; want = 301; }
    PARAMETRIZE { hp = 1;   maxHp = 3;   want = 2; }
    GIVEN {
        PLAYER(SPECIES_PIDGEOT) { HP(hp); MaxHP(maxHp); Moves(MOVE_ROOST); }
        OPPONENT(SPECIES_WOBBUFFET) { Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_ROOST); MOVE(opponent, MOVE_CELEBRATE); }
    } THEN {
        Test_MgbaPrintf("E8ROW R10 hp=%d max=%d after=%d", hp, maxHp, player->hp);
        EXPECT_EQ(player->hp, want);
    }
}

// -------------------------------------------------------------------- Wish

// W1: nothing on the turn of use; the heal comes at the end of the next turn,
// once.
SINGLE_BATTLE_TEST("GC E8 W1 Wish: heals half the max HP at the end of the next turn, once")
{
    u32 turns = 0;
    PARAMETRIZE { turns = 1; }
    PARAMETRIZE { turns = 2; }
    PARAMETRIZE { turns = 3; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { HP(100); MaxHP(301); Moves(MOVE_WISH, MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WYNAUT) { Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_WISH); }
        if (turns >= 2) TURN { MOVE(player, MOVE_CELEBRATE); }
        if (turns >= 3) TURN { MOVE(player, MOVE_CELEBRATE); }
    } SCENE {
        ANIMATION(ANIM_TYPE_MOVE, MOVE_WISH, player);
    } THEN {
        Test_MgbaPrintf("E8ROW W1 turns=%d hp=%d counter=%d", turns, player->hp, gBattleStruct->wish[0].counter);
        EXPECT_EQ(player->hp, turns >= 2 ? 250 : 100);
    }
}

// W2: the amount is the user's, whoever receives it.
SINGLE_BATTLE_TEST("GC E8 W2 Wish: a replacement gets half of the user's max HP")
{
    u32 userMax = 0, targetMax = 0, want = 0;
    PARAMETRIZE { userMax = 401; targetMax = 300; want = 201; }
    PARAMETRIZE { userMax = 201; targetMax = 500; want = 101; }
    PARAMETRIZE { userMax = 700; targetMax = 300; want = 300; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { HP(userMax); MaxHP(userMax); Moves(MOVE_WISH); }
        PLAYER(SPECIES_WYNAUT) { HP(1); MaxHP(targetMax); Moves(MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WYNAUT) { Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_WISH); }
        TURN { SWITCH(player, 1); }
    } THEN {
        Test_MgbaPrintf("E8ROW W2 user=%d target=%d hp=%d", userMax, targetMax, player->hp);
        EXPECT_EQ(player->hp, want);
    }
}

// W3: a second Wish fails while one waits; on the turn after the heal it works.
SINGLE_BATTLE_TEST("GC E8 W3 Wish: fails while one is pending, works again after the heal")
{
    u32 turns = 0, want = 0;
    PARAMETRIZE { turns = 2; want = 101; }
    PARAMETRIZE { turns = 3; want = 101; }
    PARAMETRIZE { turns = 4; want = 200; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { HP(1); MaxHP(200); MovesWithPP({MOVE_WISH, 10}, {MOVE_CELEBRATE, 10}); }
        OPPONENT(SPECIES_WYNAUT) { Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_WISH); }
        TURN { MOVE(player, MOVE_WISH); }
        if (turns >= 3) TURN { MOVE(player, MOVE_WISH); }
        if (turns >= 4) TURN { MOVE(player, MOVE_CELEBRATE); }
    } THEN {
        Test_MgbaPrintf("E8ROW W3 turns=%d hp=%d pp=%d counter=%d", turns, player->hp, player->pp[0], gBattleStruct->wish[0].counter);
        EXPECT_EQ(player->hp, want);
        EXPECT_EQ(player->pp[0], turns >= 3 ? 7 : 8);
    }
}

// W4: one Wish per position, resolved in Speed order.
DOUBLE_BATTLE_TEST("GC E8 W4 Wish: each position keeps its own, resolved in Speed order")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { HP(1); MaxHP(200); Speed(10); Moves(MOVE_WISH, MOVE_CELEBRATE); }
        PLAYER(SPECIES_WYNAUT) { HP(1); MaxHP(220); Speed(30); Moves(MOVE_WISH, MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WOBBUFFET) { HP(1); MaxHP(240); Speed(20); Moves(MOVE_WISH, MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WYNAUT) { HP(1); MaxHP(260); Speed(40); Moves(MOVE_WISH, MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(playerLeft, MOVE_WISH); MOVE(playerRight, MOVE_WISH); MOVE(opponentLeft, MOVE_WISH); MOVE(opponentRight, MOVE_WISH); }
        TURN { MOVE(playerLeft, MOVE_CELEBRATE); MOVE(playerRight, MOVE_CELEBRATE); MOVE(opponentLeft, MOVE_CELEBRATE); MOVE(opponentRight, MOVE_CELEBRATE); }
    } SCENE {
        HP_BAR(opponentRight, damage: -130);
        HP_BAR(playerRight, damage: -110);
        HP_BAR(opponentLeft, damage: -120);
        HP_BAR(playerLeft, damage: -100);
    } THEN {
        Test_MgbaPrintf("E8ROW W4 hp=%d,%d,%d,%d", playerLeft->hp, opponentLeft->hp, playerRight->hp, opponentRight->hp);
    }
}

// W5: the user fainting does not cancel it; its replacement is healed.
SINGLE_BATTLE_TEST("GC E8 W5 Wish: still comes true after the user has fainted")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { HP(1); MaxHP(400); Speed(100); Moves(MOVE_WISH); }
        PLAYER(SPECIES_WYNAUT) { HP(1); MaxHP(500); Speed(100); Moves(MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WYNAUT) { Speed(10); Moves(MOVE_SCRATCH, MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_WISH); MOVE(opponent, MOVE_SCRATCH); SEND_OUT(player, 1); }
        TURN { MOVE(player, MOVE_CELEBRATE); MOVE(opponent, MOVE_CELEBRATE); }
    } THEN {
        Test_MgbaPrintf("E8ROW W5 hp=%d", player->hp);
        EXPECT_EQ(player->hp, 201);
    }
}

// W6: with nobody in the position when it is due, the Wish is lost.
SINGLE_BATTLE_TEST("GC E8 W6 Wish: lost when the position is empty at the time")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { HP(1); MaxHP(400); Speed(100); Moves(MOVE_WISH, MOVE_CELEBRATE); }
        PLAYER(SPECIES_WYNAUT) { HP(1); MaxHP(500); Speed(100); Moves(MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WYNAUT) { Speed(10); Moves(MOVE_SCRATCH, MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_WISH); MOVE(opponent, MOVE_CELEBRATE); }
        TURN { MOVE(player, MOVE_CELEBRATE); MOVE(opponent, MOVE_SCRATCH); SEND_OUT(player, 1); }
        TURN { MOVE(player, MOVE_CELEBRATE); MOVE(opponent, MOVE_CELEBRATE); }
    } THEN {
        Test_MgbaPrintf("E8ROW W6 hp=%d counter=%d", player->hp, gBattleStruct->wish[0].counter);
        EXPECT_EQ(player->hp, 1);
        EXPECT_EQ(gBattleStruct->wish[0].counter, 0);
    }
}

// W7: at full HP it is used up without a heal.
SINGLE_BATTLE_TEST("GC E8 W7 Wish: used up at full HP")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { HP(300); MaxHP(300); Speed(100); Moves(MOVE_WISH, MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WYNAUT) { Speed(10); Moves(MOVE_CELEBRATE, MOVE_SEISMIC_TOSS); }
    } WHEN {
        TURN { MOVE(player, MOVE_WISH); MOVE(opponent, MOVE_CELEBRATE); }
        TURN { MOVE(player, MOVE_CELEBRATE); MOVE(opponent, MOVE_CELEBRATE); }
        TURN { MOVE(player, MOVE_CELEBRATE); MOVE(opponent, MOVE_SEISMIC_TOSS); }
    } THEN {
        Test_MgbaPrintf("E8ROW W7 hp=%d counter=%d", player->hp, gBattleStruct->wish[0].counter);
        EXPECT_EQ(player->hp, 200);
        EXPECT_EQ(gBattleStruct->wish[0].counter, 0);
    }
}

// W8: weather damage, then Wish, then Leftovers, then poison.
SINGLE_BATTLE_TEST("GC E8 W8 Wish: after the weather, before Leftovers and poison")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { HP(31); MaxHP(160); Speed(100); Status1(STATUS1_POISON); Item(ITEM_LEFTOVERS); Moves(MOVE_WISH, MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WYNAUT) { Speed(10); Moves(MOVE_CELEBRATE, MOVE_SANDSTORM); }
    } WHEN {
        TURN { MOVE(player, MOVE_WISH); MOVE(opponent, MOVE_CELEBRATE); }
        TURN { MOVE(player, MOVE_CELEBRATE); MOVE(opponent, MOVE_SANDSTORM); }
    } SCENE {
        HP_BAR(player, damage: -10);
        HP_BAR(player, damage: 20);
        HP_BAR(player, damage: 10);
        HP_BAR(player, damage: -80);
        HP_BAR(player, damage: -10);
        HP_BAR(player, damage: 20);
    } THEN {
        Test_MgbaPrintf("E8ROW W8 hp=%d", player->hp);
        EXPECT_EQ(player->hp, 31 + 10 - 20 - 10 + 80 + 10 - 20);
    }
}

SINGLE_BATTLE_TEST("GC E8 W8 Wish: sand damage may faint the Pokemon first")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { HP(10); MaxHP(160); Speed(100); Moves(MOVE_WISH, MOVE_CELEBRATE); }
        PLAYER(SPECIES_WYNAUT) { HP(5); MaxHP(320); Speed(100); Moves(MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WYNAUT) { Speed(10); Moves(MOVE_CELEBRATE, MOVE_SANDSTORM); }
    } WHEN {
        TURN { MOVE(player, MOVE_WISH); MOVE(opponent, MOVE_CELEBRATE); }
        TURN { MOVE(player, MOVE_CELEBRATE); MOVE(opponent, MOVE_SANDSTORM); SEND_OUT(player, 1); }
    } THEN {
        Test_MgbaPrintf("E8ROW W8 fainted hp0=%d hp1=%d", GetMonData(&gParties[B_TRAINER_PLAYER][0], MON_DATA_HP), player->hp);
        EXPECT_EQ(GetMonData(&gParties[B_TRAINER_PLAYER][0], MON_DATA_HP), 0);
        EXPECT_EQ(player->hp, 5);
    }
}

// W9: with several switches in the due turn (V25), whoever ends in the
// position is healed.
DOUBLE_BATTLE_TEST("GC E8 W9 Wish: heals the Pokemon that entered by one of several switches")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { MaxHP(400); HP(400); Speed(10); Moves(MOVE_WISH); }
        PLAYER(SPECIES_WYNAUT) { MaxHP(300); HP(100); Speed(30); Moves(MOVE_CELEBRATE); }
        PLAYER(SPECIES_WOBBUFFET) { MaxHP(500); HP(1); Speed(10); }
        PLAYER(SPECIES_WYNAUT) { MaxHP(500); HP(2); Speed(10); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(20); Moves(MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WYNAUT) { Speed(40); Moves(MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(1); }
    } WHEN {
        TURN { MOVE(playerLeft, MOVE_WISH); MOVE(playerRight, MOVE_CELEBRATE); MOVE(opponentLeft, MOVE_CELEBRATE); MOVE(opponentRight, MOVE_CELEBRATE); }
        TURN { SWITCH(playerLeft, 2); SWITCH(playerRight, 3); SWITCH(opponentLeft, 2); MOVE(opponentRight, MOVE_CELEBRATE); }
    } THEN {
        Test_MgbaPrintf("E8ROW W9 left=%d right=%d", playerLeft->hp, playerRight->hp);
        EXPECT_EQ(playerLeft->hp, 201);
        EXPECT_EQ(playerRight->hp, 2);
    }
}

// -------------------------------------------------------------- Pain Split

SINGLE_BATTLE_TEST("GC E8 P1 Pain Split: both get half of the sum, rounded down")
{
    u32 a = 0, b = 0;
    PARAMETRIZE { a = 300; b = 100; }
    PARAMETRIZE { a = 100; b = 300; }
    PARAMETRIZE { a = 200; b = 200; }
    PARAMETRIZE { a = 200; b = 201; }
    PARAMETRIZE { a = 201; b = 200; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { HP(a); MaxHP(400); Moves(MOVE_PAIN_SPLIT); }
        OPPONENT(SPECIES_WYNAUT) { HP(b); MaxHP(400); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_PAIN_SPLIT); }
    } SCENE {
        ANIMATION(ANIM_TYPE_MOVE, MOVE_PAIN_SPLIT, player);
    } THEN {
        Test_MgbaPrintf("E8ROW P1 user=%d target=%d after=%d,%d", a, b, player->hp, opponent->hp);
        EXPECT_EQ(player->hp, (a + b) / 2);
        EXPECT_EQ(opponent->hp, (a + b) / 2);
    }
}

SINGLE_BATTLE_TEST("GC E8 P2 Pain Split: capped at a side's max HP, the other side keeps the average")
{
    u32 aMax = 0, bMax = 0, a = 0, b = 0;
    PARAMETRIZE { aMax = 400; a = 400; bMax = 100; b = 100; }
    PARAMETRIZE { aMax = 100; a = 100; bMax = 400; b = 400; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { HP(a); MaxHP(aMax); Moves(MOVE_PAIN_SPLIT); }
        OPPONENT(SPECIES_WYNAUT) { HP(b); MaxHP(bMax); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_PAIN_SPLIT); }
    } THEN {
        Test_MgbaPrintf("E8ROW P2 max=%d,%d after=%d,%d", aMax, bMax, player->hp, opponent->hp);
        EXPECT_EQ(player->hp, aMax == 100 ? 100 : 250);
        EXPECT_EQ(opponent->hp, bMax == 100 ? 100 : 250);
    }
}

SINGLE_BATTLE_TEST("GC E8 P3 Pain Split: never faints either side")
{
    u32 a = 0, b = 0;
    PARAMETRIZE { a = 1; b = 1; }
    PARAMETRIZE { a = 1; b = 2; }
    PARAMETRIZE { a = 2; b = 1; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { HP(a); MaxHP(400); Moves(MOVE_PAIN_SPLIT); }
        OPPONENT(SPECIES_WYNAUT) { HP(b); MaxHP(400); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_PAIN_SPLIT); }
    } THEN {
        Test_MgbaPrintf("E8ROW P3 user=%d target=%d after=%d,%d", a, b, player->hp, opponent->hp);
        EXPECT_EQ(player->hp, 1);
        EXPECT_EQ(opponent->hp, 1);
    }
}

// The Ghost case is measured: a status move that does not check the type chart.
SINGLE_BATTLE_TEST("GC E8 P4 Pain Split: Substitute and Protect stop it, a Ghost type does not")
{
    enum Move block = MOVE_NONE;
    enum Species species = SPECIES_WYNAUT;
    PARAMETRIZE { block = MOVE_SUBSTITUTE; }
    PARAMETRIZE { block = MOVE_PROTECT; }
    PARAMETRIZE { block = MOVE_CELEBRATE; species = SPECIES_GASTLY; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { HP(100); MaxHP(400); Speed(10); Moves(MOVE_PAIN_SPLIT); }
        OPPONENT(species) { HP(400); MaxHP(400); Speed(100); Moves(block); }
    } WHEN {
        TURN { MOVE(opponent, block); MOVE(player, MOVE_PAIN_SPLIT); }
    } THEN {
        Test_MgbaPrintf("E8ROW P4 block=%d species=%d after=%d,%d", block, species, player->hp, opponent->hp);
        EXPECT_EQ(player->hp, block == MOVE_CELEBRATE ? 250 : 100);
        EXPECT_EQ(opponent->hp, block == MOVE_SUBSTITUTE ? 300 : block == MOVE_PROTECT ? 400 : 250);
    }
}

// Measured: whether a Sitrus Berry (max HP / 4) is eaten at once by a side
// that fell to half or below. 10 + 290 = 150 each of 300.
SINGLE_BATTLE_TEST("GC E8 P5 Pain Split: a Sitrus Berry holder brought to half eats it")
{
    bool32 user = FALSE;
    PARAMETRIZE { user = FALSE; }
    PARAMETRIZE { user = TRUE; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { HP(user ? 290 : 10); MaxHP(300); Speed(100); Item(user ? ITEM_SITRUS_BERRY : ITEM_NONE); Moves(MOVE_PAIN_SPLIT); }
        OPPONENT(SPECIES_WYNAUT) { HP(user ? 10 : 290); MaxHP(300); Speed(10); Item(user ? ITEM_NONE : ITEM_SITRUS_BERRY); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_PAIN_SPLIT); MOVE(opponent, MOVE_CELEBRATE); }
    } SCENE {
        ANIMATION(ANIM_TYPE_MOVE, MOVE_PAIN_SPLIT, player);
        ANIMATION(ANIM_TYPE_GENERAL, B_ANIM_HELD_ITEM_BERRY, user ? player : opponent);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_CELEBRATE, opponent);
    } THEN {
        Test_MgbaPrintf("E8ROW P5 user=%d after=%d,%d", user, player->hp, opponent->hp);
        EXPECT_EQ(player->hp, user ? 225 : 150);
        EXPECT_EQ(opponent->hp, user ? 150 : 225);
    }
}

SINGLE_BATTLE_TEST("GC E8 P6 Pain Split: no damage items on either side")
{
    enum Item userItem = ITEM_NONE, targetItem = ITEM_NONE;
    PARAMETRIZE { userItem = ITEM_LIFE_ORB; }
    PARAMETRIZE { userItem = ITEM_SHELL_BELL; }
    PARAMETRIZE { targetItem = ITEM_ROCKY_HELMET; }
    PARAMETRIZE { targetItem = ITEM_WEAKNESS_POLICY; }
    PARAMETRIZE { targetItem = ITEM_FOCUS_SASH; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { HP(100); MaxHP(400); Item(userItem); Moves(MOVE_PAIN_SPLIT); }
        OPPONENT(SPECIES_WYNAUT) { HP(400); MaxHP(400); Item(targetItem); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_PAIN_SPLIT); }
    } THEN {
        Test_MgbaPrintf("E8ROW P6 items=%d,%d after=%d,%d left=%d,%d", userItem, targetItem, player->hp, opponent->hp, player->item, opponent->item);
        EXPECT_EQ(player->hp, 250);
        EXPECT_EQ(opponent->hp, 250);
        EXPECT_EQ(player->item, userItem);
        EXPECT_EQ(opponent->item, targetItem);
    }
}

DOUBLE_BATTLE_TEST("GC E8 P7 Pain Split: with an ally, and with either foe")
{
    u32 t = 0;
    PARAMETRIZE { t = 1; }
    PARAMETRIZE { t = 2; }
    PARAMETRIZE { t = 3; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { HP(100); MaxHP(400); Speed(40); Moves(MOVE_PAIN_SPLIT); }
        PLAYER(SPECIES_WYNAUT) { HP(300); MaxHP(400); Speed(30); Moves(MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WOBBUFFET) { HP(350); MaxHP(400); Speed(20); Moves(MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WYNAUT) { HP(400); MaxHP(400); Speed(10); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(playerLeft, MOVE_PAIN_SPLIT, target: (t == 1 ? opponentLeft : t == 2 ? playerRight : opponentRight)); }
    } THEN {
        Test_MgbaPrintf("E8ROW P7 target=%d after=%d,%d,%d,%d", t, playerLeft->hp, opponentLeft->hp, playerRight->hp, opponentRight->hp);
        EXPECT_EQ(playerLeft->hp, t == 1 ? 225 : t == 2 ? 200 : 250);
        EXPECT_EQ(opponentLeft->hp, t == 1 ? 225 : 350);
        EXPECT_EQ(playerRight->hp, t == 2 ? 200 : 300);
        EXPECT_EQ(opponentRight->hp, t == 3 ? 250 : 400);
    }
}

// ------------------------------------------------------------ Strength Sap

// S1: -6 fails; otherwise the stage before the drop counts.
SINGLE_BATTLE_TEST("GC E8 S1 Strength Sap: heals the Attack with its stage, fails at -6")
{
    u32 turns = 0, want = 0, stage = 0;
    enum Move first = MOVE_NONE, last = MOVE_NONE;
    PARAMETRIZE { turns = 3; first = last = MOVE_CHARM; want = 1; stage = 0; }
    PARAMETRIZE { turns = 3; first = MOVE_CHARM; last = MOVE_GROWL; want = 1 + 101 * 2 / 7; stage = 0; }
    PARAMETRIZE { turns = 3; first = last = MOVE_SWORDS_DANCE; want = 1 + 101 * 4; stage = 11; }
    PARAMETRIZE { turns = 0; want = 102; stage = 5; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { HP(1); MaxHP(999); Speed(100); Moves(MOVE_STRENGTH_SAP, MOVE_CHARM, MOVE_GROWL, MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WYNAUT) { Attack(101); Speed(10); Moves(MOVE_CELEBRATE, MOVE_SWORDS_DANCE); }
    } WHEN {
        for (u32 k = 0; k < turns; k++)
        {
            const enum Move m = k == turns - 1 ? last : first;
            TURN { MOVE(player, m == MOVE_SWORDS_DANCE ? MOVE_CELEBRATE : m); MOVE(opponent, m == MOVE_SWORDS_DANCE ? m : MOVE_CELEBRATE); }
        }
        TURN { MOVE(player, MOVE_STRENGTH_SAP); MOVE(opponent, MOVE_CELEBRATE); }
    } THEN {
        Test_MgbaPrintf("E8ROW S1 first=%d last=%d hp=%d stage=%d", first, last, player->hp, opponent->statStages[STAT_ATK]);
        EXPECT_EQ(player->hp, want);
        EXPECT_EQ(opponent->statStages[STAT_ATK], stage);
    }
}

// S2: whatever only stops the drop does not stop the heal. (Predicted from
// Clear Body in the Expansion's own tests; Hyper Cutter and Mist measured.)
SINGLE_BATTLE_TEST("GC E8 S2 Strength Sap: heals when the drop is prevented")
{
    enum Species species = SPECIES_WYNAUT;
    enum Ability ability = ABILITY_SHADOW_TAG;
    enum Move guard = MOVE_CELEBRATE;
    PARAMETRIZE { species = SPECIES_BELDUM; ability = ABILITY_CLEAR_BODY; }
    PARAMETRIZE { species = SPECIES_TORKOAL; ability = ABILITY_WHITE_SMOKE; }
    PARAMETRIZE { species = SPECIES_KRABBY; ability = ABILITY_HYPER_CUTTER; }
    PARAMETRIZE { guard = MOVE_MIST; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { HP(1); MaxHP(400); Speed(10); Moves(MOVE_STRENGTH_SAP); }
        OPPONENT(species) { Ability(ability); Attack(100); Speed(100); Moves(guard); }
    } WHEN {
        TURN { MOVE(opponent, guard); MOVE(player, MOVE_STRENGTH_SAP); }
    } THEN {
        Test_MgbaPrintf("E8ROW S2 ability=%d guard=%d hp=%d stage=%d", ability, guard, player->hp, opponent->statStages[STAT_ATK]);
        EXPECT_EQ(player->hp, 101);
        EXPECT_EQ(opponent->statStages[STAT_ATK], DEFAULT_STAT_STAGE);
    }
}

SINGLE_BATTLE_TEST("GC E8 S3 Strength Sap: no heal through Substitute, Protect or a miss")
{
    enum Move guard = MOVE_NONE;
    PARAMETRIZE { guard = MOVE_SUBSTITUTE; }
    PARAMETRIZE { guard = MOVE_PROTECT; }
    PARAMETRIZE { guard = MOVE_DOUBLE_TEAM; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { HP(1); MaxHP(400); Speed(10); Moves(MOVE_STRENGTH_SAP); }
        OPPONENT(SPECIES_WYNAUT) { Attack(100); Speed(100); Moves(guard); }
    } WHEN {
        TURN { MOVE(opponent, guard); MOVE(player, MOVE_STRENGTH_SAP, hit: guard != MOVE_DOUBLE_TEAM); }
    } THEN {
        Test_MgbaPrintf("E8ROW S3 guard=%d hp=%d stage=%d", guard, player->hp, opponent->statStages[STAT_ATK]);
        EXPECT_EQ(player->hp, 1);
        EXPECT_EQ(opponent->statStages[STAT_ATK], DEFAULT_STAT_STAGE);
    }
}

SINGLE_BATTLE_TEST("GC E8 S4 Strength Sap: lowers Attack from a user at full HP")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { HP(400); MaxHP(400); Moves(MOVE_STRENGTH_SAP); }
        OPPONENT(SPECIES_WYNAUT) { Attack(100); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_STRENGTH_SAP); }
    } SCENE {
        ANIMATION(ANIM_TYPE_MOVE, MOVE_STRENGTH_SAP, player);
    } THEN {
        Test_MgbaPrintf("E8ROW S4 hp=%d stage=%d", player->hp, opponent->statStages[STAT_ATK]);
        EXPECT_EQ(player->hp, 400);
        EXPECT_EQ(opponent->statStages[STAT_ATK], DEFAULT_STAT_STAGE - 1);
    }
}

SINGLE_BATTLE_TEST("GC E8 S5 Strength Sap: reads the stat, not burn, Choice Band or Huge Power")
{
    u32 status = 0;
    enum Item item = ITEM_NONE;
    enum Species species = SPECIES_WYNAUT;
    enum Ability ability = ABILITY_SHADOW_TAG;
    PARAMETRIZE { status = STATUS1_BURN; }
    PARAMETRIZE { item = ITEM_CHOICE_BAND; }
    PARAMETRIZE { species = SPECIES_AZUMARILL; ability = ABILITY_HUGE_POWER; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { HP(1); MaxHP(400); Speed(100); Moves(MOVE_STRENGTH_SAP); }
        OPPONENT(species) { Ability(ability); Attack(100); Speed(10); Status1(status); Item(item); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_STRENGTH_SAP); }
    } THEN {
        Test_MgbaPrintf("E8ROW S5 status=%d item=%d ability=%d hp=%d", status, item, ability, player->hp);
        EXPECT_EQ(player->hp, 101);
    }
}

// S6: abilities that change the drop (none of them runs on the GC today), and
// the item and ability that change the heal. All measured.
SINGLE_BATTLE_TEST("GC E8 S6 Strength Sap: related abilities and Big Root")
{
    enum Species species = SPECIES_WYNAUT;
    enum Ability ability = ABILITY_SHADOW_TAG;
    enum Item item = ITEM_NONE;
    u32 want = 0;
    s32 userStage = 0, targetStage = 0;
    PARAMETRIZE { species = SPECIES_SNIVY; ability = ABILITY_CONTRARY; want = 301; targetStage = 1; }
    PARAMETRIZE { species = SPECIES_CORVIKNIGHT; ability = ABILITY_MIRROR_ARMOR; want = 301; userStage = -1; }
    PARAMETRIZE { species = SPECIES_MANKEY; ability = ABILITY_DEFIANT; want = 301; targetStage = 1; }
    PARAMETRIZE { species = SPECIES_MARILL; ability = ABILITY_SAP_SIPPER; want = 201; targetStage = 1; }
    PARAMETRIZE { species = SPECIES_TENTACOOL; ability = ABILITY_LIQUID_OOZE; want = 101; targetStage = -1; }
    PARAMETRIZE { item = ITEM_BIG_ROOT; want = 331; targetStage = -1; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { HP(201); MaxHP(400); Speed(100); Item(item); Moves(MOVE_STRENGTH_SAP); }
        OPPONENT(species) { Ability(ability); Attack(100); Speed(10); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_STRENGTH_SAP); }
    } THEN {
        Test_MgbaPrintf("E8ROW S6 ability=%d item=%d hp=%d stages=%d,%d", ability, item, player->hp, player->statStages[STAT_ATK], opponent->statStages[STAT_ATK]);
        EXPECT_EQ(player->hp, want);
        EXPECT_EQ(player->statStages[STAT_ATK], DEFAULT_STAT_STAGE + userStage);
        EXPECT_EQ(opponent->statStages[STAT_ATK], DEFAULT_STAT_STAGE + targetStage);
    }
}

// -------------------------------------------------------------- Leech Seed

SINGLE_BATTLE_TEST("GC E8 L1 Leech Seed: not on Grass, a seeded target, Substitute, Protect or a miss")
{
    u32 c = 0;
    PARAMETRIZE { c = 0; }  // Grass
    PARAMETRIZE { c = 1; }  // Substitute
    PARAMETRIZE { c = 2; }  // Protect
    PARAMETRIZE { c = 3; }  // miss
    PARAMETRIZE { c = 4; }  // lands
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { HP(100); MaxHP(400); Speed(10); Moves(MOVE_LEECH_SEED); }
        OPPONENT(c == 0 ? SPECIES_TANGELA : SPECIES_WYNAUT) { HP(400); MaxHP(400); Speed(100); Moves(MOVE_SUBSTITUTE, MOVE_PROTECT, MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(opponent, c == 1 ? MOVE_SUBSTITUTE : c == 2 ? MOVE_PROTECT : MOVE_CELEBRATE); MOVE(player, MOVE_LEECH_SEED, hit: c != 3); }
    } THEN {
        Test_MgbaPrintf("E8ROW L1 case=%d after=%d,%d seed=%d", c, player->hp, opponent->hp, opponent->volatiles.leechSeed);
        EXPECT_EQ(player->hp, c == 4 ? 150 : 100);
        EXPECT_EQ(opponent->hp, c == 4 ? 350 : c == 1 ? 300 : 400);
        EXPECT_EQ(opponent->volatiles.leechSeed != 0, c == 4);
    }
}

SINGLE_BATTLE_TEST("GC E8 L1 Leech Seed: a second seed does nothing")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { HP(100); MaxHP(400); Speed(10); Moves(MOVE_LEECH_SEED); }
        OPPONENT(SPECIES_WYNAUT) { HP(400); MaxHP(400); Speed(100); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_LEECH_SEED); }
        TURN { MOVE(player, MOVE_LEECH_SEED); }
    } THEN {
        Test_MgbaPrintf("E8ROW L1 twice after=%d,%d", player->hp, opponent->hp);
        EXPECT_EQ(player->hp, 200);
        EXPECT_EQ(opponent->hp, 300);
    }
}

SINGLE_BATTLE_TEST("GC E8 L2 Leech Seed: heals whoever stands in the seeder's position")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { HP(100); MaxHP(400); Speed(10); Moves(MOVE_LEECH_SEED); }
        PLAYER(SPECIES_WYNAUT) { HP(1); MaxHP(400); Speed(10); }
        OPPONENT(SPECIES_WYNAUT) { HP(400); MaxHP(400); Speed(100); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_LEECH_SEED); }
        TURN { SWITCH(player, 1); }
    } THEN {
        Test_MgbaPrintf("E8ROW L2 after=%d,%d", player->hp, opponent->hp);
        EXPECT_EQ(player->hp, 51);
        EXPECT_EQ(opponent->hp, 300);
    }
}

// L3: no drain while the seeder's position is empty; it goes on with the
// replacement.
SINGLE_BATTLE_TEST("GC E8 L3 Leech Seed: pauses while the seeder's position is empty")
{
    u32 turns = 0;
    PARAMETRIZE { turns = 1; }
    PARAMETRIZE { turns = 2; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { HP(1); MaxHP(400); Speed(100); Moves(MOVE_LEECH_SEED); }
        PLAYER(SPECIES_WYNAUT) { HP(10); MaxHP(400); Speed(100); Moves(MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WYNAUT) { HP(400); MaxHP(400); Speed(10); Moves(MOVE_SCRATCH, MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_LEECH_SEED); MOVE(opponent, MOVE_SCRATCH); SEND_OUT(player, 1); }
        if (turns == 2)
            TURN { MOVE(player, MOVE_CELEBRATE); MOVE(opponent, MOVE_CELEBRATE); }
    } THEN {
        Test_MgbaPrintf("E8ROW L3 turns=%d after=%d,%d", turns, player->hp, opponent->hp);
        EXPECT_EQ(player->hp, turns == 2 ? 60 : 10);
        EXPECT_EQ(opponent->hp, turns == 2 ? 350 : 400);
    }
}

DOUBLE_BATTLE_TEST("GC E8 L3 Leech Seed: no drain with nobody left for the seeder's position")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { HP(1); MaxHP(400); Speed(100); Moves(MOVE_LEECH_SEED); }
        PLAYER(SPECIES_WYNAUT) { HP(100); MaxHP(400); Speed(90); Moves(MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WYNAUT) { HP(400); MaxHP(400); Speed(10); Moves(MOVE_SCRATCH, MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WYNAUT) { HP(400); MaxHP(400); Speed(5); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(playerLeft, MOVE_LEECH_SEED, target: opponentLeft); MOVE(opponentLeft, MOVE_SCRATCH, target: playerLeft); }
        TURN { MOVE(playerRight, MOVE_CELEBRATE); MOVE(opponentLeft, MOVE_CELEBRATE); }
    } THEN {
        Test_MgbaPrintf("E8ROW L3 alone ally=%d seeded=%d", playerRight->hp, opponentLeft->hp);
        EXPECT_EQ(playerRight->hp, 100);
        EXPECT_EQ(opponentLeft->hp, 400);
    }
}

SINGLE_BATTLE_TEST("GC E8 L4 Leech Seed: gone when the seeded Pokemon leaves")
{
    bool32 roar = FALSE;
    PARAMETRIZE { roar = FALSE; }
    PARAMETRIZE { roar = TRUE; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { HP(100); MaxHP(400); Speed(100); Moves(MOVE_LEECH_SEED, MOVE_ROAR, MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WYNAUT) { HP(400); MaxHP(400); Speed(10); Moves(MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WOBBUFFET) { HP(300); MaxHP(300); Speed(10); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_LEECH_SEED); }
        if (roar) TURN { MOVE(player, MOVE_ROAR); }
        else TURN { MOVE(player, MOVE_CELEBRATE); SWITCH(opponent, 1); }
        TURN { MOVE(player, MOVE_CELEBRATE); SWITCH(opponent, 0); }
    } THEN {
        Test_MgbaPrintf("E8ROW L4 roar=%d after=%d,%d other=%d", roar, player->hp, opponent->hp, GetMonData(&gParties[B_TRAINER_OPPONENT_A][1], MON_DATA_HP));
        EXPECT_EQ(player->hp, 150);
        EXPECT_EQ(opponent->hp, 350);
    }
}

SINGLE_BATTLE_TEST("GC E8 L5 Leech Seed: drains for a seeder at full HP; related abilities and Big Root")
{
    u32 c = 0;
    PARAMETRIZE { c = 0; }  // full HP
    PARAMETRIZE { c = 1; }  // Magic Guard target
    PARAMETRIZE { c = 2; }  // Liquid Ooze target
    PARAMETRIZE { c = 3; }  // Big Root seeder
    PARAMETRIZE { c = 4; }  // seeder short of max HP by less than the drain
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { HP(c == 0 ? 400 : c == 4 ? 390 : 200); MaxHP(400); Speed(100); Item(c == 3 ? ITEM_BIG_ROOT : ITEM_NONE); Moves(MOVE_LEECH_SEED); }
        OPPONENT(c == 1 ? SPECIES_CLEFABLE : c == 2 ? SPECIES_TENTACOOL : SPECIES_WYNAUT)
        {
            Ability(c == 1 ? ABILITY_MAGIC_GUARD : c == 2 ? ABILITY_LIQUID_OOZE : ABILITY_SHADOW_TAG);
            HP(400); MaxHP(400); Speed(10); Moves(MOVE_CELEBRATE);
        }
    } WHEN {
        TURN { MOVE(player, MOVE_LEECH_SEED); }
    } THEN {
        Test_MgbaPrintf("E8ROW L5 case=%d after=%d,%d", c, player->hp, opponent->hp);
        EXPECT_EQ(player->hp, c == 0 || c == 4 ? 400 : c == 1 ? 200 : c == 2 ? 150 : 265);
        EXPECT_EQ(opponent->hp, c == 1 ? 400 : 350);
    }
}

// L6: a max HP below 8 gives 0 before any minimum. Measured.
SINGLE_BATTLE_TEST("GC E8 L6 Leech Seed: rounding and the smallest drain")
{
    u32 maxHp = 0;
    PARAMETRIZE { maxHp = 7; }
    PARAMETRIZE { maxHp = 15; }
    PARAMETRIZE { maxHp = 207; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { HP(100); MaxHP(400); Speed(100); Moves(MOVE_LEECH_SEED); }
        OPPONENT(SPECIES_WYNAUT) { HP(maxHp); MaxHP(maxHp); Speed(10); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_LEECH_SEED); }
    } THEN {
        Test_MgbaPrintf("E8ROW L6 max=%d after=%d,%d", maxHp, player->hp, opponent->hp);
        EXPECT_EQ(player->hp, 100 + (maxHp < 16 ? 1 : 25));
        EXPECT_EQ(opponent->hp, maxHp - (maxHp < 16 ? 1 : 25));
    }
}

// L7: one drain per seeded Pokemon, in its own Speed order.
DOUBLE_BATTLE_TEST("GC E8 L7 Leech Seed: several drains run in the Speed order of the seeded Pokemon")
{
    bool32 leftFast = FALSE;
    PARAMETRIZE { leftFast = FALSE; }
    PARAMETRIZE { leftFast = TRUE; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { HP(100); MaxHP(400); Speed(leftFast ? 50 : 20); Moves(MOVE_LEECH_SEED); }
        PLAYER(SPECIES_WYNAUT) { HP(200); MaxHP(400); Speed(40); Moves(MOVE_LEECH_SEED); }
        OPPONENT(SPECIES_WOBBUFFET) { HP(300); MaxHP(320); Speed(30); Moves(MOVE_LEECH_SEED); }
        OPPONENT(SPECIES_WYNAUT) { HP(300); MaxHP(480); Speed(10); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN {
            MOVE(playerLeft, MOVE_LEECH_SEED, target: opponentLeft);
            MOVE(playerRight, MOVE_LEECH_SEED, target: opponentRight);
            MOVE(opponentLeft, MOVE_LEECH_SEED, target: playerLeft);
        }
    } SCENE {
        if (leftFast)
        {
            HP_BAR(playerLeft, damage: 50);
            HP_BAR(opponentLeft, damage: -20);
            HP_BAR(opponentLeft, damage: 40);
            HP_BAR(playerLeft, damage: -40);
        }
        else
        {
            HP_BAR(opponentLeft, damage: 40);
            HP_BAR(playerLeft, damage: -40);
            HP_BAR(playerLeft, damage: 50);
            HP_BAR(opponentLeft, damage: -50);
        }
        HP_BAR(opponentRight, damage: 60);
        HP_BAR(playerRight, damage: -60);
    } THEN {
        Test_MgbaPrintf("E8ROW L7 leftFast=%d after=%d,%d,%d,%d", leftFast, playerLeft->hp, opponentLeft->hp, playerRight->hp, opponentRight->hp);
        EXPECT_EQ(playerLeft->hp, 90);
        EXPECT_EQ(opponentLeft->hp, leftFast ? 280 : 310);
        EXPECT_EQ(playerRight->hp, 260);
        EXPECT_EQ(opponentRight->hp, 240);
    }
}

// L8: Leftovers, Leech Seed, then poison or burn, on one Pokemon.
SINGLE_BATTLE_TEST("GC E8 L8 Leech Seed: after Leftovers, before poison and burn")
{
    u32 status = 0;
    PARAMETRIZE { status = STATUS1_POISON; }
    PARAMETRIZE { status = STATUS1_BURN; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { HP(100); MaxHP(400); Speed(100); Moves(MOVE_LEECH_SEED); }
        OPPONENT(SPECIES_WYNAUT) { HP(15); MaxHP(160); Speed(10); Status1(status); Item(ITEM_LEFTOVERS); Moves(MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WYNAUT) { Speed(10); }
    } WHEN {
        TURN { MOVE(player, MOVE_LEECH_SEED); SEND_OUT(opponent, 1); }
    } SCENE {
        HP_BAR(opponent, damage: -10);
        HP_BAR(opponent, damage: 20);
        HP_BAR(player, damage: -20);
        HP_BAR(opponent, hp: 0);
    } THEN {
        Test_MgbaPrintf("E8ROW L8 status=%d seeder=%d first=%d", status, player->hp, GetMonData(&gParties[B_TRAINER_OPPONENT_A][0], MON_DATA_HP));
        EXPECT_EQ(player->hp, 120);
    }
}

// L9: the last Pokemon faints to the drain; the seeder is healed first.
SINGLE_BATTLE_TEST("GC E8 L9 Leech Seed: the drain that ends the battle still heals")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { HP(100); MaxHP(400); Speed(100); Moves(MOVE_LEECH_SEED); }
        OPPONENT(SPECIES_WYNAUT) { HP(10); MaxHP(160); Speed(10); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_LEECH_SEED); }
    } SCENE {
        HP_BAR(opponent, hp: 0);
        HP_BAR(player, damage: -20);
    } THEN {
        Test_MgbaPrintf("E8ROW L9 seeder=%d outcome=%d", player->hp, gBattleOutcome);
        EXPECT_EQ(player->hp, 120);
    }
}

// L10: the holder's berry right after its HP went down, before the seeder is
// healed and before the poison. Measured (the prediction had the heal first).
SINGLE_BATTLE_TEST("GC E8 L10 Leech Seed: a Sitrus Berry holder eats right after the drain")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { HP(100); MaxHP(400); Speed(100); Moves(MOVE_LEECH_SEED); }
        OPPONENT(SPECIES_WYNAUT) { HP(90); MaxHP(160); Speed(10); Status1(STATUS1_POISON); Item(ITEM_SITRUS_BERRY); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_LEECH_SEED); }
    } SCENE {
        HP_BAR(opponent, damage: 20);
        HP_BAR(opponent, damage: -40);
        HP_BAR(player, damage: -20);
        HP_BAR(opponent, damage: 20);
    } THEN {
        Test_MgbaPrintf("E8ROW L10 after=%d,%d item=%d", player->hp, opponent->hp, opponent->item);
        EXPECT_EQ(opponent->hp, 90);
        EXPECT_EQ(opponent->item, ITEM_NONE);
    }
}

SINGLE_BATTLE_TEST("GC E8 L11 Leech Seed: the seeded Pokemon's Rapid Spin removes it")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { HP(300); MaxHP(400); Speed(100); Moves(MOVE_LEECH_SEED, MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WYNAUT) { HP(400); MaxHP(400); Speed(10); Moves(MOVE_CELEBRATE, MOVE_RAPID_SPIN); }
    } WHEN {
        TURN { MOVE(player, MOVE_LEECH_SEED); MOVE(opponent, MOVE_CELEBRATE); }
        TURN { MOVE(player, MOVE_CELEBRATE); MOVE(opponent, MOVE_RAPID_SPIN); }
    } THEN {
        Test_MgbaPrintf("E8ROW L11 seeded=%d seed=%d", opponent->hp, opponent->volatiles.leechSeed);
        EXPECT_EQ(opponent->hp, 350);
        EXPECT(!opponent->volatiles.leechSeed);
    }
}

// Infiltrator runs on the GC and passes Substitute: the three moves that a
// substitute stops (P4, S3, L1), from a user that has it.
SINGLE_BATTLE_TEST("GC E8 X5 Infiltrator: Pain Split, Strength Sap and Leech Seed pass a substitute")
{
    enum Move used = MOVE_NONE;
    PARAMETRIZE { used = MOVE_PAIN_SPLIT; }
    PARAMETRIZE { used = MOVE_STRENGTH_SAP; }
    PARAMETRIZE { used = MOVE_LEECH_SEED; }
    GIVEN {
        PLAYER(SPECIES_CROBAT) { Ability(ABILITY_INFILTRATOR); HP(100); MaxHP(400); Speed(10); Moves(used); }
        OPPONENT(SPECIES_WYNAUT) { HP(400); MaxHP(400); Attack(100); Speed(100); Moves(MOVE_SUBSTITUTE); }
    } WHEN {
        TURN { MOVE(opponent, MOVE_SUBSTITUTE); MOVE(player, used); }
    } THEN {
        Test_MgbaPrintf("E8ROW X5 used=%d after=%d,%d stage=%d sub=%d", used, player->hp, opponent->hp, opponent->statStages[STAT_ATK], opponent->volatiles.substitute);
        EXPECT_EQ(player->hp, used == MOVE_LEECH_SEED ? 150 : 200);
        EXPECT_EQ(opponent->hp, used == MOVE_PAIN_SPLIT ? 200 : used == MOVE_LEECH_SEED ? 250 : 300);
        EXPECT_EQ(opponent->statStages[STAT_ATK], DEFAULT_STAT_STAGE - (used == MOVE_STRENGTH_SAP));
        EXPECT(opponent->volatiles.substitute);
    }
}
