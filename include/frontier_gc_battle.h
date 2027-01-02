#ifndef GUARD_FRONTIER_GC_BATTLE_H
#define GUARD_FRONTIER_GC_BATTLE_H

// Frontier content: GC Battle test. Internal interface between the mode
// (frontier_gc_battle.c) and its presentation exporter (frontier_gc_battle_gfx.c).

#include "gc_ext/battle_protocol.h"

struct FrontierGcBattleScene
{
    struct Pokemon *player;    // the player's battler (party member)
    struct Pokemon *opponent;  // the opponent (mode-owned, export slot 0x80)
    u16 trainerId;
    u8 environment;
};

void FrontierGcBattle_GetScene(struct FrontierGcBattleScene *scene);
bool FrontierGcBattle_ResolveAsset(const AssetKey *key, AssetInfo *info, const u8 **data);
void FrontierGcBattle_FreeGfx(void);
// V17: the next GC battle refuses to start, instead of normalising every held
// item, if an item is not simulated (RULE_STRICT_ITEMS).
void FrontierGcBattle_SetStrictItems(bool8 strict);
// M4-B1n: starts the rental battle (frontier_gc_rental.c): V26, strict.
void FrontierGcBattle_StartRental(void);

// Exporter feature generation (M4-B1d-0c, gba-gc-extension docs/b1d0-e1-spec.md 4).
// A generation says which static conversions the exporter makes. It is not
// sent: the request bytes and the GC that reads them do not change. Each
// conversion also has the first request version it is made for, so a later
// request version keeps it (a feature is never tied to "the latest version").
//   generation 1: the exporter of M4-B1d-0 and before
//   generation 2: E1 (Hidden Power, Return, Frustration as plain hits; Beast
//                 Boost as BABIL_KO_STAT; the four critical-hit abilities as
//                 having no effect under RULE_NO_CRITICAL_HITS), for requests
//                 V23 (FGC_E1_MIN_VERSION) and later
//   generation 3: E7 (M4-B1d-b, docs/b1d-e7-design.md 14): Taunt, Encore,
//                 Disable, Torment as BEFF_LIMIT, Choice Band / Specs / Scarf
//                 and Assault Vest as their two records, for requests V24
//                 (FGC_E7_MIN_VERSION) and later, outside Rotation, when the
//                 battle passes the E7 gate (else as generation 2)
//   generation 4: E8 (M4-B1i and M4-B1j, docs/b1i-e8-first-half.md 6,
//                 b1j-e8-second-half.md 5): Roost, Wish, Pain Split, Strength
//                 Sap, Leech Seed, Rest and Sleep Talk as their V26 records,
//                 for requests V26 (FGC_E8_MIN_VERSION), in Single and Double.
//                 What battles use since release 14 (docs/b1l-v26-official.md).
//                 Requests before V26 are the same as at generation 3.
// Requests V11-V22 and V23 at generation 1 are built exactly as before; V23
// at generation 3 as at generation 2; V24 at generation 2, and V24 at
// generation 3 without an E7 element, as V23 (the version byte apart).
#define FGC_EXPORT_GENERATION_BASE 1
#define FGC_EXPORT_GENERATION_E1   2
#define FGC_EXPORT_GENERATION_E7   3
#define FGC_EXPORT_GENERATION_E8   4
#define FGC_EXPORT_GENERATION      FGC_EXPORT_GENERATION_E8  // what battles use
#define FGC_E1_MIN_VERSION         BATTLE_APP_VERSION_HIT_STAT_ITEMS
#define FGC_E7_MIN_VERSION         BATTLE_APP_VERSION_ACTION_LIMITS
#define FGC_E8_MIN_VERSION         BATTLE_APP_VERSION_RECOVERY

