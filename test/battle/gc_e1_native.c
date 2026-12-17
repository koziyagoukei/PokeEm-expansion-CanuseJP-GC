#include "global.h"
#include "test/battle.h"
#include "frontier_gc_battle.h"
#include "malloc.h"

// M4-B1d-0c GC Native check (gba-gc-extension docs/b1d0-e1-spec.md 9): each
// case is a battle of this build (the Expansion result) whose Pokemon are then
// exported by the real exporter, V23, generation 2, strict. The request bytes
// and the Expansion result are printed; gamecube/battle/battle_e1native.c
// runs those bytes on the GC core and compares (tools/e1-native-check.sh).
//   E1N_REQ id=N built=B len=L          then E1N_HEX id=N off=O hex=..
//   E1N_CASE id=N kind=dmg slot=S expect=D           first hit of the player's lead
//   E1N_CASE id=N kind=stage plan=a.b.c expect=s0,s1,s2,s3,s4   the lead's stages after the turns
//   E1N_CASE id=N kind=refuse                         the strict GC refuses the battle at the start
// The foes are Snorlax (Immunity, which the GC runs) so that strict requests start.
// In the Beast Boost doubles every other Pokemon knows only Harden, so the GC's
// own choice for them is the move they use here.

#define ROLL WITH_RNG(RNG_DAMAGE_MODIFIER, 0)
#define STAGE(mon, stat) ((s32)(mon)->statStages[stat] - DEFAULT_STAT_STAGE)
#define IVS(hp, atk, def, spa, spd, spe) \
    HPIV(hp); AttackIV(atk); DefenseIV(def); SpAttackIV(spa); SpDefenseIV(spd); SpeedIV(spe)
#define HEX_BYTES 100

// The battle's parties as they were at the start (HP put back), exported as the GC gets them.
static void PrintRequest(u32 id, u8 count, u8 format, const u16 *playerHp, const u16 *foeHp, bool8 strict)
{
    struct Pokemon *mons = AllocZeroed(2 * count * sizeof(struct Pokemon));
    struct FrontierGcExportResult r;
    for (u32 k = 0; k < count; k++)
    {
        u32 hp;
        mons[k] = gParties[B_TRAINER_PLAYER][k];
        hp = playerHp[k] ? playerHp[k] : GetMonData(&mons[k], MON_DATA_MAX_HP);
        SetMonData(&mons[k], MON_DATA_HP, &hp);
        mons[count + k] = gParties[B_TRAINER_OPPONENT_A][k];
        hp = foeHp[k] ? foeHp[k] : GetMonData(&mons[count + k], MON_DATA_MAX_HP);
        SetMonData(&mons[count + k], MON_DATA_HP, &hp);
    }
    const struct FrontierGcExportTest t = {
        .roster = BATTLE_APP_VERSION_HIT_STAT_ITEMS, .format = format, .count = count, .strictAll = strict, .mons = mons,
    };
    FrontierGcBattle_TestExport(&t, &r);
    if (!r.built || r.request == NULL)
    {
        Test_MgbaPrintf("E1N_REQ id=%d built=0 len=0", id);
    }
    else
    {
        const u32 capacity = BATTLE_REQUEST_MAX_BYTES(PARTY_SIZE, NUMBER_OF_MON_TYPES);
        u8 *bytes = AllocZeroed(capacity);
        char *hex = AllocZeroed(2 * HEX_BYTES + 1);
        const u32 length = battle_request_encode(r.request, bytes, capacity);
        const BattleEntry *lead = &r.request->player[0];
        Test_MgbaPrintf("E1N_EXP id=%d ability=%d cls=%d hooks=%d kind=%d arg0=%d power=%d type=%d cat=%d u=%d gate=%d",
                        id, lead->mon.ability.source, lead->mon.ability.cls, lead->mon.ability.count,
                        lead->mon.ability.count ? lead->mon.ability.hooks[0].kind : 0,
                        lead->mon.ability.count ? lead->mon.ability.hooks[0].arg0 : 0,
                        lead->mon.moves[0].power, lead->mon.moves[0].type, lead->mon.moves[0].category,
                        lead->mon.moves[0].unsupported, r.beastBoostGate);
        Test_MgbaPrintf("E1N_REQ id=%d built=1 len=%d", id, length);
        for (u32 off = 0; off < length; off += HEX_BYTES)
        {
            u32 n = 0;
            for (u32 j = off; j < length && j < off + HEX_BYTES; j++)
            {
                hex[n++] = "0123456789abcdef"[bytes[j] >> 4];
                hex[n++] = "0123456789abcdef"[bytes[j] & 15];
            }
            hex[n] = '\0';
            Test_MgbaPrintf("E1N_HEX id=%d off=%d hex=%s", id, off, hex);
        }
        Free(hex);
        Free(bytes);
    }
    TRY_FREE_AND_SET_NULL(r.request);
    Free(mons);
}

