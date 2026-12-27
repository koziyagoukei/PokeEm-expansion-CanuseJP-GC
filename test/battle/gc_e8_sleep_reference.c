#include "global.h"
#include "test/battle.h"

// M4-B1h (gba-gc-extension docs/b1h-e8-reference.md): the 14 planned Expansion
// references of the second half of E8, Rest and Sleep Talk (Z1-Z14), and the
// six random-number references (N1-N6), which are counted apart; and three rows
// of M4-B1j on what overlaps (Y1-Y3), not among the 57 either. The row id is
// the first word after "GC E8". Rules as in gc_e8_recovery_reference.c: each
// case prints "E8ROW <row> ..." before its EXPECTs.

#define SLP(n) STATUS1_SLEEP_TURN(n)

static u32 Selectable(enum BattlerId b)
{
    return ~CheckMoveLimitations(b, 0, MOVE_LIMITATIONS_ALL) & 0xF;
}

// -------------------------------------------------------------------- Rest

SINGLE_BATTLE_TEST("GC E8 Z1 Rest: Chesto and Lum Berry wake the user at once")
{
    enum Item item = ITEM_NONE;
    PARAMETRIZE { item = ITEM_CHESTO_BERRY; }
    PARAMETRIZE { item = ITEM_LUM_BERRY; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { HP(100); MaxHP(300); Status1(STATUS1_BURN); Item(item == ITEM_LUM_BERRY ? ITEM_NONE : item); Speed(100); Moves(MOVE_REST, MOVE_CELEBRATE); }
        PLAYER(SPECIES_WYNAUT) { HP(100); MaxHP(300); Item(ITEM_LUM_BERRY); Speed(100); Moves(MOVE_REST, MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WYNAUT) { Speed(10); Moves(MOVE_CELEBRATE); }
    } WHEN {
        if (item == ITEM_LUM_BERRY) TURN { SWITCH(player, 1); }
        TURN { MOVE(player, MOVE_REST); }
        TURN { MOVE(player, MOVE_CELEBRATE); }
    } SCENE {
        ANIMATION(ANIM_TYPE_MOVE, MOVE_REST, player);
        ANIMATION(ANIM_TYPE_GENERAL, B_ANIM_HELD_ITEM_BERRY, player);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_CELEBRATE, player);
    } THEN {
        Test_MgbaPrintf("E8ROW Z1 item=%d hp=%d status=%d left=%d", item, player->hp, player->status1, player->item);
        EXPECT_EQ(player->hp, 300);
        EXPECT_EQ(player->status1, 0);
        EXPECT_EQ(player->item, ITEM_NONE);
    }
}

// Abilities the GC does not run: Natural Cure on leaving, Early Bird counting
// by two.
SINGLE_BATTLE_TEST("GC E8 Z1 Rest: Natural Cure and Early Bird")
{
    bool32 bird = FALSE;
    PARAMETRIZE { bird = FALSE; }
    PARAMETRIZE { bird = TRUE; }
    GIVEN {
        PLAYER(bird ? SPECIES_DODUO : SPECIES_SWABLU) { Ability(bird ? ABILITY_EARLY_BIRD : ABILITY_NATURAL_CURE); HP(100); MaxHP(300); Speed(100); Moves(MOVE_REST, MOVE_CELEBRATE); }
        PLAYER(SPECIES_WYNAUT) { Speed(100); }
        OPPONENT(SPECIES_WYNAUT) { Speed(10); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_REST); }
        if (bird) TURN { MOVE(player, MOVE_CELEBRATE); }
        else TURN { SWITCH(player, 1); }
    } THEN {
        const u32 status = GetMonData(&gParties[B_TRAINER_PLAYER][0], MON_DATA_STATUS);
        Test_MgbaPrintf("E8ROW Z1 bird=%d status=%d", bird, status);
        EXPECT_EQ(status, bird ? SLP(1) : 0);
    }
}

SINGLE_BATTLE_TEST("GC E8 Z2 Rest: replaces any other status, the toxic counter with it")
{
    u32 status = 0;
    PARAMETRIZE { status = STATUS1_POISON; }
    PARAMETRIZE { status = STATUS1_TOXIC_POISON; }
    PARAMETRIZE { status = STATUS1_BURN; }
    PARAMETRIZE { status = STATUS1_PARALYSIS; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { HP(100); MaxHP(320); Status1(status); Moves(MOVE_REST); }
        OPPONENT(SPECIES_WYNAUT) { Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_REST, WITH_RNG(RNG_PARALYSIS, FALSE)); }
    } SCENE {
        ANIMATION(ANIM_TYPE_MOVE, MOVE_REST, player);
        HP_BAR(player, hp: 320);
        NOT HP_BAR(player);
    } THEN {
        Test_MgbaPrintf("E8ROW Z2 before=%d hp=%d status=%d", status, player->hp, player->status1);
        EXPECT_EQ(player->hp, 320);
        EXPECT_EQ(player->status1, SLP(3));
    }
}

