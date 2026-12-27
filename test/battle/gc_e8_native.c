#include "global.h"
#include "test/battle.h"
#include "battle_frontier.h"
#include "frontier_gc_battle.h"
#include "malloc.h"
#include "constants/battle_frontier_mons.h"

// M4-B1i GC Native check (gba-gc-extension docs/b1i-e8-first-half.md 7): each
// plan below is played by this build (the Expansion result), cut after every
// turn n; the same Pokemon, built again outside any battle, are exported by
// the real exporter at request V26, generation 4, strict (items and
// everything). gamecube/battle/battle_e8native.c runs the printed request
// bytes on the GC core and compares the state after every turn
// (tools/e8-native-check.sh). Exporting inside a battle test breaks the
// runner's state, so the two halves are separate tests (as in E1 and E7).
//   E8N_EXP id=P built=B state=S gateBy=G version=V
//   E8N_REQ id=P built=B len=L          then E8N_HEX id=P off=O hex=..
//   E8N_CASE id=P+n kind=play req=P turns=T end=E want=n plan=aaaaaaaarrrr. ..
//       per turn: the action of battlers 0..3 (two hex digits: 80 + party index
//       = switch, ff = none, else move slot + 10 x (target battler + 1), 0: the
//       move's own target), then who replaces each battler that faints (one
//       digit, 0 = nobody). T is gBattleResults.battleTurnCounter, E whether
//       the plan ends the battle.
//   E8N_MON id=P+n side=S slot=I hp= status= item= pp=a,b,c,d
//   E8N_POS id=P+n b=B slot=I atk= def= seed= wish= type=a,b
//       slot: the party index on the field (-1: nobody, or fainted); seed: the
//       battler that regains the drain + 1; wish: the turn ends left.
//   E8N_CASE id=P kind=refuse req=P     the strict GC refuses the battle at the start
//   E8N_SETREQ set=N format=F           request id 10000 + N (Double: 20000 + N) is of newly strict sets
// Nothing here depends on a random number except Leech Seed's accuracy (it
// always lands here, as every move does in a battle test; the checker takes
// the first GC seed without a miss): attacks either do not reach their target
// or knock it out (Attack 300 against Defense 1: Expansion keeps a hit's damage
// in an s16, so a bigger one would wrap around).

#define HEX_BYTES 100
#define PLAN_TURNS 8
#define MAX_PARTY 4
#define NO 0xFF
#define SW(i) (0x80 | (i))
#define AT(slot, battler) ((slot) | (((battler) + 1) << 4))

struct E8Mon
{
    u16 species, ability, item;
    u16 hp, maxHp, attack, defense, speed;
    u16 status;
    u16 moves[MAX_MON_MOVES];
};
struct E8Plan
{
    u16 id;
    u8 format, count, turns;            // count: Pokemon on each side
    struct E8Mon mons[2 * MAX_PARTY];   // the player's, then the foe's
    u8 acts[PLAN_TURNS][MAX_BATTLERS_COUNT];
    u8 send[PLAN_TURNS][MAX_BATTLERS_COUNT];
};