static const u16 sFull[PARTY_SIZE] = {0};

// ---------------------------------------------------------------- Hidden Power

SINGLE_BATTLE_TEST("GC E1 native: Hidden Power", s16 damage)
{
    u32 hp = 0, atk = 0, def = 0, spa = 0, spd = 0, spe = 0, user = SPECIES_SNORLAX;
    PARAMETRIZE { hp = 30; atk = 31; def = 30; spa = 30; spd = 31; spe = 30; }  // Fire
    PARAMETRIZE { hp = 30; atk = 31; def = 31; spa = 30; spd = 31; spe = 30; }  // Water
    PARAMETRIZE { hp = 31; atk = 31; def = 31; spa = 30; spd = 31; spe = 31; }  // Electric
    PARAMETRIZE { hp = 30; atk = 31; def = 30; spa = 30; spd = 31; spe = 31; }  // Grass
    PARAMETRIZE { hp = 31; atk = 31; def = 31; spa = 31; spd = 31; spe = 31; }  // Dark
    PARAMETRIZE { hp = 30; atk = 30; def = 30; spa = 30; spd = 30; spe = 30; }  // Fighting (super effective)
    PARAMETRIZE { hp = 31; atk = 30; def = 30; spa = 31; spd = 30; spe = 30; }  // Rock (resisted? no: neutral)
    PARAMETRIZE { hp = 3;  atk = 3;  def = 3;  spa = 3;  spd = 3;  spe = 3;  }  // Frontier fixed IV 3: Dark
    PARAMETRIZE { hp = 30; atk = 31; def = 30; spa = 30; spd = 31; spe = 30; user = SPECIES_CHARMANDER; }  // Fire, STAB
    GIVEN {
        PLAYER(user) { IVS(hp, atk, def, spa, spd, spe); Level(50); SpAttack(100); Speed(100); Moves(MOVE_HIDDEN_POWER); }
        OPPONENT(SPECIES_SNORLAX) { Ability(ABILITY_IMMUNITY); Level(50); SpDefense(100); MaxHP(999); HP(999); Speed(1); Moves(MOVE_TACKLE); }
    } WHEN {
        TURN { MOVE(player, MOVE_HIDDEN_POWER, ROLL, criticalHit: FALSE); }
    } SCENE {
        HP_BAR(opponent, captureDamage: &results[i].damage);
    } THEN {
        const u32 id = 1000 + i;
        PrintRequest(id, 1, BATTLE_FORMAT_SINGLE, sFull, sFull, TRUE);
        Test_MgbaPrintf("E1N_CASE id=%d kind=dmg slot=0 expect=%d", id, results[i].damage);
    }
}

// ------------------------------------------------------- Return, Frustration

SINGLE_BATTLE_TEST("GC E1 native: Return and Frustration", s16 damage)
{
    u32 move = MOVE_RETURN, friendship = 0, level = 50, attack = 100, foeLevel = 50, foeDefense = 100;
    PARAMETRIZE { move = MOVE_RETURN;      friendship = 100; }
    PARAMETRIZE { move = MOVE_RETURN;      friendship = 127; }
    PARAMETRIZE { move = MOVE_FRUSTRATION; friendship = 55; }
    PARAMETRIZE { move = MOVE_RETURN;      friendship = 255; level = 100; attack = 30; foeLevel = 5; foeDefense = 5; }
    PARAMETRIZE { move = MOVE_FRUSTRATION; friendship = 0;   level = 100; attack = 30; foeLevel = 5; foeDefense = 5; }
    PARAMETRIZE { move = MOVE_RETURN;      friendship = 0;   level = 100; attack = 30; foeLevel = 5; foeDefense = 5; }
    PARAMETRIZE { move = MOVE_FRUSTRATION; friendship = 255; level = 100; attack = 30; foeLevel = 5; foeDefense = 5; }
    GIVEN {
        PLAYER(SPECIES_SNORLAX) { Ability(ABILITY_IMMUNITY); Friendship(friendship); Level(level); Attack(attack); Speed(100); Moves(move); }
        OPPONENT(SPECIES_SNORLAX) { Ability(ABILITY_IMMUNITY); Level(foeLevel); Defense(foeDefense); MaxHP(999); HP(999); Speed(1); Moves(MOVE_TACKLE); }
    } WHEN {
        TURN { MOVE(player, move, ROLL, criticalHit: FALSE); }
    } SCENE {
        HP_BAR(opponent, captureDamage: &results[i].damage);
    } THEN {
        const u32 id = 2000 + i;
        PrintRequest(id, 1, BATTLE_FORMAT_SINGLE, sFull, sFull, TRUE);
        Test_MgbaPrintf("E1N_CASE id=%d kind=dmg slot=0 expect=%d", id, results[i].damage);
    }
}

