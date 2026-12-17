#include "global.h"
#include "test/battle.h"

// M4-B1d-0d Expansion references for the E1 Labs (gba-gc-extension
// docs/b1d0-e1-spec.md section 10): the Pokemon of each synthetic Lab (level,
// ability, IVs, friendship and the stats sLabE1 gives) in this build's battle
// engine. The printed values are the expected values of
// docs/verification/e1-lab-expected.json:
//   E1LREF_DMG lab=N roll=R dmg=D        the Lab's first hit at each of the 16 damage rolls
//                                        (roll 0 = 100%, 15 = 85%; no critical hit)
//   E1LREF_NOEFFECT lab=N                the hit does nothing (type immunity)
//   E1LREF_ROUGH lab=N dmg=D             Rough Skin's damage to the attacker
//   E1LREF_STAGE lab=N stages=a,d,sa,sd,s   the holder's stages after the Lab's turns
// HP does not change damage, so the foes here have 999 HP (a Lab foe has less,
// so that its battle ends soon).

#define STAGE(mon, stat) ((s32)(mon)->statStages[stat] - DEFAULT_STAT_STAGE)
#define IVS(v) HPIV((v)[0]); AttackIV((v)[1]); DefenseIV((v)[2]); SpAttackIV((v)[3]); SpDefenseIV((v)[4]); SpeedIV((v)[5])

static const u8 sIvFire[] = {30, 31, 30, 30, 31, 30};
static const u8 sIvFighting[] = {30, 30, 30, 30, 30, 30};
static const u8 sIvGhost[] = {30, 31, 30, 31, 30, 31};
static const u8 sIvDark3[] = {3, 3, 3, 3, 3, 3};
static const u8 sIv31[] = {31, 31, 31, 31, 31, 31};

struct DamageCase
{
    u8 lab;
    u16 species, ability, move;
    const u8 *ivs;
    u8 friendship;
    u16 hp, atk, def, spa, spd;
    u16 foe, foeAbility, foeAtk, foeDef, foeSpd;
};

