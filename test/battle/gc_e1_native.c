#include "global.h"
#include "test/battle.h"
#include "frontier_gc_battle.h"
#include "malloc.h"

// M4-B1d-0c GC Native check (gba-gc-extension docs/b1d0-e1-spec.md 9): each
// case is a battle of this build (the Expansion result), and the same Pokemon
// built again outside the battle (last test) are exported by the real
// exporter, V23, generation 2, strict. (Exporting inside a battle test broke
// the test runner's state, so the two halves are separate tests.) The request bytes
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

// The exporter's request for `mons` (`count` player Pokemon, then `count` foes).
static void PrintRequest(u32 id, struct Pokemon *mons, u8 count, u8 format)
{
    struct FrontierGcExportResult r;
    const struct FrontierGcExportTest t = {
        .roster = BATTLE_APP_VERSION_HIT_STAT_ITEMS, .format = format, .count = count, .strictAll = TRUE, .mons = mons,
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
}

// A Pokemon as the battle tests below set it up: level, the ability (from the
// species' slots), moves, IVs (NULL: 31), then the stats the test names
// (0: as calculated), HP (0: full), friendship.
struct NativeMon
{
    u16 species;
    u8 level;
    u16 ability;
    u16 moves[MAX_MON_MOVES];
    const u8 *ivs;  // HP, Atk, Def, SpA, SpD, Spe
    u16 maxHp, hp, atk, def, spa, spd, spe;
    u8 friendship;
};

static void BuildMon(struct Pokemon *mon, const struct NativeMon *n)
{
    u8 num = 0;
    u16 item = ITEM_NONE;
    CreateMonWithIVs(mon, n->species, n->level, 0x4D0000 + n->species, OTID_STRUCT_PLAYER_ID, 31);
    for (u32 k = 0; k < NUM_ABILITY_SLOTS; k++)
        if (gSpeciesInfo[n->species].abilities[k] == n->ability)
        {
            num = k;
            break;
        }
    SetMonData(mon, MON_DATA_ABILITY_NUM, &num);
    SetMonData(mon, MON_DATA_HELD_ITEM, &item);
    for (u32 m = 0; m < MAX_MON_MOVES; m++)
        SetMonMoveSlot(mon, n->moves[m], m);
    if (n->ivs != NULL)
    {
        for (u32 k = 0; k < NUM_STATS; k++)
        {
            u32 v = n->ivs[k];
            SetMonData(mon, MON_DATA_HP_IV + k, &v);
        }
        CalculateMonStats(mon);
    }
    u32 v;
#define SET(field, data) if (n->field) { v = n->field; SetMonData(mon, data, &v); }
    SET(maxHp, MON_DATA_MAX_HP)
    SET(atk, MON_DATA_ATK)
    SET(def, MON_DATA_DEF)
    SET(spa, MON_DATA_SPATK)
    SET(spd, MON_DATA_SPDEF)
    SET(spe, MON_DATA_SPEED)
#undef SET
    v = n->hp ? n->hp : GetMonData(mon, MON_DATA_MAX_HP);
    SetMonData(mon, MON_DATA_HP, &v);
    v = n->friendship;
    SetMonData(mon, MON_DATA_FRIENDSHIP, &v);
    if (GetMonAbility(mon) != n->ability)
        Test_MgbaPrintf("E1N_WARN species=%d ability=%d got=%d", n->species, n->ability, GetMonAbility(mon));
}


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
        PLAYER(user) { Ability(user == SPECIES_CHARMANDER ? ABILITY_BLAZE : ABILITY_IMMUNITY); IVS(hp, atk, def, spa, spd, spe); Level(50); SpAttack(100); Speed(100); Moves(MOVE_HIDDEN_POWER); }
        OPPONENT(SPECIES_SNORLAX) { Ability(ABILITY_IMMUNITY); Level(50); SpDefense(100); MaxHP(999); HP(999); Speed(1); Moves(MOVE_TACKLE); }
    } WHEN {
        TURN { MOVE(player, MOVE_HIDDEN_POWER, ROLL, criticalHit: FALSE); }
    } SCENE {
        HP_BAR(opponent, captureDamage: &results[i].damage);
    } THEN {
        const u32 id = 1000 + i;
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
        const u32 id = 4000 + i;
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
        const u32 id = 5000 + i;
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
        Test_MgbaPrintf("E1N_CASE id=%d kind=refuse", 6000);
        (void)0;
    }
}

// ------------------------------------------------- the requests (no battle)

STATIC_ASSERT(MON_DATA_ATK_IV == MON_DATA_HP_IV + 1 && MON_DATA_DEF_IV == MON_DATA_HP_IV + 2
              && MON_DATA_SPEED_IV == MON_DATA_HP_IV + 3 && MON_DATA_SPATK_IV == MON_DATA_HP_IV + 4
              && MON_DATA_SPDEF_IV == MON_DATA_HP_IV + 5, GcE1NativeIvOrder);

