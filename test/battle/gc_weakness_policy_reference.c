#include "global.h"
#include "test/battle.h"

// M4-B1c-3a (gba-gc-extension docs/weakness-policy.md): what this build's
// Expansion does with Weakness Policy, as references for the GC (request
// V23, not implemented). TryWeaknessPolicy runs at MOVEEND_ITEM_EFFECTS_TARGET
// (after MOVEEND_ABILITIES, per strike, per target): the holder alive
// (ItemBattleEffects), damaged by the strike (a substitute excluded) and the
// strike's type result super or extremely effective; then Attack +2 and
// Sp. Atk +2 (BattleScript_ItemStatChange, removeitem). Each case states what
// the code predicts ("Code:"); the measured values are printed as WP_* lines.
// No MESSAGE checks (the text is Japanese).

#define POLICY(battler) ITEM_POPUP(battler, ITEM_WEAKNESS_POLICY)
#define STAGE(mon, stat) ((s32)(mon)->statStages[stat] - DEFAULT_STAT_STAGE)

ASSUMPTIONS
{
    ASSUME(GetItemHoldEffect(ITEM_WEAKNESS_POLICY) == HOLD_EFFECT_WEAKNESS_POLICY);
    ASSUME(GetMoveType(MOVE_KARATE_CHOP) == TYPE_FIGHTING);
    ASSUME(GetMoveCategory(MOVE_KARATE_CHOP) == DAMAGE_CATEGORY_PHYSICAL);
    ASSUME(GetMoveStrikeCount(MOVE_DOUBLE_KICK) == 2);
    ASSUME(GetMoveType(MOVE_DOUBLE_KICK) == TYPE_FIGHTING);
    ASSUME(GetMoveTarget(MOVE_TWISTER) == TARGET_BOTH);
    ASSUME(GetMoveType(MOVE_TWISTER) == TYPE_DRAGON);
}

// Code: a super-effective (x2) or extremely effective (x4) strike: Atk +2, Sp. Atk +2, used up.
SINGLE_BATTLE_TEST("GC Weakness Policy reference: a super-effective hit raises Attack and Sp. Atk by 2 and uses it up")
{
    u32 species = SPECIES_SNORLAX;
    PARAMETRIZE { species = SPECIES_SNORLAX; }  // Normal: x2
    PARAMETRIZE { species = SPECIES_BISHARP; }  // Dark / Steel: x4
    GIVEN {
        PLAYER(SPECIES_MACHAMP) { Moves(MOVE_KARATE_CHOP); }
        OPPONENT(species) { Item(ITEM_WEAKNESS_POLICY); MaxHP(999); HP(999); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_KARATE_CHOP, criticalHit: FALSE); }
    } SCENE {
        ANIMATION(ANIM_TYPE_MOVE, MOVE_KARATE_CHOP, player);
        HP_BAR(opponent);
        POLICY(opponent);
        ANIMATION(ANIM_TYPE_GENERAL, B_ANIM_HELD_ITEM_EFFECT, opponent);
    } THEN {
        Test_MgbaPrintf("WP_SE species=%d atk=%d spa=%d item=%d", species, STAGE(opponent, STAT_ATK),
                        STAGE(opponent, STAT_SPATK), opponent->item);
        EXPECT_EQ(STAGE(opponent, STAT_ATK), 2);
        EXPECT_EQ(STAGE(opponent, STAT_SPATK), 2);
        EXPECT_EQ(opponent->item, ITEM_NONE);
    }
}