static const struct E8Plan sPlans[] = {
    // Roost: heals and grounds the user (KO), Flying again on the other turns; the replacement goes on.
    {7000, BATTLE_FORMAT_SINGLE, 2, 4,
     {
         {SPECIES_SKARMORY, ABILITY_KEEN_EYE, ITEM_NONE, 100, 400, 100, 1, 100, STATUS1_NONE, {MOVE_ROOST, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 400, 400, 300, 100, 10, STATUS1_NONE, {MOVE_EARTHQUAKE, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 1, NO, NO}, {1, 0, NO, NO}, {0, 0, NO, NO}, {0, 1, NO, NO}},
     {{0, 0, 0, 0}, {0, 0, 0, 0}, {1, 0, 0, 0}, {0, 0, 0, 0}}},
    // Roost after a faster Earthquake: still Flying when it is aimed at.
    {7010, BATTLE_FORMAT_SINGLE, 1, 3,
     {
         {SPECIES_SKARMORY, ABILITY_KEEN_EYE, ITEM_NONE, 100, 401, 100, 1, 10, STATUS1_NONE, {MOVE_ROOST, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 400, 400, 300, 100, 100, STATUS1_NONE, {MOVE_EARTHQUAKE, MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {0, 0, NO, NO}, {0, 0, NO, NO}},
     {{0}}},
    // Roost of a Levitate user that is not Flying.
    {7020, BATTLE_FORMAT_SINGLE, 1, 3,
     {
         {SPECIES_LATIAS, ABILITY_LEVITATE, ITEM_NONE, 1, 301, 100, 1, 100, STATUS1_NONE, {MOVE_ROOST, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 400, 400, 300, 100, 10, STATUS1_NONE, {MOVE_EARTHQUAKE, MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {0, 0, NO, NO}, {0, 0, NO, NO}},
     {{0}}},
    // Roost at full HP fails and keeps the Flying type.
    {7030, BATTLE_FORMAT_SINGLE, 1, 2,
     {
         {SPECIES_SKARMORY, ABILITY_KEEN_EYE, ITEM_NONE, 400, 400, 100, 1, 100, STATUS1_NONE, {MOVE_ROOST, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 400, 400, 300, 100, 10, STATUS1_NONE, {MOVE_EARTHQUAKE, MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {0, 0, NO, NO}},
     {{0}}},
    // Roost on Grassy Terrain: healed at the end of that turn only.
    {7040, BATTLE_FORMAT_SINGLE, 1, 4,
     {
         {SPECIES_SKARMORY, ABILITY_KEEN_EYE, ITEM_NONE, 10, 400, 100, 100, 100, STATUS1_NONE, {MOVE_ROOST, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 400, 100, 100, 10, STATUS1_NONE, {MOVE_GRASSY_TERRAIN, MOVE_HARDEN}},
     },
     {{1, 0, NO, NO}, {0, 1, NO, NO}, {1, 1, NO, NO}, {0, 1, NO, NO}},
     {{0}}},
    // Roost, then a switch: the type does not leave with the Pokemon.
    {7050, BATTLE_FORMAT_SINGLE, 2, 4,
     {
         {SPECIES_SKARMORY, ABILITY_KEEN_EYE, ITEM_NONE, 10, 400, 100, 1, 100, STATUS1_NONE, {MOVE_ROOST, MOVE_HARDEN}},
         {SPECIES_PIDGEOT, ABILITY_KEEN_EYE, ITEM_NONE, 200, 400, 100, 1, 50, STATUS1_NONE, {MOVE_ROOST, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 400, 400, 300, 100, 10, STATUS1_NONE, {MOVE_EARTHQUAKE, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 1, NO, NO}, {SW(1), 0, NO, NO}, {SW(0), 0, NO, NO}, {1, 0, NO, NO}},
     {{0}}},
    // Roost in Double: Earthquake KOs the grounded user, the others are safe.
    {7060, BATTLE_FORMAT_DOUBLE, 3, 3,
     {
         {SPECIES_SKARMORY, ABILITY_KEEN_EYE, ITEM_NONE, 100, 400, 100, 1, 100, STATUS1_NONE, {MOVE_ROOST, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 400, 100, 100, 90, STATUS1_NONE, {MOVE_PROTECT, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 400, 400, 300, 100, 10, STATUS1_NONE, {MOVE_EARTHQUAKE, MOVE_HARDEN}},
         {SPECIES_LATIAS, ABILITY_LEVITATE, ITEM_NONE, 400, 400, 100, 100, 20, STATUS1_NONE, {MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 1, 1, 0}, {0, 0, 0, 0}, {0, 1, 1, 0}},
     {{0, 0, 0, 0}, {2, 0, 0, 0}, {0, 0, 0, 0}}},
    // Wish: heals at the end of the next turn, once; works again.
    {7070, BATTLE_FORMAT_SINGLE, 1, 5,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 401, 100, 100, 100, STATUS1_NONE, {MOVE_WISH, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {1, 0, NO, NO}, {1, 0, NO, NO}, {0, 0, NO, NO}, {1, 0, NO, NO}},
     {{0}}},
    // Wish: the replacement gets half of the user's max HP.
    {7080, BATTLE_FORMAT_SINGLE, 2, 3,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 401, 100, 100, 100, STATUS1_NONE, {MOVE_WISH, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 900, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {SW(1), 0, NO, NO}, {SW(0), 0, NO, NO}},
     {{0}}},
    // Wish: fails while one is pending.
    {7090, BATTLE_FORMAT_SINGLE, 1, 4,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 10, 999, 100, 100, 100, STATUS1_NONE, {MOVE_WISH, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {0, 0, NO, NO}, {0, 0, NO, NO}, {1, 0, NO, NO}},
     {{0}}},
    // Wish: the user faints, whoever replaces it is healed.
    {7100, BATTLE_FORMAT_SINGLE, 2, 3,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 50, 400, 100, 1, 100, STATUS1_NONE, {MOVE_WISH, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 20, 300, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 400, 400, 300, 100, 10, STATUS1_NONE, {MOVE_EARTHQUAKE, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {0, 1, NO, NO}, {0, 1, NO, NO}},
     {{1, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}}},
    // Wish: lost when the position is empty at the time.
    {7110, BATTLE_FORMAT_SINGLE, 2, 3,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 50, 400, 100, 1, 100, STATUS1_NONE, {MOVE_WISH, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 20, 300, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 400, 400, 300, 100, 10, STATUS1_NONE, {MOVE_EARTHQUAKE, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 1, NO, NO}, {1, 0, NO, NO}, {0, 1, NO, NO}},
     {{0, 0, 0, 0}, {1, 0, 0, 0}, {0, 0, 0, 0}}},
    // Wish: used up at full HP; both sides wish; the heal is capped.
    {7120, BATTLE_FORMAT_SINGLE, 1, 4,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 400, 400, 100, 100, 100, STATUS1_NONE, {MOVE_WISH, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 350, 400, 100, 100, 10, STATUS1_NONE, {MOVE_WISH, MOVE_HARDEN}},
     },
     {{0, 1, NO, NO}, {1, 0, NO, NO}, {1, 1, NO, NO}, {1, 1, NO, NO}},
     {{0}}},
    // Wish: after the sandstorm, before Leftovers and poison.
    {7130, BATTLE_FORMAT_SINGLE, 1, 3,
     {
         {SPECIES_PIDGEOT, ABILITY_KEEN_EYE, ITEM_LEFTOVERS, 31, 160, 100, 100, 100, STATUS1_POISON, {MOVE_WISH, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 400, 400, 100, 100, 10, STATUS1_NONE, {MOVE_SANDSTORM, MOVE_HARDEN}},
     },
     {{0, 1, NO, NO}, {1, 0, NO, NO}, {1, 1, NO, NO}},
     {{0}}},
    // Wish in Double: each position its own; one position switched.
    {7140, BATTLE_FORMAT_DOUBLE, 3, 3,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 400, 100, 100, 40, STATUS1_NONE, {MOVE_WISH, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 300, 100, 100, 90, STATUS1_NONE, {MOVE_WISH, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 1, 500, 100, 100, 30, STATUS1_NONE, {MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 10, 200, 100, 100, 60, STATUS1_NONE, {MOVE_WISH, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 0, 0, 0}, {SW(2), 1, 1, 0}, {0, 1, 1, 0}},
     {{0}}},
    // Wish in Double: every switch of one turn, then the heals.
    {7150, BATTLE_FORMAT_DOUBLE, 4, 3,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 400, 400, 100, 100, 10, STATUS1_NONE, {MOVE_WISH, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 300, 100, 100, 30, STATUS1_NONE, {MOVE_WISH, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 1, 500, 100, 100, 12, STATUS1_NONE, {MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 2, 500, 100, 100, 11, STATUS1_NONE, {MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 400, 400, 100, 100, 20, STATUS1_NONE, {MOVE_WISH, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 400, 400, 100, 100, 40, STATUS1_NONE, {MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 3, 300, 100, 100, 14, STATUS1_NONE, {MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 400, 400, 100, 100, 13, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 0, 1, 0}, {SW(2), SW(2), SW(3), 0}, {0, 0, 0, 0}},
     {{0}}},
    // Pain Split: 300/400 and 100/400.
    {7160, BATTLE_FORMAT_SINGLE, 1, 2,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 400, 100, 100, 100, STATUS1_NONE, {MOVE_PAIN_SPLIT, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 400, 100, 100, 10, STATUS1_NONE, {MOVE_PAIN_SPLIT, MOVE_HARDEN}},
     },
     {{0, 1, NO, NO}, {1, 0, NO, NO}},
     {{0}}},
    // Pain Split: 100/400 and 300/400.
    {7170, BATTLE_FORMAT_SINGLE, 1, 2,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 400, 100, 100, 100, STATUS1_NONE, {MOVE_PAIN_SPLIT, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 400, 100, 100, 10, STATUS1_NONE, {MOVE_PAIN_SPLIT, MOVE_HARDEN}},
     },
     {{0, 1, NO, NO}, {1, 0, NO, NO}},
     {{0}}},
    // Pain Split: 200/400 and 201/400.
    {7180, BATTLE_FORMAT_SINGLE, 1, 2,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 200, 400, 100, 100, 100, STATUS1_NONE, {MOVE_PAIN_SPLIT, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 201, 400, 100, 100, 10, STATUS1_NONE, {MOVE_PAIN_SPLIT, MOVE_HARDEN}},
     },
     {{0, 1, NO, NO}, {1, 0, NO, NO}},
     {{0}}},
    // Pain Split: 1/400 and 1/400.
    {7190, BATTLE_FORMAT_SINGLE, 1, 2,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 1, 400, 100, 100, 100, STATUS1_NONE, {MOVE_PAIN_SPLIT, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 1, 400, 100, 100, 10, STATUS1_NONE, {MOVE_PAIN_SPLIT, MOVE_HARDEN}},
     },
     {{0, 1, NO, NO}, {1, 0, NO, NO}},
     {{0}}},
    // Pain Split: 1/400 and 2/400.
    {7200, BATTLE_FORMAT_SINGLE, 1, 2,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 1, 400, 100, 100, 100, STATUS1_NONE, {MOVE_PAIN_SPLIT, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 2, 400, 100, 100, 10, STATUS1_NONE, {MOVE_PAIN_SPLIT, MOVE_HARDEN}},
     },
     {{0, 1, NO, NO}, {1, 0, NO, NO}},
     {{0}}},
    // Pain Split: 20/100 and 600/700.
    {7210, BATTLE_FORMAT_SINGLE, 1, 2,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 20, 100, 100, 100, 100, STATUS1_NONE, {MOVE_PAIN_SPLIT, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 600, 700, 100, 100, 10, STATUS1_NONE, {MOVE_PAIN_SPLIT, MOVE_HARDEN}},
     },
     {{0, 1, NO, NO}, {1, 0, NO, NO}},
     {{0}}},
    // Pain Split: 600/700 and 20/100.
    {7220, BATTLE_FORMAT_SINGLE, 1, 2,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 600, 700, 100, 100, 100, STATUS1_NONE, {MOVE_PAIN_SPLIT, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 20, 100, 100, 100, 10, STATUS1_NONE, {MOVE_PAIN_SPLIT, MOVE_HARDEN}},
     },
     {{0, 1, NO, NO}, {1, 0, NO, NO}},
     {{0}}},
    // Pain Split: Substitute and Protect stop it, a Ghost type does not.
    {7230, BATTLE_FORMAT_SINGLE, 2, 5,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 50, 400, 100, 100, 10, STATUS1_NONE, {MOVE_PAIN_SPLIT, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 400, 400, 100, 100, 100, STATUS1_NONE, {MOVE_SUBSTITUTE, MOVE_PROTECT, MOVE_HARDEN}},
         {SPECIES_GASTLY, ABILITY_LEVITATE, ITEM_NONE, 300, 500, 100, 100, 90, STATUS1_NONE, {MOVE_PROTECT, MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {0, 1, NO, NO}, {1, SW(1), NO, NO}, {0, 0, NO, NO}, {0, 1, NO, NO}},
     {{0}}},
    // Pain Split: a Sitrus Berry holder brought to half eats it.
    {7240, BATTLE_FORMAT_SINGLE, 1, 2,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 20, 400, 100, 100, 100, STATUS1_NONE, {MOVE_PAIN_SPLIT, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_SITRUS_BERRY, 260, 400, 100, 100, 10, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {0, 0, NO, NO}},
     {{0}}},
    // Pain Split: Life Orb and Rocky Helmet do nothing.
    {7250, BATTLE_FORMAT_SINGLE, 1, 2,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_LIFE_ORB, 20, 400, 100, 100, 100, STATUS1_NONE, {MOVE_PAIN_SPLIT, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_ROCKY_HELMET, 390, 400, 100, 100, 10, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {0, 0, NO, NO}},
     {{0}}},
    // Pain Split: Shell Bell and Leftovers.
    {7260, BATTLE_FORMAT_SINGLE, 1, 2,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_SHELL_BELL, 20, 400, 100, 100, 100, STATUS1_NONE, {MOVE_PAIN_SPLIT, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_LEFTOVERS, 390, 400, 100, 100, 10, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {0, 0, NO, NO}},
     {{0}}},
    // Pain Split in Double: with either foe (the GC never aims it at the ally).
    {7270, BATTLE_FORMAT_DOUBLE, 2, 3,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 10, 400, 100, 100, 100, STATUS1_NONE, {MOVE_PAIN_SPLIT, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 400, 100, 100, 90, STATUS1_NONE, {MOVE_PAIN_SPLIT, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 500, 600, 100, 100, 20, STATUS1_NONE, {MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 77, 600, 100, 100, 10, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{AT(0, 1), 0, 1, 0}, {AT(0, 3), 0, AT(0, 1), 0}, {1, 0, AT(0, 3), 0}},
     {{0}}},
    // Strength Sap: the Attack with its stage, down to -6, then it fails.
    {7280, BATTLE_FORMAT_SINGLE, 1, 8,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 1, 999, 100, 100, 100, STATUS1_NONE, {MOVE_STRENGTH_SAP, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 101, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {0, 0, NO, NO}, {0, 0, NO, NO}, {0, 0, NO, NO}, {0, 0, NO, NO}, {0, 0, NO, NO}, {0, 0, NO, NO}, {0, 0, NO, NO}},
     {{0}}},
    // Strength Sap: raised Attack; the heal is capped.
    {7290, BATTLE_FORMAT_SINGLE, 1, 3,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 700, 100, 100, 10, STATUS1_NONE, {MOVE_STRENGTH_SAP, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 300, 150, 100, 100, STATUS1_NONE, {MOVE_SWORDS_DANCE, MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {0, 0, NO, NO}, {0, 1, NO, NO}},
     {{0}}},
    // Strength Sap: Substitute and Protect stop it.
    {7300, BATTLE_FORMAT_SINGLE, 1, 3,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 700, 100, 100, 10, STATUS1_NONE, {MOVE_STRENGTH_SAP, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 300, 150, 100, 100, STATUS1_NONE, {MOVE_PROTECT, MOVE_SUBSTITUTE, MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {0, 1, NO, NO}, {0, 2, NO, NO}},
     {{0}}},
    // Strength Sap: from full HP the Attack still falls.
    {7310, BATTLE_FORMAT_SINGLE, 1, 2,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 700, 700, 100, 100, 100, STATUS1_NONE, {MOVE_STRENGTH_SAP, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 77, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {0, 0, NO, NO}},
     {{0}}},
    // Strength Sap: heals when Hyper Cutter prevents the drop.
    {7320, BATTLE_FORMAT_SINGLE, 1, 2,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 700, 100, 100, 100, STATUS1_NONE, {MOVE_STRENGTH_SAP, MOVE_HARDEN}},
         {SPECIES_GLIGAR, ABILITY_HYPER_CUTTER, ITEM_NONE, 300, 300, 99, 100, 10, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {0, 0, NO, NO}},
     {{0}}},
    // Strength Sap: not the burn or the Choice Band.
    {7330, BATTLE_FORMAT_SINGLE, 1, 2,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 700, 100, 100, 100, STATUS1_NONE, {MOVE_STRENGTH_SAP, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_CHOICE_BAND, 300, 320, 99, 100, 10, STATUS1_BURN, {MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {0, 0, NO, NO}},
     {{0}}},
    // Strength Sap in Double: either foe.
    {7340, BATTLE_FORMAT_DOUBLE, 2, 3,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 1, 900, 100, 100, 100, STATUS1_NONE, {MOVE_STRENGTH_SAP, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 1, 900, 61, 100, 90, STATUS1_NONE, {MOVE_STRENGTH_SAP, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 500, 600, 88, 100, 20, STATUS1_NONE, {MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 77, 600, 203, 100, 10, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{AT(0, 1), 0, AT(0, 3), 0}, {AT(0, 3), 0, AT(0, 3), 0}, {AT(0, 1), 0, 1, 0}},
     {{0}}},
    // Leech Seed: 1/8 each turn; a second seed fails.
    {7350, BATTLE_FORMAT_SINGLE, 1, 3,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 400, 100, 100, 100, STATUS1_NONE, {MOVE_LEECH_SEED, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 325, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {0, 0, NO, NO}, {1, 0, NO, NO}},
     {{0}}},
    // Leech Seed: not on Grass, Substitute or Protect.
    {7360, BATTLE_FORMAT_SINGLE, 2, 5,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 400, 100, 100, 10, STATUS1_NONE, {MOVE_LEECH_SEED, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
         {SPECIES_VENUSAUR, ABILITY_OVERGROW, ITEM_NONE, 300, 320, 100, 100, 100, STATUS1_NONE, {MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 320, 100, 100, 100, STATUS1_NONE, {MOVE_SUBSTITUTE, MOVE_PROTECT, MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {1, SW(1), NO, NO}, {0, 1, NO, NO}, {0, 0, NO, NO}, {1, 2, NO, NO}},
     {{0}}},
    // Leech Seed: heals whoever stands in the seeder's position.
    {7370, BATTLE_FORMAT_SINGLE, 2, 4,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 400, 100, 100, 100, STATUS1_NONE, {MOVE_LEECH_SEED, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 5, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 320, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {SW(1), 0, NO, NO}, {0, 0, NO, NO}, {SW(0), 0, NO, NO}},
     {{0}}},
    // Leech Seed: leaves with the seeded Pokemon.
    {7380, BATTLE_FORMAT_SINGLE, 2, 5,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 400, 100, 100, 100, STATUS1_NONE, {MOVE_LEECH_SEED, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 320, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 640, 100, 100, 40, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {1, SW(1), NO, NO}, {0, 0, NO, NO}, {1, SW(0), NO, NO}, {1, 0, NO, NO}},
     {{0}}},
    // Leech Seed: pauses while the seeder's position is empty.
    {7390, BATTLE_FORMAT_SINGLE, 2, 3,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 400, 100, 1, 100, STATUS1_NONE, {MOVE_LEECH_SEED, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 5, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 320, 300, 100, 10, STATUS1_NONE, {MOVE_EARTHQUAKE, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 1, NO, NO}, {1, 0, NO, NO}, {0, 1, NO, NO}},
     {{0, 0, 0, 0}, {1, 0, 0, 0}, {0, 0, 0, 0}}},
    // Leech Seed: the seeded Pokemon faints, its replacement is not seeded.
    {7400, BATTLE_FORMAT_SINGLE, 2, 3,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 400, 100, 100, 100, STATUS1_NONE, {MOVE_LEECH_SEED, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 60, 320, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 200, 320, 100, 100, 40, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {1, 0, NO, NO}, {1, 0, NO, NO}},
     {{0, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 0, 0}}},
    // Leech Seed: the drain that ends the battle still heals.
    {7410, BATTLE_FORMAT_SINGLE, 1, 1,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 400, 100, 100, 100, STATUS1_NONE, {MOVE_LEECH_SEED, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 30, 320, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}},
     {{0}}},
    // Leech Seed: a Sitrus Berry holder eats after the drain; rounding.
    {7420, BATTLE_FORMAT_SINGLE, 1, 3,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 395, 400, 100, 100, 100, STATUS1_NONE, {MOVE_LEECH_SEED, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_SITRUS_BERRY, 170, 327, 100, 100, 10, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {1, 0, NO, NO}, {1, 0, NO, NO}},
     {{0}}},
    // Leech Seed: after Leftovers, before poison.
    {7430, BATTLE_FORMAT_SINGLE, 1, 3,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 400, 100, 100, 100, STATUS1_NONE, {MOVE_LEECH_SEED, MOVE_HARDEN}},
         {SPECIES_PIDGEOT, ABILITY_KEEN_EYE, ITEM_LEFTOVERS, 200, 321, 100, 100, 10, STATUS1_POISON, {MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {1, 0, NO, NO}, {1, 0, NO, NO}},
     {{0}}},
    // Leech Seed: beside bad poison; the smallest drain.
    {7440, BATTLE_FORMAT_SINGLE, 2, 6,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 1, 400, 100, 100, 100, STATUS1_NONE, {MOVE_LEECH_SEED, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
         {SPECIES_PIDGEOT, ABILITY_KEEN_EYE, ITEM_NONE, 300, 321, 100, 100, 10, STATUS1_TOXIC_POISON, {MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 9, 15, 100, 100, 40, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {1, 0, NO, NO}, {1, 0, NO, NO}, {1, SW(1), NO, NO}, {0, 0, NO, NO}, {1, 0, NO, NO}},
     {{0}}},
    // Leech Seed in Double: several drains, in the Speed order of the seeded.
    {7450, BATTLE_FORMAT_DOUBLE, 2, 3,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 400, 100, 100, 20, STATUS1_NONE, {MOVE_LEECH_SEED, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 200, 400, 100, 100, 40, STATUS1_NONE, {MOVE_LEECH_SEED, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 320, 100, 100, 30, STATUS1_NONE, {MOVE_LEECH_SEED, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 480, 100, 100, 10, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{AT(0, 1), AT(0, 0), AT(0, 3), 0}, {1, 1, 1, 0}, {1, 1, 1, 0}},
     {{0}}},
    // Leech Seed in Double: seeder and seeded switch in one turn (V25 order).
    {7460, BATTLE_FORMAT_DOUBLE, 3, 4,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 400, 100, 100, 20, STATUS1_NONE, {MOVE_LEECH_SEED, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 200, 400, 100, 100, 40, STATUS1_NONE, {MOVE_LEECH_SEED, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 3, 300, 100, 100, 12, STATUS1_NONE, {MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 320, 100, 100, 30, STATUS1_NONE, {MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 480, 100, 100, 10, STATUS1_NONE, {MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 200, 240, 100, 100, 11, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{AT(0, 1), 0, AT(0, 3), 0}, {SW(2), SW(2), 1, 0}, {0, 0, 1, 0}, {SW(0), 0, AT(0, 1), 0}},
     {{0}}},
    // Leech Seed in Double: nobody left for the seeder's position.
    {7470, BATTLE_FORMAT_DOUBLE, 2, 3,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 400, 100, 1, 100, STATUS1_NONE, {MOVE_LEECH_SEED, MOVE_HARDEN}},
         {SPECIES_SKARMORY, ABILITY_KEEN_EYE, ITEM_NONE, 200, 400, 100, 100, 40, STATUS1_NONE, {MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 320, 300, 100, 10, STATUS1_NONE, {MOVE_EARTHQUAKE, MOVE_HARDEN}},
         {SPECIES_LATIAS, ABILITY_LEVITATE, ITEM_NONE, 300, 480, 100, 100, 20, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{AT(0, 1), 1, 0, 0}, {1, 0, 0, 0}, {NO, 1, 0, 0}},
     {{0}}},
    // Leech Seed, Wish, Pain Split and Strength Sap in one battle.
    {7480, BATTLE_FORMAT_SINGLE, 1, 6,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_LEFTOVERS, 60, 480, 100, 100, 100, STATUS1_NONE, {MOVE_LEECH_SEED, MOVE_WISH, MOVE_PAIN_SPLIT, MOVE_STRENGTH_SAP}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 400, 640, 90, 100, 10, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {1, 0, NO, NO}, {2, 0, NO, NO}, {3, 0, NO, NO}, {1, 0, NO, NO}, {3, 0, NO, NO}},
     {{0}}},
    // Roost while seeded, against a Wish.
    {7490, BATTLE_FORMAT_SINGLE, 1, 5,
     {
         {SPECIES_SKARMORY, ABILITY_KEEN_EYE, ITEM_NONE, 100, 404, 100, 100, 100, STATUS1_NONE, {MOVE_ROOST, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 300, 100, 100, 10, STATUS1_NONE, {MOVE_LEECH_SEED, MOVE_WISH, MOVE_PAIN_SPLIT}},
     },
     {{1, 0, NO, NO}, {0, 1, NO, NO}, {0, 2, NO, NO}, {1, 1, NO, NO}, {1, 2, NO, NO}},
     {{0}}},
    // Encore on Wish.
    {7500, BATTLE_FORMAT_SINGLE, 1, 4,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 401, 100, 100, 100, STATUS1_NONE, {MOVE_WISH, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 300, 100, 100, 10, STATUS1_NONE, {MOVE_ENCORE, MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {0, 1, NO, NO}, {0, 1, NO, NO}, {0, 1, NO, NO}},
     {{0}}},
    // Taunt stops Roost and the seed.
    {7510, BATTLE_FORMAT_SINGLE, 1, 3,
     {
         {SPECIES_SKARMORY, ABILITY_KEEN_EYE, ITEM_NONE, 100, 404, 100, 100, 10, STATUS1_NONE, {MOVE_ROOST, MOVE_EARTHQUAKE, MOVE_LEECH_SEED}},
         {SPECIES_SKARMORY, ABILITY_KEEN_EYE, ITEM_NONE, 300, 300, 100, 100, 100, STATUS1_NONE, {MOVE_TAUNT, MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {1, 1, NO, NO}, {1, 1, NO, NO}},
     {{0}}},
    // Choice Scarf locks Leech Seed; the scarf decides the order.
    {7520, BATTLE_FORMAT_SINGLE, 1, 3,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_CHOICE_SCARF, 100, 400, 100, 100, 60, STATUS1_NONE, {MOVE_LEECH_SEED, MOVE_WISH}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 320, 100, 100, 80, STATUS1_NONE, {MOVE_SUBSTITUTE, MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {0, 1, NO, NO}, {0, 1, NO, NO}},
     {{0}}},
};

static void SetUpMon(const struct E8Mon *m)
{
    Ability(m->ability);
    Level(50);
    MaxHP(m->maxHp);
    HP(m->hp);
    Attack(m->attack);
    Defense(m->defense);
    Speed(m->speed);
    Item(m->item);
    if (m->status)
        Status1(m->status);
    Moves(m->moves[0], m->moves[1], m->moves[2], m->moves[3]);
}

// One turn of the plan. party: who stands at each battler (updated here).
static void PlanTurn(const struct E8Plan *s, u32 t, u8 *party)
{
    const u32 battlers = s->format == BATTLE_FORMAT_DOUBLE ? 4 : 2;
    for (u32 b = 0; b < battlers; b++)
    {
        const u32 act = s->acts[t][b];
        const struct E8Mon *m = &s->mons[(b & 1) * s->count + party[b]];
        if (act == NO)
            continue;
        if (act & 0x80)
        {
            party[b] = act & 0xF;
            SWITCH(&gBattleMons[b], party[b]);
        }
        else if (act >> 4)
        {
            MOVE(&gBattleMons[b], m->moves[act & 0xF], target: &gBattleMons[(act >> 4) - 1]);
        }
        else
        {
            MOVE(&gBattleMons[b], m->moves[act]);
        }
    }
    for (u32 b = 0; b < battlers; b++)
        if (s->send[t][b])
        {
            party[b] = s->send[t][b];
            SEND_OUT(&gBattleMons[b], party[b]);
        }
}

// 0 for a slot the plan leaves empty (the test runner may put a Celebrate of
// its own there, for a battler without a command).
static u32 MovePP(struct Pokemon *mon, const struct E8Mon *planned, u32 slot)
{
    return planned->moves[slot] == MOVE_NONE ? 0 : GetMonData(mon, MON_DATA_PP1 + slot);
}

static void PrintState(const struct E8Plan *s, u32 turns)
{
    static const char digits[] = "0123456789abcdef";
    const u32 id = s->id + turns, battlers = s->format == BATTLE_FORMAT_DOUBLE ? 4 : 2;
    char plan[PLAN_TURNS * 13 + 1];
    u32 n = 0, alive[2] = {0, 0};
    for (u32 t = 0; t < turns; t++)
    {
        for (u32 b = 0; b < MAX_BATTLERS_COUNT; b++)
        {
            const u32 act = b < battlers ? s->acts[t][b] : NO;
            plan[n++] = digits[act >> 4];
            plan[n++] = digits[act & 15];
        }
        for (u32 b = 0; b < MAX_BATTLERS_COUNT; b++)
            plan[n++] = digits[s->send[t][b]];
        plan[n++] = '.';
    }
    plan[n] = '\0';
    for (u32 side = 0; side < 2; side++)
        for (u32 i = 0; i < s->count; i++)
        {
            struct Pokemon *mon = &gParties[side ? B_TRAINER_OPPONENT_A : B_TRAINER_PLAYER][i];
            const struct E8Mon *m = &s->mons[side * s->count + i];
            const u32 hp = GetMonData(mon, MON_DATA_HP);
            alive[side] += hp != 0;
            // The toxic counter is not the Pokemon's: its damage shows it.
            Test_MgbaPrintf("E8N_MON id=%d side=%d slot=%d hp=%d status=%d item=%d pp=%d,%d,%d,%d", id, side, i, hp,
                            hp ? GetMonData(mon, MON_DATA_STATUS) & 0xFF : 0, GetMonData(mon, MON_DATA_HELD_ITEM),
                            MovePP(mon, m, 0), MovePP(mon, m, 1), MovePP(mon, m, 2), MovePP(mon, m, 3));
        }
    for (u32 b = 0; b < battlers; b++)
    {
        const struct BattlePokemon *mon = &gBattleMons[b];
        if (mon->hp == 0)
            Test_MgbaPrintf("E8N_POS id=%d b=%d slot=-1 atk=0 def=0 seed=0 wish=%d type=0,0", id, b,
                            gBattleStruct->wish[b].counter);
        else
            Test_MgbaPrintf("E8N_POS id=%d b=%d slot=%d atk=%d def=%d seed=%d wish=%d type=%d,%d", id, b,
                            gBattlerPartyIndexes[b], mon->statStages[STAT_ATK] - DEFAULT_STAT_STAGE,
                            mon->statStages[STAT_DEF] - DEFAULT_STAT_STAGE, mon->volatiles.leechSeed,
                            gBattleStruct->wish[b].counter, mon->types[0], mon->types[1]);
    }
    Test_MgbaPrintf("E8N_CASE id=%d kind=play req=%d turns=%d end=%d want=%d plan=%s", id, s->id,
                    gBattleResults.battleTurnCounter, !alive[0] || !alive[1], turns, plan);
}

SINGLE_BATTLE_TEST("GC E8 native: recovery moves in Single, turn by turn")
{
    u32 c = 0, turns = 0;
    for (u32 k = 0; k < ARRAY_COUNT(sPlans); k++)
        for (u32 n = 1; sPlans[k].format == BATTLE_FORMAT_SINGLE && n <= sPlans[k].turns; n++)
            PARAMETRIZE { c = k; turns = n; }
    const struct E8Plan *s = &sPlans[c];
    GIVEN {
        for (u32 k = 0; k < s->count; k++)
            PLAYER(s->mons[k].species) { SetUpMon(&s->mons[k]); }
        for (u32 k = 0; k < s->count; k++)
            OPPONENT(s->mons[s->count + k].species) { SetUpMon(&s->mons[s->count + k]); }
    } WHEN {
        u8 party[MAX_BATTLERS_COUNT] = {0, 0, 1, 1};
        for (u32 t = 0; t < turns; t++)
            TURN { PlanTurn(s, t, party); }
    } THEN {
        EXPECT_GE(gBattleResults.battleTurnCounter + 1, turns);  // the checker compares it exactly
        PrintState(s, turns);
    }
}

DOUBLE_BATTLE_TEST("GC E8 native: recovery moves in Double, turn by turn")
{
    u32 c = 0, turns = 0;
    for (u32 k = 0; k < ARRAY_COUNT(sPlans); k++)
        for (u32 n = 1; sPlans[k].format == BATTLE_FORMAT_DOUBLE && n <= sPlans[k].turns; n++)
            PARAMETRIZE { c = k; turns = n; }
    const struct E8Plan *s = &sPlans[c];
    GIVEN {
        for (u32 k = 0; k < s->count; k++)
            PLAYER(s->mons[k].species) { SetUpMon(&s->mons[k]); }
        for (u32 k = 0; k < s->count; k++)
            OPPONENT(s->mons[s->count + k].species) { SetUpMon(&s->mons[s->count + k]); }
    } WHEN {
        u8 party[MAX_BATTLERS_COUNT] = {0, 0, 1, 1};
        for (u32 t = 0; t < turns; t++)
            TURN { PlanTurn(s, t, party); }
    } THEN {
        EXPECT_GE(gBattleResults.battleTurnCounter + 1, turns);
        PrintState(s, turns);
    }
}

// ------------------------------------------------- the requests (no battle)

static bool32 PrintRequest(u32 id, struct Pokemon *mons, u8 count, u8 format, u8 version, u8 generation)
{
    struct FrontierGcExportResult r;
    bool32 built;
    const struct FrontierGcExportTest t = {
        .roster = version, .format = format, .count = count, .strictItems = TRUE, .strictAll = TRUE, .mons = mons,
    };
    FrontierGcBattle_TestSetExportGeneration(generation);
    FrontierGcBattle_TestExport(&t, &r);
    FrontierGcBattle_TestSetExportGeneration(0);
    built = r.built && r.request != NULL;
    Test_MgbaPrintf("E8N_EXP id=%d built=%d state=%d gateBy=%d version=%d", id, built, r.e7State, r.e7GateBy,
                    r.request != NULL ? r.request->version : 0);
    if (!built)
    {
        Test_MgbaPrintf("E8N_REQ id=%d built=0 len=0", id);
        if (r.refusal != NULL)
            Test_MgbaPrintf("E8N_REFUSAL id=%d %S", id, r.refusal);
    }
    else
    {
        const u32 capacity = BATTLE_REQUEST_MAX_BYTES(PARTY_SIZE, NUMBER_OF_MON_TYPES);
        u8 *bytes = AllocZeroed(capacity);
        char *hex = AllocZeroed(2 * HEX_BYTES + 1);
        const u32 length = battle_request_encode(r.request, bytes, capacity);
        Test_MgbaPrintf("E8N_REQ id=%d built=1 len=%d", id, length);
        for (u32 off = 0; off < length; off += HEX_BYTES)
        {
            u32 n = 0;
            for (u32 j = off; j < length && j < off + HEX_BYTES; j++)
            {
                hex[n++] = "0123456789abcdef"[bytes[j] >> 4];
                hex[n++] = "0123456789abcdef"[bytes[j] & 15];
            }
            hex[n] = '\0';
            Test_MgbaPrintf("E8N_HEX id=%d off=%d hex=%s", id, off, hex);
        }
        Free(hex);
        Free(bytes);
    }
    TRY_FREE_AND_SET_NULL(r.request);
    return built;
}

static void BuildMon(struct Pokemon *mon, const struct E8Mon *m)
{
    u8 num = 0;
    u32 v;
    CreateMonWithIVs(mon, m->species, 50, 0x4D0000 + m->species, OTID_STRUCT_PLAYER_ID, 31);
    for (u32 k = 0; k < NUM_ABILITY_SLOTS; k++)
        if (gSpeciesInfo[m->species].abilities[k] == m->ability)
        {
            num = k;
            break;
        }
    SetMonData(mon, MON_DATA_ABILITY_NUM, &num);
    EXPECT_EQ(GetMonAbility(mon), m->ability);
    SetMonData(mon, MON_DATA_HELD_ITEM, &m->item);
    for (u32 k = 0; k < MAX_MON_MOVES; k++)
        SetMonMoveSlot(mon, m->moves[k], k);
#define SET(x, data) v = (x); SetMonData(mon, data, &v);
    SET(m->maxHp, MON_DATA_MAX_HP)
    SET(m->hp, MON_DATA_HP)
    SET(m->attack, MON_DATA_ATK)
    SET(m->defense, MON_DATA_DEF)
    SET(m->speed, MON_DATA_SPEED)
    SET(m->status, MON_DATA_STATUS)
#undef SET
}

TEST("GC E8 native: the requests of the plans")
{
    struct Pokemon *mons = AllocZeroed(2 * MAX_PARTY * sizeof(struct Pokemon));
    u32 requests = 0, built = 0;
    static const struct E8Mon wish = {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 400, 100, 100, 100, 0,
                                      {MOVE_WISH, MOVE_HARDEN}};
    static const struct E8Mon rest = {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 400, 100, 100, 100, 0,
                                      {MOVE_WISH, MOVE_REST}};
    static const struct E8Mon plain = {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 400, 400, 100, 100, 10, 0,
                                       {MOVE_HARDEN}};
    static const struct
    {
        u16 id;
        const struct E8Mon *lead;
        u8 count, format, version, generation;
    } refused[] = {
        // Rest is not run (the second half), Rotation has no E8 record, and
        // neither V25 nor generation 3 sends one: the strict GC refuses.
        {7900, &rest, 1, BATTLE_FORMAT_SINGLE, BATTLE_APP_VERSION_RECOVERY, FGC_EXPORT_GENERATION_E8},
        {7901, &wish, 3, BATTLE_FORMAT_ROTATION, BATTLE_APP_VERSION_RECOVERY, FGC_EXPORT_GENERATION_E8},
        {7902, &wish, 1, BATTLE_FORMAT_SINGLE, BATTLE_APP_VERSION_SWITCH_ORDER, FGC_EXPORT_GENERATION_E8},
        {7903, &wish, 1, BATTLE_FORMAT_SINGLE, BATTLE_APP_VERSION_RECOVERY, FGC_EXPORT_GENERATION_E7},
    };

    for (u32 i = 0; i < ARRAY_COUNT(sPlans); i++)
    {
        for (u32 k = 0; k < 2 * sPlans[i].count; k++)
            BuildMon(&mons[k], &sPlans[i].mons[k]);
        built += PrintRequest(sPlans[i].id, mons, sPlans[i].count, sPlans[i].format, BATTLE_APP_VERSION_RECOVERY,
                              FGC_EXPORT_GENERATION_E8);
        requests++;
    }
    EXPECT_EQ(built, ARRAY_COUNT(sPlans));
    for (u32 i = 0; i < ARRAY_COUNT(refused); i++)
    {
        for (u32 k = 0; k < 2 * refused[i].count; k++)
            BuildMon(&mons[k], k == 0 ? refused[i].lead : &plain);
        PrintRequest(refused[i].id, mons, refused[i].count, refused[i].format, refused[i].version,
                     refused[i].generation);
        Test_MgbaPrintf("E8N_CASE id=%d kind=refuse req=%d", refused[i].id, refused[i].id);
        requests++;
    }
    Test_MgbaPrintf("E8N_REQUESTS count=%d", requests);
    Free(mons);
}

// ------------------------------------------------- the newly strict sets

static bool32 HasFirstHalfMove(struct Pokemon *mon)
{
    for (u32 m = 0; m < MAX_MON_MOVES; m++)
        switch (GetMonData(mon, MON_DATA_MOVE1 + m))
        {
        case MOVE_ROOST:
        case MOVE_WISH:
        case MOVE_PAIN_SPLIT:
        case MOVE_STRENGTH_SAP:
        case MOVE_LEECH_SEED:
            return TRUE;
        default:
            break;
        }
    return FALSE;
}

// Everything of `mon` runs in a strict Single at V26, generation 4 (as in
// gc_e8_coverage.c, against itself).
static bool32 StrictAtV26(struct Pokemon *mons)
{
    struct FrontierGcExportResult r;
    bool32 run;
    const struct FrontierGcExportTest t = {
        .roster = BATTLE_APP_VERSION_RECOVERY, .format = BATTLE_FORMAT_SINGLE, .count = 1, .strictItems = TRUE,
        .strictAll = TRUE, .mons = mons,
    };
    FrontierGcBattle_TestSetExportGeneration(FGC_EXPORT_GENERATION_E8);
    FrontierGcBattle_TestExport(&t, &r);
    FrontierGcBattle_TestSetExportGeneration(0);
    run = r.built && r.request != NULL && r.request->player[0].mon.ability.cls != BACLASS_UNSUPPORTED;
    for (u32 m = 0; run && m < MAX_MON_MOVES; m++)
        run = r.request->player[0].record.moves[m] == MOVE_NONE || r.request->player[0].mon.moves[m].unsupported == 0;
    TRY_FREE_AND_SET_NULL(r.request);
    return run;
}

// Real sets with the five moves, all of each set simulated: a Single of every
// one against the one before it in the chunk (the first: against itself), and
// a Double of four in a row. The GC plays them with its own AI.
#define SETS_CHUNK 255
TEST("GC E8 native: battles of the newly strict Battle Frontier sets")
{
    u32 chunk, found = 0, requests = 0;
    u16 last[4] = {0};
    struct Pokemon *mons = AllocZeroed(4 * sizeof(struct Pokemon));
    for (chunk = 0; chunk < 8; chunk++)
        PARAMETRIZE_LABEL("%d", chunk) {}
    chunk = gFunctionTestRunnerState->runParameter;
    for (u32 set = chunk * SETS_CHUNK; set < (chunk + 1) * SETS_CHUNK && set < NUM_FRONTIER_MONS; set++)
    {
        CreateFacilityMon(&gBattleFrontierMons[set], 50, 31, 0x12345678, 0, &mons[0]);
        if (!HasFirstHalfMove(&mons[0]))
            continue;
        mons[1] = mons[0];
        if (!StrictAtV26(mons))
            continue;
        last[3] = last[2], last[2] = last[1], last[1] = last[0], last[0] = set;
        found++;
        if (found > 1)
            CreateFacilityMon(&gBattleFrontierMons[last[1]], 50, 31, 0x12345678, 0, &mons[1]);
        Test_MgbaPrintf("E8N_SETREQ set=%d format=%d", set, BATTLE_FORMAT_SINGLE);
        EXPECT(PrintRequest(10000 + set, mons, 1, BATTLE_FORMAT_SINGLE, BATTLE_APP_VERSION_RECOVERY,
                            FGC_EXPORT_GENERATION_E8));
        requests++;
        if (found >= 4 && found % 4 == 0)
        {
            for (u32 k = 0; k < 4; k++)
                CreateFacilityMon(&gBattleFrontierMons[last[k]], 50, 31, 0x12345678, 0, &mons[k]);
            Test_MgbaPrintf("E8N_SETREQ set=%d format=%d", set, BATTLE_FORMAT_DOUBLE);
            EXPECT(PrintRequest(20000 + set, mons, 2, BATTLE_FORMAT_DOUBLE, BATTLE_APP_VERSION_RECOVERY,
                                FGC_EXPORT_GENERATION_E8));
            requests++;
        }
    }
    Test_MgbaPrintf("E8N_SETREQUESTS chunk=%d sets=%d count=%d", chunk, found, requests);
    Free(mons);
}
