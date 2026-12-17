#include "global.h"
#include "test/battle.h"

// M4-B1d-0b (gba-gc-extension docs/b1d0-e1-spec.md): what this build's
// Expansion does for the eight E1 elements, measured before any exporter
// change. E1 would send each of them as something the GC core already runs:
//   Hidden Power         -> a 60-power special move of its IV type, no effect
//   Return / Frustration -> a physical Normal move of power 10 * f / 25 (min 1)
//   Beast Boost          -> BABIL_KO_STAT (Moxie's hook) on the highest raw stat
//   Battle Armor, Shell Armor, Sniper, Super Luck -> no hook, while the request
//                          carries RULE_NO_CRITICAL_HITS (the exporter's rule)
// These tests check that those conversions hold here: each pairs the E1 move
// or ability with what it would be converted to and expects the same result,
// or prints the fact the conversion rests on. No exporter code is changed by
// this file and no GC result is assumed: the pairs are both Expansion runs.
// Every hit has a fixed roll and no critical hit unless a case says otherwise.

#define STAGE(mon, stat) ((s32)(mon)->statStages[stat] - DEFAULT_STAT_STAGE)
#define ROLL WITH_RNG(RNG_DAMAGE_MODIFIER, 0)

// The six IVs, as HPIV .. SpeedIV in one line.
#define IVS(hp, atk, def, spa, spd, spe) \
    HPIV(hp); AttackIV(atk); DefenseIV(def); SpAttackIV(spa); SpDefenseIV(spd); SpeedIV(spe)

// The Hidden Power types in this build's order (the types with isHiddenPowerType).
static enum Type HiddenPowerTypeFromIVs(u32 hp, u32 atk, u32 def, u32 spa, u32 spd, u32 spe)
{
    u32 bits = (hp & 1) | ((atk & 1) << 1) | ((def & 1) << 2) | ((spe & 1) << 3) | ((spa & 1) << 4) | ((spd & 1) << 5);
    enum Type types[NUMBER_OF_MON_TYPES];
    u32 count = 0;
    for (enum Type t = 0; t < NUMBER_OF_MON_TYPES; t++)
        if (gTypesInfo[t].isHiddenPowerType)
            types[count++] = t;
    return types[((count - 1) * bits) / 63];
}

// ---------------------------------------------------------------- Hidden Power