// The same Pokemon as the battle tests above, in the same order (ids).
// Built outside any battle: the exporter runs here as on the GBA, not
// inside the battle engine's test harness.
#define SNORLAX_FOE(lv, d, sd, h) {SPECIES_SNORLAX, lv, ABILITY_IMMUNITY, {MOVE_TACKLE}, NULL, 999, h, 0, d, 0, sd, 1, 0}

static const u8 sIvsHp[][NUM_STATS] = {  // HP, Atk, Def, SpA, SpD, Spe (the test's IVS order is HP Atk Def SpA SpD Spe)
    {30, 31, 30, 30, 31, 30}, {30, 31, 31, 30, 31, 30}, {31, 31, 31, 30, 31, 31}, {30, 31, 30, 30, 31, 31},
    {31, 31, 31, 31, 31, 31}, {30, 30, 30, 30, 30, 30}, {31, 30, 30, 31, 30, 30}, {3, 3, 3, 3, 3, 3},
    {30, 31, 30, 30, 31, 30},
};

TEST("GC E1 native: the requests of the cases")
{
    struct Pokemon *mons = AllocZeroed(8 * sizeof(struct Pokemon));
    u32 requests = 0;

    // Hidden Power (1000..1008).
    for (u32 i = 0; i < ARRAY_COUNT(sIvsHp); i++)
    {
        // MON_DATA_*_IV order is HP, Atk, Def, Speed, SpA, SpD.
        const u8 ivs[NUM_STATS] = {sIvsHp[i][0], sIvsHp[i][1], sIvsHp[i][2], sIvsHp[i][5], sIvsHp[i][3], sIvsHp[i][4]};
        const struct NativeMon user = {i == 8 ? SPECIES_CHARMANDER : SPECIES_SNORLAX, 50,
                                       i == 8 ? ABILITY_BLAZE : ABILITY_IMMUNITY, {MOVE_HIDDEN_POWER}, ivs,
                                       0, 0, 0, 0, 100, 0, 100, 0};
        const struct NativeMon foe = SNORLAX_FOE(50, 0, 100, 999);
        BuildMon(&mons[0], &user);
        BuildMon(&mons[1], &foe);
        PrintRequest(1000 + i, mons, 1, BATTLE_FORMAT_SINGLE);
        requests++;
    }
    // Return / Frustration (2000..2006).
    static const struct { u16 move; u8 friendship, level, attack, foeLevel, foeDefense; } rf[] = {
        {MOVE_RETURN, 100, 50, 100, 50, 100}, {MOVE_RETURN, 127, 50, 100, 50, 100}, {MOVE_FRUSTRATION, 55, 50, 100, 50, 100},
        {MOVE_RETURN, 255, 100, 30, 5, 5}, {MOVE_FRUSTRATION, 0, 100, 30, 5, 5}, {MOVE_RETURN, 0, 100, 30, 5, 5},
        {MOVE_FRUSTRATION, 255, 100, 30, 5, 5},
    };
    for (u32 i = 0; i < ARRAY_COUNT(rf); i++)
    {
        const struct NativeMon user = {SPECIES_SNORLAX, rf[i].level, ABILITY_IMMUNITY, {rf[i].move}, NULL,
                                       0, 0, rf[i].attack, 0, 0, 0, 100, rf[i].friendship};
        const struct NativeMon foe = SNORLAX_FOE(rf[i].foeLevel, rf[i].foeDefense, 0, 999);
        BuildMon(&mons[0], &user);
        BuildMon(&mons[1], &foe);
        PrintRequest(2000 + i, mons, 1, BATTLE_FORMAT_SINGLE);
        requests++;
    }
    // Critical-hit abilities (3000..3003).
    static const struct { u16 attacker, atkAbility, defender, defAbility; } crit[] = {
        {SPECIES_HORSEA, ABILITY_SNIPER, SPECIES_SNORLAX, ABILITY_IMMUNITY},
        {SPECIES_ABSOL, ABILITY_SUPER_LUCK, SPECIES_SNORLAX, ABILITY_IMMUNITY},
        {SPECIES_SNORLAX, ABILITY_IMMUNITY, SPECIES_KABUTO, ABILITY_BATTLE_ARMOR},
        {SPECIES_SNORLAX, ABILITY_IMMUNITY, SPECIES_SHELLDER, ABILITY_SHELL_ARMOR},
    };
    for (u32 i = 0; i < ARRAY_COUNT(crit); i++)
    {
        const struct NativeMon user = {crit[i].attacker, 50, crit[i].atkAbility, {MOVE_SCRATCH}, NULL,
                                       0, 0, 100, 0, 0, 0, 100, 0};
        const struct NativeMon foe = {crit[i].defender, 50, crit[i].defAbility, {MOVE_TACKLE}, NULL,
                                      999, 999, 0, 100, 0, 0, 1, 0};
        BuildMon(&mons[0], &user);
        BuildMon(&mons[1], &foe);
        PrintRequest(3000 + i, mons, 1, BATTLE_FORMAT_SINGLE);
        requests++;
    }
    // Beast Boost, Single (4000..4005).
    static const u16 bb[][5] = {
        {100, 100, 100, 100, 100}, {100, 120, 120, 100, 100}, {100, 100, 120, 120, 100},
        {120, 100, 100, 100, 120}, {120, 100, 100, 100, 121}, {100, 100, 100, 130, 100},
    };
    for (u32 i = 0; i < ARRAY_COUNT(bb); i++)
    {
        const struct NativeMon holder = {SPECIES_NIHILEGO, 100, ABILITY_BEAST_BOOST, {MOVE_SCRATCH}, NULL,
                                         0, 0, bb[i][0], bb[i][1], bb[i][2], bb[i][3], bb[i][4], 0};
        const struct NativeMon ally = {SPECIES_SNORLAX, 100, ABILITY_IMMUNITY, {MOVE_TACKLE}, NULL, 0, 0, 0, 0, 0, 0, 1, 0};
        const struct NativeMon foe0 = {SPECIES_SNORLAX, 100, ABILITY_IMMUNITY, {MOVE_TACKLE}, NULL, 0, 1, 0, 0, 0, 0, 1, 0};
        BuildMon(&mons[0], &holder);
        BuildMon(&mons[1], &ally);
        BuildMon(&mons[2], &foe0);
        BuildMon(&mons[3], &ally);
        PrintRequest(4000 + i, mons, 2, BATTLE_FORMAT_SINGLE);
        requests++;
    }
    // Beast Boost, Double (5000..5002).
    for (u32 i = 0; i < 3; i++)
    {
        const u16 move = i == 2 ? MOVE_EARTHQUAKE : MOVE_DAZZLING_GLEAM;
        const struct NativeMon holder = {SPECIES_NIHILEGO, 100, ABILITY_BEAST_BOOST,
                                         {move, MOVE_SWORDS_DANCE, MOVE_MEDITATE}, NULL, 0, 0, 200, 50, 150, 50, 100, 0};
        const struct NativeMon other = {SPECIES_SNORLAX, 100, ABILITY_IMMUNITY, {MOVE_HARDEN}, NULL, 0, 0, 0, 0, 0, 0, 1, 0};
        const struct NativeMon low = {SPECIES_SNORLAX, 100, ABILITY_IMMUNITY, {MOVE_HARDEN}, NULL, 0, 1, 0, 0, 0, 0, 1, 0};
        BuildMon(&mons[0], &holder);
        BuildMon(&mons[1], i == 2 ? &low : &other);
        BuildMon(&mons[2], &other);
        BuildMon(&mons[3], &other);
        BuildMon(&mons[4], &low);
        BuildMon(&mons[5], &low);
        BuildMon(&mons[6], &other);
        BuildMon(&mons[7], &other);
        PrintRequest(5000 + i, mons, 4, BATTLE_FORMAT_DOUBLE);
        requests++;
    }
    // The gate (6000).
    {
        const struct NativeMon holder = {SPECIES_NIHILEGO, 100, ABILITY_BEAST_BOOST, {MOVE_SCRATCH}, NULL, 0, 0, 0, 0, 0, 0, 100, 0};
        const struct NativeMon ally = {SPECIES_SNORLAX, 100, ABILITY_IMMUNITY, {MOVE_TACKLE}, NULL, 0, 0, 0, 0, 0, 0, 1, 0};
        const struct NativeMon foe0 = {SPECIES_SNORLAX, 100, ABILITY_IMMUNITY, {MOVE_TACKLE}, NULL, 0, 1, 0, 0, 0, 0, 1, 0};
        const struct NativeMon foe1 = {SPECIES_SNORLAX, 100, ABILITY_IMMUNITY, {MOVE_TACKLE, MOVE_SKILL_SWAP}, NULL, 0, 0, 0, 0, 0, 0, 1, 0};
        BuildMon(&mons[0], &holder);
        BuildMon(&mons[1], &ally);
        BuildMon(&mons[2], &foe0);
        BuildMon(&mons[3], &foe1);
        PrintRequest(6000, mons, 2, BATTLE_FORMAT_SINGLE);
        requests++;
    }
    Free(mons);
    Test_MgbaPrintf("E1N_REQUESTS count=%d", requests);
    EXPECT_EQ(requests, 30);
}