// Code: neutral, resisted or no effect: no flag, nothing; the item kept.
SINGLE_BATTLE_TEST("GC Weakness Policy reference: neutral, resisted and immune hits do nothing")
{
    u32 species = SPECIES_SNORLAX, move = MOVE_SCRATCH;
    PARAMETRIZE { species = SPECIES_SNORLAX; move = MOVE_SCRATCH; }       // x1
    PARAMETRIZE { species = SPECIES_GOLEM; move = MOVE_SCRATCH; }         // x0.5
    PARAMETRIZE { species = SPECIES_GENGAR; move = MOVE_KARATE_CHOP; }    // x0
    GIVEN {
        PLAYER(SPECIES_MACHAMP) { Moves(move); }
        OPPONENT(species) { Item(ITEM_WEAKNESS_POLICY); MaxHP(999); HP(999); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, move, criticalHit: FALSE); }
    } SCENE {
        NONE_OF { POLICY(opponent); }
    } THEN {
        Test_MgbaPrintf("WP_NOT_SE species=%d atk=%d spa=%d item=%d", species, STAGE(opponent, STAT_ATK),
                        STAGE(opponent, STAT_SPATK), opponent->item);
        EXPECT_EQ(STAGE(opponent, STAT_ATK), 0);
        EXPECT_EQ(opponent->item, ITEM_WEAKNESS_POLICY);
    }
}

