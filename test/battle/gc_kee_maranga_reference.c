#include "global.h"
#include "test/battle.h"

// M4-B1c-3a (gba-gc-extension docs/weakness-policy.md): what this build's
// Expansion does with Kee Berry and Maranga Berry, as references for the GC
// (request V23, not implemented). DamagedStatBoostBerryEffect runs once per
// move at MOVEEND_KEE_MARANGA_HP_THRESHOLD_ITEM_TARGET (after every strike and
// target, after MOVEEND_SHEER_FORCE), for each battler but the attacker in
// battler order: the holder alive, the stat below +6 (else nothing and the
// berry kept), the move's category (Kee physical, Maranga special) and the
// holder damaged by it (a substitute excluded); +1 (Ripen +2), removeitem.
// Unnerve blocks berries. Each case states what the code predicts ("Code:");
// the measured values are printed as KM_* lines. No MESSAGE checks.

#define BERRY_ANIM(battler) ANIMATION(ANIM_TYPE_GENERAL, B_ANIM_HELD_ITEM_BERRY, battler)
#define STAGE(mon, stat) ((s32)(mon)->statStages[stat] - DEFAULT_STAT_STAGE)

ASSUMPTIONS
{
    ASSUME(GetItemHoldEffect(ITEM_KEE_BERRY) == HOLD_EFFECT_KEE_BERRY);
    ASSUME(GetItemHoldEffect(ITEM_MARANGA_BERRY) == HOLD_EFFECT_MARANGA_BERRY);
    ASSUME(GetMoveCategory(MOVE_SCRATCH) == DAMAGE_CATEGORY_PHYSICAL);
    ASSUME(GetMoveCategory(MOVE_SWIFT) == DAMAGE_CATEGORY_SPECIAL);
    ASSUME(GetMoveCategory(MOVE_GROWL) == DAMAGE_CATEGORY_STATUS);
    ASSUME(GetMoveStrikeCount(MOVE_DOUBLE_HIT) == 2);
    ASSUME(GetMoveCategory(MOVE_DOUBLE_HIT) == DAMAGE_CATEGORY_PHYSICAL);
}

// The berry and the stat it raises.
static u32 Stat(u32 item) { return item == ITEM_KEE_BERRY ? STAT_DEF : STAT_SPDEF; }
// A move of the berry's category (`own`) or of the other one.
static u32 Hit(u32 item, bool32 own)
{
    return (item == ITEM_KEE_BERRY) == own ? MOVE_SCRATCH : MOVE_SWIFT;
}
// A single-target, non-Normal move of the berry's category (Swift hits both
// foes in a Double; Normal moves miss a Ghost such as Mimikyu).
static u32 Single(u32 item) { return item == ITEM_KEE_BERRY ? MOVE_METAL_CLAW : MOVE_WATER_GUN; }

// Code: the berry's category: +1, used up; the other category or a status move: nothing.
SINGLE_BATTLE_TEST("GC Kee Maranga reference: a hit of the berry's category raises the stat by 1 and uses it up")
{
    u32 item = ITEM_KEE_BERRY, move = MOVE_SCRATCH;
    bool32 fires = TRUE;
    PARAMETRIZE { item = ITEM_KEE_BERRY;     move = MOVE_SCRATCH; fires = TRUE; }
    PARAMETRIZE { item = ITEM_KEE_BERRY;     move = MOVE_SWIFT;   fires = FALSE; }
    PARAMETRIZE { item = ITEM_KEE_BERRY;     move = MOVE_GROWL;   fires = FALSE; }
    PARAMETRIZE { item = ITEM_MARANGA_BERRY; move = MOVE_SWIFT;   fires = TRUE; }
    PARAMETRIZE { item = ITEM_MARANGA_BERRY; move = MOVE_SCRATCH; fires = FALSE; }
    PARAMETRIZE { item = ITEM_MARANGA_BERRY; move = MOVE_GROWL;   fires = FALSE; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Moves(move); }
        OPPONENT(SPECIES_SNORLAX) { Item(item); MaxHP(999); HP(999); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, move, criticalHit: FALSE); }
    } SCENE {
        ANIMATION(ANIM_TYPE_MOVE, move, player);
        if (fires)
            BERRY_ANIM(opponent);
        else
            NONE_OF { BERRY_ANIM(opponent); }
    } THEN {
        Test_MgbaPrintf("KM_CATEGORY item=%d move=%d stage=%d kept=%d", item, move, STAGE(opponent, Stat(item)),
                        opponent->item == item);
        EXPECT_EQ(STAGE(opponent, Stat(item)), fires ? 1 : 0);
        EXPECT_EQ(opponent->item, fires ? ITEM_NONE : item);
    }
}

