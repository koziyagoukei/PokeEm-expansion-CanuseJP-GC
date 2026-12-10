#include "global.h"
#include "test/battle.h"

// M4-B1c-3c (gba-gc-extension docs/weakness-policy.md section 16.6): Kee Berry
// and Maranga Berry where Disguise or Ice Face blocks a hit that would knock
// the holder out. The GC runs neither ability (unsupported, inert): there the
// hit costs its HP, the holder faints and keeps its berry. Here the holder
// stands and eats. This is the boundary of the two engines' agreement, not a
// rule of the items: the berries themselves act on the same condition (hit by
// the move, standing). Measured values are printed as HB_* lines.

#define BERRY_ANIM(battler) ANIMATION(ANIM_TYPE_GENERAL, B_ANIM_HELD_ITEM_BERRY, battler)
#define STAGE(mon, stat) ((s32)(mon)->statStages[stat] - DEFAULT_STAT_STAGE)

ASSUMPTIONS
{
    ASSUME(GetItemHoldEffect(ITEM_KEE_BERRY) == HOLD_EFFECT_KEE_BERRY);
    ASSUME(GetItemHoldEffect(ITEM_MARANGA_BERRY) == HOLD_EFFECT_MARANGA_BERRY);
    ASSUME(GetMoveCategory(MOVE_METAL_CLAW) == DAMAGE_CATEGORY_PHYSICAL);
    ASSUME(GetMoveCategory(MOVE_WATER_GUN) == DAMAGE_CATEGORY_SPECIAL);
    ASSUME(GetMoveStrikeCount(MOVE_DUAL_WINGBEAT) == 2);
    ASSUME(GetMoveCategory(MOVE_DUAL_WINGBEAT) == DAMAGE_CATEGORY_PHYSICAL);
}

// Code: blocked: 0 damage, the holder stands at 1 HP and eats. Ice Face does
// not block a special hit, and a plain holder blocks nothing: knocked out, kept.
SINGLE_BATTLE_TEST("GC hit stat block reference: a blocked knock-out leaves the holder standing to eat its berry")
{
    u32 species = SPECIES_SNORLAX, ability = ABILITY_IMMUNITY, item = ITEM_KEE_BERRY;
    bool32 blocked = FALSE;
    PARAMETRIZE { species = SPECIES_MIMIKYU_DISGUISED; ability = ABILITY_DISGUISE; item = ITEM_KEE_BERRY;     blocked = TRUE; }
    PARAMETRIZE { species = SPECIES_MIMIKYU_DISGUISED; ability = ABILITY_DISGUISE; item = ITEM_MARANGA_BERRY; blocked = TRUE; }
    PARAMETRIZE { species = SPECIES_EISCUE_ICE;        ability = ABILITY_ICE_FACE; item = ITEM_KEE_BERRY;     blocked = TRUE; }
    PARAMETRIZE { species = SPECIES_EISCUE_ICE;        ability = ABILITY_ICE_FACE; item = ITEM_MARANGA_BERRY; blocked = FALSE; }
    PARAMETRIZE { species = SPECIES_SNORLAX;           ability = ABILITY_IMMUNITY; item = ITEM_KEE_BERRY;     blocked = FALSE; }
    PARAMETRIZE { species = SPECIES_SNORLAX;           ability = ABILITY_IMMUNITY; item = ITEM_MARANGA_BERRY; blocked = FALSE; }
    u32 move = item == ITEM_KEE_BERRY ? MOVE_METAL_CLAW : MOVE_WATER_GUN;
    u32 stat = item == ITEM_KEE_BERRY ? STAT_DEF : STAT_SPDEF;
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Moves(move); }
        OPPONENT(species) { Ability(ability); Item(item); MaxHP(999); HP(1); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, move, criticalHit: FALSE); }
    } SCENE {
        ANIMATION(ANIM_TYPE_MOVE, move, player);
        if (blocked)
            BERRY_ANIM(opponent);
        else
            NONE_OF { BERRY_ANIM(opponent); }
    } THEN {
        Test_MgbaPrintf("HB_KO species=%d item=%d blocked=%d hp=%d stage=%d kept=%d", species, item, blocked, opponent->hp,
                        blocked ? STAGE(opponent, stat) : 0, opponent->item == item);
        EXPECT_EQ(opponent->hp, blocked ? 1 : 0);
        if (blocked)
        {
            EXPECT_EQ(STAGE(opponent, stat), 1);
            EXPECT_EQ(opponent->item, ITEM_NONE);
        }
    }
}

// Code: only the first strike is blocked; the second costs HP. At 1 HP the
// holder faints all the same (no berry); with HP for one strike it stands and
// eats, where two strikes' damage may knock the GC's holder out.
SINGLE_BATTLE_TEST("GC hit stat block reference: Disguise blocks only the first of two strikes")
{
    u32 hp = 1;
    PARAMETRIZE { hp = 1; }
    PARAMETRIZE { hp = 999; }
    GIVEN {
        PLAYER(SPECIES_WOBBUFFET) { Moves(MOVE_DUAL_WINGBEAT); }
        OPPONENT(SPECIES_MIMIKYU_DISGUISED) { Ability(ABILITY_DISGUISE); Item(ITEM_KEE_BERRY); MaxHP(999); HP(hp); Moves(MOVE_CELEBRATE); }
    } WHEN {
        TURN { MOVE(player, MOVE_DUAL_WINGBEAT, criticalHit: FALSE); }
    } SCENE {
        ANIMATION(ANIM_TYPE_MOVE, MOVE_DUAL_WINGBEAT, player);
        if (hp == 1)
            NONE_OF { BERRY_ANIM(opponent); }
        else
            BERRY_ANIM(opponent);
    } THEN {
        Test_MgbaPrintf("HB_MULTI hp=%d after=%d kept=%d", hp, opponent->hp, opponent->item == ITEM_KEE_BERRY);
        if (hp == 1)
            EXPECT_EQ(opponent->hp, 0);
        else
            EXPECT(opponent->hp < 999 && opponent->item == ITEM_NONE);
    }
}