// ----------------------------------------------------- critical-hit abilities

SINGLE_BATTLE_TEST("GC E1 native: critical-hit abilities without critical hits", s16 damage)
{
    u32 attacker = SPECIES_SNORLAX, atkAbility = ABILITY_IMMUNITY, defender = SPECIES_SNORLAX, defAbility = ABILITY_IMMUNITY;
    PARAMETRIZE { attacker = SPECIES_HORSEA;  atkAbility = ABILITY_SNIPER; }
    PARAMETRIZE { attacker = SPECIES_ABSOL;   atkAbility = ABILITY_SUPER_LUCK; }
    PARAMETRIZE { defender = SPECIES_KABUTO;  defAbility = ABILITY_BATTLE_ARMOR; }
    PARAMETRIZE { defender = SPECIES_SHELLDER; defAbility = ABILITY_SHELL_ARMOR; }
    GIVEN {
        PLAYER(attacker) { Ability(atkAbility); Level(50); Attack(100); Speed(100); Moves(MOVE_SCRATCH); }
        OPPONENT(defender) { Ability(defAbility); Level(50); Defense(100); MaxHP(999); HP(999); Speed(1); Moves(MOVE_TACKLE); }
    } WHEN {
        TURN { MOVE(player, MOVE_SCRATCH, ROLL, criticalHit: FALSE); }
    } SCENE {
        HP_BAR(opponent, captureDamage: &results[i].damage);
    } THEN {
        const u32 id = 3000 + i;
        EXPECT_EQ(GetMonAbility(&gParties[B_TRAINER_PLAYER][0]), atkAbility);
        EXPECT_EQ(GetMonAbility(&gParties[B_TRAINER_OPPONENT_A][0]), defAbility);
        PrintRequest(id, 1, BATTLE_FORMAT_SINGLE, sFull, sFull, TRUE);
        Test_MgbaPrintf("E1N_CASE id=%d kind=dmg slot=0 expect=%d", id, results[i].damage);
    }
}

// ----------------------------------------------------------------- Beast Boost

SINGLE_BATTLE_TEST("GC E1 native: Beast Boost after a knockout")
{
    u32 atk = 100, def = 100, spa = 100, spd = 100, spe = 100;
    PARAMETRIZE { }
    PARAMETRIZE { def = 120; spa = 120; }
    PARAMETRIZE { spa = 120; spd = 120; }
    PARAMETRIZE { atk = 120; spe = 120; }
    PARAMETRIZE { atk = 120; spe = 121; }
    PARAMETRIZE { spd = 130; }
    GIVEN {
        PLAYER(SPECIES_NIHILEGO) { Ability(ABILITY_BEAST_BOOST); Attack(atk); Defense(def); SpAttack(spa);
                                   SpDefense(spd); Speed(spe); Moves(MOVE_SCRATCH); }
        PLAYER(SPECIES_SNORLAX) { Ability(ABILITY_IMMUNITY); Speed(1); Moves(MOVE_TACKLE); }
        OPPONENT(SPECIES_SNORLAX) { Ability(ABILITY_IMMUNITY); HP(1); Speed(1); Moves(MOVE_TACKLE); }
        OPPONENT(SPECIES_SNORLAX) { Ability(ABILITY_IMMUNITY); Speed(1); Moves(MOVE_TACKLE); }
    } WHEN {
        TURN { MOVE(player, MOVE_SCRATCH, criticalHit: FALSE); SEND_OUT(opponent, 1); }
    } THEN {
        static const u16 foeHp[PARTY_SIZE] = {1};
        const u32 id = 4000 + i;
        PrintRequest(id, 2, BATTLE_FORMAT_SINGLE, sFull, foeHp, TRUE);
        Test_MgbaPrintf("E1N_CASE id=%d kind=stage plan=0 expect=%d,%d,%d,%d,%d", id, STAGE(player, STAT_ATK),
                        STAGE(player, STAT_DEF), STAGE(player, STAT_SPATK), STAGE(player, STAT_SPDEF), STAGE(player, STAT_SPEED));
    }
}