// The type the exporter can read from the party (outside the battle) is the
// type the move has in the battle, for every IV pattern, including the
// Frontier's fixed IVs (every IV the same: odd -> Dark, even -> Fighting).
SINGLE_BATTLE_TEST("GC E1 reference: Hidden Power's type from the party equals its type in battle")
{
    u32 hp = 0, atk = 0, def = 0, spa = 0, spd = 0, spe = 0;
    PARAMETRIZE { hp = 30; atk = 30; def = 30; spa = 30; spd = 30; spe = 30; }  // Fighting
    PARAMETRIZE { hp = 31; atk = 30; def = 31; spa = 30; spd = 30; spe = 30; }  // Flying
    PARAMETRIZE { hp = 31; atk = 30; def = 30; spa = 30; spd = 30; spe = 31; }  // Poison
    PARAMETRIZE { hp = 31; atk = 30; def = 31; spa = 30; spd = 30; spe = 31; }  // Ground
    PARAMETRIZE { hp = 31; atk = 30; def = 30; spa = 31; spd = 30; spe = 30; }  // Rock
    PARAMETRIZE { hp = 31; atk = 30; def = 31; spa = 31; spd = 30; spe = 30; }  // Bug
    PARAMETRIZE { hp = 30; atk = 31; def = 30; spa = 31; spd = 30; spe = 31; }  // Ghost
    PARAMETRIZE { hp = 30; atk = 31; def = 31; spa = 31; spd = 30; spe = 31; }  // Steel
    PARAMETRIZE { hp = 30; atk = 31; def = 30; spa = 30; spd = 31; spe = 30; }  // Fire
    PARAMETRIZE { hp = 30; atk = 31; def = 31; spa = 30; spd = 31; spe = 30; }  // Water
    PARAMETRIZE { hp = 30; atk = 31; def = 30; spa = 30; spd = 31; spe = 31; }  // Grass
    PARAMETRIZE { hp = 31; atk = 31; def = 31; spa = 30; spd = 31; spe = 31; }  // Electric
    PARAMETRIZE { hp = 31; atk = 31; def = 30; spa = 31; spd = 31; spe = 30; }  // Psychic
    PARAMETRIZE { hp = 31; atk = 31; def = 31; spa = 31; spd = 31; spe = 30; }  // Ice
    PARAMETRIZE { hp = 31; atk = 31; def = 30; spa = 31; spd = 31; spe = 31; }  // Dragon
    PARAMETRIZE { hp = 31; atk = 31; def = 31; spa = 31; spd = 31; spe = 31; }  // Dark
    PARAMETRIZE { hp = 3;  atk = 3;  def = 3;  spa = 3;  spd = 3;  spe = 3;  }  // Frontier fixed IV 3
    PARAMETRIZE { hp = 6;  atk = 6;  def = 6;  spa = 6;  spd = 6;  spe = 6;  }  // Frontier fixed IV 6
    PARAMETRIZE { hp = 21; atk = 21; def = 21; spa = 21; spd = 21; spe = 21; }  // Frontier fixed IV 21
    GIVEN {
        ASSUME(GetMoveEffect(MOVE_HIDDEN_POWER) == EFFECT_HIDDEN_POWER);
        ASSUME(GetMovePower(MOVE_HIDDEN_POWER) == 60);
        ASSUME(GetMoveCategory(MOVE_HIDDEN_POWER) == DAMAGE_CATEGORY_SPECIAL);
        PLAYER(SPECIES_WOBBUFFET) { IVS(hp, atk, def, spa, spd, spe); Moves(MOVE_HIDDEN_POWER); }
        OPPONENT(SPECIES_WOBBUFFET) { MaxHP(999); HP(999); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_HIDDEN_POWER, ROLL, criticalHit: FALSE); }
    } THEN {
        enum Type party = GetDynamicMoveType(GetBattlerMon(B_BATTLER_0), MOVE_HIDDEN_POWER,
                                             B_BATTLER_0, ABILITY_NONE, HOLD_EFFECT_NONE, MON_OUTSIDE_BATTLE);
        enum Type battle = GetDynamicMoveType(GetBattlerMon(B_BATTLER_0), MOVE_HIDDEN_POWER,
                                              B_BATTLER_0, GetBattlerAbility(B_BATTLER_0),
                                              GetBattlerHoldEffect(B_BATTLER_0), MON_IN_BATTLE);
        enum Type formula = HiddenPowerTypeFromIVs(hp, atk, def, spa, spd, spe);
        Test_MgbaPrintf("E1_HP_TYPE ivs=%d/%d/%d/%d/%d/%d party=%d battle=%d formula=%d", hp, atk, def, spa, spd, spe,
                        party, battle, formula);
        EXPECT_EQ(party, formula);
        EXPECT_EQ(battle, formula);
    }
}

