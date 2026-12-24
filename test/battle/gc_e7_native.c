#include "global.h"
#include "test/battle.h"
#include "frontier_gc_battle.h"
#include "malloc.h"

// M4-B1d-b GC Native check (gba-gc-extension docs/b1d-e7-design.md 17): each
// case is a battle of this build (the Expansion result); the same Pokemon,
// built again outside any battle (last test), are exported by the real
// exporter at request V24, generation 3, strict (items and everything). The
// request bytes and the Expansion result are printed;
// gamecube/battle/battle_e7native.c runs those bytes on the GC core and
// compares (tools/e7-native-check.sh). Exporting inside a battle test breaks
// the runner's state, so the two halves are separate tests (as in E1).
//   E7N_EXP id=N built=B state=S gateBy=G version=V
//   E7N_REQ id=N built=B len=L          then E7N_HEX id=N off=O hex=..
//   E7N_CASE id=N kind=dmg slot=S expect=D     first hit of the player's lead (100% roll)
//   E7N_CASE id=N kind=seq plan=PO.PO.. p=pp0,pp1,pp2,pp3,mask,atk,def o=... turns=T
//       each turn: P = the player's action, O = the foe's: a move slot, or F
//       (Fight, the game picks: Struggle). An encored Pokemon still selects
//       its move (the encored one), as in gc_e7_reference.c. After the last
//       turn, for each lead: PP left (0 for an empty slot), the slots it may select
//       (CheckMoveLimitations), Attack and Defense stages. turns is the
//       battle's count of completed turns (gBattleResults.battleTurnCounter):
//       THEN checks it equals the plan's length, and the GC checker refuses a
//       line whose turns differ from its plan (M4-B1e hardening).
//   The timelines (ids 7300 + 10 k + n): Encore and Disable, before and after
//       the target acts, played 1..8 turns, one case per length n; the GC
//       compares each turn's mask, so the limit's first and last turns are
//       compared, not only the final state.
//   E7N_CASE id=N kind=refuse                  the strict GC refuses the battle at the start
// Everyone is Snorlax with Immunity (which the GC runs), 999 HP, level 50.

#define ROLL WITH_RNG(RNG_DAMAGE_MODIFIER, 0)
#define STAGE(mon, stat) ((s32)(mon)->statStages[stat] - DEFAULT_STAT_STAGE)
#define HEX_BYTES 100
#define E7F 0xF  // Fight: the game picks (Struggle)
#define PP(mon, k) ((mon)->moves[k] != MOVE_NONE ? (mon)->pp[k] : 0)

static u32 Selectable(enum BattlerId b)
{
    return ~CheckMoveLimitations(b, 0, MOVE_LIMITATIONS_ALL) & 0xF;
}

// ---------------------------------------------------------------- the cases

struct E7Side
{
    u16 item;
    u16 speed;
    u16 moves[MAX_MON_MOVES];
};
struct E7Seq
{
    u16 id;
    u8 turns;
    struct E7Side player, foe;
    u8 p[8], o[8];  // per turn: a move slot or F
};