// Code: once per move, after the last strike (the stage follows MOVEEND_MULTIHIT_MOVE).
SINGLE_BATTLE_TEST("GC Kee Maranga reference: a multi-hit move triggers it once, after the last strike")
{
    u32 item = ITEM_KEE_BERRY, move = MOVE_DOUBLE_HIT;
    PARAMETRIZE { item = ITEM_KEE_BERRY;     move = MOVE_DOUBLE_HIT; }
    PARAMETRIZE { item = ITEM_MARANGA_BERRY; move = MOVE_WATER_SHURIKEN; }
    GIVEN {
        ASSUME(GetMoveCategory(MOVE_WATER_SHURIKEN) == DAMAGE_CATEGORY_SPECIAL);
        PLAYER(SPECIES_WOBBUFFET) { Moves(move); }
        OPPONENT(SPECIES_SNORLAX) { Item(item); MaxHP(999); HP(999); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, move, criticalHit: FALSE, WITH_RNG(RNG_HITS, 2)); }
    } SCENE {
        ANIMATION(ANIM_TYPE_MOVE, move, player);
        HP_BAR(opponent);
        NONE_OF { BERRY_ANIM(opponent); }
        HP_BAR(opponent);
        BERRY_ANIM(opponent);
    } THEN {
        Test_MgbaPrintf("KM_MULTI item=%d stage=%d", item, STAGE(opponent, Stat(item)));
        EXPECT_EQ(STAGE(opponent, Stat(item)), 1);
    }
}

// Code: a fainted holder eats nothing; a hit on the substitute is not damage to the holder.
SINGLE_BATTLE_TEST("GC Kee Maranga reference: a fainted holder or a substitute hit does nothing")
{
    u32 item = ITEM_KEE_BERRY;
    bool32 sub = FALSE;
    PARAMETRIZE { item = ITEM_KEE_BERRY;     sub = FALSE; }
    PARAMETRIZE { item = ITEM_MARANGA_BERRY; sub = FALSE; }
    PARAMETRIZE { item = ITEM_KEE_BERRY;     sub = TRUE; }
    PARAMETRIZE { item = ITEM_MARANGA_BERRY; sub = TRUE; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Level(sub ? 5 : 100); Moves(Hit(item, TRUE), MOVE_CELEBRATE); }
        OPPONENT(SPECIES_SNORLAX) { Item(item); MaxHP(999); HP(sub ? 999 : 1); Moves(MOVE_SUBSTITUTE, MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WOBBUFFET);
    } WHEN {
        if (sub)
            TURN { MOVE(opponent, MOVE_SUBSTITUTE); MOVE(player, MOVE_CELEBRATE); }
        TURN { MOVE(opponent, MOVE_CELEBRATE); MOVE(player, Hit(item, TRUE), criticalHit: FALSE); if (!sub) SEND_OUT(opponent, 1); }
    } SCENE {
        ANIMATION(ANIM_TYPE_MOVE, Hit(item, TRUE), player);
        NONE_OF { BERRY_ANIM(opponent); }
    } THEN {
        if (sub)
            EXPECT_EQ(opponent->item, item);
    }
}