// Hidden Power hits exactly as a 60-power special move of its type with no
// other effect: each pair is Hidden Power (IVs of type T) and a 60-power
// special move of type T, same user, same target, same roll. The last pair
// has STAB (a Fire user).
SINGLE_BATTLE_TEST("GC E1 reference: Hidden Power hits as a 60-power special move of its IV type", s16 damage)
{
    u32 move = MOVE_HIDDEN_POWER, hp = 0, atk = 0, def = 0, spa = 0, spd = 0, spe = 0, user = SPECIES_WOBBUFFET;
#define HP_PAIR(twin, a, b, c, d, e, f, species) \
    PARAMETRIZE { move = MOVE_HIDDEN_POWER; hp = a; atk = b; def = c; spa = d; spd = e; spe = f; user = species; } \
    PARAMETRIZE { move = twin;              hp = a; atk = b; def = c; spa = d; spd = e; spe = f; user = species; }
    HP_PAIR(MOVE_INCINERATE,    30, 31, 30, 30, 31, 30, SPECIES_WOBBUFFET)   // Fire
    HP_PAIR(MOVE_WATER_PULSE,   30, 31, 31, 30, 31, 30, SPECIES_WOBBUFFET)   // Water
    HP_PAIR(MOVE_SHOCK_WAVE,    31, 31, 31, 30, 31, 31, SPECIES_WOBBUFFET)   // Electric
    HP_PAIR(MOVE_MAGICAL_LEAF,  30, 31, 30, 30, 31, 31, SPECIES_WOBBUFFET)   // Grass
    HP_PAIR(MOVE_OMINOUS_WIND,  30, 31, 30, 31, 30, 31, SPECIES_WOBBUFFET)   // Ghost
    HP_PAIR(MOVE_AIR_CUTTER,    31, 30, 31, 30, 30, 30, SPECIES_WOBBUFFET)   // Flying
    HP_PAIR(MOVE_DRAGON_BREATH, 31, 31, 30, 31, 31, 31, SPECIES_WOBBUFFET)   // Dragon
    HP_PAIR(MOVE_ANCIENT_POWER, 31, 30, 30, 31, 30, 30, SPECIES_WOBBUFFET)   // Rock
    HP_PAIR(MOVE_SILVER_WIND,   31, 30, 31, 31, 30, 30, SPECIES_WOBBUFFET)   // Bug
    HP_PAIR(MOVE_INCINERATE,    30, 31, 30, 30, 31, 30, SPECIES_CHARMANDER)  // Fire, with STAB
#undef HP_PAIR
    GIVEN {
        ASSUME(GetMovePower(move) == 60);
        ASSUME(GetMoveCategory(move) == DAMAGE_CATEGORY_SPECIAL);
        PLAYER(user) { IVS(hp, atk, def, spa, spd, spe); Level(50); SpAttack(100); Speed(100); Moves(move); }
        OPPONENT(SPECIES_WOBBUFFET) { Level(50); SpDefense(100); MaxHP(999); HP(999); Speed(1); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, move, ROLL, criticalHit: FALSE); }
    } SCENE {
        HP_BAR(opponent, captureDamage: &results[i].damage);
    } THEN {
        Test_MgbaPrintf("E1_HP_TWIN move=%d user=%d damage=%d", move, user, results[i].damage);
    } FINALLY {
        for (u32 k = 0; k < 10; k++)
            EXPECT_EQ(results[2 * k].damage, results[2 * k + 1].damage);
    }
}

// The user's type-changing abilities leave Hidden Power alone (this build
// returns its IV type before Normalize, the -ate abilities and Liquid Voice
// are looked at): the same damage as with an inert ability. Hidden Power is
// Fire here, into a Grass target.
SINGLE_BATTLE_TEST("GC E1 reference: Hidden Power keeps its IV type under type-changing abilities", s16 damage)
{
    u32 ability = ABILITY_TELEPATHY;
    PARAMETRIZE { ability = ABILITY_TELEPATHY; }  // inert in a single battle: the baseline
    PARAMETRIZE { ability = ABILITY_NORMALIZE; }
    PARAMETRIZE { ability = ABILITY_PIXILATE; }
    PARAMETRIZE { ability = ABILITY_REFRIGERATE; }
    PARAMETRIZE { ability = ABILITY_AERILATE; }
    PARAMETRIZE { ability = ABILITY_GALVANIZE; }
    PARAMETRIZE { ability = ABILITY_DRAGONIZE; }
    PARAMETRIZE { ability = ABILITY_LIQUID_VOICE; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Ability(ability); IVS(30, 31, 30, 30, 31, 30); Level(50); SpAttack(100);
                                    Speed(100); Moves(MOVE_HIDDEN_POWER); }
        OPPONENT(SPECIES_TANGELA) { Level(50); SpDefense(100); MaxHP(999); HP(999); Speed(1); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_HIDDEN_POWER, ROLL, criticalHit: FALSE); }
    } SCENE {
        HP_BAR(opponent, captureDamage: &results[i].damage);
    } THEN {
        Test_MgbaPrintf("E1_HP_ABILITY ability=%d damage=%d", ability, results[i].damage);
    } FINALLY {
        for (u32 k = 1; k < 8; k++)
            EXPECT_EQ(results[k].damage, results[0].damage);
    }
}

// ------------------------------------------------------- Return, Frustration