// Code: IsBattlerTurnDamaged(EXCLUDING_SUBSTITUTES): a hit on the substitute does not count.
SINGLE_BATTLE_TEST("GC Weakness Policy reference: a super-effective hit on the holder's substitute does nothing")
{
    GIVEN {
        PLAYER(SPECIES_MACHAMP) { Level(5); Moves(MOVE_KARATE_CHOP, MOVE_CELEBRATE); }
        OPPONENT(SPECIES_SNORLAX) { Item(ITEM_WEAKNESS_POLICY); MaxHP(999); HP(999); Moves(MOVE_SUBSTITUTE, MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(opponent, MOVE_SUBSTITUTE); MOVE(player, MOVE_CELEBRATE); }
        TURN { MOVE(opponent, MOVE_CELEBRATE); MOVE(player, MOVE_KARATE_CHOP, criticalHit: FALSE); }
    } SCENE {
        ANIMATION(ANIM_TYPE_MOVE, MOVE_KARATE_CHOP, player);
        SUB_HIT(opponent);
        NONE_OF { POLICY(opponent); }
    } THEN {
        EXPECT_EQ(STAGE(opponent, STAT_ATK), 0);
        EXPECT_EQ(opponent->item, ITEM_WEAKNESS_POLICY);
    }
}

// Code: per strike: the first strike breaks the substitute (nothing), the second hits the holder (fires).
SINGLE_BATTLE_TEST("GC Weakness Policy reference: a strike after the substitute breaks triggers it")
{
    GIVEN {
        PLAYER(SPECIES_MACHAMP) { Moves(MOVE_DOUBLE_KICK, MOVE_CELEBRATE); }
        OPPONENT(SPECIES_SNORLAX) { Item(ITEM_WEAKNESS_POLICY); MaxHP(400); HP(400); Moves(MOVE_SUBSTITUTE, MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(opponent, MOVE_SUBSTITUTE); MOVE(player, MOVE_CELEBRATE); }
        TURN { MOVE(opponent, MOVE_CELEBRATE); MOVE(player, MOVE_DOUBLE_KICK, criticalHit: FALSE); }
    } SCENE {
        ANIMATION(ANIM_TYPE_MOVE, MOVE_DOUBLE_KICK, player);
        SUB_HIT(opponent, subBreak: TRUE);
        HP_BAR(opponent);
        POLICY(opponent);
    } THEN {
        Test_MgbaPrintf("WP_SUB_BREAK atk=%d spa=%d hp=%d", STAGE(opponent, STAT_ATK), STAGE(opponent, STAT_SPATK),
                        opponent->hp);
        EXPECT_EQ(STAGE(opponent, STAT_ATK), 2);
        EXPECT_EQ(opponent->item, ITEM_NONE);
    }
}

// Code: per strike, but used up at the first: once, between the strikes.
SINGLE_BATTLE_TEST("GC Weakness Policy reference: a multi-hit move triggers it once, after the first strike")
{
    GIVEN {
        PLAYER(SPECIES_MACHAMP) { Moves(MOVE_DOUBLE_KICK); }
        OPPONENT(SPECIES_SNORLAX) { Item(ITEM_WEAKNESS_POLICY); MaxHP(999); HP(999); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_DOUBLE_KICK, criticalHit: FALSE); }
    } SCENE {
        ANIMATION(ANIM_TYPE_MOVE, MOVE_DOUBLE_KICK, player);
        HP_BAR(opponent);
        POLICY(opponent);
        HP_BAR(opponent);
        NONE_OF { POLICY(opponent); }
    } THEN {
        Test_MgbaPrintf("WP_MULTI atk=%d spa=%d", STAGE(opponent, STAT_ATK), STAGE(opponent, STAT_SPATK));
        EXPECT_EQ(STAGE(opponent, STAT_ATK), 2);
        EXPECT_EQ(STAGE(opponent, STAT_SPATK), 2);
    }
}

// Code: ItemBattleEffects returns for a fainted holder (Weakness Policy is not exempt).
SINGLE_BATTLE_TEST("GC Weakness Policy reference: a holder knocked out by the hit does not use it")
{
    GIVEN {
        PLAYER(SPECIES_MACHAMP) { Moves(MOVE_KARATE_CHOP); }
        OPPONENT(SPECIES_SNORLAX) { Item(ITEM_WEAKNESS_POLICY); MaxHP(999); HP(1); Moves(MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WOBBUFFET);
    } WHEN {
        TURN { MOVE(player, MOVE_KARATE_CHOP, criticalHit: FALSE); SEND_OUT(opponent, 1); }
    } SCENE {
        HP_BAR(opponent);
        NONE_OF { POLICY(opponent); }
    } THEN {
        EXPECT_EQ(gBattleMons[B_POSITION_OPPONENT_LEFT].statStages[STAT_ATK], DEFAULT_STAT_STAGE);
    }
}

// Code: Sturdy keeps the holder at 1 HP; it stands, so the policy fires.
SINGLE_BATTLE_TEST("GC Weakness Policy reference: a Sturdy holder that survives at 1 HP uses it")
{
    GIVEN {
        PLAYER(SPECIES_MACHAMP) { Moves(MOVE_KARATE_CHOP); }
        OPPONENT(SPECIES_SNORLAX) { Ability(ABILITY_STURDY); Item(ITEM_WEAKNESS_POLICY); MaxHP(20); HP(20);
                                    Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_KARATE_CHOP, criticalHit: FALSE); }
    } SCENE {
        HP_BAR(opponent, hp: 1);
        ABILITY_POPUP(opponent, ABILITY_STURDY);
        POLICY(opponent);
    } THEN {
        EXPECT_EQ(opponent->hp, 1);
        EXPECT_EQ(STAGE(opponent, STAT_ATK), 2);
    }
}

// Code: Disguise and Ice Face (physical) take the strike for 0 and clear the flags: nothing.
// Ice Face does not block a special move: the policy fires.
SINGLE_BATTLE_TEST("GC Weakness Policy reference: Disguise and Ice Face blocking the hit stop it")
{
    u32 species = SPECIES_MIMIKYU_DISGUISED, ability = ABILITY_DISGUISE, move = MOVE_METAL_CLAW;
    bool32 fires = FALSE;
    PARAMETRIZE { species = SPECIES_MIMIKYU_DISGUISED; ability = ABILITY_DISGUISE; move = MOVE_METAL_CLAW; fires = FALSE; }
    PARAMETRIZE { species = SPECIES_EISCUE_ICE; ability = ABILITY_ICE_FACE; move = MOVE_KARATE_CHOP; fires = FALSE; }
    PARAMETRIZE { species = SPECIES_EISCUE_ICE; ability = ABILITY_ICE_FACE; move = MOVE_FLAMETHROWER; fires = TRUE; }
    GIVEN {
        PLAYER(SPECIES_MACHAMP) { Moves(move); }
        OPPONENT(species) { Ability(ability); Item(ITEM_WEAKNESS_POLICY); MaxHP(999); HP(999); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, move, criticalHit: FALSE); }
    } SCENE {
        ANIMATION(ANIM_TYPE_MOVE, move, player);
        if (fires)
            POLICY(opponent);
        else
            NONE_OF { POLICY(opponent); }
    } THEN {
        Test_MgbaPrintf("WP_BLOCK species=%d move=%d atk=%d item=%d hp=%d", species, move, STAGE(opponent, STAT_ATK),
                        opponent->item, opponent->hp);
        EXPECT_EQ(opponent->item, fires ? ITEM_NONE : ITEM_WEAKNESS_POLICY);
    }
}