// M4-B1d-b: E7 in a request (FinishE7), the first reason found.
enum FrontierGcE7
{
    FGC_E7_NONE,           // no E7 move or item in the battle (or not V24 at generation 3)
    FGC_E7_SENT,           // sent as BEFF_LIMIT and the item records
    FGC_E7_OFF_ROTATION,   // Rotation: E7 elements kept as before (the GC refuses them there)
    FGC_E7_OFF_MOVE,       // a Pokemon knows a gate move (items, move callers, Sucker Punch ...)
    FGC_E7_OFF_ABILITY,    // a Pokemon has a gate ability (Oblivious, Aroma Veil, Prankster ...)
    FGC_E7_OFF_ITEM,       // a Pokemon holds a gate item (Mental Herb)
};

// Whether the battle's held items take part (V17), as the GBA shows it.
enum FrontierGcItemState
{
    FGC_ITEMS_NOT_SENT,
    FGC_ITEMS_SIMULATED,
    FGC_ITEMS_OFF_ITEM,     // an item is not simulated: every item is off
    FGC_ITEMS_OFF_ABILITY,  // an item ability: every item is off
};

// M4-B1a+ (V18): what became of the battle's audited Z-Crystals and Mega
// Stones (AcceptGimmickItems). Accepted: held, with no effect (BICLASS_NONE).
enum FrontierGcGimmickItemState
{
    FGC_GIMMICK_ITEMS_NONE,         // no Pokemon holds an audited candidate
    FGC_GIMMICK_ITEMS_ACCEPTED,
    FGC_GIMMICK_ITEMS_OFF_VERSION,  // not a V18 request
    FGC_GIMMICK_ITEMS_OFF_RULES,    // the request does not forbid gimmicks
    FGC_GIMMICK_ITEMS_OFF_FORM,     // a Pokemon of the battle changes form by itself
    FGC_GIMMICK_ITEMS_OFF_MOVE,     // a Pokemon knows a move that reads or moves held items
};

// M4-B1d-0c: Beast Boost (E1) in a request, for the first holder the exporter
// looked at; the first reason found. UNSUPPORTED keeps the M4-B1d-0 handling.
enum FrontierGcBeastBoost
{
    FGC_BEAST_BOOST_NONE,          // no Pokemon of the battle has Beast Boost
    FGC_BEAST_BOOST_SENT,          // sent as BABIL_KO_STAT
    FGC_BEAST_BOOST_OFF_E1,        // older generation or request version
    FGC_BEAST_BOOST_OFF_MOVE,      // a Pokemon knows a move that can change its stats or ability
    FGC_BEAST_BOOST_OFF_ABILITY,   // a Pokemon has an ability that can change or suppress it
    FGC_BEAST_BOOST_OFF_FORM,      // the holder can change form in this battle
    FGC_BEAST_BOOST_OFF_RULES,     // the request allows gimmicks (Mega Evolution, Dynamax, Tera)
};

#if TESTING
// Test hooks (test/battle/gc_gimmick_item_reference.c): the exporter's own
// judgement, through the code a real battle runs.
struct FrontierGcExportTest
{
    u8 roster;            // BATTLE_APP_VERSION_* of the battle
    u8 format;            // BATTLE_FORMAT_*
    u8 count;             // Pokemon per side, 1..3
    bool8 strictItems;    // FrontierGcBattle_SetStrictItems
    bool8 strictAll;      // also RULE_STRICT_ABILITIES and RULE_STRICT_MOVES
    bool8 allowGimmicks;  // a request without RULE_NO_GIMMICKS
    bool8 allowCriticalHits;  // M4-B1d-0c: a request without RULE_NO_CRITICAL_HITS (exporter tests only)
    struct Pokemon *mons; // `count` player Pokemon, then `count` opponents
};
struct FrontierGcExportResult
{
    bool8 built;             // a request was built (else `refusal` says why)
    const u8 *refusal;
    u8 itemState;            // FGC_ITEMS_*
    u16 itemReason;          // the item or ability that turned every item off
    u8 gimmickState;         // FGC_GIMMICK_ITEMS_*
    BattleRequest *request;  // the request as the GC decodes it (caller frees; NULL if not built)
    u8 beastBoostGate;       // M4-B1d-0c FGC_BEAST_BOOST_*: why Beast Boost stayed UNSUPPORTED
    u16 beastBoostGateBy;    // the move or ability that closed the gate (0 otherwise)
    u8 e7State;              // M4-B1d-b FGC_E7_*
    u16 e7GateBy;            // the move, ability or item that closed the E7 gate (0 otherwise)
};
u8 FrontierGcBattle_TestMoveSupport(u8 roster, u8 format, u16 move);  // UNSUP_* reasons, 0 = supported
u8 FrontierGcBattle_TestGimmickItem(u16 item, u16 species);          // 0, or the audited candidate's kind
void FrontierGcBattle_TestExport(const struct FrontierGcExportTest *test, struct FrontierGcExportResult *result);
void FrontierGcBattle_TestExportFixture(u16 lab, u8 roster, u8 format, bool8 endurance, u16 trainer,
                                        struct FrontierGcExportResult *result);