DOUBLE_BATTLE_TEST("GC E1 native: Beast Boost after several knockouts")
{
    u32 setup = 0, move = MOVE_DAZZLING_GLEAM, allyHp = 0;
    PARAMETRIZE { setup = 0; move = MOVE_DAZZLING_GLEAM; allyHp = 0; }  // both foes: +2
    PARAMETRIZE { setup = 1; move = MOVE_DAZZLING_GLEAM; allyHp = 0; }  // +5, two KOs: +6
    PARAMETRIZE { setup = 0; move = MOVE_EARTHQUAKE;     allyHp = 1; }  // two foes and the ally: +3
    GIVEN {
        PLAYER(SPECIES_NIHILEGO) { Ability(ABILITY_BEAST_BOOST); Attack(200); Defense(50); SpAttack(150); SpDefense(50);
                                   Speed(100); Moves(move, MOVE_SWORDS_DANCE, MOVE_MEDITATE); }
        PLAYER(SPECIES_SNORLAX) { Ability(ABILITY_IMMUNITY); if (allyHp) HP(allyHp); Speed(1); Moves(MOVE_HARDEN); }
        PLAYER(SPECIES_SNORLAX) { Ability(ABILITY_IMMUNITY); Speed(1); Moves(MOVE_HARDEN); }
        PLAYER(SPECIES_SNORLAX) { Ability(ABILITY_IMMUNITY); Speed(1); Moves(MOVE_HARDEN); }
        OPPONENT(SPECIES_SNORLAX) { Ability(ABILITY_IMMUNITY); HP(1); Speed(1); Moves(MOVE_HARDEN); }
        OPPONENT(SPECIES_SNORLAX) { Ability(ABILITY_IMMUNITY); HP(1); Speed(1); Moves(MOVE_HARDEN); }
        OPPONENT(SPECIES_SNORLAX) { Ability(ABILITY_IMMUNITY); Speed(1); Moves(MOVE_HARDEN); }
        OPPONENT(SPECIES_SNORLAX) { Ability(ABILITY_IMMUNITY); Speed(1); Moves(MOVE_HARDEN); }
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
        static const u16 foeHp[PARTY_SIZE] = {1, 1};
        u16 playerHp[PARTY_SIZE] = {0};
        const u32 id = 5000 + i;
        playerHp[1] = allyHp;
        PrintRequest(id, 4, BATTLE_FORMAT_DOUBLE, playerHp, foeHp, TRUE);
        Test_MgbaPrintf("E1N_CASE id=%d kind=stage plan=%s expect=%d,%d,%d,%d,%d", id, setup ? "1.1.2.0" : "0",
                        STAGE(playerLeft, STAT_ATK), STAGE(playerLeft, STAT_DEF), STAGE(playerLeft, STAT_SPATK),
                        STAGE(playerLeft, STAT_SPDEF), STAGE(playerLeft, STAT_SPEED));
    }
}

// The gate: a foe on the bench knows Skill Swap. The strict GC refuses the
// battle (Beast Boost and Skill Swap are unsupported), as before E1.
SINGLE_BATTLE_TEST("GC E1 native: Beast Boost beside Skill Swap is refused by the strict GC")
{
    GIVEN {
        PLAYER(SPECIES_NIHILEGO) { Ability(ABILITY_BEAST_BOOST); Speed(100); Moves(MOVE_SCRATCH); }
        PLAYER(SPECIES_SNORLAX) { Ability(ABILITY_IMMUNITY); Speed(1); Moves(MOVE_TACKLE); }
        OPPONENT(SPECIES_SNORLAX) { Ability(ABILITY_IMMUNITY); HP(1); Speed(1); Moves(MOVE_TACKLE); }
        OPPONENT(SPECIES_SNORLAX) { Ability(ABILITY_IMMUNITY); Speed(1); Moves(MOVE_TACKLE, MOVE_SKILL_SWAP); }
    } WHEN {
        TURN { MOVE(player, MOVE_SCRATCH, criticalHit: FALSE); SEND_OUT(opponent, 1); }
    } THEN {
        static const u16 foeHp[PARTY_SIZE] = {1};
        PrintRequest(6000, 2, BATTLE_FORMAT_SINGLE, sFull, foeHp, TRUE);
        Test_MgbaPrintf("E1N_CASE id=%d kind=refuse", 6000);
    }
}