// Code: IncreaseStat trims the step at +5 (+1) and at +4 (+2); at +6 "won't go higher", the other still +2.
SINGLE_BATTLE_TEST("GC Weakness Policy reference: one stat near or at +6")
{
    u32 setup = 0;
    s32 atk = 0, expectAtk = 0;
    PARAMETRIZE { setup = 0; atk = 4; expectAtk = 6; }  // Swords Dance x2
    PARAMETRIZE { setup = 1; atk = 5; expectAtk = 6; }  // Swords Dance x2, Howl
    PARAMETRIZE { setup = 2; atk = 6; expectAtk = 6; }  // Swords Dance x3
    GIVEN {
        ASSUME(GetMoveEffect(MOVE_HOWL) != EFFECT_PLACEHOLDER);
        PLAYER(SPECIES_MACHAMP) { Moves(MOVE_KARATE_CHOP, MOVE_CELEBRATE); }
        OPPONENT(SPECIES_SNORLAX) { Item(ITEM_WEAKNESS_POLICY); MaxHP(999); HP(999);
                                    Moves(MOVE_SWORDS_DANCE, MOVE_HOWL, MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(opponent, MOVE_SWORDS_DANCE); MOVE(player, MOVE_CELEBRATE); }
        TURN { MOVE(opponent, MOVE_SWORDS_DANCE); MOVE(player, MOVE_CELEBRATE); }
        if (setup == 1)
            TURN { MOVE(opponent, MOVE_HOWL); MOVE(player, MOVE_CELEBRATE); }
        if (setup == 2)
            TURN { MOVE(opponent, MOVE_SWORDS_DANCE); MOVE(player, MOVE_CELEBRATE); }
        TURN { MOVE(opponent, MOVE_CELEBRATE); MOVE(player, MOVE_KARATE_CHOP, criticalHit: FALSE); }
    } SCENE {
        ANIMATION(ANIM_TYPE_MOVE, MOVE_KARATE_CHOP, player);
        POLICY(opponent);
    } THEN {
        Test_MgbaPrintf("WP_ONE_CAP before=%d atk=%d spa=%d item=%d", atk, STAGE(opponent, STAT_ATK),
                        STAGE(opponent, STAT_SPATK), opponent->item);
        EXPECT_EQ(STAGE(opponent, STAT_ATK), expectAtk);
        EXPECT_EQ(STAGE(opponent, STAT_SPATK), 2);
        EXPECT_EQ(opponent->item, ITEM_NONE);
    }
}

// Code: nothing checks the stages before the script: at +6 / +6 the policy
// shows, changes nothing and is used up (removeitem is unconditional).
SINGLE_BATTLE_TEST("GC Weakness Policy reference: Attack and Sp. Atk both at +6")
{
    GIVEN {
        PLAYER(SPECIES_MACHAMP) { Moves(MOVE_KARATE_CHOP, MOVE_CELEBRATE); }
        OPPONENT(SPECIES_SNORLAX) { Item(ITEM_WEAKNESS_POLICY); MaxHP(999); HP(999); Moves(MOVE_SHELL_SMASH, MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(opponent, MOVE_SHELL_SMASH); MOVE(player, MOVE_CELEBRATE); }
        TURN { MOVE(opponent, MOVE_SHELL_SMASH); MOVE(player, MOVE_CELEBRATE); }
        TURN { MOVE(opponent, MOVE_SHELL_SMASH); MOVE(player, MOVE_CELEBRATE); }
        TURN { MOVE(opponent, MOVE_CELEBRATE); MOVE(player, MOVE_KARATE_CHOP, criticalHit: FALSE); }
    } SCENE {
        ANIMATION(ANIM_TYPE_MOVE, MOVE_KARATE_CHOP, player);
        HP_BAR(opponent);
        POLICY(opponent);
        NONE_OF { ANIMATION(ANIM_TYPE_GENERAL, B_ANIM_STATS_CHANGE, opponent); }
    } THEN {
        Test_MgbaPrintf("WP_BOTH_CAP atk=%d spa=%d item=%d", STAGE(opponent, STAT_ATK), STAGE(opponent, STAT_SPATK),
                        opponent->item);
        EXPECT_EQ(STAGE(opponent, STAT_ATK), 6);
        EXPECT_EQ(STAGE(opponent, STAT_SPATK), 6);
        EXPECT_EQ(opponent->item, ITEM_NONE);
    }
}

// Code: the item's change has no move, so AdjustStatStage applies the holder's Contrary (-2) or Simple (+4).
SINGLE_BATTLE_TEST("GC Weakness Policy reference: Contrary and Simple holders")
{
    u32 ability = ABILITY_CONTRARY;
    s32 expected = -2;
    PARAMETRIZE { ability = ABILITY_CONTRARY; expected = -2; }
    PARAMETRIZE { ability = ABILITY_SIMPLE; expected = 4; }
    GIVEN {
        PLAYER(SPECIES_MACHAMP) { Moves(MOVE_KARATE_CHOP); }
        OPPONENT(SPECIES_SNORLAX) { Ability(ability); Item(ITEM_WEAKNESS_POLICY); MaxHP(999); HP(999); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_KARATE_CHOP, criticalHit: FALSE); }
    } SCENE {
        POLICY(opponent);
    } THEN {
        Test_MgbaPrintf("WP_ABILITY ability=%d atk=%d spa=%d item=%d", ability, STAGE(opponent, STAT_ATK),
                        STAGE(opponent, STAT_SPATK), opponent->item);
        EXPECT_EQ(STAGE(opponent, STAT_ATK), expected);
        EXPECT_EQ(STAGE(opponent, STAT_SPATK), expected);
    }
}

// Code: fixed damage clears the effectiveness flags (DoFixedDamageMoveCalc); Struggle is typeless.
SINGLE_BATTLE_TEST("GC Weakness Policy reference: fixed damage and Struggle do not trigger it")
{
    u32 move = MOVE_SEISMIC_TOSS;
    PARAMETRIZE { move = MOVE_SEISMIC_TOSS; }
    PARAMETRIZE { move = MOVE_STRUGGLE; }
    GIVEN {
        ASSUME(GetMoveType(MOVE_SEISMIC_TOSS) == TYPE_FIGHTING);
        PLAYER(SPECIES_MACHAMP) { Moves(MOVE_SEISMIC_TOSS, MOVE_STRUGGLE); }
        OPPONENT(SPECIES_SNORLAX) { Item(ITEM_WEAKNESS_POLICY); MaxHP(999); HP(999); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, move); }
    } SCENE {
        HP_BAR(opponent);
        NONE_OF { POLICY(opponent); }
    } THEN {
        EXPECT_EQ(opponent->item, ITEM_WEAKNESS_POLICY);
    }
}