// Z3: nothing changes on a failure: full HP with poison, full HP on Electric
// Terrain, asleep (called by Sleep Talk: Z13), Insomnia.
SINGLE_BATTLE_TEST("GC E8 Z3 Rest: a failure keeps HP and status and spends the PP")
{
    u32 hp = 0, status = 0;
    enum Ability ability = ABILITY_VITAL_SPIRIT;
    enum Move first = MOVE_NONE;
    PARAMETRIZE { hp = 320; status = STATUS1_POISON; first = MOVE_CELEBRATE; ability = ABILITY_ILLUMINATE; }
    PARAMETRIZE { hp = 320; status = 0; first = MOVE_ELECTRIC_TERRAIN; ability = ABILITY_ILLUMINATE; }
    PARAMETRIZE { hp = 100; status = 0; first = MOVE_CELEBRATE; ability = ABILITY_INSOMNIA; }
    PARAMETRIZE { hp = 100; status = STATUS1_POISON; first = MOVE_ELECTRIC_TERRAIN; ability = ABILITY_ILLUMINATE; }
    GIVEN {
        PLAYER(ability == ABILITY_INSOMNIA ? SPECIES_HOOTHOOT : SPECIES_STARYU) { Ability(ability == ABILITY_INSOMNIA ? ABILITY_INSOMNIA : ABILITY_ILLUMINATE); HP(hp); MaxHP(320); Status1(status); Speed(10); MovesWithPP({MOVE_REST, 5}); }
        OPPONENT(SPECIES_WYNAUT) { Speed(100); Moves(first); }
    } WHEN {
        TURN { MOVE(opponent, first); MOVE(player, MOVE_REST); }
    } SCENE {
        NOT ANIMATION(ANIM_TYPE_MOVE, MOVE_REST, player);
    } THEN {
        Test_MgbaPrintf("E8ROW Z3 hp0=%d status0=%d ability=%d terrain=%d hp=%d status=%d pp=%d", hp, status, ability, first == MOVE_ELECTRIC_TERRAIN, player->hp, player->status1, player->pp[0]);
        EXPECT_EQ(player->hp, status ? hp - 40 : hp);
        EXPECT_EQ(player->status1, status);
        EXPECT_EQ(player->pp[0], 4);
    }
}

SINGLE_BATTLE_TEST("GC E8 Z4 Rest: Electric and Misty Terrain stop a grounded user only")
{
    enum Move terrain = MOVE_NONE;
    enum Species species = SPECIES_NONE;
    PARAMETRIZE { terrain = MOVE_ELECTRIC_TERRAIN; species = SPECIES_WOBBUFFET; }
    PARAMETRIZE { terrain = MOVE_MISTY_TERRAIN;    species = SPECIES_WOBBUFFET; }
    PARAMETRIZE { terrain = MOVE_ELECTRIC_TERRAIN; species = SPECIES_PIDGEOT; }
    PARAMETRIZE { terrain = MOVE_MISTY_TERRAIN;    species = SPECIES_PIDGEOT; }
    PARAMETRIZE { terrain = MOVE_GRASSY_TERRAIN;   species = SPECIES_WOBBUFFET; }
    GIVEN {
        PLAYER(species) { HP(100); MaxHP(320); Speed(10); Moves(MOVE_REST); }
        OPPONENT(SPECIES_WYNAUT) { Speed(100); Moves(terrain); }
    } WHEN {
        TURN { MOVE(opponent, terrain); MOVE(player, MOVE_REST); }
    } THEN {
        const bool32 works = species == SPECIES_PIDGEOT || terrain == MOVE_GRASSY_TERRAIN;
        Test_MgbaPrintf("E8ROW Z4 terrain=%d species=%d hp=%d status=%d", terrain, species, player->hp, player->status1);
        EXPECT_EQ(player->hp, works ? 320 : 100);
        EXPECT_EQ(player->status1, works ? SLP(3) : 0);
    }
}

SINGLE_BATTLE_TEST("GC E8 Z5 Rest: the counter is kept on the bench")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { HP(100); MaxHP(320); Moves(MOVE_REST, MOVE_CELEBRATE); }
        PLAYER(SPECIES_WYNAUT) { Moves(MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WYNAUT) { Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_REST); }
        TURN { MOVE(player, MOVE_CELEBRATE); }
        TURN { SWITCH(player, 1); }
        TURN { MOVE(player, MOVE_CELEBRATE); }
        TURN { SWITCH(player, 0); }
    } THEN {
        Test_MgbaPrintf("E8ROW Z5 status=%d", player->status1);
        EXPECT_EQ(player->status1, SLP(2));
    }
}

// -------------------------------------------------------------- Sleep Talk

// Z6: the counter goes down before the move: at 1 the user wakes and Sleep
// Talk fails; at 2 it works.
SINGLE_BATTLE_TEST("GC E8 Z6 Sleep Talk: fails on the turn the user wakes up")
{
    u32 left = 0;
    PARAMETRIZE { left = 1; }
    PARAMETRIZE { left = 2; }
    PARAMETRIZE { left = 3; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Status1(SLP(left)); Moves(MOVE_SLEEP_TALK, MOVE_SCRATCH); }
        OPPONENT(SPECIES_WYNAUT) { HP(500); MaxHP(500); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_SLEEP_TALK); }
    } THEN {
        Test_MgbaPrintf("E8ROW Z6 left=%d status=%d hit=%d pp=%d", left, player->status1, opponent->hp < 500, player->pp[0]);
        EXPECT_EQ(player->status1, SLP(left - 1));
        EXPECT_EQ(opponent->hp < 500, left > 1);
        EXPECT_EQ(player->pp[0], 9);
    }
}

SINGLE_BATTLE_TEST("GC E8 Z7 Sleep Talk: fails awake and spends the PP")
{
    u32 status = 0;
    PARAMETRIZE { status = 0; }
    PARAMETRIZE { status = STATUS1_BURN; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Status1(status); Moves(MOVE_SLEEP_TALK, MOVE_SCRATCH); }
        OPPONENT(SPECIES_WYNAUT) { HP(500); MaxHP(500); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_SLEEP_TALK); }
    } THEN {
        Test_MgbaPrintf("E8ROW Z7 status=%d foe=%d pp=%d,%d", status, opponent->hp, player->pp[0], player->pp[1]);
        EXPECT_EQ(opponent->hp, 500);
        EXPECT_EQ(player->pp[0], 9);
        EXPECT_EQ(player->pp[1], 35);
    }
}