static const struct E7Seq sSeq[] = {
    // Choice Band: Scratch locks the slot; Growl is not selectable after it.
    {7100, 2, {ITEM_CHOICE_BAND, 100, {MOVE_SCRATCH, MOVE_GROWL}}, {ITEM_NONE, 1, {MOVE_HARDEN}}, {0, 0}, {0, 0}},
    // Choice Scarf: 50 x 1.5 = 75 outruns 70, Taunt lands first, Harden fails.
    {7101, 1, {ITEM_CHOICE_SCARF, 50, {MOVE_TAUNT, MOVE_SCRATCH}}, {ITEM_NONE, 70, {MOVE_HARDEN, MOVE_TACKLE}}, {0}, {0}},
    // The same without the Scarf: Harden runs before Taunt.
    {7102, 1, {ITEM_NONE, 50, {MOVE_TAUNT, MOVE_SCRATCH}}, {ITEM_NONE, 70, {MOVE_HARDEN, MOVE_TACKLE}}, {0}, {0}},
    // Choice Specs locks a status move too (Growl), Scratch is then not selectable.
    {7103, 2, {ITEM_CHOICE_SPECS, 100, {MOVE_SCRATCH, MOVE_GROWL}}, {ITEM_NONE, 1, {MOVE_HARDEN}}, {1, 1}, {0, 0}},
    // Assault Vest: status moves are never selectable.
    {7104, 1, {ITEM_ASSAULT_VEST, 100, {MOVE_SCRATCH, MOVE_GROWL}}, {ITEM_NONE, 1, {MOVE_HARDEN}}, {0}, {0}},
    // Taunt before the target acts: its Growl fails, then only Struggle (no
    // damaging move), then Growl again once the taunt wears off.
    {7105, 4, {ITEM_NONE, 1, {MOVE_GROWL, MOVE_HARDEN}}, {ITEM_NONE, 100, {MOVE_TAUNT, MOVE_TACKLE}},
     {0, E7F, E7F, 0}, {0, 1, 1, 1}},
    // Taunt after the target acted (4 turns).
    {7106, 5, {ITEM_NONE, 100, {MOVE_SCRATCH, MOVE_GROWL}}, {ITEM_NONE, 1, {MOVE_TAUNT, MOVE_TACKLE}},
     {0, 0, 0, 0, 0}, {0, 1, 1, 1, 1}},
    // Encore before the target acts: its Tackle is replaced by Harden.
    {7107, 3, {ITEM_NONE, 100, {MOVE_ENCORE, MOVE_SCRATCH}}, {ITEM_NONE, 1, {MOVE_HARDEN, MOVE_TACKLE}},
     {1, 0, 1}, {0, 1, 0}},
    // Encore after the target acted.
    {7108, 4, {ITEM_NONE, 1, {MOVE_ENCORE, MOVE_SCRATCH}}, {ITEM_NONE, 100, {MOVE_HARDEN, MOVE_TACKLE}},
     {1, 0, 1, 1}, {0, 0, 0, 0}},
    // Disable: the last move (Harden) cannot be selected; Tackle runs.
    {7109, 4, {ITEM_NONE, 100, {MOVE_DISABLE, MOVE_SCRATCH}}, {ITEM_NONE, 1, {MOVE_HARDEN, MOVE_TACKLE}},
     {1, 0, 1, 1}, {0, 1, 1, 1}},
    // Disable before the target acts: the Harden it chose fails (no PP paid).
    {7110, 2, {ITEM_NONE, 100, {MOVE_DISABLE, MOVE_SCRATCH}}, {ITEM_NONE, 1, {MOVE_HARDEN, MOVE_TACKLE}},
     {1, 0}, {0, 0}},
    // Torment: the last move cannot be selected twice in a row.
    {7111, 3, {ITEM_NONE, 100, {MOVE_TORMENT, MOVE_SCRATCH}}, {ITEM_NONE, 1, {MOVE_HARDEN, MOVE_TACKLE}},
     {0, 1, 1}, {0, 1, 0}},
    // Torment on a Pokemon with one move: Struggle.
    {7112, 2, {ITEM_NONE, 100, {MOVE_TORMENT, MOVE_SCRATCH}}, {ITEM_NONE, 1, {MOVE_HARDEN}}, {0, 1}, {0, E7F}},
    // Choice lock on Growl, then taunted: Struggle.
    {7113, 2, {ITEM_CHOICE_BAND, 100, {MOVE_GROWL, MOVE_SCRATCH}}, {ITEM_NONE, 1, {MOVE_TAUNT, MOVE_TACKLE}},
     {0, E7F}, {0, 1}},
    // Encore on a Choice-locked Pokemon (the lock and the encore name the same move).
    {7114, 3, {ITEM_CHOICE_SCARF, 1, {MOVE_SCRATCH, MOVE_HARDEN}}, {ITEM_NONE, 100, {MOVE_ENCORE, MOVE_TACKLE}},
     {1, 1, 1}, {1, 0, 1}},
    // Assault Vest beside Disable: Scratch disabled, Growl blocked by the vest: Struggle.
    {7115, 2, {ITEM_ASSAULT_VEST, 100, {MOVE_SCRATCH, MOVE_GROWL}}, {ITEM_NONE, 1, {MOVE_TACKLE, MOVE_DISABLE}},
     {0, E7F}, {1, 0}},
};

