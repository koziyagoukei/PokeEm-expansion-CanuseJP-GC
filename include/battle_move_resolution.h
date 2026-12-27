#ifndef GUARD_BATTLE_MOVE_RESOLUTION_H
#define GUARD_BATTLE_MOVE_RESOLUTION_H

#include "constants/battle_move_resolution.h"

enum CancelerResult DoAttackCanceler(void);
enum MoveEndResult DoMoveEnd(enum MoveEndState endMode, enum MoveEndState endState);
enum MoveResult DoStatChange(void);

bool32 IsStatChangeMove(enum Move move);

#if TESTING
// M4-B1k: what each battler's last calling move (Sleep Talk) called, and at whom,
// for test/battle/gc_e8_lab_reference.c. turn: 1 on the first turn; target: battler + 1.
struct TestCalledMove
{
    u16 turn, move, target;
};
extern struct TestCalledMove gTestCalledMoves[MAX_BATTLERS_COUNT];
#endif
#endif // GUARD_BATTLE_MOVE_RESOLUTION_H
