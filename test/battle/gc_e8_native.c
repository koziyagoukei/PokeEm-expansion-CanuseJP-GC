#include "global.h"
#include "test/battle.h"
#include "battle_frontier.h"
#include "frontier_gc_battle.h"
#include "malloc.h"
#include "constants/battle_frontier_mons.h"

// M4-B1i and M4-B1j GC Native check (gba-gc-extension docs/b1i-e8-first-half.md 7,
// b1j-e8-second-half.md 6): each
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
//   E8N_LIM id=P+n b=B sel=M calls=M talk=S last=ID res=ID
//       sel: the slots the Pokemon may choose now; calls: the slots its Sleep Talk
//       (in slot S; -1: none) may draw now if it is asleep, whichever limits hold;
//       last, res: gLastMoves and gLastResultingMoves: after Sleep Talk, res is
//       the move it called.
//   E8N_CASE id=P kind=refuse req=P     the strict GC refuses the battle at the start
//   E8N_CASE id=P kind=draw req=P calls=M bad=M     not strict: Sleep Talk's draws, the slots of moves the GC cannot run
//   E8N_CASE id=P kind=old req=P        a V24 or V25 request of a Pokemon with recovery moves, not strict: compared
//                                       between two GC cores, not with the game (tools/e8-native-check.sh)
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
    u8 noPP;                            // the slots (bits) that start without PP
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