// Encore and Disable timelines: the same plan, cut after each turn n (one
// case, one request per n). The target always picks a move that stays legal
// (Harden while it may be encored, Tackle once Harden may be disabled), so
// the plan never depends on the turn the limit ends.
#define TIMELINE_TURNS 8
static const struct E7Seq sTimeline[] = {
    // Encore before the target acts (the user is faster): turn 2.
    {7300, TIMELINE_TURNS, {ITEM_NONE, 100, {MOVE_ENCORE, MOVE_SCRATCH}}, {ITEM_NONE, 1, {MOVE_HARDEN, MOVE_TACKLE}},
     {1, 0, 1, 1, 1, 1, 1, 1}, {0, 0, 0, 0, 0, 0, 0, 0}},
    // Encore after the target acted (the user is slower): turn 2.
    {7310, TIMELINE_TURNS, {ITEM_NONE, 1, {MOVE_ENCORE, MOVE_SCRATCH}}, {ITEM_NONE, 100, {MOVE_HARDEN, MOVE_TACKLE}},
     {1, 0, 1, 1, 1, 1, 1, 1}, {0, 0, 0, 0, 0, 0, 0, 0}},
    // Disable before the target acts: turn 2 (the target picked Tackle).
    {7320, TIMELINE_TURNS, {ITEM_NONE, 100, {MOVE_DISABLE, MOVE_SCRATCH}}, {ITEM_NONE, 1, {MOVE_HARDEN, MOVE_TACKLE}},
     {1, 0, 1, 1, 1, 1, 1, 1}, {0, 1, 1, 1, 1, 1, 1, 1}},
    // Disable after the target acted: turn 2.
    {7330, TIMELINE_TURNS, {ITEM_NONE, 1, {MOVE_DISABLE, MOVE_SCRATCH}}, {ITEM_NONE, 100, {MOVE_HARDEN, MOVE_TACKLE}},
     {1, 0, 1, 1, 1, 1, 1, 1}, {0, 0, 1, 1, 1, 1, 1, 1}},
};

#define ACT(battler, moves, action)          \
    do {                                      \
        if ((action) == E7F)                    \
            FORCED_MOVE(battler);             \
        else                                  \
            MOVE(battler, (moves)[(action)]); \
    } while (0)

static void PrintSeq(u32 id, const struct E7Seq *s, u32 turns, const struct BattlePokemon *player,
                     const struct BattlePokemon *opponent)
{
    char plan[3 * ARRAY_COUNT(s->p) + 1];
    u32 n = 0;
    for (u32 t = 0; t < turns; t++)
    {
        if (t)
            plan[n++] = '.';
        plan[n++] = s->p[t] == E7F ? 'F' : '0' + s->p[t];
        plan[n++] = s->o[t] == E7F ? 'F' : '0' + s->o[t];
    }
    plan[n] = '\0';
    Test_MgbaPrintf("E7N_CASE id=%d kind=seq plan=%s p=%d,%d,%d,%d,%d,%d,%d o=%d,%d,%d,%d,%d,%d,%d turns=%d", id, plan,
                    PP(player, 0), PP(player, 1), PP(player, 2), PP(player, 3), Selectable(B_BATTLER_0),
                    STAGE(player, STAT_ATK), STAGE(player, STAT_DEF), PP(opponent, 0), PP(opponent, 1),
                    PP(opponent, 2), PP(opponent, 3), Selectable(B_BATTLER_1), STAGE(opponent, STAT_ATK),
                    STAGE(opponent, STAT_DEF), gBattleResults.battleTurnCounter);
}

SINGLE_BATTLE_TEST("GC E7 native: action limits")
{
    u32 c = 0;
    for (u32 k = 0; k < ARRAY_COUNT(sSeq); k++)
        PARAMETRIZE { c = k; }
    const struct E7Seq *s = &sSeq[c];
    GIVEN {
        PLAYER(SPECIES_SNORLAX) { Ability(ABILITY_IMMUNITY); Level(50); MaxHP(999); HP(999); Item(s->player.item);
                                  Speed(s->player.speed); Moves(s->player.moves[0], s->player.moves[1],
                                  s->player.moves[2], s->player.moves[3]); }
        OPPONENT(SPECIES_SNORLAX) { Ability(ABILITY_IMMUNITY); Level(50); MaxHP(999); HP(999); Item(s->foe.item);
                                    Speed(s->foe.speed); Moves(s->foe.moves[0], s->foe.moves[1], s->foe.moves[2],
                                    s->foe.moves[3]); }
    } WHEN {
        for (u32 t = 0; t < s->turns; t++)
            TURN { ACT(player, s->player.moves, s->p[t]); ACT(opponent, s->foe.moves, s->o[t]); }
    } THEN {
        EXPECT_EQ(gBattleResults.battleTurnCounter, s->turns);
        PrintSeq(s->id, s, s->turns, player, opponent);
    }
}