// The player's lead and the foe's lead of each Lab (sLabFixtures, sLabE1).
static const struct DamageCase sDamage[] = {
    {194, SPECIES_SNORLAX, ABILITY_IMMUNITY, MOVE_HIDDEN_POWER, sIvFire, 0, 200, 100, 100, 100, 100, SPECIES_SNORLAX, ABILITY_IMMUNITY, 60, 100, 100},
    {195, SPECIES_SNORLAX, ABILITY_IMMUNITY, MOVE_HIDDEN_POWER, sIvFighting, 0, 200, 100, 100, 100, 100, SPECIES_SNORLAX, ABILITY_IMMUNITY, 60, 100, 100},
    {196, SPECIES_CHARMANDER, ABILITY_BLAZE, MOVE_HIDDEN_POWER, sIvFire, 0, 200, 100, 100, 100, 100, SPECIES_SNORLAX, ABILITY_IMMUNITY, 60, 100, 100},
    {197, SPECIES_SNORLAX, ABILITY_IMMUNITY, MOVE_HIDDEN_POWER, sIvFire, 0, 200, 100, 100, 100, 100, SPECIES_SQUIRTLE, ABILITY_TORRENT, 60, 100, 100},
    {198, SPECIES_SNORLAX, ABILITY_IMMUNITY, MOVE_HIDDEN_POWER, sIvGhost, 0, 60, 100, 50, 100, 100, SPECIES_SNORLAX, ABILITY_IMMUNITY, 100, 100, 100},
    {199, SPECIES_SNORLAX, ABILITY_IMMUNITY, MOVE_HIDDEN_POWER, sIvDark3, 0, 200, 100, 100, 100, 100, SPECIES_SNORLAX, ABILITY_IMMUNITY, 60, 100, 100},
    {201, SPECIES_DELCATTY, ABILITY_NORMALIZE, MOVE_HIDDEN_POWER, sIvFire, 0, 200, 100, 100, 100, 100, SPECIES_SNORLAX, ABILITY_IMMUNITY, 60, 100, 100},
    {202, SPECIES_SNORLAX, ABILITY_IMMUNITY, MOVE_RETURN, sIv31, 255, 200, 100, 100, 100, 100, SPECIES_SNORLAX, ABILITY_IMMUNITY, 60, 100, 100},
    {203, SPECIES_SNORLAX, ABILITY_IMMUNITY, MOVE_RETURN, sIv31, 0, 200, 100, 100, 100, 100, SPECIES_SNORLAX, ABILITY_IMMUNITY, 60, 100, 100},
    {204, SPECIES_SNORLAX, ABILITY_IMMUNITY, MOVE_FRUSTRATION, sIv31, 0, 200, 100, 100, 100, 100, SPECIES_SNORLAX, ABILITY_IMMUNITY, 60, 100, 100},
    {205, SPECIES_SNORLAX, ABILITY_IMMUNITY, MOVE_FRUSTRATION, sIv31, 255, 200, 100, 100, 100, 100, SPECIES_SNORLAX, ABILITY_IMMUNITY, 60, 100, 100},
    {206, SPECIES_SNORLAX, ABILITY_IMMUNITY, MOVE_RETURN, sIv31, 127, 200, 100, 100, 100, 100, SPECIES_SNORLAX, ABILITY_IMMUNITY, 60, 100, 100},
    {207, SPECIES_SNORLAX, ABILITY_IMMUNITY, MOVE_FRUSTRATION, sIv31, 55, 200, 100, 100, 100, 100, SPECIES_SNORLAX, ABILITY_IMMUNITY, 60, 100, 100},
    {208, SPECIES_SNORLAX, ABILITY_IMMUNITY, MOVE_RETURN, sIv31, 2, 200, 100, 100, 100, 100, SPECIES_SNORLAX, ABILITY_IMMUNITY, 60, 100, 100},
    {209, SPECIES_SNORLAX, ABILITY_IMMUNITY, MOVE_RETURN, sIv31, 255, 200, 100, 100, 100, 100, SPECIES_CARVANHA, ABILITY_ROUGH_SKIN, 60, 100, 100},
    {228, SPECIES_HORSEA, ABILITY_SNIPER, MOVE_SCRATCH, sIv31, 0, 200, 100, 100, 100, 100, SPECIES_SNORLAX, ABILITY_IMMUNITY, 60, 100, 100},
    {229, SPECIES_ABSOL, ABILITY_SUPER_LUCK, MOVE_SCRATCH, sIv31, 0, 200, 100, 100, 100, 100, SPECIES_SNORLAX, ABILITY_IMMUNITY, 60, 100, 100},
    {230, SPECIES_SNORLAX, ABILITY_IMMUNITY, MOVE_SCRATCH, sIv31, 0, 200, 100, 100, 100, 100, SPECIES_KABUTO, ABILITY_BATTLE_ARMOR, 60, 100, 100},
    {231, SPECIES_SNORLAX, ABILITY_IMMUNITY, MOVE_SCRATCH, sIv31, 0, 200, 100, 100, 100, 100, SPECIES_SHELLDER, ABILITY_SHELL_ARMOR, 60, 100, 100},
    {233, SPECIES_HORSEA, ABILITY_SNIPER, MOVE_SCRATCH, sIv31, 0, 200, 100, 100, 100, 100, SPECIES_SNORLAX, ABILITY_IMMUNITY, 60, 100, 100},
    {236, SPECIES_ABSOL, ABILITY_SUPER_LUCK, MOVE_HIDDEN_POWER, sIvFire, 0, 200, 100, 100, 100, 100, SPECIES_NIHILEGO, ABILITY_BEAST_BOOST, 200, 100, 100},
};

SINGLE_BATTLE_TEST("GC E1 Lab reference: the first hit of each damage Lab at every roll", s16 damage)
{
    u32 c = 0, roll = 0;
    for (u32 k = 0; k < ARRAY_COUNT(sDamage); k++)
        for (u32 r = 0; r <= DMG_ROLL_PERCENT_HI - DMG_ROLL_PERCENT_LO; r++)
            PARAMETRIZE { c = k; roll = r; }
    const struct DamageCase *x = &sDamage[c];
    GIVEN {
        PLAYER(x->species) { Ability(x->ability); Level(50); IVS(x->ivs); Friendship(x->friendship); MaxHP(x->hp); HP(x->hp);
                             Attack(x->atk); Defense(x->def); SpAttack(x->spa); SpDefense(x->spd); Speed(100); Moves(x->move); }
        OPPONENT(x->foe) { Ability(x->foeAbility); Level(50); MaxHP(999); HP(999); Attack(x->foeAtk); Defense(x->foeDef);
                           SpAttack(100); SpDefense(x->foeSpd); Speed(1); Moves(MOVE_TACKLE); }
    } WHEN {
        TURN { MOVE(player, x->move, WITH_RNG(RNG_DAMAGE_MODIFIER, roll), criticalHit: FALSE); }
    } SCENE {
        if (x->lab != 198)
            HP_BAR(opponent, captureDamage: &results[i].damage);
    } THEN {
        if (x->lab == 198)
        {
            EXPECT_EQ(opponent->hp, 999);
            if (roll == 0)
                Test_MgbaPrintf("E1LREF_NOEFFECT lab=%d", x->lab);
        }
        else
        {
            Test_MgbaPrintf("E1LREF_DMG lab=%d roll=%d dmg=%d", x->lab, roll, results[i].damage);
        }
        if (x->lab == 209 && roll == 0)
            Test_MgbaPrintf("E1LREF_ROUGH lab=%d dmg=%d", x->lab, x->hp - player->hp);
    }
}