SINGLE_BATTLE_TEST("GC E8 Z8 Sleep Talk: the called move keeps its PP and may have none")
{
    u32 pp = 0;
    PARAMETRIZE { pp = 35; }
    PARAMETRIZE { pp = 0; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Status1(SLP(3)); MovesWithPP({MOVE_SLEEP_TALK, 10}, {MOVE_SCRATCH, pp}); }
        OPPONENT(SPECIES_WYNAUT) { HP(500); MaxHP(500); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_SLEEP_TALK); }
    } THEN {
        Test_MgbaPrintf("E8ROW Z8 pp0=%d foe=%d pp=%d,%d", pp, opponent->hp, player->pp[0], player->pp[1]);
        EXPECT(opponent->hp < 500);
        EXPECT_EQ(player->pp[0], 9);
        EXPECT_EQ(player->pp[1], pp);
    }
}

// Z9: Choice Band: the lock is on Sleep Talk, the called move is boosted and
// not locked. Awake again only Sleep Talk can be chosen.
SINGLE_BATTLE_TEST("GC E8 Z9 Sleep Talk: a Choice item locks Sleep Talk, not the called move")
{
    u32 turns = 0;
    PARAMETRIZE { turns = 1; }
    PARAMETRIZE { turns = 2; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Status1(SLP(3)); Item(ITEM_CHOICE_BAND); Moves(MOVE_SLEEP_TALK, MOVE_SCRATCH, MOVE_FLY, MOVE_DIG); }
        OPPONENT(SPECIES_WYNAUT) { HP(500); MaxHP(500); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_SLEEP_TALK); }
        if (turns == 2) TURN { MOVE(player, MOVE_SLEEP_TALK); }
    } THEN {
        Test_MgbaPrintf("E8ROW Z9 turns=%d choiced=%d sel=%d foe=%d pp=%d,%d", turns, gBattleStruct->choicedMove[0], Selectable(0), opponent->hp, player->pp[0], player->pp[1]);
        EXPECT_EQ(gBattleStruct->choicedMove[0], MOVE_SLEEP_TALK);
        EXPECT_EQ(Selectable(0), 1);
        EXPECT_EQ(player->pp[0], 10 - turns);
    }
}

// Z10: the E7 limits. Disabled and tormented moves are not called; Taunt stops
// Sleep Talk itself.
SINGLE_BATTLE_TEST("GC E8 Z10 Sleep Talk: does not call a disabled move")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(100); Moves(MOVE_SCRATCH, MOVE_SLEEP_TALK, MOVE_GROWL, MOVE_FLY); }
        OPPONENT(SPECIES_WYNAUT) { Speed(10); HP(500); MaxHP(500); Moves(MOVE_DISABLE, MOVE_SPORE, MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_SCRATCH); MOVE(opponent, MOVE_DISABLE); }
        TURN { MOVE(player, MOVE_GROWL); MOVE(opponent, MOVE_SPORE, WITH_RNG(RNG_SLEEP_TURNS, 4)); }
        TURN { MOVE(player, MOVE_SLEEP_TALK); MOVE(opponent, MOVE_CELEBRATE); }
    } SCENE {
        ANIMATION(ANIM_TYPE_MOVE, MOVE_SLEEP_TALK, player);
        NOT ANIMATION(ANIM_TYPE_MOVE, MOVE_SCRATCH, player);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_GROWL, player);
    } THEN {
        Test_MgbaPrintf("E8ROW Z10 disable last=%d disabled=%d status=%d", gLastMoves[0], player->volatiles.disabledMove, player->status1);
    }
}

// Torment is on before turn 1's second move. Measured: which move Torment
// takes as the last one after Sleep Talk called another.
SINGLE_BATTLE_TEST("GC E8 Z10 Sleep Talk: under Torment")
{
    u32 turns = 0;
    PARAMETRIZE { turns = 1; }
    PARAMETRIZE { turns = 2; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(10); Status1(SLP(4)); Moves(MOVE_SLEEP_TALK, MOVE_SCRATCH, MOVE_FLY, MOVE_DIG); }
        OPPONENT(SPECIES_WYNAUT) { Speed(100); HP(500); MaxHP(500); Moves(MOVE_TORMENT, MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(opponent, MOVE_TORMENT); MOVE(player, MOVE_SLEEP_TALK); }
        if (turns == 2) TURN { MOVE(opponent, MOVE_CELEBRATE); MOVE(player, MOVE_FLY); }
    } THEN {
        Test_MgbaPrintf("E8ROW Z10 torment turns=%d last=%d res=%d sel=%d foe=%d", turns, gLastMoves[0], gLastResultingMoves[0], Selectable(0), opponent->hp);
        EXPECT(opponent->hp < 500);
    }
}

// Tormented after an ordinary move: that move is not called either.
SINGLE_BATTLE_TEST("GC E8 Z10 Sleep Talk: does not call the move Torment forbids")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(100); Moves(MOVE_SCRATCH, MOVE_SLEEP_TALK, MOVE_GROWL, MOVE_FLY); }
        OPPONENT(SPECIES_WYNAUT) { Speed(10); HP(500); MaxHP(500); Moves(MOVE_TORMENT, MOVE_SPORE, MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_GROWL); MOVE(opponent, MOVE_TORMENT); }
        TURN { MOVE(player, MOVE_SCRATCH); MOVE(opponent, MOVE_SPORE, WITH_RNG(RNG_SLEEP_TURNS, 4)); }
        TURN { MOVE(player, MOVE_SLEEP_TALK); MOVE(opponent, MOVE_CELEBRATE); }
    } SCENE {
        ANIMATION(ANIM_TYPE_MOVE, MOVE_SLEEP_TALK, player);
        NOT ANIMATION(ANIM_TYPE_MOVE, MOVE_SCRATCH, player);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_GROWL, player);
    } THEN {
        Test_MgbaPrintf("E8ROW Z10 tormented last=%d res=%d sel=%d", gLastMoves[0], gLastResultingMoves[0], Selectable(0));
    }
}