SINGLE_BATTLE_TEST("GC E7 native: Encore and Disable timelines")
{
    u32 c = 0, turns = 0;
    for (u32 k = 0; k < ARRAY_COUNT(sTimeline); k++)
        for (u32 n = 1; n <= sTimeline[k].turns; n++)
            PARAMETRIZE { c = k; turns = n; }
    const struct E7Seq *s = &sTimeline[c];
    GIVEN {
        PLAYER(SPECIES_SNORLAX) { Ability(ABILITY_IMMUNITY); Level(50); MaxHP(999); HP(999); Item(s->player.item);
                                  Speed(s->player.speed); Moves(s->player.moves[0], s->player.moves[1],
                                  s->player.moves[2], s->player.moves[3]); }
        OPPONENT(SPECIES_SNORLAX) { Ability(ABILITY_IMMUNITY); Level(50); MaxHP(999); HP(999); Item(s->foe.item);
                                    Speed(s->foe.speed); Moves(s->foe.moves[0], s->foe.moves[1], s->foe.moves[2],
                                    s->foe.moves[3]); }
    } WHEN {
        for (u32 t = 0; t < turns; t++)
            TURN { ACT(player, s->player.moves, s->p[t]); ACT(opponent, s->foe.moves, s->o[t]); }
    } THEN {
        EXPECT_EQ(gBattleResults.battleTurnCounter, turns);
        PrintSeq(s->id + turns, s, turns, player, opponent);
    }
}

// The damage items: Choice Band, Choice Specs, the foe's Assault Vest.
struct E7Dmg
{
    u16 id, move, item, foeItem;
};
static const struct E7Dmg sDmg[] = {
    {7000, MOVE_SCRATCH, ITEM_CHOICE_BAND, ITEM_NONE},
    {7001, MOVE_EMBER, ITEM_CHOICE_SPECS, ITEM_NONE},
    {7002, MOVE_EMBER, ITEM_NONE, ITEM_ASSAULT_VEST},
    {7003, MOVE_SCRATCH, ITEM_NONE, ITEM_ASSAULT_VEST},
    {7004, MOVE_SCRATCH, ITEM_CHOICE_SCARF, ITEM_NONE},
    {7005, MOVE_EMBER, ITEM_CHOICE_BAND, ITEM_NONE},
    {7006, MOVE_SCRATCH, ITEM_CHOICE_SPECS, ITEM_NONE},
};

SINGLE_BATTLE_TEST("GC E7 native: damage items", s16 damage)
{
    u32 c = 0;
    for (u32 k = 0; k < ARRAY_COUNT(sDmg); k++)
        PARAMETRIZE { c = k; }
    GIVEN {
        PLAYER(SPECIES_SNORLAX) { Ability(ABILITY_IMMUNITY); Level(50); Item(sDmg[c].item); Attack(100); SpAttack(100);
                                  Speed(100); Moves(sDmg[c].move); }
        OPPONENT(SPECIES_SNORLAX) { Ability(ABILITY_IMMUNITY); Level(50); Item(sDmg[c].foeItem); Defense(100);
                                    SpDefense(100); MaxHP(999); HP(999); Speed(1); Moves(MOVE_TACKLE); }
    } WHEN {
        // The foe's move is named: an unnamed one is Celebrate, which an
        // Assault Vest holder cannot select.
        TURN { MOVE(player, sDmg[c].move, ROLL, criticalHit: FALSE); MOVE(opponent, MOVE_TACKLE); }
    } SCENE {
        HP_BAR(opponent, captureDamage: &results[i].damage);
    } THEN {
        Test_MgbaPrintf("E7N_CASE id=%d kind=dmg slot=0 expect=%d", sDmg[c].id, results[i].damage);
    }
}