// ----------------------------------------------------------------- Beast Boost

struct BeastCase { u8 lab; u16 atk, def, spa, spd, spe; u8 plan; };
enum { PLAN_KO, PLAN_SWORDS_DANCE_KO, PLAN_PLUS5_KO_KO };

static const struct BeastCase sBeast[] = {
    {210, 100, 100, 100, 100, 100, PLAN_KO},
    {211, 100, 120, 120, 100, 100, PLAN_KO},
    {212, 100, 100, 120, 120, 100, PLAN_KO},
    {213, 120, 100, 100, 100, 120, PLAN_KO},
    {214, 120, 100, 100, 100, 121, PLAN_KO},
    {215, 100, 100, 100, 130, 100, PLAN_KO},
    {216, 100, 80, 120, 80, 80, PLAN_SWORDS_DANCE_KO},
    {217, 150, 80, 80, 80, 100, PLAN_PLUS5_KO_KO},
    // The non-strict gate Labs: Expansion's Beast Boost acts; the GC's stays unsupported (no stage).
    {222, 100, 100, 100, 100, 100, PLAN_KO},
    {224, 100, 100, 100, 100, 100, PLAN_KO},
};

SINGLE_BATTLE_TEST("GC E1 Lab reference: Beast Boost in the Single Labs")
{
    u32 c = 0;
    for (u32 k = 0; k < ARRAY_COUNT(sBeast); k++)
        PARAMETRIZE { c = k; }
    const struct BeastCase *x = &sBeast[c];
    GIVEN {
        PLAYER(SPECIES_NIHILEGO) { Ability(ABILITY_BEAST_BOOST); Level(50); MaxHP(200); HP(200); Attack(x->atk); Defense(x->def);
                                   SpAttack(x->spa); SpDefense(x->spd); Speed(x->spe);
                                   Moves(MOVE_SCRATCH, MOVE_SWORDS_DANCE, MOVE_MEDITATE); }
        PLAYER(SPECIES_SNORLAX) { Ability(ABILITY_IMMUNITY); Level(50); Speed(1); Moves(MOVE_TACKLE); }
        if (x->lab == 224)
            OPPONENT(SPECIES_RALTS) { Ability(ABILITY_TRACE); Level(50); MaxHP(100); HP(1); Speed(1); Moves(MOVE_TACKLE); }
        else
            OPPONENT(SPECIES_SNORLAX) { Ability(ABILITY_IMMUNITY); Level(50); MaxHP(100); HP(1); Speed(1); Moves(MOVE_TACKLE); }
        if (x->lab == 222)  // Skill Swap in the reserve
            OPPONENT(SPECIES_SNORLAX) { Ability(ABILITY_IMMUNITY); Level(50); MaxHP(100); HP(100); Speed(1);
                                        Moves(MOVE_TACKLE, MOVE_SKILL_SWAP); }
        else
            OPPONENT(SPECIES_SNORLAX) { Ability(ABILITY_IMMUNITY); Level(50); MaxHP(100); HP(x->plan == PLAN_PLUS5_KO_KO ? 1 : 100);
                                        Speed(1); Moves(MOVE_TACKLE); }
        if (x->plan == PLAN_PLUS5_KO_KO)
            OPPONENT(SPECIES_SNORLAX) { Ability(ABILITY_IMMUNITY); Level(50); MaxHP(999); HP(999); Speed(1); Moves(MOVE_TACKLE); }
    } WHEN {
        if (x->plan == PLAN_SWORDS_DANCE_KO)
            TURN { MOVE(player, MOVE_SWORDS_DANCE); }
        if (x->plan == PLAN_PLUS5_KO_KO)
        {
            TURN { MOVE(player, MOVE_SWORDS_DANCE); }
            TURN { MOVE(player, MOVE_SWORDS_DANCE); }
            TURN { MOVE(player, MOVE_MEDITATE); }
        }
        TURN { MOVE(player, MOVE_SCRATCH, criticalHit: FALSE); SEND_OUT(opponent, 1); }
        if (x->plan == PLAN_PLUS5_KO_KO)
            TURN { MOVE(player, MOVE_SCRATCH, criticalHit: FALSE); SEND_OUT(opponent, 2); }
    } THEN {
        Test_MgbaPrintf("E1LREF_STAGE lab=%d stages=%d,%d,%d,%d,%d", x->lab, STAGE(player, STAT_ATK), STAGE(player, STAT_DEF),
                        STAGE(player, STAT_SPATK), STAGE(player, STAT_SPDEF), STAGE(player, STAT_SPEED));
    }
}