// Code: at +6 (CompareStat < MAX_STAT_STAGE fails) nothing happens and the berry is kept.
SINGLE_BATTLE_TEST("GC Kee Maranga reference: at +6 the berry is not eaten")
{
    u32 item = ITEM_KEE_BERRY, setup = MOVE_IRON_DEFENSE;
    PARAMETRIZE { item = ITEM_KEE_BERRY;     setup = MOVE_IRON_DEFENSE; }
    PARAMETRIZE { item = ITEM_MARANGA_BERRY; setup = MOVE_AMNESIA; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Moves(Hit(item, TRUE), MOVE_CELEBRATE); }
        OPPONENT(SPECIES_SNORLAX) { Item(item); MaxHP(999); HP(999); Moves(setup, MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(opponent, setup); MOVE(player, MOVE_CELEBRATE); }
        TURN { MOVE(opponent, setup); MOVE(player, MOVE_CELEBRATE); }
        TURN { MOVE(opponent, setup); MOVE(player, MOVE_CELEBRATE); }
        TURN { MOVE(opponent, MOVE_CELEBRATE); MOVE(player, Hit(item, TRUE), criticalHit: FALSE); }
    } SCENE {
        ANIMATION(ANIM_TYPE_MOVE, Hit(item, TRUE), player);
        HP_BAR(opponent);
        NONE_OF { BERRY_ANIM(opponent); }
    } THEN {
        Test_MgbaPrintf("KM_CAP item=%d stage=%d kept=%d", item, STAGE(opponent, Stat(item)), opponent->item == item);
        EXPECT_EQ(STAGE(opponent, Stat(item)), 6);
        EXPECT_EQ(opponent->item, item);
    }
}

// Code: no move in the change: Contrary -1, Simple +2; Ripen doubles (+2, with its pop-up).
SINGLE_BATTLE_TEST("GC Kee Maranga reference: Contrary, Simple and Ripen holders")
{
    u32 item = ITEM_KEE_BERRY, ability = ABILITY_CONTRARY;
    s32 expected = -1;
    PARAMETRIZE { item = ITEM_KEE_BERRY;     ability = ABILITY_CONTRARY; expected = -1; }
    PARAMETRIZE { item = ITEM_KEE_BERRY;     ability = ABILITY_SIMPLE;   expected = 2; }
    PARAMETRIZE { item = ITEM_KEE_BERRY;     ability = ABILITY_RIPEN;    expected = 2; }
    PARAMETRIZE { item = ITEM_MARANGA_BERRY; ability = ABILITY_CONTRARY; expected = -1; }
    PARAMETRIZE { item = ITEM_MARANGA_BERRY; ability = ABILITY_SIMPLE;   expected = 2; }
    PARAMETRIZE { item = ITEM_MARANGA_BERRY; ability = ABILITY_RIPEN;    expected = 2; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Moves(Hit(item, TRUE)); }
        OPPONENT(SPECIES_APPLIN) { Ability(ability); Item(item); MaxHP(999); HP(999); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, Hit(item, TRUE), criticalHit: FALSE); }
    } SCENE {
        BERRY_ANIM(opponent);
    } THEN {
        Test_MgbaPrintf("KM_ABILITY item=%d ability=%d stage=%d item_after=%d", item, ability, STAGE(opponent, Stat(item)),
                        opponent->item);
        EXPECT_EQ(STAGE(opponent, Stat(item)), expected);
        EXPECT_EQ(opponent->item, ITEM_NONE);
    }
}

// Code: the attacker's Unnerve (IsUnnerveBlocked) stops the berry.
SINGLE_BATTLE_TEST("GC Kee Maranga reference: an Unnerve attacker stops the berry")
{
    u32 item = ITEM_KEE_BERRY;
    PARAMETRIZE { item = ITEM_KEE_BERRY; }
    PARAMETRIZE { item = ITEM_MARANGA_BERRY; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Ability(ABILITY_UNNERVE); Moves(Hit(item, TRUE)); }
        OPPONENT(SPECIES_SNORLAX) { Item(item); MaxHP(999); HP(999); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, Hit(item, TRUE), criticalHit: FALSE); }
    } SCENE {
        ANIMATION(ANIM_TYPE_MOVE, Hit(item, TRUE), player);
        NONE_OF { BERRY_ANIM(opponent); }
    } THEN {
        EXPECT_EQ(opponent->item, item);
        EXPECT_EQ(STAGE(opponent, Stat(item)), 0);
    }
}

