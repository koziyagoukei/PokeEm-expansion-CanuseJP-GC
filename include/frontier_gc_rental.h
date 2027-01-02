#ifndef GUARD_FRONTIER_GC_RENTAL_H
#define GUARD_FRONTIER_GC_RENTAL_H

// Frontier content (M4-B1n, M4-B1p): the Cube Tester's rental battles. The
// player picks three of six fixed Battle Frontier sets and fights a fixed team
// of three on the GameCube (Single or Double, request V26, every strict rule).
// In a Double the first two lead, left and right, and the third is the reserve. The Pokemon exist only
// in this mode's own memory: the player's party, boxes and save are not used.

#define GC_RENTAL_CHOICES 6
#define GC_RENTAL_TEAM    3
#define GC_RENTAL_FOES    3
#define GC_RENTAL_LEVEL   50

// VAR_0x8004 of FrontierGcRental_Choose (data/maps/FrontierCubeTester/scripts.inc).
enum FrontierGcRentalFormat { GC_RENTAL_SINGLE, GC_RENTAL_DOUBLE };

// What the reception is told, once per battle (FrontierGcRental_TakeOutcome).
// data/maps/FrontierCubeTester/scripts.inc switches on these numbers.
enum FrontierGcRentalOutcome
{
    GC_RENTAL_NONE,         // no battle was asked for, or its outcome was already taken
    GC_RENTAL_WIN,
    GC_RENTAL_LOSE,
    GC_RENTAL_DRAW,
    GC_RENTAL_CANCELLED,    // the player gave the battle up (the GameCube confirmed it)
    GC_RENTAL_NO_RESULT,    // the battle had begun, and no result was accepted
    GC_RENTAL_NOT_STARTED,  // refused, another version, or left before the first turn
};

struct Pokemon;

// Pokemon `index` (0..2, in battle order) of a side of the battle asked for.
void FrontierGcRental_CreateBattleMon(u32 side, u32 index, struct Pokemon *mon);
bool32 FrontierGcRental_IsDouble(void);
void FrontierGcRental_SetOutcome(u8 outcome);

// Script specials.
void FrontierGcRental_Choose(void);       // waitstate; VAR_0x8004: the format; VAR_RESULT: TRUE when three are chosen
void FrontierGcRental_Start(void);        // waitstate
u16 FrontierGcRental_TakeOutcome(void);   // GC_RENTAL_*, then GC_RENTAL_NONE

#if TESTING
// The format of the calls below (Single until told otherwise, and after TakeOutcome).
void FrontierGcRental_TestSetFormat(u32 format);
u16 FrontierGcRental_TestSet(bool32 foe, u32 team, u32 index);  // the Frontier set's number
void FrontierGcRental_TestCreateChoice(u32 choice, struct Pokemon *mon);  // as the choice screen shows it
void FrontierGcRental_TestSetTeam(const u8 *picks, u32 foe);    // as the choice screen leaves it
u32 FrontierGcRental_TestPickCount(void);
u32 FrontierGcRental_TestFoe(void);
// The choice screen's own key handling, without the screen. Returns GC_RENTAL_KEY_*.
enum { GC_RENTAL_KEY_STAY, GC_RENTAL_KEY_FAIL, GC_RENTAL_KEY_CONFIRMED, GC_RENTAL_KEY_LEFT };
void FrontierGcRental_TestOpenChoice(void);
u32 FrontierGcRental_TestChoiceKey(u16 key);
const u8 *FrontierGcRental_TestPicks(void);
#endif

#endif // GUARD_FRONTIER_GC_RENTAL_H