SINGLE_BATTLE_TEST("GC E8 Z10 Sleep Talk: Taunt stops it, chosen before or after")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(10); Status1(SLP(4)); Moves(MOVE_SLEEP_TALK, MOVE_SCRATCH); }
        OPPONENT(SPECIES_WYNAUT) { Speed(100); HP(500); MaxHP(500); Moves(MOVE_TAUNT); }
    } WHEN {
        TURN { MOVE(opponent, MOVE_TAUNT); MOVE(player, MOVE_SLEEP_TALK); }
    } THEN {
        Test_MgbaPrintf("E8ROW Z10 taunt sel=%d foe=%d pp=%d status=%d", Selectable(0), opponent->hp, player->pp[0], player->status1);
        EXPECT_EQ(opponent->hp, 500);
        EXPECT_EQ(Selectable(0), 2);
    }
}

// Encore fails on Sleep Talk (encoreBanned). A Pokemon encored into another
// move cannot choose Sleep Talk.
SINGLE_BATTLE_TEST("GC E8 Z10 Sleep Talk: Encore after it")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(100); Status1(SLP(4)); Moves(MOVE_SLEEP_TALK, MOVE_SCRATCH); }
        OPPONENT(SPECIES_WYNAUT) { Speed(10); HP(500); MaxHP(500); Moves(MOVE_ENCORE); }
    } WHEN {
        TURN { MOVE(player, MOVE_SLEEP_TALK); MOVE(opponent, MOVE_ENCORE); }
    } THEN {
        Test_MgbaPrintf("E8ROW Z10 encore move=%d timer=%d sel=%d last=%d", player->volatiles.encoredMove, player->volatiles.encoreTimer, Selectable(0), gLastMoves[0]);
        EXPECT(!player->volatiles.encoredMove);
        EXPECT_EQ(Selectable(0), 3);
    }
}

SINGLE_BATTLE_TEST("GC E8 Z10 Sleep Talk: cannot be chosen while encored into another move")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(100); Moves(MOVE_SCRATCH, MOVE_SLEEP_TALK); }
        OPPONENT(SPECIES_WYNAUT) { Speed(10); HP(500); MaxHP(500); Moves(MOVE_ENCORE, MOVE_SPORE); }
    } WHEN {
        TURN { MOVE(player, MOVE_SCRATCH); MOVE(opponent, MOVE_ENCORE); }
        TURN { MOVE(player, MOVE_SCRATCH); MOVE(opponent, MOVE_SPORE); }
    } THEN {
        Test_MgbaPrintf("E8ROW Z10 encored sel=%d status=%d", Selectable(0), player->status1);
        EXPECT_EQ(Selectable(0), 1);
    }
}

// Z11: what Disable and the last-move records take after a called move.
SINGLE_BATTLE_TEST("GC E8 Z11 Sleep Talk: the last move recorded, and what Disable takes")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(100); Status1(SLP(4)); Moves(MOVE_SLEEP_TALK, MOVE_SCRATCH, MOVE_FLY, MOVE_DIG); }
        OPPONENT(SPECIES_WYNAUT) { Speed(10); HP(500); MaxHP(500); Moves(MOVE_DISABLE); }
    } WHEN {
        TURN { MOVE(player, MOVE_SLEEP_TALK); MOVE(opponent, MOVE_DISABLE); }
    } THEN {
        Test_MgbaPrintf("E8ROW Z11 last=%d res=%d disabled=%d timer=%d sel=%d", gLastMoves[0], gLastResultingMoves[0], player->volatiles.disabledMove, player->volatiles.disableTimer, Selectable(0));
        EXPECT(opponent->hp < 500);
        EXPECT(player->volatiles.disabledMove != MOVE_NONE);
    }
}

SINGLE_BATTLE_TEST("GC E8 Z12 Sleep Talk: fails with no move to call")
{
    u32 c = 0;
    PARAMETRIZE { c = 0; }
    PARAMETRIZE { c = 1; }
    PARAMETRIZE { c = 2; }
    GIVEN {
        if (c == 0)
            PLAYER(SPECIES_WOBBUFFET) { Speed(100); Status1(SLP(4)); Moves(MOVE_SLEEP_TALK); }
        else if (c == 1)
            PLAYER(SPECIES_WOBBUFFET) { Speed(100); Status1(SLP(4)); Moves(MOVE_SLEEP_TALK, MOVE_FLY, MOVE_DIG, MOVE_SOLAR_BEAM); }
        else
            PLAYER(SPECIES_WOBBUFFET) { Speed(100); Status1(SLP(4)); Moves(MOVE_SLEEP_TALK, MOVE_UPROAR, MOVE_FOCUS_PUNCH, MOVE_METRONOME); }
        OPPONENT(SPECIES_WYNAUT) { Speed(10); HP(500); MaxHP(500); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_SLEEP_TALK); }
    } THEN {
        Test_MgbaPrintf("E8ROW Z12 case=%d foe=%d pp=%d last=%d", c, opponent->hp, player->pp[0], gLastMoves[0]);
        EXPECT_EQ(opponent->hp, 500);
        EXPECT_EQ(player->pp[0], 9);
    }
}