// Code: Sheer Force jumps past the stage for the moves it boosts (Fire Punch,
// Ember: a burn chance); a move it does not boost (Scratch, Swift) still triggers it.
SINGLE_BATTLE_TEST("GC Kee Maranga reference: Sheer Force skips the berry only for the moves it boosts")
{
    u32 item = ITEM_KEE_BERRY, move = MOVE_FIRE_PUNCH;
    bool32 fires = FALSE;
    PARAMETRIZE { item = ITEM_KEE_BERRY;     move = MOVE_FIRE_PUNCH; fires = FALSE; }
    PARAMETRIZE { item = ITEM_KEE_BERRY;     move = MOVE_SCRATCH;    fires = TRUE; }
    PARAMETRIZE { item = ITEM_MARANGA_BERRY; move = MOVE_EMBER;      fires = FALSE; }
    PARAMETRIZE { item = ITEM_MARANGA_BERRY; move = MOVE_SWIFT;      fires = TRUE; }
    GIVEN {
        ASSUME(IsSheerForceAffected(MOVE_FIRE_PUNCH, ABILITY_SHEER_FORCE));
        ASSUME(IsSheerForceAffected(MOVE_EMBER, ABILITY_SHEER_FORCE));
        ASSUME(!IsSheerForceAffected(MOVE_SCRATCH, ABILITY_SHEER_FORCE));
        ASSUME(!IsSheerForceAffected(MOVE_SWIFT, ABILITY_SHEER_FORCE));
        PLAYER(SPECIES_NIDOKING) { Ability(ABILITY_SHEER_FORCE); Moves(move); }
        OPPONENT(SPECIES_SNORLAX) { Item(item); MaxHP(999); HP(999); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, move, criticalHit: FALSE); }
    } SCENE {
        ANIMATION(ANIM_TYPE_MOVE, move, player);
        HP_BAR(opponent);
        if (fires)
            BERRY_ANIM(opponent);
        else
            NONE_OF { BERRY_ANIM(opponent); }
    } THEN {
        Test_MgbaPrintf("KM_SHEER_FORCE item=%d move=%d stage=%d", item, move, STAGE(opponent, Stat(item)));
        EXPECT_EQ(opponent->item, fires ? ITEM_NONE : item);
    }
}

// Code: Struggle is physical and damages: Kee yes, Maranga no.
SINGLE_BATTLE_TEST("GC Kee Maranga reference: Struggle triggers Kee, not Maranga")
{
    u32 item = ITEM_KEE_BERRY;
    PARAMETRIZE { item = ITEM_KEE_BERRY; }
    PARAMETRIZE { item = ITEM_MARANGA_BERRY; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { MaxHP(600); HP(600); }
        OPPONENT(SPECIES_SNORLAX) { Item(item); MaxHP(999); HP(999); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_STRUGGLE); }
    } SCENE {
        ANIMATION(ANIM_TYPE_MOVE, MOVE_STRUGGLE, player);
        HP_BAR(opponent);
        if (item == ITEM_KEE_BERRY)
            BERRY_ANIM(opponent);
        else
            NONE_OF { BERRY_ANIM(opponent); }
    } THEN {
        Test_MgbaPrintf("KM_STRUGGLE item=%d stage=%d", item, STAGE(opponent, Stat(item)));
        EXPECT_EQ(opponent->item, item == ITEM_KEE_BERRY ? ITEM_NONE : item);
    }
}

// Code: any battler but the attacker: an ally hit by its partner eats it.
DOUBLE_BATTLE_TEST("GC Kee Maranga reference: a hit from the holder's partner triggers it")
{
    u32 item = ITEM_KEE_BERRY;
    PARAMETRIZE { item = ITEM_KEE_BERRY; }
    PARAMETRIZE { item = ITEM_MARANGA_BERRY; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Moves(Single(item), MOVE_CELEBRATE); }
        PLAYER(SPECIES_SNORLAX) { Item(item); MaxHP(999); HP(999); Moves(MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WOBBUFFET) { Moves(MOVE_CELEBRATE); }
        OPPONENT(SPECIES_WOBBUFFET) { Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(playerLeft, Single(item), target: playerRight, criticalHit: FALSE); }
    } SCENE {
        ANIMATION(ANIM_TYPE_MOVE, Single(item), playerLeft);
        HP_BAR(playerRight);
        BERRY_ANIM(playerRight);
    } THEN {
        EXPECT_EQ(STAGE(playerRight, Stat(item)), 1);
        EXPECT_EQ(playerRight->item, ITEM_NONE);
    }
}