// Power 10 * friendship / 25 (Frustration: 10 * (255 - friendship) / 25),
// floored, at least 1: each pair is the move at a friendship and a plain
// physical Normal contact move of that power.
SINGLE_BATTLE_TEST("GC E1 reference: Return and Frustration hit as Normal moves of the friendship power", s16 damage)
{
    u32 move = MOVE_RETURN, friendship = 0, twin = 0, power = 0;
#define RF_PAIR(m, f, t, p) \
    PARAMETRIZE { move = m; friendship = f; twin = t; power = p; } \
    PARAMETRIZE { move = t; friendship = f; twin = t; power = p; }
    RF_PAIR(MOVE_RETURN,      100, MOVE_TACKLE,   40)   // 1000 / 25 = 40
    RF_PAIR(MOVE_RETURN,      125, MOVE_CUT,      50)   // 1250 / 25 = 50
    RF_PAIR(MOVE_RETURN,      127, MOVE_CUT,      50)   // 1270 / 25 = 50.8 -> 50 (floored)
    RF_PAIR(MOVE_RETURN,      175, MOVE_HEADBUTT, 70)
    RF_PAIR(MOVE_RETURN,      200, MOVE_STRENGTH, 80)
    RF_PAIR(MOVE_FRUSTRATION, 155, MOVE_TACKLE,   40)   // 10 * 100 / 25
    RF_PAIR(MOVE_FRUSTRATION,  55, MOVE_STRENGTH, 80)   // 10 * 200 / 25
#undef RF_PAIR
    GIVEN {
        ASSUME(GetMovePower(twin) == power);
        ASSUME(GetMoveType(twin) == TYPE_NORMAL && GetMoveType(MOVE_RETURN) == TYPE_NORMAL);
        ASSUME(GetMoveCategory(twin) == DAMAGE_CATEGORY_PHYSICAL);
        ASSUME(GetMoveCategory(MOVE_RETURN) == DAMAGE_CATEGORY_PHYSICAL);
        ASSUME(GetMoveCategory(MOVE_FRUSTRATION) == DAMAGE_CATEGORY_PHYSICAL);
        ASSUME(MoveMakesContact(twin) && MoveMakesContact(MOVE_RETURN) && MoveMakesContact(MOVE_FRUSTRATION));
        PLAYER(SPECIES_WOBBUFFET) { Friendship(friendship); Level(50); Attack(100); Speed(100); Moves(move); }
        OPPONENT(SPECIES_WOBBUFFET) { Level(50); Defense(100); MaxHP(999); HP(999); Speed(1); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, move, ROLL, criticalHit: FALSE); }
    } SCENE {
        HP_BAR(opponent, captureDamage: &results[i].damage);
    } THEN {
        Test_MgbaPrintf("E1_RF_TWIN move=%d friendship=%d power=%d damage=%d", move, friendship, power,
                        results[i].damage);
    } FINALLY {
        for (u32 k = 0; k < 7; k++)
            EXPECT_EQ(results[2 * k].damage, results[2 * k + 1].damage);
    }
}

// The ends: Return at 255 = Frustration at 0 (power 102); Return at 0 and 2,
// Frustration at 255 all have power 0 -> 1 (B_RETURN_FRUSTRATION_DMG >= GEN_3),
// the same as Return at 3 (power 1). The hits stay below the target's 999 HP.
SINGLE_BATTLE_TEST("GC E1 reference: Return and Frustration at the friendship ends", s16 damage)
{
    u32 move = MOVE_RETURN, friendship = 0;
    PARAMETRIZE { move = MOVE_RETURN;      friendship = 255; }
    PARAMETRIZE { move = MOVE_FRUSTRATION; friendship = 0; }
    PARAMETRIZE { move = MOVE_RETURN;      friendship = 0; }
    PARAMETRIZE { move = MOVE_RETURN;      friendship = 2; }
    PARAMETRIZE { move = MOVE_FRUSTRATION; friendship = 255; }
    PARAMETRIZE { move = MOVE_RETURN;      friendship = 3; }
    GIVEN {
        ASSUME(GetConfig(B_RETURN_FRUSTRATION_DMG) >= GEN_3);
        PLAYER(SPECIES_WOBBUFFET) { Friendship(friendship); Level(100); Attack(30); Speed(100); Moves(move); }
        OPPONENT(SPECIES_WOBBUFFET) { Level(5); Defense(5); MaxHP(999); HP(999); Speed(1); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, move, ROLL, criticalHit: FALSE); }
    } SCENE {
        HP_BAR(opponent, captureDamage: &results[i].damage);
    } THEN {
        Test_MgbaPrintf("E1_RF_END move=%d friendship=%d damage=%d", move, friendship, results[i].damage);
    } FINALLY {
        EXPECT_EQ(results[0].damage, results[1].damage);
        EXPECT_EQ(results[2].damage, results[3].damage);
        EXPECT_EQ(results[2].damage, results[4].damage);
        EXPECT_EQ(results[2].damage, results[5].damage);
        EXPECT_GT(results[0].damage, results[2].damage);
        EXPECT_LT(results[0].damage, 999);  // not capped by the target's HP
    }
}