// Code: a spread move's move end runs per target: only the target the move is super effective on.
DOUBLE_BATTLE_TEST("GC Weakness Policy reference: a spread move triggers only the holder it is super effective on")
{
    GIVEN {
        PLAYER(SPECIES_GARCHOMP) { Moves(MOVE_TWISTER); }
        PLAYER(SPECIES_WOBBUFFET) { Moves(MOVE_CELEBRATE); }
        OPPONENT(SPECIES_DRAGONITE) { Item(ITEM_WEAKNESS_POLICY); MaxHP(999); HP(999); Moves(MOVE_CELEBRATE); }
        OPPONENT(SPECIES_SNORLAX) { Item(ITEM_WEAKNESS_POLICY); MaxHP(999); HP(999); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(playerLeft, MOVE_TWISTER, criticalHit: FALSE); }
    } SCENE {
        ANIMATION(ANIM_TYPE_MOVE, MOVE_TWISTER, playerLeft);
        POLICY(opponentLeft);
        NONE_OF { POLICY(opponentRight); }
    } THEN {
        Test_MgbaPrintf("WP_SPREAD left=%d/%d right=%d/%d", STAGE(opponentLeft, STAT_ATK), opponentLeft->item,
                        STAGE(opponentRight, STAT_ATK), opponentRight->item);
        EXPECT_EQ(STAGE(opponentLeft, STAT_ATK), 2);
        EXPECT_EQ(opponentLeft->item, ITEM_NONE);
        EXPECT_EQ(STAGE(opponentRight, STAT_ATK), 0);
        EXPECT_EQ(opponentRight->item, ITEM_WEAKNESS_POLICY);
    }
}