// Every move Sleep Talk may not call, by id (the exporter's slot mask).
TEST("GC E8 Z12 Sleep Talk: the banned moves")
{
    u32 n = 0;
    for (u32 move = 1; move < MOVES_COUNT; move++)
    {
        const bool32 banned = IsMoveSleepTalkBanned(move), twoTurn = gBattleMoveEffects[GetMoveEffect(move)].twoTurnEffect;
        if (banned || twoTurn)
        {
            Test_MgbaPrintf("E8BAN move=%d banned=%d twoturn=%d", move, banned, twoTurn);
            n++;
        }
    }
    Test_MgbaPrintf("E8ROW Z12 banned=%d", n);
    EXPECT(IsMoveSleepTalkBanned(MOVE_SLEEP_TALK));
    EXPECT(n > 1);
}

// Z13: priority of Sleep Talk, not of the called move.
SINGLE_BATTLE_TEST("GC E8 Z13 Sleep Talk: a called priority move runs at Sleep Talk's priority")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(10); Status1(SLP(4)); Moves(MOVE_SLEEP_TALK, MOVE_EXTREME_SPEED); }
        OPPONENT(SPECIES_WYNAUT) { Speed(100); HP(500); MaxHP(500); Moves(MOVE_SCRATCH); }
    } WHEN {
        TURN { MOVE(opponent, MOVE_SCRATCH); MOVE(player, MOVE_SLEEP_TALK); }
    } SCENE {
        ANIMATION(ANIM_TYPE_MOVE, MOVE_SCRATCH, opponent);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_EXTREME_SPEED, player);
    } THEN {
        Test_MgbaPrintf("E8ROW Z13 priority foe=%d", opponent->hp);
    }
}

// Psychic Terrain reads the called move's own priority or Sleep Talk's?
SINGLE_BATTLE_TEST("GC E8 Z13 Sleep Talk: a called priority move on Psychic Terrain")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(10); Status1(SLP(4)); Moves(MOVE_SLEEP_TALK, MOVE_EXTREME_SPEED); }
        OPPONENT(SPECIES_WYNAUT) { Speed(100); HP(500); MaxHP(500); Moves(MOVE_PSYCHIC_TERRAIN); }
    } WHEN {
        TURN { MOVE(opponent, MOVE_PSYCHIC_TERRAIN); MOVE(player, MOVE_SLEEP_TALK); }
    } THEN {
        Test_MgbaPrintf("E8ROW Z13 psychic foe=%d", opponent->hp);
        EXPECT(opponent->hp < 500);
    }
}

SINGLE_BATTLE_TEST("GC E8 Z13 Sleep Talk: Rest fails when called, multi-hit and pivot moves work")
{
    enum Move called = MOVE_NONE;
    PARAMETRIZE { called = MOVE_REST; }
    PARAMETRIZE { called = MOVE_DUAL_CHOP; }
    PARAMETRIZE { called = MOVE_U_TURN; }
    PARAMETRIZE { called = MOVE_ROOST; }
    PARAMETRIZE { called = MOVE_PROTECT; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { HP(100); MaxHP(320); Speed(100); Status1(SLP(4)); Moves(MOVE_SLEEP_TALK, called); }
        PLAYER(SPECIES_WYNAUT) { HP(77); MaxHP(320); Speed(100); }
        OPPONENT(SPECIES_WYNAUT) { Speed(10); HP(500); MaxHP(500); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_SLEEP_TALK); if (called == MOVE_U_TURN) SEND_OUT(player, 1); }
    } THEN {
        Test_MgbaPrintf("E8ROW Z13 called=%d hp=%d status=%d foe=%d pp0=%d", called, player->hp, player->status1, opponent->hp, player->pp[0]);
        EXPECT_EQ(player->hp, called == MOVE_U_TURN ? 77 : called == MOVE_ROOST ? 260 : 100);
        EXPECT_EQ(opponent->hp < 500, called == MOVE_DUAL_CHOP || called == MOVE_U_TURN);
    }
}