// Friendship does not change in a battle without the bag (only an X item
// raises it in battle): the same hit on turns 1, 3 and after a switch.
SINGLE_BATTLE_TEST("GC E1 reference: Return's power does not change during the battle")
{
    s16 first, second, third;
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Friendship(100); Level(50); Attack(100); Speed(100); Moves(MOVE_RETURN, MOVE_CELEBRATE); }
        PLAYER(SPECIES_WYNAUT) { Speed(50); Moves(MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WOBBUFFET) { Level(50); Defense(100); MaxHP(999); HP(999); Speed(1); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_RETURN, ROLL, criticalHit: FALSE); }
        TURN { MOVE(player, MOVE_CELEBRATE); }
        TURN { MOVE(player, MOVE_RETURN, ROLL, criticalHit: FALSE); }
        TURN { SWITCH(player, 1); }
        TURN { SWITCH(player, 0); }
        TURN { MOVE(player, MOVE_RETURN, ROLL, criticalHit: FALSE); }
    } SCENE {
        HP_BAR(opponent, captureDamage: &first);
        HP_BAR(opponent, captureDamage: &second);
        HP_BAR(opponent, captureDamage: &third);
    } THEN {
        Test_MgbaPrintf("E1_RF_STEADY damage=%d/%d/%d friendship=%d", first, second, third,
                        GetMonData(GetBattlerMon(B_BATTLER_0), MON_DATA_FRIENDSHIP));
        EXPECT_EQ(first, second);
        EXPECT_EQ(first, third);
        EXPECT_EQ(GetMonData(GetBattlerMon(B_BATTLER_0), MON_DATA_FRIENDSHIP), 100);
    }
}

// ------------------------------------------------------------------ Beast Boost