// The knockout that wins the battle: Beast Boost does not act (every Lab's last knockout).
SINGLE_BATTLE_TEST("GC E1 Lab reference: Beast Boost does not act once the battle is won")
{
    GIVEN {
        PLAYER(SPECIES_NIHILEGO) { Ability(ABILITY_BEAST_BOOST); Level(50); Attack(100); Defense(100); SpAttack(100);
                                   SpDefense(100); Speed(100); Moves(MOVE_SCRATCH); }
        OPPONENT(SPECIES_SNORLAX) { Ability(ABILITY_IMMUNITY); Level(50); MaxHP(100); HP(1); Speed(1); Moves(MOVE_TACKLE); }
    } WHEN {
        TURN { MOVE(player, MOVE_SCRATCH, criticalHit: FALSE); }
    } SCENE {
        NOT ABILITY_POPUP(player, ABILITY_BEAST_BOOST);
    } THEN {
        EXPECT_EQ(STAGE(player, STAT_ATK), 0);
        Test_MgbaPrintf("E1LREF_STAGE lab=0 stages=%d,%d,%d,%d,%d", STAGE(player, STAT_ATK), STAGE(player, STAT_DEF),
                        STAGE(player, STAT_SPATK), STAGE(player, STAT_SPDEF), STAGE(player, STAT_SPEED));
    }
}

DOUBLE_BATTLE_TEST("GC E1 Lab reference: Beast Boost in the Double Labs")
{
    u32 lab = 0;
    PARAMETRIZE { lab = 218; }
    PARAMETRIZE { lab = 219; }
    PARAMETRIZE { lab = 220; }
    PARAMETRIZE { lab = 226; }  // not strict: the partner's Skill Swap closes the GC's gate; Expansion acts
    const u16 move = lab == 220 ? MOVE_EARTHQUAKE : MOVE_DAZZLING_GLEAM;
    GIVEN {
        PLAYER(SPECIES_NIHILEGO) { Ability(ABILITY_BEAST_BOOST); Level(50); MaxHP(200); HP(200); Attack(200); Defense(50);
                                   SpAttack(150); SpDefense(50); Speed(100); Moves(move, MOVE_SWORDS_DANCE, MOVE_MEDITATE); }
        PLAYER(SPECIES_SNORLAX) { Ability(ABILITY_IMMUNITY); Level(50); MaxHP(200); HP(lab == 220 ? 1 : 200); Speed(1);
                                  Moves(MOVE_HARDEN, MOVE_SKILL_SWAP); }
        PLAYER(SPECIES_SNORLAX) { Ability(ABILITY_IMMUNITY); Level(50); Speed(1); Moves(MOVE_HARDEN); }
        OPPONENT(SPECIES_SNORLAX) { Ability(ABILITY_IMMUNITY); Level(50); MaxHP(100); HP(1); Speed(1); Moves(MOVE_HARDEN); }
        OPPONENT(SPECIES_SNORLAX) { Ability(ABILITY_IMMUNITY); Level(50); MaxHP(100); HP(1); Speed(1); Moves(MOVE_HARDEN); }
        OPPONENT(SPECIES_SNORLAX) { Ability(ABILITY_IMMUNITY); Level(50); Speed(1); Moves(MOVE_HARDEN); }
    } WHEN {
        if (lab == 219)
        {
            TURN { MOVE(playerLeft, MOVE_SWORDS_DANCE); MOVE(playerRight, MOVE_HARDEN); }
            TURN { MOVE(playerLeft, MOVE_SWORDS_DANCE); MOVE(playerRight, MOVE_HARDEN); }
            TURN { MOVE(playerLeft, MOVE_MEDITATE); MOVE(playerRight, MOVE_HARDEN); }
        }
        if (lab == 220)
            TURN { MOVE(playerLeft, move, criticalHit: FALSE); MOVE(playerRight, MOVE_HARDEN); SEND_OUT(opponentLeft, 2);
                   SEND_OUT(playerRight, 2); }
        else
            TURN { MOVE(playerLeft, move, criticalHit: FALSE); MOVE(playerRight, MOVE_HARDEN); SEND_OUT(opponentLeft, 2); }
    } THEN {
        Test_MgbaPrintf("E1LREF_STAGE lab=%d stages=%d,%d,%d,%d,%d", lab, STAGE(playerLeft, STAT_ATK),
                        STAGE(playerLeft, STAT_DEF), STAGE(playerLeft, STAT_SPATK), STAGE(playerLeft, STAT_SPDEF),
                        STAGE(playerLeft, STAT_SPEED));
    }
}