// Code: MOVEEND_ABILITIES (Rough Skin) before MOVEEND_ITEM_EFFECTS_TARGET.
SINGLE_BATTLE_TEST("GC Weakness Policy reference: Rough Skin on the holder comes first")
{
    GIVEN {
        ASSUME(MoveMakesContact(MOVE_KARATE_CHOP));
        PLAYER(SPECIES_MACHAMP) { MaxHP(600); HP(600); Moves(MOVE_KARATE_CHOP); }
        OPPONENT(SPECIES_SNORLAX) { Ability(ABILITY_ROUGH_SKIN); Item(ITEM_WEAKNESS_POLICY); MaxHP(999); HP(999);
                                    Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_KARATE_CHOP, criticalHit: FALSE); }
    } SCENE {
        HP_BAR(opponent);
        ABILITY_POPUP(opponent, ABILITY_ROUGH_SKIN);
        HP_BAR(player, damage: 75);
        POLICY(opponent);
    } THEN {
        EXPECT_EQ(STAGE(opponent, STAT_ATK), 2);
    }
}

// Code: MOVEEND_ITEM_EFFECTS_TARGET is before MOVEEND_SHEER_FORCE: a boosted move still triggers it.
SINGLE_BATTLE_TEST("GC Weakness Policy reference: a move Sheer Force boosts still triggers it")
{
    GIVEN {
        ASSUME(IsSheerForceAffected(MOVE_ICE_PUNCH, ABILITY_SHEER_FORCE));
        PLAYER(SPECIES_NIDOKING) { Ability(ABILITY_SHEER_FORCE); Moves(MOVE_ICE_PUNCH); }
        OPPONENT(SPECIES_GARCHOMP) { Ability(ABILITY_SAND_VEIL); Item(ITEM_WEAKNESS_POLICY); MaxHP(999); HP(999);
                                     Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_ICE_PUNCH, criticalHit: FALSE); }
    } SCENE {
        HP_BAR(opponent);
        POLICY(opponent);
    } THEN {
        EXPECT_EQ(STAGE(opponent, STAT_ATK), 2);
        EXPECT_EQ(opponent->item, ITEM_NONE);
    }
}

// Code: the raise queues Opportunist on the other side (IncreaseStat); MOVEEND_OPPORTUNIST copies +2 / +2.
SINGLE_BATTLE_TEST("GC Weakness Policy reference: an Opportunist foe copies the raise")
{
    GIVEN {
        PLAYER(SPECIES_ESPATHRA) { Ability(ABILITY_OPPORTUNIST); Moves(MOVE_KARATE_CHOP); }
        OPPONENT(SPECIES_SNORLAX) { Item(ITEM_WEAKNESS_POLICY); MaxHP(999); HP(999); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_KARATE_CHOP, criticalHit: FALSE); }
    } SCENE {
        POLICY(opponent);
        ABILITY_POPUP(player, ABILITY_OPPORTUNIST);
    } THEN {
        Test_MgbaPrintf("WP_OPPORTUNIST holder=%d/%d foe=%d/%d", STAGE(opponent, STAT_ATK), STAGE(opponent, STAT_SPATK),
                        STAGE(player, STAT_ATK), STAGE(player, STAT_SPATK));
        EXPECT_EQ(STAGE(player, STAT_ATK), 2);
        EXPECT_EQ(STAGE(player, STAT_SPATK), 2);
    }
}