DOUBLE_BATTLE_TEST("GC E8 Z13 Sleep Talk: a called spread move hits both, a self move the user")
{
    enum Move called = MOVE_NONE;
    PARAMETRIZE { called = MOVE_HYPER_VOICE; }
    PARAMETRIZE { called = MOVE_SWORDS_DANCE; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(100); Status1(SLP(4)); Moves(MOVE_SLEEP_TALK, called); }
        PLAYER(SPECIES_WYNAUT) { Speed(50); HP(500); MaxHP(500); Moves(MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WYNAUT) { Speed(10); HP(500); MaxHP(500); Moves(MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WYNAUT) { Speed(5); HP(500); MaxHP(500); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(playerLeft, MOVE_SLEEP_TALK); }
    } THEN {
        const bool32 voice = called == MOVE_HYPER_VOICE;
        Test_MgbaPrintf("E8ROW Z13 spread called=%d foes=%d,%d ally=%d atk=%d", called, opponentLeft->hp, opponentRight->hp, playerRight->hp, playerLeft->statStages[STAT_ATK]);
        EXPECT_EQ(opponentLeft->hp < 500, voice);
        EXPECT_EQ(opponentRight->hp < 500, voice);
        EXPECT_EQ(playerRight->hp, 500);
        EXPECT_EQ(playerLeft->statStages[STAT_ATK], DEFAULT_STAT_STAGE + (voice ? 0 : 2));
    }
}

// A called single-target move has no chosen target: it takes either foe with
// equal probability, and the one that stands if the other has fainted.
DOUBLE_BATTLE_TEST("GC E8 Z13 Sleep Talk: a called single-target move takes a random foe")
{
    PASSES_RANDOMLY(1, 2, RNG_RANDOM_TARGET);
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(100); Status1(SLP(4)); Moves(MOVE_SLEEP_TALK, MOVE_SCRATCH); }
        PLAYER(SPECIES_WYNAUT) { Speed(50); Moves(MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WYNAUT) { Speed(10); HP(500); MaxHP(500); Moves(MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WYNAUT) { Speed(5); HP(500); MaxHP(500); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(playerLeft, MOVE_SLEEP_TALK); }
    } SCENE {
        HP_BAR(opponentRight);
    }
}

DOUBLE_BATTLE_TEST("GC E8 Z13 Sleep Talk: a called single-target move finds the foe that stands")
{
    struct BattlePokemon *gone = NULL;
    PARAMETRIZE { gone = opponentLeft; }
    PARAMETRIZE { gone = opponentRight; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(10); Status1(SLP(4)); Moves(MOVE_SLEEP_TALK, MOVE_SCRATCH); }
        PLAYER(SPECIES_WYNAUT) { Speed(50); Attack(100); Moves(MOVE_SCRATCH); }
        OPPONENT(SPECIES_WYNAUT) { Speed(5); HP(gone == opponentLeft ? 1 : 500); MaxHP(500); Moves(MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WYNAUT) { Speed(5); HP(gone == opponentRight ? 1 : 500); MaxHP(500); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(playerRight, MOVE_SCRATCH, target: gone); MOVE(playerLeft, MOVE_SLEEP_TALK); }
    } THEN {
        const s32 left = opponentLeft->hp, right = opponentRight->hp;
        Test_MgbaPrintf("E8ROW Z13 single gone=%d foes=%d,%d", gone == opponentLeft ? 1 : 3, left, right);
        EXPECT(gone == opponentLeft ? left == 0 && right < 500 : right == 0 && left < 500);
    }
}

// A called recharge move: the next turn is lost to the recharge. Measured:
// whether the sleep counter goes down on it.
SINGLE_BATTLE_TEST("GC E8 Z13 Sleep Talk: a called recharge move")
{
    u32 turns = 0;
    PARAMETRIZE { turns = 1; }
    PARAMETRIZE { turns = 2; }
    PARAMETRIZE { turns = 3; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Speed(100); Status1(SLP(4)); Moves(MOVE_SLEEP_TALK, MOVE_HYPER_BEAM); }
        OPPONENT(SPECIES_WYNAUT) { Speed(10); HP(900); MaxHP(900); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_SLEEP_TALK); }
        if (turns >= 2) TURN { SKIP_TURN(player); }
        if (turns >= 3) TURN { MOVE(player, MOVE_SLEEP_TALK); }
    } THEN {
        Test_MgbaPrintf("E8ROW Z13 recharge turns=%d status=%d foe=%d pp=%d,%d", turns, player->status1, opponent->hp, player->pp[0], player->pp[1]);
        EXPECT(opponent->hp < 900);
        EXPECT_EQ(player->pp[1], 5);
    }
}

SINGLE_BATTLE_TEST("GC E8 Z14 Sleep Talk: the called hit meets the items as usual")
{
    enum Item userItem = ITEM_NONE, foeItem = ITEM_NONE;
    PARAMETRIZE { userItem = ITEM_LIFE_ORB; }
    PARAMETRIZE { foeItem = ITEM_ROCKY_HELMET; }
    PARAMETRIZE { userItem = ITEM_SHELL_BELL; }
    PARAMETRIZE { foeItem = ITEM_WEAKNESS_POLICY; }
    PARAMETRIZE { foeItem = ITEM_FOCUS_SASH; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { HP(200); MaxHP(300); Speed(100); Attack(200); Status1(SLP(4)); Item(userItem); Moves(MOVE_SLEEP_TALK, MOVE_BITE); }
        OPPONENT(SPECIES_WYNAUT) { Speed(10); HP(foeItem == ITEM_FOCUS_SASH ? 20 : 500); MaxHP(foeItem == ITEM_FOCUS_SASH ? 20 : 500); Defense(100); Item(foeItem); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_SLEEP_TALK); }
    } THEN {
        Test_MgbaPrintf("E8ROW Z14 items=%d,%d hp=%d foe=%d left=%d,%d atk=%d", userItem, foeItem, player->hp, opponent->hp, player->item, opponent->item, opponent->statStages[STAT_ATK]);
        if (userItem == ITEM_LIFE_ORB) EXPECT_EQ(player->hp, 170);
        if (foeItem == ITEM_ROCKY_HELMET) EXPECT_EQ(player->hp, 150);
        if (userItem == ITEM_SHELL_BELL) EXPECT_EQ(player->hp, 200 + (500 - opponent->hp) / 8);
        if (foeItem == ITEM_WEAKNESS_POLICY) EXPECT_EQ(opponent->statStages[STAT_ATK], DEFAULT_STAT_STAGE + 2);
        if (foeItem == ITEM_FOCUS_SASH) EXPECT_EQ(opponent->hp, 1);
    }
}

// ----------------------------------------------------------- random numbers

// N1: nothing random in Roost, Wish and Pain Split (50 seeds, no tag).
SINGLE_BATTLE_TEST("GC E8 N1 random numbers: Roost, Wish and Pain Split never vary")
{
    PASSES_RANDOMLY(100, 100);
    GIVEN {
        PLAYER(SPECIES_PIDGEOT) { HP(1); MaxHP(400); Speed(100); Moves(MOVE_ROOST, MOVE_WISH, MOVE_PAIN_SPLIT); }
        OPPONENT(SPECIES_WYNAUT) { HP(100); MaxHP(400); Speed(10); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_PAIN_SPLIT); }
        TURN { MOVE(player, MOVE_WISH); }
        TURN { MOVE(player, MOVE_ROOST); }
    } SCENE {
        HP_BAR(player, hp: 50);
        HP_BAR(opponent, hp: 50);
        HP_BAR(player, hp: 250);
        HP_BAR(player, hp: 400);
    }
}