// M4-B1j: Rest and Sleep Talk. The slot Sleep Talk calls is the one thing random here
// that both sides draw (each with its own numbers): E8N_LIM says which it was.
static const struct E8Plan sSleepPlans[] = {
    // Rest: two turns lost, the third acts; a full Rest again fails at full HP.
    {7540, BATTLE_FORMAT_SINGLE, 1, 5,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 400, 100, 100, 100, STATUS1_NONE, {MOVE_REST, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {1, 0, NO, NO}, {1, 0, NO, NO}, {1, 0, NO, NO}, {0, 0, NO, NO}},
     {{0}}},
    // Rest over a burn, then the bench and back: the counter waits there.
    {7550, BATTLE_FORMAT_SINGLE, 2, 8,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 400, 100, 100, 100, STATUS1_BURN, {MOVE_REST, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {1, 0, NO, NO}, {SW(1), 0, NO, NO}, {0, 0, NO, NO}, {SW(0), 0, NO, NO}, {1, 0, NO, NO}, {1, 0, NO, NO}, {1, 0, NO, NO}},
     {{0}}},
    // The same bench with a sleep of another cause (counter 3 as well).
    {7560, BATTLE_FORMAT_SINGLE, 2, 6,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 400, 100, 100, 100, STATUS1_SLEEP_TURN(3), {MOVE_REST, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{1, 0, NO, NO}, {SW(1), 0, NO, NO}, {0, 0, NO, NO}, {SW(0), 0, NO, NO}, {1, 0, NO, NO}, {1, 0, NO, NO}},
     {{0}}},
    // Rest at full HP with poison: fails, works on the next turn, the poison gone.
    {7570, BATTLE_FORMAT_SINGLE, 1, 5,
     {
         {SPECIES_PIDGEOT, ABILITY_KEEN_EYE, ITEM_NONE, 320, 320, 100, 100, 100, STATUS1_POISON, {MOVE_REST, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {0, 0, NO, NO}, {1, 0, NO, NO}, {1, 0, NO, NO}, {1, 0, NO, NO}},
     {{0}}},
    // Rest over bad poison and a paralysis-free fail on Electric Terrain, until the terrain ends.
    {7580, BATTLE_FORMAT_SINGLE, 1, 7,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 400, 100, 100, 10, STATUS1_NONE, {MOVE_REST, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 100, STATUS1_NONE, {MOVE_ELECTRIC_TERRAIN, MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {1, 1, NO, NO}, {1, 1, NO, NO}, {1, 1, NO, NO}, {1, 1, NO, NO}, {0, 1, NO, NO}, {1, 1, NO, NO}},
     {{0}}},
    // Misty Terrain stops a user on the ground, not a flying one.
    {7590, BATTLE_FORMAT_SINGLE, 1, 4,
     {
         {SPECIES_SKARMORY, ABILITY_KEEN_EYE, ITEM_NONE, 100, 400, 100, 100, 10, STATUS1_NONE, {MOVE_REST, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 200, 600, 100, 100, 100, STATUS1_NONE, {MOVE_MISTY_TERRAIN, MOVE_REST, MOVE_HARDEN}},
     },
     {{1, 0, NO, NO}, {0, 1, NO, NO}, {1, 1, NO, NO}, {1, 2, NO, NO}},
     {{0}}},
    // Insomnia: Rest fails, nothing changes.
    {7600, BATTLE_FORMAT_SINGLE, 1, 2,
     {
         {SPECIES_HOOTHOOT, ABILITY_INSOMNIA, ITEM_NONE, 100, 400, 100, 100, 100, STATUS1_NONE, {MOVE_REST, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {1, 0, NO, NO}},
     {{0}}},
    // Chesto Berry: awake at once.
    {7610, BATTLE_FORMAT_SINGLE, 1, 3,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_CHESTO_BERRY, 100, 400, 100, 100, 100, STATUS1_NONE, {MOVE_REST, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {1, 0, NO, NO}, {0, 0, NO, NO}},
     {{0}}},
    // Lum Berry over a burn: Rest needs its sleep only once.
    {7620, BATTLE_FORMAT_SINGLE, 1, 2,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_LUM_BERRY, 50, 400, 100, 100, 100, STATUS1_NONE, {MOVE_REST, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {1, 0, NO, NO}},
     {{0}}},
    // Rest while seeded, with Leftovers: the drain goes on asleep.
    {7630, BATTLE_FORMAT_SINGLE, 1, 5,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_LEFTOVERS, 100, 320, 100, 100, 10, STATUS1_NONE, {MOVE_REST, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 600, 100, 100, 100, STATUS1_NONE, {MOVE_LEECH_SEED, MOVE_HARDEN}},
     },
     {{1, 0, NO, NO}, {0, 1, NO, NO}, {1, 1, NO, NO}, {1, 1, NO, NO}, {1, 1, NO, NO}},
     {{0}}},
    // Rest against Pain Split: the healed HP is shared.
    {7640, BATTLE_FORMAT_SINGLE, 1, 4,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 400, 100, 100, 100, STATUS1_NONE, {MOVE_REST, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 20, 600, 100, 100, 10, STATUS1_NONE, {MOVE_PAIN_SPLIT, MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {1, 0, NO, NO}, {1, 1, NO, NO}, {1, 1, NO, NO}},
     {{0}}},
    // A Wish made before Rest comes while asleep, for nothing at full HP.
    {7650, BATTLE_FORMAT_SINGLE, 1, 4,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 400, 100, 100, 100, STATUS1_NONE, {MOVE_WISH, MOVE_REST, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 20, 600, 100, 100, 10, STATUS1_NONE, {MOVE_PAIN_SPLIT, MOVE_HARDEN}},
     },
     {{0, 1, NO, NO}, {1, 0, NO, NO}, {2, 1, NO, NO}, {2, 1, NO, NO}},
     {{0}}},
    // Rest is Encored, and Encore holds it asleep.
    {7660, BATTLE_FORMAT_SINGLE, 1, 4,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 400, 100, 100, 100, STATUS1_NONE, {MOVE_REST, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 10, STATUS1_NONE, {MOVE_ENCORE, MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {0, 1, NO, NO}, {0, 1, NO, NO}, {0, 1, NO, NO}},
     {{0}}},
    // Taunt before Rest: nothing but an attack can be chosen.
    {7670, BATTLE_FORMAT_SINGLE, 1, 5,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 400, 100, 100, 10, STATUS1_NONE, {MOVE_REST, MOVE_EARTHQUAKE}},
         {SPECIES_SKARMORY, ABILITY_KEEN_EYE, ITEM_NONE, 300, 600, 100, 100, 100, STATUS1_NONE, {MOVE_TAUNT, MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {1, 1, NO, NO}, {1, 1, NO, NO}, {1, 1, NO, NO}, {0, 1, NO, NO}},
     {{0}}},
    // Sleep Talk with one candidate: three calls, then awake it fails; an awake use fails too.
    {7680, BATTLE_FORMAT_SINGLE, 1, 6,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 400, 100, 100, 100, STATUS1_SLEEP_TURN(4), {MOVE_SLEEP_TALK, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {0, 0, NO, NO}, {0, 0, NO, NO}, {0, 0, NO, NO}, {1, 0, NO, NO}, {0, 0, NO, NO}},
     {{0}}},
    // Two sleepers, three candidates each.
    {7690, BATTLE_FORMAT_SINGLE, 1, 4,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 400, 100, 100, 100, STATUS1_SLEEP_TURN(4), {MOVE_SLEEP_TALK, MOVE_HARDEN, MOVE_SWORDS_DANCE, MOVE_WISH}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_SLEEP_TURN(4), {MOVE_SLEEP_TALK, MOVE_WISH, MOVE_RECOVER, MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {0, 0, NO, NO}, {0, 0, NO, NO}, {0, 0, NO, NO}},
     {{0}}},
    // A candidate without PP is called like the others; the caller alone pays.
    {7700, BATTLE_FORMAT_SINGLE, 1, 3,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 400, 100, 100, 100, STATUS1_SLEEP_TURN(4), {MOVE_SLEEP_TALK, MOVE_HARDEN, MOVE_SWORDS_DANCE}, 6},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {0, 0, NO, NO}, {0, 0, NO, NO}},
     {{0}}},
    // The chosen move without PP cannot be chosen asleep; Sleep Talk calls it.
    {7710, BATTLE_FORMAT_SINGLE, 1, 3,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 400, 100, 100, 100, STATUS1_SLEEP_TURN(4), {MOVE_SLEEP_TALK, MOVE_SWORDS_DANCE, MOVE_HARDEN}, 2},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {2, 0, NO, NO}, {0, 0, NO, NO}},
     {{0}}},
    // No candidate: Sleep Talk fails and pays.
    {7720, BATTLE_FORMAT_SINGLE, 1, 2,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 400, 100, 100, 100, STATUS1_SLEEP_TURN(4), {MOVE_SLEEP_TALK, MOVE_FLY, MOVE_SOLAR_BEAM}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {0, 0, NO, NO}},
     {{0}}},
    // A charging move is no candidate beside one that is.
    {7730, BATTLE_FORMAT_SINGLE, 1, 3,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 400, 100, 100, 100, STATUS1_SLEEP_TURN(4), {MOVE_SLEEP_TALK, MOVE_FLY, MOVE_HARDEN, MOVE_SOLAR_BEAM}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {0, 0, NO, NO}, {0, 0, NO, NO}},
     {{0}}},
    // Rest, then Sleep Talk with Rest itself a candidate (it fails asleep), then awake.
    {7740, BATTLE_FORMAT_SINGLE, 1, 5,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 400, 100, 100, 100, STATUS1_NONE, {MOVE_REST, MOVE_SLEEP_TALK, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {1, 0, NO, NO}, {1, 0, NO, NO}, {1, 0, NO, NO}, {2, 0, NO, NO}},
     {{0}}},
    // Sleep Talk on the wake-up turn after a switch.
    {7750, BATTLE_FORMAT_SINGLE, 2, 5,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 400, 100, 100, 100, STATUS1_SLEEP_TURN(2), {MOVE_SLEEP_TALK, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {SW(1), 0, NO, NO}, {SW(0), 0, NO, NO}, {0, 0, NO, NO}, {1, 0, NO, NO}},
     {{0}}},
    // Sleep Talk calls Wish: due on the next turn, a second one fails, a third works.
    {7760, BATTLE_FORMAT_SINGLE, 1, 4,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 900, 100, 100, 100, STATUS1_SLEEP_TURN(4), {MOVE_SLEEP_TALK, MOVE_WISH, MOVE_HARDEN}, 4},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {0, 0, NO, NO}, {0, 0, NO, NO}, {1, 0, NO, NO}},
     {{0}}},
    // Sleep Talk calls Wish alone; the replacement gets it.
    {7770, BATTLE_FORMAT_SINGLE, 2, 3,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 800, 100, 100, 100, STATUS1_SLEEP_TURN(4), {MOVE_SLEEP_TALK, MOVE_WISH}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 10, 900, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {SW(1), 0, NO, NO}, {0, 0, NO, NO}},
     {{0}}},
    // Sleep Talk calls Pain Split, stopped by a Substitute afterwards.
    {7780, BATTLE_FORMAT_SINGLE, 1, 3,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 400, 100, 100, 10, STATUS1_SLEEP_TURN(4), {MOVE_SLEEP_TALK, MOVE_PAIN_SPLIT}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 100, STATUS1_NONE, {MOVE_HARDEN, MOVE_SUBSTITUTE}},
     },
     {{0, 0, NO, NO}, {0, 1, NO, NO}, {0, 0, NO, NO}},
     {{0}}},
    // Sleep Talk calls Strength Sap.
    {7790, BATTLE_FORMAT_SINGLE, 1, 3,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 900, 100, 100, 100, STATUS1_SLEEP_TURN(4), {MOVE_SLEEP_TALK, MOVE_STRENGTH_SAP}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 150, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {0, 0, NO, NO}, {0, 0, NO, NO}},
     {{0}}},
    // Sleep Talk calls Leech Seed: once, then it fails.
    {7800, BATTLE_FORMAT_SINGLE, 1, 3,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 900, 100, 100, 100, STATUS1_SLEEP_TURN(4), {MOVE_SLEEP_TALK, MOVE_LEECH_SEED}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {0, 0, NO, NO}, {0, 0, NO, NO}},
     {{0}}},
    // Sleep Talk calls Roost: on the ground for Earthquake.
    {7810, BATTLE_FORMAT_SINGLE, 2, 2,
     {
         {SPECIES_SKARMORY, ABILITY_KEEN_EYE, ITEM_NONE, 100, 400, 100, 1, 100, STATUS1_SLEEP_TURN(4), {MOVE_SLEEP_TALK, MOVE_ROOST}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 400, 400, 300, 100, 10, STATUS1_NONE, {MOVE_EARTHQUAKE, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {0, 1, NO, NO}},
     {{1, 0, 0, 0}, {0, 0, 0, 0}}},
    // Sleep Talk calls Protect: the attack does not reach it.
    {7820, BATTLE_FORMAT_SINGLE, 1, 1,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 400, 100, 1, 100, STATUS1_SLEEP_TURN(4), {MOVE_SLEEP_TALK, MOVE_PROTECT}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 400, 400, 300, 100, 10, STATUS1_NONE, {MOVE_EARTHQUAKE, MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}},
     {{0}}},
    // Sleep Talk calls a priority move at its own place: the foe's attack comes first.
    {7830, BATTLE_FORMAT_SINGLE, 2, 2,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 400, 300, 1, 10, STATUS1_SLEEP_TURN(4), {MOVE_SLEEP_TALK, MOVE_EXTREME_SPEED}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 20, 20, 300, 1, 100, STATUS1_NONE, {MOVE_HARDEN, MOVE_EARTHQUAKE}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 1, NO, NO}, {0, 0, NO, NO}},
     {{1, 0, 0, 0}, {0, 0, 0, 0}}},
    // Sleep Talk calls a pivot-free knock-out; the replacement goes on.
    {7840, BATTLE_FORMAT_SINGLE, 2, 2,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 400, 300, 100, 100, STATUS1_SLEEP_TURN(4), {MOVE_SLEEP_TALK, MOVE_EARTHQUAKE}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 20, 20, 100, 1, 50, STATUS1_NONE, {MOVE_HARDEN}},
         {SPECIES_SKARMORY, ABILITY_KEEN_EYE, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {0, 0, NO, NO}},
     {{0, 1, 0, 0}, {0, 0, 0, 0}}},
    // Everything of the pair and the first half, for eight turns.
    {7850, BATTLE_FORMAT_SINGLE, 1, 8,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_LEFTOVERS, 100, 480, 100, 100, 100, STATUS1_NONE, {MOVE_REST, MOVE_SLEEP_TALK, MOVE_LEECH_SEED, MOVE_WISH}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 400, 640, 90, 100, 10, STATUS1_NONE, {MOVE_PAIN_SPLIT, MOVE_STRENGTH_SAP, MOVE_HARDEN}},
     },
     {{0, 2, NO, NO}, {1, 0, NO, NO}, {1, 1, NO, NO}, {2, 0, NO, NO}, {0, 1, NO, NO}, {1, 0, NO, NO}, {1, 2, NO, NO}, {3, 2, NO, NO}},
     {{0}}},
    // Two sleepers with the first half to call.
    {7860, BATTLE_FORMAT_SINGLE, 1, 3,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 480, 100, 100, 100, STATUS1_SLEEP_TURN(4), {MOVE_SLEEP_TALK, MOVE_PAIN_SPLIT, MOVE_LEECH_SEED, MOVE_STRENGTH_SAP}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 400, 640, 90, 100, 10, STATUS1_SLEEP_TURN(4), {MOVE_SLEEP_TALK, MOVE_WISH, MOVE_PAIN_SPLIT, MOVE_REST}},
     },
     {{0, 0, NO, NO}, {0, 0, NO, NO}, {0, 0, NO, NO}},
     {{0}}},
    // Choice Band: locked into Sleep Talk, free to call; awake it can only fail.
    {7870, BATTLE_FORMAT_SINGLE, 1, 3,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_CHOICE_BAND, 100, 400, 100, 100, 60, STATUS1_SLEEP_TURN(3), {MOVE_SLEEP_TALK, MOVE_HARDEN, MOVE_SWORDS_DANCE}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 80, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {0, 0, NO, NO}, {0, 0, NO, NO}},
     {{0}}},
    // Choice Specs: locked into Sleep Talk, free to call; awake it can only fail.
    {7880, BATTLE_FORMAT_SINGLE, 1, 3,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_CHOICE_SPECS, 100, 400, 100, 100, 60, STATUS1_SLEEP_TURN(3), {MOVE_SLEEP_TALK, MOVE_HARDEN, MOVE_SWORDS_DANCE}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 80, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {0, 0, NO, NO}, {0, 0, NO, NO}},
     {{0}}},
    // Choice Scarf: locked into Sleep Talk, free to call; awake it can only fail.
    {7890, BATTLE_FORMAT_SINGLE, 1, 3,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_CHOICE_SCARF, 100, 400, 100, 100, 60, STATUS1_SLEEP_TURN(3), {MOVE_SLEEP_TALK, MOVE_HARDEN, MOVE_SWORDS_DANCE}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 80, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {0, 0, NO, NO}, {0, 0, NO, NO}},
     {{0}}},
    // Choice Scarf locked into Rest: Sleep Talk cannot be chosen.
    {7900, BATTLE_FORMAT_SINGLE, 1, 4,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_CHOICE_SCARF, 100, 400, 100, 100, 60, STATUS1_NONE, {MOVE_REST, MOVE_SLEEP_TALK, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 80, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {0, 0, NO, NO}, {0, 0, NO, NO}, {0, 0, NO, NO}},
     {{0}}},
    // Assault Vest: neither Rest nor Sleep Talk can be chosen; asleep, the attack is lost.
    {7910, BATTLE_FORMAT_SINGLE, 1, 3,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_ASSAULT_VEST, 100, 400, 100, 100, 100, STATUS1_SLEEP_TURN(3), {MOVE_SLEEP_TALK, MOVE_REST, MOVE_EARTHQUAKE}},
         {SPECIES_SKARMORY, ABILITY_KEEN_EYE, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{2, 0, NO, NO}, {2, 0, NO, NO}, {2, 0, NO, NO}},
     {{0}}},
    // Taunt stops a chosen Sleep Talk and takes it away; the calls lose their status moves.
    {7920, BATTLE_FORMAT_SINGLE, 1, 4,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 400, 100, 100, 10, STATUS1_SLEEP_TURN(4), {MOVE_SLEEP_TALK, MOVE_EARTHQUAKE, MOVE_HARDEN}},
         {SPECIES_SKARMORY, ABILITY_KEEN_EYE, ITEM_NONE, 300, 600, 100, 100, 100, STATUS1_NONE, {MOVE_TAUNT, MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {1, 1, NO, NO}, {1, 1, NO, NO}, {1, 1, NO, NO}},
     {{0}}},
    // Taunt after Sleep Talk: only the attack is left, and stays a candidate.
    {7930, BATTLE_FORMAT_SINGLE, 1, 3,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 400, 100, 100, 100, STATUS1_SLEEP_TURN(4), {MOVE_SLEEP_TALK, MOVE_EARTHQUAKE, MOVE_HARDEN}},
         {SPECIES_SKARMORY, ABILITY_KEEN_EYE, ITEM_NONE, 300, 600, 100, 100, 10, STATUS1_NONE, {MOVE_TAUNT, MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {1, 1, NO, NO}, {1, 1, NO, NO}},
     {{0}}},
    // Encore fails on Sleep Talk.
    {7940, BATTLE_FORMAT_SINGLE, 1, 3,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 400, 100, 100, 100, STATUS1_SLEEP_TURN(4), {MOVE_SLEEP_TALK, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 10, STATUS1_NONE, {MOVE_ENCORE, MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {0, 1, NO, NO}, {1, 0, NO, NO}},
     {{0}}},
    // Encore into Rest: the only slot, asleep too.
    {7950, BATTLE_FORMAT_SINGLE, 1, 4,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 400, 100, 100, 100, STATUS1_NONE, {MOVE_REST, MOVE_SLEEP_TALK, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 10, STATUS1_NONE, {MOVE_ENCORE, MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {0, 1, NO, NO}, {0, 1, NO, NO}, {0, 1, NO, NO}},
     {{0}}},
    // Disable takes Sleep Talk, not the move it called.
    {7960, BATTLE_FORMAT_SINGLE, 1, 4,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 400, 100, 100, 100, STATUS1_SLEEP_TURN(4), {MOVE_SLEEP_TALK, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 10, STATUS1_NONE, {MOVE_DISABLE, MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {1, 1, NO, NO}, {1, 1, NO, NO}, {1, 1, NO, NO}},
     {{0}}},
    // Disable on Rest: no longer a candidate.
    {7970, BATTLE_FORMAT_SINGLE, 1, 4,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 400, 100, 100, 100, STATUS1_NONE, {MOVE_REST, MOVE_SLEEP_TALK, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 10, STATUS1_NONE, {MOVE_DISABLE, MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {1, 1, NO, NO}, {1, 1, NO, NO}, {1, 1, NO, NO}},
     {{0}}},
    // Disable on the only candidate: Sleep Talk fails and pays.
    {7980, BATTLE_FORMAT_SINGLE, 1, 3,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 400, 100, 100, 100, STATUS1_NONE, {MOVE_REST, MOVE_SLEEP_TALK, MOVE_FLY}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 10, STATUS1_NONE, {MOVE_DISABLE, MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {1, 1, NO, NO}, {1, 1, NO, NO}},
     {{0}}},
    // Torment: Sleep Talk is the last move, whatever it called; Rest no candidate right after itself.
    {7990, BATTLE_FORMAT_SINGLE, 1, 4,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 400, 100, 100, 100, STATUS1_NONE, {MOVE_REST, MOVE_SLEEP_TALK, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 10, STATUS1_NONE, {MOVE_TORMENT, MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {1, 1, NO, NO}, {2, 1, NO, NO}, {0, 1, NO, NO}},
     {{0}}},
    // Torment on a sleeper: a turn lost to sleep does not change the last move, so Sleep
    // Talk stays closed until another move is used, awake.
    {8000, BATTLE_FORMAT_SINGLE, 1, 5,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 400, 100, 100, 100, STATUS1_SLEEP_TURN(4), {MOVE_SLEEP_TALK, MOVE_HARDEN, MOVE_SWORDS_DANCE}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 10, STATUS1_NONE, {MOVE_TORMENT, MOVE_HARDEN}},
     },
     {{0, 0, NO, NO}, {1, 1, NO, NO}, {2, 1, NO, NO}, {1, 1, NO, NO}, {0, 1, NO, NO}},
     {{0}}},
    // Rest and Sleep Talk on both sides of a Double.
    {8010, BATTLE_FORMAT_DOUBLE, 2, 4,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 400, 100, 100, 100, STATUS1_NONE, {MOVE_REST, MOVE_SLEEP_TALK, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 50, 400, 100, 100, 90, STATUS1_SLEEP_TURN(4), {MOVE_SLEEP_TALK, MOVE_WISH}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 80, STATUS1_SLEEP_TURN(4), {MOVE_SLEEP_TALK, MOVE_HARDEN, MOVE_SWORDS_DANCE}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 20, 600, 100, 100, 70, STATUS1_NONE, {MOVE_REST, MOVE_HARDEN}},
     },
     {{0, 0, 0, 0}, {1, 0, 0, 1}, {1, 0, 0, 1}, {2, 0, 1, 1}},
     {{0}}},
    // Sleep Talk calls a single-target move: either foe.
    {8020, BATTLE_FORMAT_DOUBLE, 2, 3,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 1, 900, 100, 100, 100, STATUS1_SLEEP_TURN(4), {MOVE_SLEEP_TALK, MOVE_STRENGTH_SAP}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 90, STATUS1_NONE, {MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 61, 100, 20, STATUS1_NONE, {MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 203, 100, 10, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}},
     {{0}}},
    // Sleep Talk calls Pain Split and Leech Seed against two foes.
    {8030, BATTLE_FORMAT_DOUBLE, 2, 3,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 10, 900, 100, 100, 100, STATUS1_SLEEP_TURN(4), {MOVE_SLEEP_TALK, MOVE_PAIN_SPLIT, MOVE_LEECH_SEED}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 90, STATUS1_NONE, {MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 20, STATUS1_NONE, {MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 500, 700, 100, 100, 10, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}},
     {{0}}},
    // Sleep Talk calls Earthquake: both foes fall, the flying ally stands.
    {8040, BATTLE_FORMAT_DOUBLE, 3, 2,
     {
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 400, 300, 100, 100, STATUS1_SLEEP_TURN(4), {MOVE_SLEEP_TALK, MOVE_EARTHQUAKE}},
         {SPECIES_SKARMORY, ABILITY_KEEN_EYE, ITEM_NONE, 200, 400, 100, 100, 90, STATUS1_NONE, {MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 100, 100, 50, STATUS1_NONE, {MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 20, 20, 100, 1, 20, STATUS1_NONE, {MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 20, 20, 100, 1, 10, STATUS1_NONE, {MOVE_HARDEN}},
         {SPECIES_SKARMORY, ABILITY_KEEN_EYE, ITEM_NONE, 300, 600, 100, 100, 5, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 0, 0, 0}, {0, 0, 0, NO}},
     {{0, 2, 0, 0}, {0, 0, 0, 0}}},
    // Sleep Talk with one foe standing: always that one.
    {8050, BATTLE_FORMAT_DOUBLE, 2, 3,
     {
         {SPECIES_SKARMORY, ABILITY_KEEN_EYE, ITEM_NONE, 1, 900, 100, 100, 50, STATUS1_SLEEP_TURN(4), {MOVE_SLEEP_TALK, MOVE_STRENGTH_SAP}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 300, 600, 300, 100, 90, STATUS1_NONE, {MOVE_EARTHQUAKE, MOVE_HARDEN}},
         {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 20, 20, 100, 1, 95, STATUS1_NONE, {MOVE_HARDEN}},
         {SPECIES_LATIAS, ABILITY_LEVITATE, ITEM_NONE, 300, 600, 203, 100, 10, STATUS1_NONE, {MOVE_HARDEN}},
     },
     {{0, 0, 0, 0}, {0, NO, 1, 0}, {0, NO, 1, 0}},
     {{0}}},
};

static u32 StartPP(const struct E8Mon *m, u32 slot)
{
    return m->moves[slot] == MOVE_NONE || (m->noPP & (1u << slot)) ? 0 : GetMovePP(m->moves[slot]);
}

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
    if (m->noPP)
        MovesWithPP({m->moves[0], StartPP(m, 0)}, {m->moves[1], StartPP(m, 1)}, {m->moves[2], StartPP(m, 2)}, {m->moves[3], StartPP(m, 3)});
    else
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

// What the battler may choose, and what its Sleep Talk may draw (GetSleepTalkMove's
// own question), asked by the game's functions after the last turn.
static void PrintLimits(const struct E8Plan *s, u32 id, u32 b)
{
    const struct BattlePokemon *mon = &gBattleMons[b];
    const struct E8Mon *m = &s->mons[(b & 1) * s->count + gBattlerPartyIndexes[b]];
    u32 planned = 0, banned = 0, sel = 0, calls = 0;
    s32 talk = -1;
    if (mon->hp != 0)
    {
        for (u32 k = 0; k < MAX_MON_MOVES; k++)
        {
            planned |= (m->moves[k] != MOVE_NONE) << k;
            if (m->moves[k] == MOVE_SLEEP_TALK)
                talk = k;
            if (IsMoveSleepTalkBanned(mon->moves[k]) || gBattleMoveEffects[GetMoveEffect(mon->moves[k])].twoTurnEffect)
                banned |= 1u << k;
        }
        sel = ~CheckMoveLimitations(b, 0, MOVE_LIMITATIONS_ALL) & planned;
        if (talk >= 0)
            calls = ~CheckMoveLimitations(b, banned, ~(MOVE_LIMITATION_PP | MOVE_LIMITATION_CHOICE_ITEM | MOVE_LIMITATION_UNUSABLE)) & planned;
    }
    Test_MgbaPrintf("E8N_LIM id=%d b=%d sel=%d calls=%d talk=%d last=%d res=%d", id, b, sel, calls, talk, gLastMoves[b],
                    gLastResultingMoves[b]);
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
    for (u32 b = 0; b < battlers; b++)
        PrintLimits(s, id, b);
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
        EXPECT_GE(gBattleResults.battleTurnCounter + 1, turns);  // the checker compares it exactly
        PrintState(s, turns);
    }
}

SINGLE_BATTLE_TEST("GC E8 native: Rest and Sleep Talk in Single, turn by turn")
{
    u32 c = 0, turns = 0;
    for (u32 k = 0; k < ARRAY_COUNT(sSleepPlans); k++)
        for (u32 n = 1; sSleepPlans[k].format == BATTLE_FORMAT_SINGLE && n <= sSleepPlans[k].turns; n++)
            PARAMETRIZE { c = k; turns = n; }
    const struct E8Plan *s = &sSleepPlans[c];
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

DOUBLE_BATTLE_TEST("GC E8 native: Rest and Sleep Talk in Double, turn by turn")
{
    u32 c = 0, turns = 0;
    for (u32 k = 0; k < ARRAY_COUNT(sSleepPlans); k++)
        for (u32 n = 1; sSleepPlans[k].format == BATTLE_FORMAT_DOUBLE && n <= sSleepPlans[k].turns; n++)
            PARAMETRIZE { c = k; turns = n; }
    const struct E8Plan *s = &sSleepPlans[c];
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

// ------------------------------------------------- the requests (no battle)

static bool32 PrintRequestAs(u32 id, struct Pokemon *mons, u8 count, u8 format, u8 version, u8 generation, bool8 strict)
{
    struct FrontierGcExportResult r;
    bool32 built;
    const struct FrontierGcExportTest t = {
        .roster = version, .format = format, .count = count, .strictItems = strict, .strictAll = strict, .mons = mons,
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

static bool32 PrintRequest(u32 id, struct Pokemon *mons, u8 count, u8 format, u8 version, u8 generation)
{
    return PrintRequestAs(id, mons, count, format, version, generation, TRUE);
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
    {
        SetMonMoveSlot(mon, m->moves[k], k);
        if (m->noPP & (1u << k))
        {
            v = 0;
            SetMonData(mon, MON_DATA_PP1 + k, &v);
        }
    }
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
                                      {MOVE_REST, MOVE_SLEEP_TALK, MOVE_HARDEN}};
    // Snore is a candidate that the GC does not run; Metronome is none.
    static const struct E8Mon snore = {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 100, 400, 100, 100, 100,
                                       STATUS1_SLEEP_TURN(4), {MOVE_SLEEP_TALK, MOVE_SNORE, MOVE_HARDEN, MOVE_METRONOME}};
    static const struct E8Mon plain = {SPECIES_SNORLAX, ABILITY_IMMUNITY, ITEM_NONE, 400, 400, 100, 100, 10, 0,
                                       {MOVE_HARDEN}};
    static const struct
    {
        u16 id;
        const struct E8Mon *lead;
        u8 count, format, version, generation;
    } refused[] = {
        // A candidate of Sleep Talk that the GC cannot run; Rotation and Triple have no
        // E8 record, and neither V25 nor generation 3 sends one: the strict GC refuses.
        {8900, &snore, 1, BATTLE_FORMAT_SINGLE, BATTLE_APP_VERSION_RECOVERY, FGC_EXPORT_GENERATION_E8},
        {8901, &wish, 3, BATTLE_FORMAT_ROTATION, BATTLE_APP_VERSION_RECOVERY, FGC_EXPORT_GENERATION_E8},
        {8902, &wish, 1, BATTLE_FORMAT_SINGLE, BATTLE_APP_VERSION_SWITCH_ORDER, FGC_EXPORT_GENERATION_E8},
        {8903, &wish, 1, BATTLE_FORMAT_SINGLE, BATTLE_APP_VERSION_RECOVERY, FGC_EXPORT_GENERATION_E7},
        {8904, &rest, 3, BATTLE_FORMAT_ROTATION, BATTLE_APP_VERSION_RECOVERY, FGC_EXPORT_GENERATION_E8},
        {8905, &rest, 3, BATTLE_FORMAT_TRIPLE, BATTLE_APP_VERSION_RECOVERY, FGC_EXPORT_GENERATION_E8},
        {8906, &rest, 1, BATTLE_FORMAT_SINGLE, BATTLE_APP_VERSION_SWITCH_ORDER, FGC_EXPORT_GENERATION_E8},
        {8907, &rest, 1, BATTLE_FORMAT_SINGLE, BATTLE_APP_VERSION_RECOVERY, FGC_EXPORT_GENERATION_E7},
    };

    for (u32 i = 0; i < ARRAY_COUNT(sPlans) + ARRAY_COUNT(sSleepPlans); i++)
    {
        const struct E8Plan *s = i < ARRAY_COUNT(sPlans) ? &sPlans[i] : &sSleepPlans[i - ARRAY_COUNT(sPlans)];
        for (u32 k = 0; k < 2 * s->count; k++)
            BuildMon(&mons[k], &s->mons[k]);
        built += PrintRequest(s->id, mons, s->count, s->format, BATTLE_APP_VERSION_RECOVERY, FGC_EXPORT_GENERATION_E8);
        requests++;
    }
    EXPECT_EQ(built, ARRAY_COUNT(sPlans) + ARRAY_COUNT(sSleepPlans));
    for (u32 i = 0; i < ARRAY_COUNT(refused); i++)
    {
        for (u32 k = 0; k < 2 * refused[i].count; k++)
            BuildMon(&mons[k], k == 0 ? refused[i].lead : &plain);
        PrintRequest(refused[i].id, mons, refused[i].count, refused[i].format, refused[i].version,
                     refused[i].generation);
        Test_MgbaPrintf("E8N_CASE id=%d kind=refuse req=%d", refused[i].id, refused[i].id);
        requests++;
    }
    // Not strict: Snore stays in the draw, half of the time, and fails there.
    BuildMon(&mons[0], &snore);
    BuildMon(&mons[1], &plain);
    EXPECT(PrintRequestAs(8950, mons, 1, BATTLE_FORMAT_SINGLE, BATTLE_APP_VERSION_RECOVERY, FGC_EXPORT_GENERATION_E8, FALSE));
    Test_MgbaPrintf("E8N_CASE id=8950 kind=draw req=8950 calls=6 bad=2");
    requests++;
    Test_MgbaPrintf("E8N_REQUESTS count=%d", requests);
    Free(mons);
}

// ------------------------------------------------- the newly strict sets

static bool32 HasRecoveryMove(struct Pokemon *mon)
{
    for (u32 m = 0; m < MAX_MON_MOVES; m++)
        switch (GetMonData(mon, MON_DATA_MOVE1 + m))
        {
        case MOVE_ROOST:
        case MOVE_WISH:
        case MOVE_PAIN_SPLIT:
        case MOVE_STRENGTH_SAP:
        case MOVE_LEECH_SEED:
        case MOVE_REST:
        case MOVE_SLEEP_TALK:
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

// Real sets with the seven moves, all of each set simulated: a Single of every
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
        if (!HasRecoveryMove(&mons[0]))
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

// The same sets as battles of today send them (V24 and V25, generation 3, not
// strict): their recovery moves are unsupported, their E7 items or moves may be
// closed by the gate. Two GC cores must play them alike.
#define OLD_EVERY 7
TEST("GC E8 native: older requests of sets with recovery moves")
{
    u32 chunk, found = 0, requests = 0;
    struct Pokemon *mons = AllocZeroed(2 * sizeof(struct Pokemon));
    for (chunk = 0; chunk < 8; chunk++)
        PARAMETRIZE_LABEL("%d", chunk) {}
    chunk = gFunctionTestRunnerState->runParameter;
    for (u32 set = chunk * SETS_CHUNK; set < (chunk + 1) * SETS_CHUNK && set < NUM_FRONTIER_MONS; set++)
    {
        CreateFacilityMon(&gBattleFrontierMons[set], 50, 31, 0x12345678, 0, &mons[0]);
        if (!HasRecoveryMove(&mons[0]) || found++ % OLD_EVERY != 0)
            continue;
        mons[1] = mons[0];
        for (u32 version = BATTLE_APP_VERSION_ACTION_LIMITS; version <= BATTLE_APP_VERSION_SWITCH_ORDER; version++)
            for (u32 strict = 0; strict < 2; strict++)
            {
                const u32 id = 30000 + 10000 * (version - BATTLE_APP_VERSION_ACTION_LIMITS) + 5000 * strict + set;
                PrintRequestAs(id, mons, 1, BATTLE_FORMAT_SINGLE, version, FGC_EXPORT_GENERATION_E7, strict);
                Test_MgbaPrintf("E8N_CASE id=%d kind=old req=%d strict=%d", id, id, strict);
                requests++;
            }
    }
    Test_MgbaPrintf("E8N_OLDREQUESTS chunk=%d sets=%d count=%d", chunk, found, requests);
    EXPECT_GT(requests, 0);
    Free(mons);
}