// Code: after a spread move, battler order (player left 0, opponent left 1,
// player right 2, opponent right 3): each target's Kee or HP berry, one per battler.
DOUBLE_BATTLE_TEST("GC Kee Maranga reference: after a spread move the berries go in battler order")
{
    bool32 keeLeft = TRUE;
    PARAMETRIZE { keeLeft = TRUE; }
    PARAMETRIZE { keeLeft = FALSE; }
    GIVEN {
        ASSUME(GetMoveTarget(MOVE_ROCK_SLIDE) == TARGET_BOTH);
        ASSUME(GetMoveCategory(MOVE_ROCK_SLIDE) == DAMAGE_CATEGORY_PHYSICAL);
        PLAYER(SPECIES_GOLEM) { Moves(MOVE_ROCK_SLIDE); }
        PLAYER(SPECIES_WOBBUFFET) { Moves(MOVE_CELEBRATE); }
        OPPONENT(SPECIES_SNORLAX) { Item(keeLeft ? ITEM_KEE_BERRY : ITEM_SITRUS_BERRY); MaxHP(999); HP(keeLeft ? 999 : 520);
                                    Moves(MOVE_CELEBRATE); }
        OPPONENT(SPECIES_SNORLAX) { Item(keeLeft ? ITEM_SITRUS_BERRY : ITEM_KEE_BERRY); MaxHP(999); HP(keeLeft ? 520 : 999);
                                    Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(playerLeft, MOVE_ROCK_SLIDE, criticalHit: FALSE, WITH_RNG(RNG_ACCURACY, TRUE)); }
    } SCENE {
        ANIMATION(ANIM_TYPE_MOVE, MOVE_ROCK_SLIDE, playerLeft);
        HP_BAR(opponentLeft);
        HP_BAR(opponentRight);
        BERRY_ANIM(opponentLeft);
        BERRY_ANIM(opponentRight);
    } THEN {
        Test_MgbaPrintf("KM_SPREAD keeLeft=%d leftItem=%d rightItem=%d leftDef=%d rightDef=%d leftHP=%d rightHP=%d",
                        keeLeft, opponentLeft->item, opponentRight->item, STAGE(opponentLeft, STAT_DEF),
                        STAGE(opponentRight, STAT_DEF), opponentLeft->hp, opponentRight->hp);
        EXPECT_EQ(opponentLeft->item, ITEM_NONE);
        EXPECT_EQ(opponentRight->item, ITEM_NONE);
    }
}

// Draft prediction: Disguise and Ice Face blocking the hit stop the berry.
// Measured (B1c-3a): they do not. The berry is eaten and the stat raised by 1
// whether the hit was blocked (Mimikyu, Eiscue with a physical move: HP 999)
// or not (Eiscue, special). Unlike the Weakness Policy, which a block stops.
SINGLE_BATTLE_TEST("GC Kee Maranga reference: Disguise and Ice Face blocking the hit still let the berry be eaten")
{
    u32 species = SPECIES_MIMIKYU_DISGUISED, ability = ABILITY_DISGUISE, item = ITEM_KEE_BERRY;
    PARAMETRIZE { species = SPECIES_MIMIKYU_DISGUISED; ability = ABILITY_DISGUISE; item = ITEM_KEE_BERRY; }
    PARAMETRIZE { species = SPECIES_MIMIKYU_DISGUISED; ability = ABILITY_DISGUISE; item = ITEM_MARANGA_BERRY; }
    PARAMETRIZE { species = SPECIES_EISCUE_ICE; ability = ABILITY_ICE_FACE; item = ITEM_KEE_BERRY; }
    PARAMETRIZE { species = SPECIES_EISCUE_ICE; ability = ABILITY_ICE_FACE; item = ITEM_MARANGA_BERRY; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Moves(Single(item)); }
        OPPONENT(species) { Ability(ability); Item(item); MaxHP(999); HP(999); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, Single(item), criticalHit: FALSE); }
    } SCENE {
        ANIMATION(ANIM_TYPE_MOVE, Single(item), player);
        BERRY_ANIM(opponent);
    } THEN {
        Test_MgbaPrintf("KM_BLOCK species=%d item=%d stage=%d kept=%d hp=%d", species, item, STAGE(opponent, Stat(item)),
                        opponent->item == item, opponent->hp);
        EXPECT_EQ(STAGE(opponent, Stat(item)), 1);
        EXPECT_EQ(opponent->item, ITEM_NONE);
    }
}