// ------------------------------------------------- the requests (no battle)

static void PrintRequest(u32 id, struct Pokemon *mons, u8 count, u8 format)
{
    struct FrontierGcExportResult r;
    const struct FrontierGcExportTest t = {
        .roster = BATTLE_APP_VERSION_ACTION_LIMITS, .format = format, .count = count, .strictItems = TRUE,
        .strictAll = TRUE, .mons = mons,
    };
    FrontierGcBattle_TestSetExportGeneration(FGC_EXPORT_GENERATION_E7);
    FrontierGcBattle_TestExport(&t, &r);
    FrontierGcBattle_TestSetExportGeneration(0);
    Test_MgbaPrintf("E7N_EXP id=%d built=%d state=%d gateBy=%d version=%d", id, r.built, r.e7State, r.e7GateBy,
                    r.request != NULL ? r.request->version : 0);
    if (!r.built || r.request == NULL)
    {
        Test_MgbaPrintf("E7N_REQ id=%d built=0 len=0", id);
        if (r.refusal != NULL)
            Test_MgbaPrintf("E7N_REFUSAL id=%d %S", id, r.refusal);
    }
    else
    {
        const u32 capacity = BATTLE_REQUEST_MAX_BYTES(PARTY_SIZE, NUMBER_OF_MON_TYPES);
        u8 *bytes = AllocZeroed(capacity);
        char *hex = AllocZeroed(2 * HEX_BYTES + 1);
        const u32 length = battle_request_encode(r.request, bytes, capacity);
        Test_MgbaPrintf("E7N_REQ id=%d built=1 len=%d", id, length);
        for (u32 off = 0; off < length; off += HEX_BYTES)
        {
            u32 n = 0;
            for (u32 j = off; j < length && j < off + HEX_BYTES; j++)
            {
                hex[n++] = "0123456789abcdef"[bytes[j] >> 4];
                hex[n++] = "0123456789abcdef"[bytes[j] & 15];
            }
            hex[n] = '\0';
            Test_MgbaPrintf("E7N_HEX id=%d off=%d hex=%s", id, off, hex);
        }
        Free(hex);
        Free(bytes);
    }
    TRY_FREE_AND_SET_NULL(r.request);
}

// Snorlax with Immunity as the battles above set it up (stats 0: as calculated).
static void BuildMon(struct Pokemon *mon, u16 item, const u16 *moves, u16 hp, u16 atk, u16 def, u16 spa, u16 spd,
                     u16 spe)
{
    u8 num = 0;
    u32 v;
    CreateMonWithIVs(mon, SPECIES_SNORLAX, 50, 0x4D0000 + SPECIES_SNORLAX, OTID_STRUCT_PLAYER_ID, 31);
    for (u32 k = 0; k < NUM_ABILITY_SLOTS; k++)
        if (gSpeciesInfo[SPECIES_SNORLAX].abilities[k] == ABILITY_IMMUNITY)
        {
            num = k;
            break;
        }
    SetMonData(mon, MON_DATA_ABILITY_NUM, &num);
    SetMonData(mon, MON_DATA_HELD_ITEM, &item);
    for (u32 m = 0; m < MAX_MON_MOVES; m++)
        SetMonMoveSlot(mon, moves[m], m);
#define SET(x, data) if (x) { v = x; SetMonData(mon, data, &v); }
    SET(hp, MON_DATA_MAX_HP)
    SET(atk, MON_DATA_ATK)
    SET(def, MON_DATA_DEF)
    SET(spa, MON_DATA_SPATK)
    SET(spd, MON_DATA_SPDEF)
    SET(spe, MON_DATA_SPEED)
#undef SET
    v = GetMonData(mon, MON_DATA_MAX_HP);
    SetMonData(mon, MON_DATA_HP, &v);
}