u16 FrontierGcBattle_TestLabCount(void);
// M4-B1m: what FrontierGcBattle_Start asked for, and what Init made of it.
struct FrontierGcPendingTest
{
    u8 appVersion;    // the version MODE announces
    u8 askedPolicy;   // RESULT_POLICY_* from the script
    u8 policy;        // ... and the one in the request
    u8 generation;    // FGC_EXPORT_GENERATION_* in effect
    u8 count;         // Pokemon per side
    u8 leadSlot;      // the export slot of the first player Pokemon
    bool8 strictItems;
};
void FrontierGcBattle_TestExportPending(struct FrontierGcExportResult *result, struct FrontierGcPendingTest *pending,
                                        struct Pokemon *mons);
// M4-B1n: the mode's own handler and battle id; a rental battle with other Pokemon.
struct GcModeHandler;
const struct GcModeHandler *FrontierGcBattle_TestMode(void);
u32 FrontierGcBattle_TestBattleId(void);
bool8 FrontierGcBattle_TestQuitPromptOpen(void);
bool8 FrontierGcBattle_TestRentalRefusal(struct Pokemon *mons, const u8 **reason);
// M4-B1k: a Lab's Pokemon (L194 on, no Frontier set) as the exporter builds it.
struct FrontierGcLabMon
{
    u16 species, ability, item, status;
    u16 hp, maxHp, attack, defense, spAttack, spDefense, speed;
    u16 moves[MAX_MON_MOVES];
    u8 pp[MAX_MON_MOVES];
};
bool8 FrontierGcBattle_TestLabMon(u16 lab, u32 side, u32 index, struct FrontierGcLabMon *out);  // FALSE past the last
void FrontierGcBattle_TestResolveAbility(u8 roster, u16 ability, BattleAbility *out);
void FrontierGcBattle_TestSetLegacyExport(bool8 legacy);  // TRUE: as M4-B1a (no move flags, no gimmick items)
// M4-B1d-0c: build with another exporter generation (0 = FGC_EXPORT_GENERATION), for
// TestExport, TestExportFixture and TestMoveSupport alike; tests set it back to 0.
#define FGC_HAS_EXPORT_GENERATION 1
void FrontierGcBattle_TestSetExportGeneration(u8 generation);
// Generation 4 without Rest and Sleep Talk, as M4-B1i left it (gc_e8_coverage.c). TRUE until set back.
void FrontierGcBattle_TestSetE8FirstHalf(bool8 firstHalf);
void FrontierGcBattle_TestSetMapEnvironment(bool8 fromMap);  // TRUE: a fixture export takes the map's environment
// M4-B1d-0c: the move as FillEntry resolves it for `mon` (E1 reads its IVs and friendship).
void FrontierGcBattle_TestResolveMonMove(u8 roster, u8 format, struct Pokemon *mon, u16 move, BattleMove *out);
#endif

#endif // GUARD_FRONTIER_GC_BATTLE_H