SINGLE_BATTLE_TEST("GC E8 N2 random numbers: Strength Sap always lands at normal accuracy")
{
    PASSES_RANDOMLY(100, 100);
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { HP(1); MaxHP(400); Moves(MOVE_STRENGTH_SAP); }
        OPPONENT(SPECIES_WYNAUT) { Attack(100); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_STRENGTH_SAP); }
    } SCENE {
        HP_BAR(player, hp: 101);
    }
}

SINGLE_BATTLE_TEST("GC E8 N3 random numbers: Leech Seed lands 90 times in 100, the drain never misses")
{
    PASSES_RANDOMLY(90, 100, RNG_ACCURACY);
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { HP(100); MaxHP(400); Moves(MOVE_LEECH_SEED, MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WYNAUT) { HP(400); MaxHP(400); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_LEECH_SEED); }
        TURN { MOVE(player, MOVE_CELEBRATE); }
    } SCENE {
        HP_BAR(opponent, hp: 350);
        HP_BAR(player, hp: 150);
        HP_BAR(opponent, hp: 300);
        HP_BAR(player, hp: 200);
    }
}

SINGLE_BATTLE_TEST("GC E8 N4 random numbers: Rest always lasts the same")
{
    PASSES_RANDOMLY(100, 100);
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { HP(1); MaxHP(400); Speed(100); Moves(MOVE_REST, MOVE_SWORDS_DANCE); }
        OPPONENT(SPECIES_WYNAUT) { Speed(1); Moves(MOVE_CELEBRATE, MOVE_SPLASH, MOVE_GROWL); }
    } WHEN {
        TURN { MOVE(player, MOVE_REST); }
        TURN { MOVE(player, MOVE_SWORDS_DANCE); }
        TURN { MOVE(player, MOVE_SWORDS_DANCE); MOVE(opponent, MOVE_GROWL); }
        TURN { MOVE(player, MOVE_SWORDS_DANCE); }
    } SCENE {
        ANIMATION(ANIM_TYPE_MOVE, MOVE_REST, player);
        NOT ANIMATION(ANIM_TYPE_MOVE, MOVE_SWORDS_DANCE, player);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_GROWL, opponent);
        ANIMATION(ANIM_TYPE_MOVE, MOVE_SWORDS_DANCE, player);
    }
}

// N5: each callable slot is as likely. Sleep Talk draws with an untagged
// Random(), so the test counts the called move over fixed seeds: 64 battles
// with 1, 2 and 3 callable moves. The bounds are 4 standard deviations wide.
#define N5_SEEDS 64
SINGLE_BATTLE_TEST("GC E8 N5 random numbers: Sleep Talk calls each of its moves equally often", u32 called)
{
    u32 n = 0, seed = 0;
    for (u32 k = 0; k < 3 * N5_SEEDS; k++)
        PARAMETRIZE { n = 1 + k / N5_SEEDS; seed = 0x1234 + 977 * k; }
    GIVEN {
        RNGSeed(LocalRandomSeed(seed));
        PLAYER(SPECIES_WOBBUFFET) { Status1(SLP(4)); Moves(MOVE_SLEEP_TALK, n > 2 ? MOVE_LEER : MOVE_FLY, n > 1 ? MOVE_GROWL : MOVE_DIG, MOVE_SWORDS_DANCE); }
        OPPONENT(SPECIES_WYNAUT) { Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_SLEEP_TALK); }
    } THEN {
        results[i].called = gLastResultingMoves[0];
    } FINALLY {
        u32 count[3][3] = {{0}};
        for (u32 k = 0; k < 3 * N5_SEEDS; k++)
        {
            const u32 slot = results[k].called == MOVE_SWORDS_DANCE ? 0 : results[k].called == MOVE_GROWL ? 1 : results[k].called == MOVE_LEER ? 2 : 3;
            EXPECT(slot < 3);
            count[k / N5_SEEDS][slot]++;
        }
        for (u32 k = 0; k < 3; k++)
            Test_MgbaPrintf("E8ROW N5 callable=%d counts=%d,%d,%d", k + 1, count[k][0], count[k][1], count[k][2]);
        EXPECT_EQ(count[0][0], N5_SEEDS);
        EXPECT(count[1][0] > 16 && count[1][1] > 16 && count[1][0] + count[1][1] == N5_SEEDS);
        EXPECT(count[2][0] > 6 && count[2][1] > 6 && count[2][2] > 6);
    }
}

SINGLE_BATTLE_TEST("GC E8 N6 random numbers: a called move rolls its own accuracy")
{
    PASSES_RANDOMLY(GetMoveAccuracy(MOVE_DYNAMIC_PUNCH), 100, RNG_ACCURACY);
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Status1(SLP(4)); Moves(MOVE_SLEEP_TALK, MOVE_DYNAMIC_PUNCH); }
        OPPONENT(SPECIES_WYNAUT) { HP(500); MaxHP(500); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_SLEEP_TALK); }
    } SCENE {
        HP_BAR(opponent);
    }
}

// ------------------------------------------- M4-B1j: what overlaps, and in which order