TEST("GC E7 native: the requests of the cases")
{
    struct Pokemon *mons = AllocZeroed(6 * sizeof(struct Pokemon));
    u32 requests = 0;

    for (u32 i = 0; i < ARRAY_COUNT(sSeq); i++)
    {
        BuildMon(&mons[0], sSeq[i].player.item, sSeq[i].player.moves, 999, 0, 0, 0, 0, sSeq[i].player.speed);
        BuildMon(&mons[1], sSeq[i].foe.item, sSeq[i].foe.moves, 999, 0, 0, 0, 0, sSeq[i].foe.speed);
        PrintRequest(sSeq[i].id, mons, 1, BATTLE_FORMAT_SINGLE);
        requests++;
    }
    for (u32 i = 0; i < ARRAY_COUNT(sTimeline); i++)
        for (u32 n = 1; n <= sTimeline[i].turns; n++)
        {
            BuildMon(&mons[0], sTimeline[i].player.item, sTimeline[i].player.moves, 999, 0, 0, 0, 0,
                     sTimeline[i].player.speed);
            BuildMon(&mons[1], sTimeline[i].foe.item, sTimeline[i].foe.moves, 999, 0, 0, 0, 0, sTimeline[i].foe.speed);
            PrintRequest(sTimeline[i].id + n, mons, 1, BATTLE_FORMAT_SINGLE);
            requests++;
        }
    for (u32 i = 0; i < ARRAY_COUNT(sDmg); i++)
    {
        const u16 user[MAX_MON_MOVES] = {sDmg[i].move};
        const u16 foe[MAX_MON_MOVES] = {MOVE_TACKLE};  // not a status move: the Vest holder may use it
        BuildMon(&mons[0], sDmg[i].item, user, 0, 100, 0, 100, 0, 100);
        BuildMon(&mons[1], sDmg[i].foeItem, foe, 999, 0, 100, 0, 100, 1);
        PrintRequest(sDmg[i].id, mons, 1, BATTLE_FORMAT_SINGLE);
        requests++;
    }
    // The gate: Oblivious (no Taunt) beside a Taunt user. The exporter sends
    // generation 2 (Taunt unsupported); the strict GC refuses the battle.
    {
        const u16 taunt[MAX_MON_MOVES] = {MOVE_TAUNT, MOVE_SCRATCH};
        const u16 tackle[MAX_MON_MOVES] = {MOVE_TACKLE};
        u8 num = 0;
        BuildMon(&mons[0], ITEM_NONE, taunt, 999, 0, 0, 0, 0, 100);
        CreateMonWithIVs(&mons[1], SPECIES_SLOWPOKE, 50, 0x4D0000 + SPECIES_SLOWPOKE, OTID_STRUCT_PLAYER_ID, 31);
        for (u32 k = 0; k < NUM_ABILITY_SLOTS; k++)
            if (gSpeciesInfo[SPECIES_SLOWPOKE].abilities[k] == ABILITY_OBLIVIOUS)
                num = k;
        SetMonData(&mons[1], MON_DATA_ABILITY_NUM, &num);
        for (u32 m = 0; m < MAX_MON_MOVES; m++)
            SetMonMoveSlot(&mons[1], tackle[m], m);
        EXPECT_EQ(GetMonAbility(&mons[1]), ABILITY_OBLIVIOUS);
        PrintRequest(7900, mons, 1, BATTLE_FORMAT_SINGLE);
        Test_MgbaPrintf("E7N_CASE id=%d kind=refuse", 7900);
        requests++;
    }
    // Rotation: E7 is never sent (design 5.3, option A); the strict GC refuses.
    {
        const u16 taunt[MAX_MON_MOVES] = {MOVE_TAUNT, MOVE_SCRATCH};
        const u16 tackle[MAX_MON_MOVES] = {MOVE_TACKLE};
        for (u32 k = 0; k < 6; k++)
            BuildMon(&mons[k], ITEM_NONE, k == 0 ? taunt : tackle, 999, 0, 0, 0, 0, k < 3 ? 100 : 1);
        PrintRequest(7901, mons, 3, BATTLE_FORMAT_ROTATION);
        Test_MgbaPrintf("E7N_CASE id=%d kind=refuse", 7901);
        requests++;
    }
    Test_MgbaPrintf("E7N_REQUESTS count=%d", requests);
    EXPECT_EQ(requests, ARRAY_COUNT(sSeq) + ARRAY_COUNT(sTimeline) * TIMELINE_TURNS + ARRAY_COUNT(sDmg) + 2);
    Free(mons);
}