// Abilities at MOVEEND_ABILITIES that change the berry's stat first (the
// owner's question 4). The GC does not run them; if one moves the stat to or
// from +6 the berry's own outcome (eaten or kept) changes.

// Code: Stamina (+1 Def on a hit) reaches +6 first: the berry is kept.
SINGLE_BATTLE_TEST("GC Kee Maranga reference: Stamina reaching +6 first keeps the Kee Berry")
{
    bool32 nearCap = FALSE;
    PARAMETRIZE { nearCap = FALSE; }
    PARAMETRIZE { nearCap = TRUE; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Moves(MOVE_SCRATCH, MOVE_CELEBRATE); }
        OPPONENT(SPECIES_SNORLAX) { Ability(ABILITY_STAMINA); Item(ITEM_KEE_BERRY); MaxHP(999); HP(999);
                                    Moves(MOVE_IRON_DEFENSE, MOVE_DEFENSE_CURL, MOVE_CELEBRATE); }
    } WHEN {
        if (nearCap) {
            TURN { MOVE(opponent, MOVE_IRON_DEFENSE); MOVE(player, MOVE_CELEBRATE); }
            TURN { MOVE(opponent, MOVE_IRON_DEFENSE); MOVE(player, MOVE_CELEBRATE); }
            TURN { MOVE(opponent, MOVE_DEFENSE_CURL); MOVE(player, MOVE_CELEBRATE); }
        }
        TURN { MOVE(opponent, MOVE_CELEBRATE); MOVE(player, MOVE_SCRATCH, criticalHit: FALSE); }
    } SCENE {
        ABILITY_POPUP(opponent, ABILITY_STAMINA);
        if (nearCap)
            NONE_OF { BERRY_ANIM(opponent); }
        else
            BERRY_ANIM(opponent);
    } THEN {
        Test_MgbaPrintf("KM_STAMINA nearCap=%d def=%d kept=%d", nearCap, STAGE(opponent, STAT_DEF),
                        opponent->item == ITEM_KEE_BERRY);
        EXPECT_EQ(STAGE(opponent, STAT_DEF), nearCap ? 6 : 2);
        EXPECT_EQ(opponent->item, nearCap ? ITEM_KEE_BERRY : ITEM_NONE);
    }
}

// Code: Weak Armor (Def -1 on a physical hit) leaves +6 first: the berry is eaten (back to +6).
SINGLE_BATTLE_TEST("GC Kee Maranga reference: Weak Armor leaving +6 first lets the Kee Berry be eaten")
{
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Moves(MOVE_SCRATCH, MOVE_CELEBRATE); }
        OPPONENT(SPECIES_SNORLAX) { Ability(ABILITY_WEAK_ARMOR); Item(ITEM_KEE_BERRY); MaxHP(999); HP(999);
                                    Moves(MOVE_IRON_DEFENSE, MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(opponent, MOVE_IRON_DEFENSE); MOVE(player, MOVE_CELEBRATE); }
        TURN { MOVE(opponent, MOVE_IRON_DEFENSE); MOVE(player, MOVE_CELEBRATE); }
        TURN { MOVE(opponent, MOVE_IRON_DEFENSE); MOVE(player, MOVE_CELEBRATE); }
        TURN { MOVE(opponent, MOVE_CELEBRATE); MOVE(player, MOVE_SCRATCH, criticalHit: FALSE); }
    } SCENE {
        ABILITY_POPUP(opponent, ABILITY_WEAK_ARMOR);
        BERRY_ANIM(opponent);
    } THEN {
        Test_MgbaPrintf("KM_WEAK_ARMOR def=%d spe=%d item=%d", STAGE(opponent, STAT_DEF), STAGE(opponent, STAT_SPEED),
                        opponent->item);
        EXPECT_EQ(STAGE(opponent, STAT_DEF), 6);
        EXPECT_EQ(opponent->item, ITEM_NONE);
    }
}