// Abilities at MOVEEND_ABILITIES that change the holder's stages before the
// policy (docs/weakness-policy.md 6, the owner's question 4). The GC does not
// run them; these cases show whether they change the item's own outcome.

// Code: Justified (+1 Atk on a Dark hit) first; at Atk +5 it reaches +6 and the policy then raises only Sp. Atk.
SINGLE_BATTLE_TEST("GC Weakness Policy reference: Justified raises Attack first")
{
    bool32 nearCap = FALSE;
    PARAMETRIZE { nearCap = FALSE; }
    PARAMETRIZE { nearCap = TRUE; }
    GIVEN {
        ASSUME(GetMoveType(MOVE_CRUNCH) == TYPE_DARK);
        PLAYER(SPECIES_MACHAMP) { Moves(MOVE_CRUNCH, MOVE_CELEBRATE); }
        OPPONENT(SPECIES_ALAKAZAM) { Ability(ABILITY_JUSTIFIED); Item(ITEM_WEAKNESS_POLICY); MaxHP(999); HP(999);
                                     Moves(MOVE_SWORDS_DANCE, MOVE_HOWL, MOVE_CELEBRATE); }
    } WHEN {
        if (nearCap) {
            TURN { MOVE(opponent, MOVE_SWORDS_DANCE); MOVE(player, MOVE_CELEBRATE); }
            TURN { MOVE(opponent, MOVE_SWORDS_DANCE); MOVE(player, MOVE_CELEBRATE); }
            TURN { MOVE(opponent, MOVE_HOWL); MOVE(player, MOVE_CELEBRATE); }
        }
        TURN { MOVE(opponent, MOVE_CELEBRATE); MOVE(player, MOVE_CRUNCH, criticalHit: FALSE); }
    } SCENE {
        ABILITY_POPUP(opponent, ABILITY_JUSTIFIED);
        POLICY(opponent);
    } THEN {
        Test_MgbaPrintf("WP_JUSTIFIED nearCap=%d atk=%d spa=%d item=%d", nearCap, STAGE(opponent, STAT_ATK),
                        STAGE(opponent, STAT_SPATK), opponent->item);
        EXPECT_EQ(STAGE(opponent, STAT_ATK), nearCap ? 6 : 3);
        EXPECT_EQ(STAGE(opponent, STAT_SPATK), 2);
        EXPECT_EQ(opponent->item, ITEM_NONE);
    }
}

// Code: Weak Armor (a physical hit: Def -1, Speed +2) first; the policy is unaffected.
SINGLE_BATTLE_TEST("GC Weakness Policy reference: Weak Armor changes its stages first, the policy as usual")
{
    GIVEN {
        PLAYER(SPECIES_MACHAMP) { Moves(MOVE_KARATE_CHOP); }
        OPPONENT(SPECIES_SNORLAX) { Ability(ABILITY_WEAK_ARMOR); Item(ITEM_WEAKNESS_POLICY); MaxHP(999); HP(999);
                                    Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_KARATE_CHOP, criticalHit: FALSE); }
    } SCENE {
        ABILITY_POPUP(opponent, ABILITY_WEAK_ARMOR);
        POLICY(opponent);
    } THEN {
        Test_MgbaPrintf("WP_WEAK_ARMOR atk=%d spa=%d def=%d spe=%d", STAGE(opponent, STAT_ATK), STAGE(opponent, STAT_SPATK),
                        STAGE(opponent, STAT_DEF), STAGE(opponent, STAT_SPEED));
        EXPECT_EQ(STAGE(opponent, STAT_ATK), 2);
        EXPECT_EQ(STAGE(opponent, STAT_SPATK), 2);
        EXPECT_EQ(STAGE(opponent, STAT_DEF), -1);
    }
}