// Several reasons to fail at once (gba-gc-extension docs/b1j-e8-second-half.md 2):
// asleep, then full HP, then the ability (it alone shows itself), then the terrain.
SINGLE_BATTLE_TEST("GC E8 Y1 Rest: the first reason to fail is the one that is told")
{
    u32 hp = 0, status = 0;
    bool32 popup = FALSE;
    PARAMETRIZE { hp = 320; status = 0;      popup = FALSE; }  // full HP, Insomnia, terrain
    PARAMETRIZE { hp = 100; status = 0;      popup = TRUE; }   // Insomnia, terrain
    PARAMETRIZE { hp = 320; status = SLP(4); popup = FALSE; }  // asleep, full HP, terrain
    PARAMETRIZE { hp = 100; status = SLP(4); popup = FALSE; }  // asleep, terrain
    GIVEN {
        PLAYER(status ? SPECIES_WOBBUFFET : SPECIES_HOOTHOOT) { Ability(status ? ABILITY_TELEPATHY : ABILITY_INSOMNIA); HP(hp); MaxHP(320); Status1(status); Speed(10); MovesWithPP({status ? MOVE_SLEEP_TALK : MOVE_REST, 5}, {status ? MOVE_REST : MOVE_NONE, 5}); }
        OPPONENT(SPECIES_WYNAUT) { Speed(100); Moves(MOVE_ELECTRIC_TERRAIN); }
    } WHEN {
        TURN { MOVE(opponent, MOVE_ELECTRIC_TERRAIN); MOVE(player, status ? MOVE_SLEEP_TALK : MOVE_REST); }
    } SCENE {
        ANIMATION(ANIM_TYPE_MOVE, MOVE_ELECTRIC_TERRAIN, opponent);
        if (popup) {
            ABILITY_POPUP(player, ABILITY_INSOMNIA);
            NONE_OF {
                ANIMATION(ANIM_TYPE_MOVE, MOVE_REST, player);
                HP_BAR(player);
            }
        } else {
            NONE_OF {
                ABILITY_POPUP(player);
                ANIMATION(ANIM_TYPE_MOVE, MOVE_REST, player);
                HP_BAR(player);
            }
        }
    } THEN {
        Test_MgbaPrintf("E8ROW Y1 hp0=%d status0=%d hp=%d status=%d pp=%d,%d", hp, status, player->hp, player->status1, player->pp[0], player->pp[1]);
        EXPECT_EQ(player->hp, hp);
        EXPECT_EQ(player->status1, status ? SLP(3) : 0);
        EXPECT_EQ(player->pp[0], 4);
        if (status)
            EXPECT_EQ(player->pp[1], 5);
    }
}

// The same counter (3) from Rest and from another cause: which turns are lost, with
// two turns on the bench between them, and what the turns that act leave behind.
SINGLE_BATTLE_TEST("GC E8 Y2 Rest: its sleep and another one lose the same turns")
{
    bool32 rest = FALSE;
    u32 turns = 0;
    for (u32 r = 0; r < 2; r++)
        for (u32 n = 1; n <= 3; n++)
            PARAMETRIZE { rest = r; turns = n; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { HP(100); MaxHP(320); Status1(rest ? 0 : SLP(3)); Speed(100); MovesWithPP({MOVE_REST, 5}, {MOVE_HARDEN, 30}); }
        PLAYER(SPECIES_WYNAUT) { Speed(100); Moves(MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WYNAUT) { Speed(10); Moves(MOVE_CELEBRATE); }
    } WHEN {
        if (rest) TURN { MOVE(player, MOVE_REST); }
        TURN { SWITCH(player, 1); }
        TURN { MOVE(player, MOVE_CELEBRATE); }
        TURN { SWITCH(player, 0); }
        for (u32 n = 0; n < turns; n++)
            TURN { MOVE(player, MOVE_HARDEN); }
    } THEN {
        // Two turns lost, the third acts.
        Test_MgbaPrintf("E8ROW Y2 rest=%d turns=%d hp=%d status=%d pp=%d def=%d", rest, turns, player->hp, player->status1, player->pp[1], player->statStages[STAT_DEF]);
        EXPECT_EQ(player->hp, rest ? 320 : 100);
        EXPECT_EQ(player->status1, SLP(3 - turns));
        EXPECT_EQ(player->pp[1], turns == 3 ? 29 : 30);
        EXPECT_EQ(player->statStages[STAT_DEF], DEFAULT_STAT_STAGE + (turns == 3));
    }
}

// Protect called by Sleep Talk is a use of Protect: the next call may fail.
SINGLE_BATTLE_TEST("GC E8 Y3 Sleep Talk: a called Protect counts for the next one")
{
    u32 turns = 0;
    PARAMETRIZE { turns = 1; }
    PARAMETRIZE { turns = 2; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { HP(300); MaxHP(320); Status1(SLP(5)); Speed(100); MovesWithPP({MOVE_SLEEP_TALK, 10}, {MOVE_PROTECT, 10}); }
        OPPONENT(SPECIES_WYNAUT) { Speed(10); Moves(MOVE_TACKLE); }
    } WHEN {
        for (u32 n = 0; n < turns; n++)
            TURN { MOVE(player, MOVE_SLEEP_TALK, WITH_RNG(RNG_PROTECT_FAIL, 2)); MOVE(opponent, MOVE_TACKLE); }
    } THEN {
        Test_MgbaPrintf("E8ROW Y3 turns=%d hp=%d uses=%d pp=%d,%d", turns, player->hp, player->volatiles.consecutiveMoveUses, player->pp[0], player->pp[1]);
        EXPECT_EQ(player->hp == 300, turns == 1);
        EXPECT_EQ(player->volatiles.consecutiveMoveUses != 0, turns == 1);
        EXPECT_EQ(player->pp[0], 10 - turns);
        EXPECT_EQ(player->pp[1], 10);
    }
}