// The stat Beast Boost raises is the highest raw stat (no stage, no item):
// ties go to Attack, then Defense, Sp. Atk, Sp. Def; Speed only when it is
// higher than all of them. A stat already at +6 is not raised and no other
// stat is raised instead.
SINGLE_BATTLE_TEST("GC E1 reference: Beast Boost picks the highest raw stat")
{
    u32 atk = 100, def = 100, spa = 100, spd = 100, spe = 100, setup = MOVE_CELEBRATE, item = ITEM_NONE, raised = STAT_ATK;
    s32 stage = 1;
    PARAMETRIZE { raised = STAT_ATK;   }                                           // all equal
    PARAMETRIZE { def = 120; spa = 120;          raised = STAT_DEF;   }            // Def = SpA: Def
    PARAMETRIZE { spa = 120; spd = 120;          raised = STAT_SPATK; }            // SpA = SpD: SpA
    PARAMETRIZE { atk = 120; spe = 120;          raised = STAT_ATK;   }            // Speed tied: not Speed
    PARAMETRIZE { atk = 120; spe = 121;          raised = STAT_SPEED; }            // Speed higher
    PARAMETRIZE { atk = 120; spa = 110; setup = MOVE_NASTY_PLOT; raised = STAT_ATK; }  // a stage does not count
    PARAMETRIZE { atk = 120; spa = 110; item = ITEM_CHOICE_SPECS; raised = STAT_ATK; } // an item does not count
    PARAMETRIZE { atk = 120; setup = MOVE_SWORDS_DANCE; raised = STAT_ATK; stage = 0; } // at +6 (3 x +2): nothing
    GIVEN {
        PLAYER(SPECIES_NIHILEGO) { Ability(ABILITY_BEAST_BOOST); Item(item); Attack(atk); Defense(def); SpAttack(spa);
                                   SpDefense(spd); Speed(spe); Moves(MOVE_SCRATCH, setup); }
        OPPONENT(SPECIES_WOBBUFFET) { HP(1); Speed(1); Moves(MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WOBBUFFET) { Speed(1); Moves(MOVE_CELEBRATE); }
    } WHEN {
        if (setup == MOVE_SWORDS_DANCE) {
            TURN { MOVE(player, MOVE_SWORDS_DANCE); }
            TURN { MOVE(player, MOVE_SWORDS_DANCE); }
            TURN { MOVE(player, MOVE_SWORDS_DANCE); }
        } else if (setup == MOVE_NASTY_PLOT) {
            TURN { MOVE(player, MOVE_NASTY_PLOT); }
        }
        TURN { MOVE(player, MOVE_SCRATCH, criticalHit: FALSE); SEND_OUT(opponent, 1); }
    } THEN {
        s32 before[NUM_BATTLE_STATS] = {0};
        if (setup == MOVE_SWORDS_DANCE) before[STAT_ATK] = 6;
        if (setup == MOVE_NASTY_PLOT) before[STAT_SPATK] = 2;
        Test_MgbaPrintf("E1_BB_STAT stats=%d/%d/%d/%d/%d setup=%d item=%d stages=%d,%d,%d,%d,%d", atk, def, spa, spd,
                        spe, setup, item, STAGE(player, STAT_ATK), STAGE(player, STAT_DEF), STAGE(player, STAT_SPATK),
                        STAGE(player, STAT_SPDEF), STAGE(player, STAT_SPEED));
        for (enum Stat s = STAT_ATK; s <= STAT_SPDEF; s++)
            EXPECT_EQ(STAGE(player, s), before[s] + (s == raised ? stage : 0));
    }
}

// One stage per Pokemon the move knocked out, capped at +6 (+5 and two KOs:
// +6); the holder's ally counts too.
DOUBLE_BATTLE_TEST("GC E1 reference: Beast Boost after several knockouts and at the cap")
{
    u32 setup = 0, move = MOVE_DAZZLING_GLEAM, allyHp = 300;
    s32 expected = 2;
    PARAMETRIZE { setup = 0; move = MOVE_DAZZLING_GLEAM; allyHp = 300; expected = 2; }  // both foes
    PARAMETRIZE { setup = 1; move = MOVE_DAZZLING_GLEAM; allyHp = 300; expected = 6; }  // +5, two KOs: +6
    PARAMETRIZE { setup = 0; move = MOVE_EARTHQUAKE;     allyHp = 1;   expected = 3; }  // two foes and the ally
    GIVEN {
        ASSUME(GetMoveTarget(MOVE_DAZZLING_GLEAM) == TARGET_BOTH);
        ASSUME(GetMoveTarget(MOVE_EARTHQUAKE) == TARGET_FOES_AND_ALLY);
        PLAYER(SPECIES_NIHILEGO) { Ability(ABILITY_BEAST_BOOST); Attack(200); Defense(50); SpAttack(150); SpDefense(50);
                                   Speed(100); Moves(move, MOVE_SWORDS_DANCE, MOVE_MEDITATE); }
        PLAYER(SPECIES_WOBBUFFET) { HP(allyHp); Speed(1); Moves(MOVE_CELEBRATE); }
        PLAYER(SPECIES_WYNAUT) { Speed(1); Moves(MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WOBBUFFET) { HP(1); Speed(1); Moves(MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WOBBUFFET) { HP(1); Speed(1); Moves(MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WYNAUT) { Speed(1); Moves(MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WYNAUT) { Speed(1); Moves(MOVE_CELEBRATE); }
    } WHEN {
        if (setup) {
            TURN { MOVE(playerLeft, MOVE_SWORDS_DANCE); }
            TURN { MOVE(playerLeft, MOVE_SWORDS_DANCE); }
            TURN { MOVE(playerLeft, MOVE_MEDITATE); }
        }
        if (allyHp == 1)
            TURN { MOVE(playerLeft, move, criticalHit: FALSE); SEND_OUT(opponentLeft, 2); SEND_OUT(opponentRight, 3);
                   SEND_OUT(playerRight, 2); }
        else
            TURN { MOVE(playerLeft, move, criticalHit: FALSE); SEND_OUT(opponentLeft, 2); SEND_OUT(opponentRight, 3); }
    } THEN {
        Test_MgbaPrintf("E1_BB_KO move=%d setup=%d allyHp=%d atk=%d", move, setup, allyHp, STAGE(playerLeft, STAT_ATK));
        EXPECT_EQ(STAGE(playerLeft, STAT_ATK), expected);
    }
}

// ----------------------------------------------- the abilities that act on crits

// With no critical hit (the GC's RULE_NO_CRITICAL_HITS), Sniper and Super
// Luck on the attacker and Battle Armor and Shell Armor on the target change
// nothing: the same damage as an inert ability, roll for roll.
SINGLE_BATTLE_TEST("GC E1 reference: crit abilities change no damage without critical hits", s16 damage)
{
    u32 atkAbility = ABILITY_TELEPATHY, defAbility = ABILITY_TELEPATHY;
    PARAMETRIZE { atkAbility = ABILITY_TELEPATHY;  defAbility = ABILITY_TELEPATHY; }  // the baseline
    PARAMETRIZE { atkAbility = ABILITY_SNIPER;     defAbility = ABILITY_TELEPATHY; }
    PARAMETRIZE { atkAbility = ABILITY_SUPER_LUCK; defAbility = ABILITY_TELEPATHY; }
    PARAMETRIZE { atkAbility = ABILITY_TELEPATHY;  defAbility = ABILITY_BATTLE_ARMOR; }
    PARAMETRIZE { atkAbility = ABILITY_TELEPATHY;  defAbility = ABILITY_SHELL_ARMOR; }
    PARAMETRIZE { atkAbility = ABILITY_SNIPER;     defAbility = ABILITY_SHELL_ARMOR; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Ability(atkAbility); Level(50); Attack(100); Speed(100); Moves(MOVE_SLASH); }
        OPPONENT(SPECIES_WOBBUFFET) { Ability(defAbility); Level(50); Defense(100); MaxHP(999); HP(999); Speed(1);
                                      Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_SLASH, ROLL, criticalHit: FALSE); }
    } SCENE {
        HP_BAR(opponent, captureDamage: &results[i].damage);
    } THEN {
        Test_MgbaPrintf("E1_CRIT_OFF atk=%d def=%d damage=%d", atkAbility, defAbility, results[i].damage);
    } FINALLY {
        for (u32 k = 1; k < 6; k++)
            EXPECT_EQ(results[k].damage, results[0].damage);
    }
}

// What they do act on, for the record: a critical hit. Battle Armor turns a
// critical hit into a normal one; Sniper makes a critical hit stronger. The
// GC has no critical hit, so none of this can happen there; if the GC ever
// gets critical hits, these four must stop being sent as "no hook".
SINGLE_BATTLE_TEST("GC E1 reference: crit abilities act only on a critical hit", s16 damage)
{
    u32 atkAbility = ABILITY_TELEPATHY, defAbility = ABILITY_TELEPATHY;
    bool32 crit = FALSE;
    PARAMETRIZE { atkAbility = ABILITY_TELEPATHY; defAbility = ABILITY_TELEPATHY;    crit = FALSE; }
    PARAMETRIZE { atkAbility = ABILITY_TELEPATHY; defAbility = ABILITY_TELEPATHY;    crit = TRUE;  }
    PARAMETRIZE { atkAbility = ABILITY_TELEPATHY; defAbility = ABILITY_BATTLE_ARMOR; crit = TRUE;  }
    PARAMETRIZE { atkAbility = ABILITY_SNIPER;    defAbility = ABILITY_TELEPATHY;    crit = TRUE;  }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Ability(atkAbility); Level(50); Attack(100); Speed(100); Moves(MOVE_SLASH); }
        OPPONENT(SPECIES_WOBBUFFET) { Ability(defAbility); Level(50); Defense(100); MaxHP(999); HP(999); Speed(1);
                                      Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_SLASH, ROLL, criticalHit: crit); }
    } SCENE {
        HP_BAR(opponent, captureDamage: &results[i].damage);
    } THEN {
        Test_MgbaPrintf("E1_CRIT_ON atk=%d def=%d crit=%d damage=%d", atkAbility, defAbility, crit, results[i].damage);
    } FINALLY {
        EXPECT_GT(results[1].damage, results[0].damage);  // a critical hit
        EXPECT_EQ(results[2].damage, results[0].damage);  // Battle Armor: none
        EXPECT_GT(results[3].damage, results[1].damage);  // Sniper: stronger
    }
}
