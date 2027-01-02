// Frontier content: Single and multi-format GC Battle tests (GC_MODE_BATTLE).
//
// Started from the debug menu. Builds a GcBattleRequestV1 from the player's
// lead Pokemon and the lead of a trainer's party, resolved from this game's
// own move/species/type data, and runs it through the generic GC Extension
// connector. The GameCube owns the temporary battle state; the GBA is the
// command input and second screen. The result is shown; with the "apply"
// variant, HP and PP of the lead are written back once, after the link is
// closed and the result was validated. Nothing else is changed.
#include "global.h"
#include "battle.h"
#include "battle_frontier.h"
#include "battle_main.h"
#include "battle_setup.h"
#include "battle_stat_change.h"
#include "config_changes.h"
#include "data.h"
#include "event_data.h"
#include "field_weather.h"
#include "item.h"
#include "main.h"
#include "malloc.h"
#include "move.h"
#include "pokemon.h"
#include "random.h"
#include "script.h"
#include "sound.h"
#include "string_util.h"
#include "constants/battle.h"
#include "constants/battle_frontier.h"
#include "constants/battle_set_effect.h"
#include "constants/characters.h"
#include "constants/hold_effects.h"
#include "constants/items.h"
#include "constants/songs.h"
#include "gc_extension.h"
#include "gc_ext/battle_protocol.h"
#include "frontier_gc_battle.h"
#include "frontier_gc_rental.h"

// The largest request this mode can build (six Pokemon in all, every block at
// its maximum), from the protocol's own formula, so the encoder never refuses one.
#define REQUEST_CAPACITY BATTLE_REQUEST_MAX_BYTES(PARTY_SIZE, NUMBER_OF_MON_TYPES)
STATIC_ASSERT(MAX_MON_MOVES == 4, GcRequestFourMoves);

enum GbaScreen { SCREEN_PREPARE, SCREEN_COMMAND, SCREEN_MOVES, SCREEN_TARGET, SCREEN_REPLACE, SCREEN_SWITCH, SCREEN_PIVOT, SCREEN_QUIT, SCREEN_WAIT, SCREEN_ENDED };

struct FrontierGcBattle
{
    struct Pokemon opponent[GC_MAX_EXTRA_MONS];
    u8 request[REQUEST_CAPACITY];
    u32 requestLength;
    u32 battleId;
    u32 leadPersonality;
    u16 trainerId;
    u8 environment;
    u8 leadSlot;
    u8 policy;
    u8 format, count, fieldCount;
    u8 roster; // zero for the legacy app, otherwise the roster app version
    bool8 endurance; // debug: V9 fixtures against weak foes for long battles
    u16 lab;         // debug: ability lab fixture (1..), 0 otherwise (M4-B1d-c: past 255)
    bool8 gen5Weather; // debug lab: the Gen 5 weather rules instead of this build's (V15)
    bool8 gen7Terrain; // debug lab: the Gen 7 terrain boost (x1.5) instead of this build's (V16)
    bool8 strictItems; // V17: refuse to start rather than normalise items (RULE_STRICT_ITEMS)
    bool8 gen3Items;   // debug lab: the Gen 3 type item boost (x1.1, Sea Incense x1.05) (V17)
    u8 itemState;      // V17 ITEMS_*: simulated, or why every item is off
    u16 itemReason;    // the item (ITEMS_OFF_ITEM) or ability (ITEMS_OFF_ABILITY) that normalised them
    u8 gimmickState;   // V18 FGC_GIMMICK_ITEMS_*: the audited Z-Crystals and Mega Stones (AcceptGimmickItems)
    bool8 rental;      // M4-B1n: the Cube Tester's rental battle (frontier_gc_rental.c), every strict rule
    u8 labGeneration;  // M4-B1d-0d debug lab: the exporter generation (0: FGC_EXPORT_GENERATION)
    bool8 e7Off;       // M4-B1d-b: the E7 gate closed; E7 elements are built as at generation 2
    u8 e7State;        // FGC_E7_* (FinishE7)
    u16 e7GateBy;      // the move, ability or item that closed the gate
#if TESTING
    struct Pokemon *testMons;  // FrontierGcBattle_TestExport: the battle's Pokemon
    bool8 testStrictAll, testAllowGimmicks, testAllowCriticalHits;
    u8 testBeastBoost;     // FGC_BEAST_BOOST_* (ExportE1Abilities)
    u16 testBeastBoostBy;
#endif
    u8 rotation, target;
    BattleMultiState multiState;
    u8 status[2][BATTLE_FIELD_SLOTS];
    s8 stages[2][BATTLE_FIELD_SLOTS][BSTAT_COUNT];
    u8 volatiles[2][BATTLE_FIELD_SLOTS]; // APP V9 BVF_* flags
    u8 reserveMask, struggleMask;
    BattleMultiAction multiAction;
    u8 screen;
    u8 quitFrom;       // SCREEN_QUIT: the screen B was pressed on
    bool8 quitYes;
    u8 cursor;
    u8 supportedMask;
    BattleState state;
    bool8 haveState;
    BattleAction pending;
    bool8 resultAccepted;
    bool8 applied;
    BattleResult result;
    u8 message[48];
};

static EWRAM_DATA struct FrontierGcBattle *sBattle = NULL;
static EWRAM_DATA u8 sPendingPolicy = 0;
static EWRAM_DATA u16 sPendingTrainer = 0;
static EWRAM_DATA u8 sPendingFormat = 0;
static EWRAM_DATA u8 sPendingRoster = 0;
static EWRAM_DATA bool8 sPendingEndurance = FALSE;
static EWRAM_DATA u16 sPendingLab = 0;
static EWRAM_DATA bool8 sPendingStrictItems = FALSE;
static EWRAM_DATA bool8 sPendingRental = FALSE;
static EWRAM_DATA u8 sItemRefusal[64] = {0};  // a strict item refusal (outlives the battle data)
enum
{
    ITEMS_NOT_SENT = FGC_ITEMS_NOT_SENT,
    ITEMS_SIMULATED = FGC_ITEMS_SIMULATED,
    ITEMS_OFF_ITEM = FGC_ITEMS_OFF_ITEM,
    ITEMS_OFF_ABILITY = FGC_ITEMS_OFF_ABILITY,
};

static const u8 sText_StruggleRules[] = _("{ENG}Unsupported Struggle rules.");
static const u8 sText_NoMemory[] = _("{ENG}Not enough memory.");
static const u8 sText_RequestTooLarge[] = _("{ENG}GC battle request too large.");
static const u8 sText_InDevelopment[] = _("{ENG}GC request V26 is not in this ROM.");
static const u8 sText_NoLead[] = _("{ENG}No able Pokemon with a supported move.");
static const u8 sText_NoOpponent[] = _("{ENG}The trainer has no Pokemon.");
static const u8 sText_NoMoves[] = _("{ENG}Lead has no supported move.");
static const u8 sText_NoOpponentMoves[] = _("{ENG}Opponent has no supported move.");
static const u8 sText_Prepare[] = _("{ENG}GC Battle: waiting for the GameCube");
static const u8 sText_Fight[] = _("たたかう");
static const u8 sText_Cursor[] = _("{ENG}>");
static const u8 sText_Unsupported[] = _("{ENG}(unsupported)");
static const u8 sText_Wait[] = _("{ENG}GameCube is resolving the turn...");
static const u8 sText_Win[] = _("{ENG}WIN!");
static const u8 sText_Draw[] = _("{ENG}Draw.");
static const u8 sText_Lose[] = _("{ENG}LOSE...");
static const u8 sText_Cancelled[] = _("{ENG}Battle cancelled.");
static const u8 sText_Refused[] = _("{ENG}Battle not supported.");
static const u8 sText_HelpCommand[] = _("{ENG}A: Fight   B: Quit?");
static const u8 sText_HelpMoves[] = _("{ENG}A: Use move   B: Back");
static const u8 sText_HelpEnded[] = _("{ENG}A: Return");
static const u8 sText_Vs[] = _("{ENG}VS ");
static const u8 sText_Lv[] = _("{ENG} Lv.");
static const u8 sText_Hp[] = _("{ENG}HP ");
static const u8 sText_Pp[] = _("{ENG}PP ");
static const u8 sText_Slash[] = _("{ENG}/");
static const u8 sText_Jpn[] = _("{JPN}");
static const u8 sText_Eng[] = _("{ENG}");
static const u8 sText_NotApplied[] = _("{ENG}Result shown only; party unchanged.");
static const u8 sText_NoResult[] = _("{ENG}No battle result; party unchanged.");
static const u8 sText_AppliedHp[] = _("{ENG}Applied to lead: HP ");
static const u8 sText_ApplyRefused[] = _("{ENG}Result not applied (lead changed).");

// ------------------------------------------------------------- request

static u8 TypeQuarters(enum Type attack, enum Type defend)
{
    return (gTypeEffectivenessTable[attack][defend] + 512) >> 10;
}

static u8 ResolveConditionEffect(enum Move move, u16 effect)
{
    // Export only single-stat primary effects. Multi-stat and conditional
    // effects remain unavailable until the GC supports their full behavior.
    if (effect == EFFECT_STAT_CHANGE && GetMoveAdditionalEffectCount(move) == 1)
    {
        static const enum Stat stats[] = {STAT_ATK, STAT_DEF, STAT_SPATK, STAT_SPDEF, STAT_SPEED, STAT_ACC, STAT_EVASION};
        const struct AdditionalEffect *change = gMovesInfo[move].additionalEffects;
        const bool32 down = change->moveEffect == STAT_CHANGE_EFFECT_MINUS;
        if (!down && change->moveEffect != STAT_CHANGE_EFFECT_PLUS)
            return BME_HIT;
        if (change->chance || change->onlyIfTargetRaisedStats || change->onChargeTurnOnly
         || change->preAttackEffect || change->onSide || change->pledgeCombo
         || (change->self && GetMoveTarget(move) != TARGET_USER))
            return BME_HIT;
        u8 resolved = BME_HIT;
        for (u32 stat = 0; stat < ARRAY_COUNT(stats); stat++)
        {
            s32 amount = GetStatStage(stats[stat], change);
            if (!amount)
                continue;
            if (resolved || amount > 6)
                return BME_HIT;
            resolved = BATTLE_STAGE_EFFECT(stat, down ? -amount : amount);
        }
        return resolved;
    }
    if (effect == EFFECT_REFRESH)
        return BME_REFRESH;
    if (effect != EFFECT_NON_VOLATILE_STATUS || gMovesInfo[move].powderMove)
        return BME_HIT;
    switch (GetMoveNonVolatileStatus(move))
    {
    case MOVE_EFFECT_POISON: return BATTLE_STATUS_EFFECT(BST_POISON);
    case MOVE_EFFECT_TOXIC: return BATTLE_STATUS_EFFECT(BST_TOXIC);
    case MOVE_EFFECT_BURN: return BATTLE_STATUS_EFFECT(BST_BURN);
    case MOVE_EFFECT_PARALYSIS:
        return move == MOVE_THUNDER_WAVE ? BME_ELECTRIC_PARALYSIS : BATTLE_STATUS_EFFECT(BST_PARALYSIS);
    case MOVE_EFFECT_SLEEP: return BATTLE_STATUS_EFFECT(BST_SLEEP);
    default: return BME_HIT;
    }
}

// ------------------------------------------------------------- V8 effects
//
// Resolves a move into the GC's effect descriptors from this build's move
// data (effect, argument, hit count, flags and additional effects) and
// battle config. Anything that cannot be expressed exactly is reported as
// unsupported, with the game's effect id kept for the host's debug log.

// Set when a list would need more than BATTLE_MAX_EFFECTS descriptors; the
// move is then refused instead of being sent with a truncated list.
static EWRAM_DATA bool8 sEffectOverflow = FALSE;

static bool8 PushEffect(BattleMove *out, BattleEffect e)
{
    if (out->effect_count >= BATTLE_MAX_EFFECTS)
    {
        sEffectOverflow = TRUE;
        return FALSE;
    }
    out->effects[out->effect_count++] = e;
    return TRUE;
}

// V10: when an additional effect of a hit runs, as the battle engine does it
// (Cmd_setadditionaleffects / CanApplyAdditionalEffect): a self effect once
// after the move (after the last target of a spread move), other effects
// on every hit of a multi-strike move, otherwise once per target.
static u8 EffectTiming(enum Move move, bool8 self, bool8 damaging)
{
    if (sBattle->roster < BATTLE_APP_VERSION_TIMING || !damaging)
        return 0;
    if (self)
        return BEFL_TIMING(BETIME_AFTER_MOVE);
    if (gMovesInfo[move].multiHit || GetMoveStrikeCount(move) > 1)
        return BEFL_TIMING(BETIME_PER_HIT);
    return BEFL_TIMING(BETIME_PER_TARGET);
}

static bool8 VolatilesEnabled(void)
{
    return sBattle->roster >= BATTLE_APP_VERSION_VOLATILES;
}

// Modifier records (requests V13+, gba-gc-extension docs/modifiers.md): one
// record type for moves and abilities, a stage, a percent and up to two
// predicates that must all hold. The GC runs them without code of its own
// for any move or ability.
#define MODIFIER(stage, percent, k0, a0, k1, a1) \
    ((BattleModifier){stage, percent, {{k0, a0}, {k1, a1}}})

static BattleEffect ModifierEffect(BattleModifier mod)
{
    BattleEffect e = {.kind = BEFF_MODIFIER};
    e.mod = mod;
    return e;
}

static BattleAbilityHook ModifierHook(BattleModifier mod)
{
    BattleAbilityHook h = {.kind = BABIL_MODIFIER};
    h.mod = mod;
    return h;
}

static bool8 PushEffect(BattleMove *out, BattleEffect e);
static u8 ExportStatusMask(u32 status);

// ---------------------------------------------------------------------------
// Game data -> modifier records (every battle). Each entry reproduces one
// modifier of this build's damage code (battle_util.c) exactly: its stage,
// its condition and its factor. Requests before V14 keep the V13 export
// (Hex only), so V13 requests are unchanged; the Ability Lab's own
// definitions are separate (sLabAbilities, debug fixtures only).

static const struct AbilityModifier
{
    u16 ability;
    BattleModifier mod;
} sAbilityModifiers[] = {
    // CalcMoveBasePowerAfterModifiers: power x1.5 while poisoned (physical) or burned (special).
    {ABILITY_TOXIC_BOOST, MODIFIER(BATTLE_MODIFIER_STAGE(BMOD_POWER, BCAT_PHYSICAL), 150,
                                   BPRED_STATUS, (1u << BST_POISON) | (1u << BST_TOXIC), 0, 0)},
    {ABILITY_FLARE_BOOST, MODIFIER(BATTLE_MODIFIER_STAGE(BMOD_POWER, BCAT_SPECIAL), 150,
                                   BPRED_STATUS, 1u << BST_BURN, 0, 0)},
    // CalcAttackStat: the attacking stat x0.5 at half HP or less (both categories).
    {ABILITY_DEFEATIST, MODIFIER(BMOD_ATTACK, 50, BPRED_HP_AT_MOST, 2, 0, 0)},
};

// The move's own modifier record, or FALSE if the effect cannot be one.
static bool8 ExportMoveModifier(enum Move move, enum BattleMoveEffects effect, BattleMove *out)
{
    switch (effect)
    {
    case EFFECT_DOUBLE_POWER_ON_ARG_STATUS:
    {
        // CalcMoveBasePower: Hex, Venoshock ... base power x2 while the target
        // has one of the move's statuses. The moves that also cure the status
        // (their substitute exception) stay unsupported.
        const u8 mask = ExportStatusMask(GetMoveEffectArg_Status(move));
        if (sBattle->roster < BATTLE_APP_VERSION_MODIFIERS || mask == 0
         || (GetMoveAdditionalEffectCount(move) && GetMoveAdditionalEffectById(move, 0)->moveEffect == MOVE_EFFECT_REMOVE_STATUS))
            return FALSE;
        return PushEffect(out, ModifierEffect(MODIFIER(BMOD_BASE_POWER, 200, BPRED_STATUS | BPRED_DEFENDER, mask, 0, 0)));
    }
    case EFFECT_BRINE:
        // CalcMoveBasePowerAfterModifiers: power x2 while the target is at half HP or less.
        if (sBattle->roster < BATTLE_APP_VERSION_FIXED_POINT)
            return FALSE;
        return PushEffect(out, ModifierEffect(MODIFIER(BMOD_POWER, 200, BPRED_HP_AT_MOST | BPRED_DEFENDER, 2, 0, 0)));
    default:
        return FALSE;
    }
}

static void ExportAbilityModifiers(enum Ability ability, BattleAbility *a);

// ---------------------------------------------------------------------------
// Request V15 weather (gba-gc-extension docs/weather.md). The GC keeps one
// weather state and runs the shared operations (set, suppression, countdown,
// residual, the weather step of the damage); everything this build decides
// becomes data here, read from its battle code and configs:
//   - the field rules: residual damage and its immune types, no freezing in
//     sun, the weather damage step and the weather stat boosts;
//   - the weather moves (EFFECT_WEATHER), the weather rules of other moves
//     (accuracy, charge, type, power, healing);
//   - the weather abilities (setters, suppression, speed, evasion, power,
//     residual). Everything else about weather stays unsupported.
// The Ability Lab can ask for the Gen 5 rules instead (gen5Weather) to show
// that the same GC follows the GBA's settings.

static bool8 WeatherEnabled(void)
{
    return sBattle->roster >= BATTLE_APP_VERSION_WEATHER;
}

// This build's weather kinds the GC models; primal weather, strong winds,
// fog and darkness have no GC kind (their moves and abilities stay unsupported).
static u8 ExportWeather(enum BattleWeather weather)
{
    switch (weather)
    {
    case BATTLE_WEATHER_SUN:          return BWEATHER_SUN;
    case BATTLE_WEATHER_RAIN:
    case BATTLE_WEATHER_RAIN_DOWNPOUR: return BWEATHER_RAIN;
    case BATTLE_WEATHER_SANDSTORM:    return BWEATHER_SANDSTORM;
    case BATTLE_WEATHER_HAIL:         return BWEATHER_HAIL;
    case BATTLE_WEATHER_SNOW:         return BWEATHER_SNOW;
    default:                          return BWEATHER_NONE;
    }
}

// TryChangeBattleWeather: 5 turns; ability weather before Gen 6 keeps the
// counter it finds (none: no end). A rock's 8 turns are the holder's item
// record (V17, ResolveItem); the GC applies it only to a limited count.
static u8 AbilityWeatherTurns(void)
{
    return sBattle->gen5Weather || GetConfig(B_ABILITY_WEATHER) < GEN_6 ? BWEATHER_TURNS_KEEP : 5;
}

static u8 SnowWarningWeather(void)
{
    return sBattle->gen5Weather || GetConfig(B_SNOW_WARNING) < GEN_9 ? BWEATHER_HAIL : BWEATHER_SNOW;
}

#define W_SUN BWEATHER_BIT(BWEATHER_SUN)
#define W_RAIN BWEATHER_BIT(BWEATHER_RAIN)
#define W_SAND BWEATHER_BIT(BWEATHER_SANDSTORM)
#define W_HAIL BWEATHER_BIT(BWEATHER_HAIL)
#define W_SNOW BWEATHER_BIT(BWEATHER_SNOW)

// TryFieldEffects FIELD_EFFECT_OVERWORLD_WEATHER: the map weathers this build
// brings into a battle (rain, sandstorm, drought, snow, fog).
static bool8 MapBringsWeather(void)
{
    u8 frontier;
    if (TryGetRandomFrontierLogicalWeather(&frontier))
        return TRUE;
    switch (GetCurrentWeather())
    {
    case WEATHER_RAIN:
    case WEATHER_RAIN_THUNDERSTORM:
    case WEATHER_DOWNPOUR:
    case WEATHER_SANDSTORM:
    case WEATHER_DROUGHT:
    case WEATHER_SNOW:
    case WEATHER_FOG_HORIZONTAL:
    case WEATHER_FOG_DIAGONAL:
        return TRUE;
    default:
        return FALSE;
    }
}

static void ResolveFieldRules(BattleFieldRules *f)
{
    u32 k, n = 0;
    memset(f, 0, sizeof(*f));
    for (k = 0; k < BWEATHER_KINDS; k++)
        memset(f->weather[k].immune_types, BABIL_NO_TYPE, sizeof(f->weather[k].immune_types));
    // HandleEndTurnWeatherDamage: max HP / 16, not underground (underwater is not
    // modelled); the immune abilities are hooks, Safety Goggles an item (not simulated).
    f->weather[BWEATHER_SANDSTORM - 1] = (BattleWeatherKindRules){16, BWKF_UNDERGROUND_SAFE,
                                                                   {TYPE_ROCK, TYPE_GROUND, TYPE_STEEL}};
    f->weather[BWEATHER_HAIL - 1] = (BattleWeatherKindRules){16, BWKF_UNDERGROUND_SAFE,
                                                              {TYPE_ICE, BABIL_NO_TYPE, BABIL_NO_TYPE}};
    // CanSetNonVolatileStatus: no freeze or frostbite in sun.
    f->weather[BWEATHER_SUN - 1].flags = BWKF_NO_FREEZE;
    // GetWeatherDamageModifier (the weather step, one factor).
    f->modifiers[n++] = MODIFIER(BMOD_WEATHER, 150, BPRED_WEATHER, W_SUN, BPRED_MOVE_TYPE, TYPE_FIRE);
    f->modifiers[n++] = MODIFIER(BMOD_WEATHER, 50, BPRED_WEATHER, W_SUN, BPRED_MOVE_TYPE, TYPE_WATER);
    f->modifiers[n++] = MODIFIER(BMOD_WEATHER, 150, BPRED_WEATHER, W_RAIN, BPRED_MOVE_TYPE, TYPE_WATER);
    f->modifiers[n++] = MODIFIER(BMOD_WEATHER, 50, BPRED_WEATHER, W_RAIN, BPRED_MOVE_TYPE, TYPE_FIRE);
    // CalcDefenseStat, after the items: sandstorm Rock Sp. Def, snow Ice Defense.
    if (GetConfig(B_SANDSTORM_SPDEF_BOOST) >= GEN_4)
        f->modifiers[n++] = MODIFIER(BATTLE_MODIFIER_STAGE(BMOD_DEFENSE, BCAT_SPECIAL), 150, BPRED_WEATHER, W_SAND,
                                     BPRED_HAS_TYPE | BPRED_DEFENDER, TYPE_ROCK);
    f->modifiers[n++] = MODIFIER(BATTLE_MODIFIER_STAGE(BMOD_DEFENSE, BCAT_PHYSICAL), 150, BPRED_WEATHER, W_SNOW,
                                 BPRED_HAS_TYPE | BPRED_DEFENDER, TYPE_ICE);
    f->modifier_count = n;
}

// ---------------------------------------------------------------------------
// Request V16 terrain (gba-gc-extension docs/terrain.md). As for the weather,
// the GC owns the state and the shared operations (set, the grounded rule,
// the terrain predicates, status and priority prevention, the heal and the
// countdown); this build's terrain rules are data:
//   - the terrain rules: the airborne type, what each terrain prevents, the
//     Grassy heal, and the type power records (CalcMoveBasePowerAfterModifiers);
//   - the terrain moves (EFFECT_TERRAIN), Earthquake's Grassy halving;
//   - the surge abilities, Levitate's ungrounding, Surge Surfer, Grass Pelt.
// The Ability Lab can ask for the Gen 7 boost (gen7Terrain).

static bool8 TerrainEnabled(void)
{
    return sBattle->roster >= BATTLE_APP_VERSION_TERRAIN;
}

static u8 ExportTerrain(enum BattleTerrain terrain)
{
    switch (terrain)
    {
    case B_TERRAIN_ELECTRIC: return BTERRAIN_ELECTRIC;
    case B_TERRAIN_GRASSY:   return BTERRAIN_GRASSY;
    case B_TERRAIN_MISTY:    return BTERRAIN_MISTY;
    case B_TERRAIN_PSYCHIC:  return BTERRAIN_PSYCHIC;
    default:                 return BTERRAIN_NONE;
    }
}

#define T_ELEC BTERRAIN_BIT(BTERRAIN_ELECTRIC)
#define T_GRASS BTERRAIN_BIT(BTERRAIN_GRASSY)
#define T_MIST BTERRAIN_BIT(BTERRAIN_MISTY)
#define T_PSY BTERRAIN_BIT(BTERRAIN_PSYCHIC)

static void ResolveTerrainRules(BattleTerrainRules *t)
{
    // B_TERRAIN_TYPE_BOOST: x1.3 from Gen 8, x1.5 before.
    const u8 boost = sBattle->gen7Terrain || GetConfig(B_TERRAIN_TYPE_BOOST) < GEN_8 ? 150 : 130;
    u32 n = 0;
    memset(t, 0, sizeof(*t));
    t->airborne_type = TYPE_FLYING;  // IsBattlerGrounded (Levitate is a hook)
    t->terrain[BTERRAIN_ELECTRIC - 1].flags = BTKF_NO_SLEEP;                   // CanSetNonVolatileStatus
    t->terrain[BTERRAIN_GRASSY - 1].heal_divisor = 16;                         // FIRST_EVENT_BLOCK_GRASSY_TERRAIN_HEAL
    t->terrain[BTERRAIN_MISTY - 1].flags = BTKF_NO_STATUS | BTKF_NO_CONFUSION; // and CanBeConfused
    t->terrain[BTERRAIN_PSYCHIC - 1].flags = BTKF_BLOCK_PRIORITY;              // CanPsychicTerrainProtectTarget
    // CalcMoveBasePowerAfterModifiers, after the move's own modifiers, in this order.
    t->modifiers[n++] = MODIFIER(BMOD_POWER, boost, BPRED_ON_TERRAIN, T_GRASS, BPRED_MOVE_TYPE, TYPE_GRASS);
    t->modifiers[n++] = MODIFIER(BMOD_POWER, 50, BPRED_ON_TERRAIN | BPRED_DEFENDER, T_MIST, BPRED_MOVE_TYPE, TYPE_DRAGON);
    t->modifiers[n++] = MODIFIER(BMOD_POWER, boost, BPRED_ON_TERRAIN, T_ELEC, BPRED_MOVE_TYPE, TYPE_ELECTRIC);
    t->modifiers[n++] = MODIFIER(BMOD_POWER, boost, BPRED_ON_TERRAIN, T_PSY, BPRED_MOVE_TYPE, TYPE_PSYCHIC);
    t->modifier_count = n;
}

// The weather rules of a move other than its effect: accuracy (Thunder,
// Hurricane, Blizzard ...), read from this build's move flags.
static void ExportWeatherAccuracy(enum Move move, BattleMove *out)
{
    if (MoveAlwaysHitsInRain(move))
        PushEffect(out, (BattleEffect){.kind = BEFF_WEATHER_ACCURACY, .arg0 = W_RAIN, .arg2 = 0});
    if (MoveAlwaysHitsInHailSnow(move))
        PushEffect(out, (BattleEffect){.kind = BEFF_WEATHER_ACCURACY, .arg0 = W_HAIL | W_SNOW, .arg2 = 0});
    if (MoveHas50AccuracyInSun(move))
        PushEffect(out, (BattleEffect){.kind = BEFF_WEATHER_ACCURACY, .arg0 = W_SUN, .arg2 = 50});
}

// CalcMoveBasePowerAfterModifiers EFFECT_SOLAR_BEAM: x0.5 in rain, hail,
// snow and (B_SANDSTORM_SOLAR_BEAM) sandstorm; fog has no GC kind.
static bool8 ExportSolarBeamPower(BattleMove *out)
{
    const u8 mask = W_RAIN | W_HAIL | W_SNOW | (GetConfig(B_SANDSTORM_SOLAR_BEAM) >= GEN_3 ? W_SAND : 0);
    return PushEffect(out, ModifierEffect(MODIFIER(BMOD_POWER, 50, BPRED_WEATHER, mask, 0, 0)));
}

// Weather Ball (GetDynamicMoveType, CalcMoveBasePower): the weather's type and x2 power.
static bool8 ExportWeatherBall(BattleMove *out)
{
    return PushEffect(out, (BattleEffect){.kind = BEFF_WEATHER_TYPE, .arg0 = W_SUN, .arg2 = TYPE_FIRE})
        && PushEffect(out, (BattleEffect){.kind = BEFF_WEATHER_TYPE, .arg0 = W_RAIN, .arg2 = TYPE_WATER})
        && PushEffect(out, (BattleEffect){.kind = BEFF_WEATHER_TYPE, .arg0 = W_SAND, .arg2 = TYPE_ROCK})
        && PushEffect(out, (BattleEffect){.kind = BEFF_WEATHER_TYPE, .arg0 = W_HAIL | W_SNOW, .arg2 = TYPE_ICE})
        && PushEffect(out, ModifierEffect(MODIFIER(BMOD_BASE_POWER, 200, BPRED_WEATHER, BWEATHER_ALL, 0, 0)));
}

// Cmd_recoverbasedonsunlight: 20/30 of max HP in sun (sandstorm for Shore Up),
// 1/4 in any other weather (not Shore Up), else 1/2.
static bool8 ExportWeatherHeal(enum BattleMoveEffects effect, BattleMove *out)
{
    const u8 boosted = effect == EFFECT_SHORE_UP ? W_SAND : W_SUN;
    if (!PushEffect(out, (BattleEffect){.kind = BEFF_HEAL, .who = BWHO_USER, .arg0 = 1, .arg2 = 2})
     || !PushEffect(out, (BattleEffect){.kind = BEFF_WEATHER_HEAL, .who = BWHO_USER, .arg0 = boosted, .arg1 = 20, .arg2 = 30}))
        return FALSE;
    if (effect != EFFECT_SHORE_UP)
        return PushEffect(out, (BattleEffect){.kind = BEFF_WEATHER_HEAL, .who = BWHO_USER,
                                              .arg0 = BWEATHER_ALL & ~W_SUN, .arg1 = 1, .arg2 = 4});
    return TRUE;
}


// STATUS1_* bits of a move argument as a mask of 1 << BST_*.
static u8 ExportStatusMask(u32 status)
{
    u8 mask = 0;
    if (status & STATUS1_SLEEP)        mask |= 1u << BST_SLEEP;
    if (status & STATUS1_POISON)       mask |= 1u << BST_POISON;
    if (status & STATUS1_BURN)         mask |= 1u << BST_BURN;
    if (status & STATUS1_FREEZE)       mask |= 1u << BST_FREEZE;
    if (status & STATUS1_PARALYSIS)    mask |= 1u << BST_PARALYSIS;
    if (status & STATUS1_TOXIC_POISON) mask |= 1u << BST_TOXIC;
    if (status & STATUS1_FROSTBITE)    mask |= 1u << BST_FROSTBITE;
    return mask;
}

static u8 ExportMoveStatus(enum MoveEffect effect)
{
    switch (effect)
    {
    case MOVE_EFFECT_POISON:    return BST_POISON;
    case MOVE_EFFECT_TOXIC:     return BST_TOXIC;
    case MOVE_EFFECT_BURN:      return BST_BURN;
    case MOVE_EFFECT_PARALYSIS: return BST_PARALYSIS;
    case MOVE_EFFECT_SLEEP:     return BST_SLEEP;
    case MOVE_EFFECT_FREEZE:    return BST_FREEZE;
    case MOVE_EFFECT_FROSTBITE: return BST_FROSTBITE;
    default:                    return BST_NONE;
    }
}

static u8 ResolveAdditionalEffects(enum Move move, BattleMove *out, bool8 damaging)
{
    static const enum Stat stats[] = {STAT_ATK, STAT_DEF, STAT_SPATK, STAT_SPDEF, STAT_SPEED, STAT_ACC, STAT_EVASION};
    const bool8 selfTargeted = GetMoveTarget(move) == TARGET_USER;
    u32 i, stat;

    for (i = 0; i < GetMoveAdditionalEffectCount(move); i++)
    {
        const struct AdditionalEffect *e = GetMoveAdditionalEffectById(move, i);
        const u8 who = e->self && !selfTargeted ? BWHO_USER : BWHO_TARGET;
        const u8 chance = damaging ? e->chance : 0;
        u8 status;
        if (e->onlyIfTargetRaisedStats || e->onChargeTurnOnly || e->preAttackEffect || e->onSide || e->pledgeCombo
         || (!damaging && e->chance))
            return UNSUP_SECONDARY;
        switch (e->moveEffect)
        {
        case STAT_CHANGE_EFFECT_PLUS:
        case STAT_CHANGE_EFFECT_MINUS:
        case MOVE_EFFECT_STAT_PLUS:
        case MOVE_EFFECT_STAT_MINUS:
        {
            const bool8 down = e->moveEffect == STAT_CHANGE_EFFECT_MINUS || e->moveEffect == MOVE_EFFECT_STAT_MINUS;
            bool8 any = FALSE;
            for (stat = 0; stat < ARRAY_COUNT(stats); stat++)
            {
                s32 amount = GetStatStage(stats[stat], e);
                if (!amount)
                    continue;
                if (amount > 6 || !PushEffect(out, (BattleEffect){.kind = BEFF_STAT, .who = who, .chance = chance,
                                                                   .arg0 = stat, .arg1 = down ? -amount : amount,
                                                                   .flags = EffectTiming(move, who == BWHO_USER, damaging)}))
                    return UNSUP_OTHER;
                any = TRUE;
            }
            if (!any)
                return UNSUP_SECONDARY;
            break;
        }
        case MOVE_EFFECT_FLINCH:
            if (!VolatilesEnabled() || !damaging || e->self
             || !PushEffect(out, (BattleEffect){.kind = BEFF_FLINCH, .who = BWHO_TARGET, .chance = chance,
                                                .flags = EffectTiming(move, FALSE, damaging)}))
                return UNSUP_SECONDARY;
            break;
        case MOVE_EFFECT_CONFUSION:
            if (!VolatilesEnabled() || e->self
             || !PushEffect(out, (BattleEffect){.kind = BEFF_CONFUSE, .who = BWHO_TARGET, .chance = chance,
                                                .flags = EffectTiming(move, FALSE, damaging)}))
                return UNSUP_SECONDARY;
            break;
        case MOVE_EFFECT_RECHARGE:
            // Hyper Beam style: the user must recharge after a hit.
            if (!VolatilesEnabled() || !damaging || !e->self || e->chance
             || !PushEffect(out, (BattleEffect){.kind = BEFF_RECHARGE, .who = BWHO_USER}))
                return UNSUP_SECONDARY;
            break;
        case MOVE_EFFECT_ABSORB:
            if (!damaging || e->self || !e->argument.absorbPercentage
             || !PushEffect(out, (BattleEffect){.kind = BEFF_DRAIN, .who = BWHO_USER,
                                                .arg0 = e->argument.absorbPercentage}))
                return UNSUP_SECONDARY;
            break;
        default:
            status = ExportMoveStatus(e->moveEffect);
            if (status == BST_NONE)
                return UNSUP_SECONDARY;
            if (!PushEffect(out, (BattleEffect){.kind = BEFF_STATUS, .who = who, .chance = chance, .arg0 = status,
                                                .flags = EffectTiming(move, who == BWHO_USER, damaging)}))
                return UNSUP_OTHER;
            break;
        }
    }
    return 0;
}

// M4-B1a+: move behaviour this build keys to move flags the request has no
// input for, so such a move is never sent as a plain hit. Shadow moves are
// 2x against any Pokemon that is not a Shadow Pokemon, without STAB or PP
// use (IsShadowMove); Sacred Sword, Chip Away and Darkest Lariat ignore the
// target's Defense and evasion stages; Thousand Arrows hits Flying types and
// Levitate; from V11, where abilities take part, Sunsteel Strike, Moongeist
// Beam ... ignore the target's ability (moldBreakerActive); Z-Moves and Max
// Moves are gimmicks (RULE_NO_GIMMICKS).
#if TESTING
// Regression hashes (gc_gimmick_item_reference.c): the M4-B1a export, with
// neither the move flags below nor the gimmick items.
static EWRAM_DATA bool8 sTestLegacyExport = FALSE;
#define LEGACY_EXPORT() sTestLegacyExport
#else
#define LEGACY_EXPORT() FALSE
#endif

// ---------------------------------------------------------------------------
// M4-B1d-0c: the exporter generation and E1 (gba-gc-extension docs/b1d0-e1-spec.md).
// E1 sends, from the request version FGC_E1_MIN_VERSION on, four things the GC
// core already runs in place of what it does not: no new record, no GC change.
#if TESTING
static EWRAM_DATA u8 sTestExportGeneration = 0;  // 0: FGC_EXPORT_GENERATION
#endif

// Battles use FGC_EXPORT_GENERATION. Only an E1 debug Lab (M4-B1d-0d, sLabE1)
// may name another one, so that the GBA -> GC path can show generation 1.
static u8 ExportGeneration(void)
{
#if TESTING
    if (sTestExportGeneration)
        return sTestExportGeneration;
#endif
    return sBattle->labGeneration ? sBattle->labGeneration : FGC_EXPORT_GENERATION;
}

static bool8 E1Enabled(void)
{
    return ExportGeneration() >= FGC_EXPORT_GENERATION_E1 && sBattle->roster >= FGC_E1_MIN_VERSION;
}

// M4-B1d-b (gba-gc-extension docs/b1d-e7-design.md 7 and 14): E7 from request
// V24 at generation 3. Rotation never: the GC refuses E7 there, so its
// elements stay as before (unsupported moves, items off; strict refuses).
// FinishE7 sets e7Off when the battle's gate closes, and the E7 moves and
// items are then resolved again as at generation 2.
static bool8 E7Enabled(void)
{
    return ExportGeneration() >= FGC_EXPORT_GENERATION_E7 && sBattle->roster >= FGC_E7_MIN_VERSION
        && sBattle->format != BATTLE_FORMAT_ROTATION && !sBattle->e7Off;
}

// The measured descriptors (docs/b1d-e7-design.md 14.2) under this build's
// configs; any other config keeps the move unsupported:
//  - Taunt (Cmd_settaunt, B_TAUNT_TURNS >= GEN_5): B_TAUNT_TIMER - 1 = 4, 3 if the
//    target has not acted this turn;
//  - Encore (Cmd_trysetencore, B_ENCORE_TURNS >= GEN_5): B_ENCORE_TIMER = 4, 3 likewise;
//  - Disable (Cmd_disablelastusedattack, B_DISABLE_TURNS >= GEN_5): B_DISABLE_TIMER = 4;
//  - Torment (Cmd_settorment): the flag only, no timer: until the Pokemon leaves.
// The move is a status move at one selected target, with no other effect.
static u8 ResolveLimitMove(enum Move move, enum BattleMoveEffects effect, BattleMove *out)
{
    BattleEffect e = {.kind = BEFF_LIMIT, .who = BWHO_TARGET};
    if (!E7Enabled() || out->category != BCAT_STATUS || out->target != BTARGET_SINGLE
     || GetMoveAdditionalEffectCount(move) != 0)
        return UNSUP_EFFECT;
    switch (effect)
    {
    case EFFECT_TAUNT:
        if (GetConfig(B_TAUNT_TURNS) < GEN_5 || B_TAUNT_TIMER != 5)
            return UNSUP_EFFECT;
        e.arg0 = BLIMIT_TAUNT, e.arg1 = -1, e.arg2 = B_TAUNT_TIMER - 1;
        break;
    case EFFECT_ENCORE:
        if (GetConfig(B_ENCORE_TURNS) < GEN_5 || B_ENCORE_TIMER != 4)
            return UNSUP_EFFECT;
        e.arg0 = BLIMIT_ENCORE, e.arg1 = -1, e.arg2 = B_ENCORE_TIMER;
        break;
    case EFFECT_DISABLE:
        if (B_DISABLE_TURNS < GEN_5 || B_DISABLE_TIMER != 4)
            return UNSUP_EFFECT;
        e.arg0 = BLIMIT_DISABLE, e.arg2 = B_DISABLE_TIMER;
        break;
    case EFFECT_TORMENT:
        e.arg0 = BLIMIT_TORMENT;
        break;
    default:
        return UNSUP_EFFECT;
    }
    PushEffect(out, e);
    return 0;
}

// M4-B1i and M4-B1j (gba-gc-extension docs/b1i-e8-first-half.md 6,
// b1j-e8-second-half.md 5): the seven recovery moves from request V26 at
// generation 4, in Single and Double (nothing else was measured: elsewhere
// they stay unsupported moves).
static bool8 E8Enabled(void)
{
    return ExportGeneration() >= FGC_EXPORT_GENERATION_E8
        && sBattle->roster >= FGC_E8_MIN_VERSION
        && (sBattle->format == BATTLE_FORMAT_SINGLE || sBattle->format == BATTLE_FORMAT_DOUBLE);
}

// The Pokemon whose moves ResolveMove is resolving (FillEntry); NULL elsewhere.
// Hidden Power reads its IVs, Return and Frustration its friendship, Sleep Talk
// its other moves.
static EWRAM_DATA struct Pokemon *sMoveMon = NULL;
#if TESTING
// gc_e8_coverage.c: generation 4 as it was with the first half alone (M4-B1i).
static EWRAM_DATA bool8 sTestE8FirstHalf = FALSE;
#endif

// Rest and Sleep Talk are sent (E8Enabled, but for the coverage test above).
static bool8 E8SleepEnabled(void)
{
#if TESTING
    if (sTestE8FirstHalf)
        return FALSE;
#endif
    return E8Enabled();
}

// The slots Sleep Talk may draw, as GetSleepTalkMove rules out moves before it
// asks for the limits of the moment (which the GC does): every move of the
// Pokemon that is neither banned nor takes two turns. A move the GC cannot run
// is a candidate like the others: left out, the others would be drawn more
// often than in the game. The GC fails when it draws one; strict moves refuse
// its Pokemon before the battle.
static u8 SleepTalkSlots(void)
{
    u32 i;
    u8 slots = 0;
    for (i = 0; i < MAX_MON_MOVES; i++)
    {
        const enum Move move = GetMonData(sMoveMon, MON_DATA_MOVE1 + i);
        if (move != MOVE_NONE && move < MOVES_COUNT_ALL && !IsMoveSleepTalkBanned(move)
         && !gBattleMoveEffects[GetMoveEffect(move)].twoTurnEffect)
            slots |= 1u << i;
    }
    return slots;
}

// The records measured in gc_e8_recovery_reference.c and gc_e8_sleep_reference.c,
// under the same configs;
// any other config or move data keeps the move unsupported:
//  - Roost (EFFECT_ROOST: max HP / 2, then the Flying type goes for the turn;
//    a pure Flying type is Normal, B_ROOST_PURE_FLYING >= GEN_5);
//  - Wish (B_WISH_HP_SOURCE >= GEN_5: half of the user's max HP, at the end of the next turn);
//  - Pain Split (Cmd_painsplitdmgcalc);
//  - Strength Sap: the target's Attack with its stage, then its one additional
//    effect, Attack -1, which ResolveAdditionalEffects adds after this record;
//  - Leech Seed: max HP / 8 each turn end, not on Grass types;
//  - Rest (Cmd_trysetrest): asleep with the counter at 3, then full HP;
//  - Sleep Talk (TARGET_DEPENDS: the called move decides; for the GC the user is its target).
static u8 ResolveRecoveryMove(enum Move move, enum BattleMoveEffects effect, BattleMove *out)
{
    const bool8 self = effect == EFFECT_ROOST || effect == EFFECT_WISH || effect == EFFECT_REST;
    const u8 target = effect == EFFECT_SLEEP_TALK ? BTARGET_OTHER : self ? BTARGET_SELF : BTARGET_SINGLE;
    const u32 additional = effect == EFFECT_STRENGTH_SAP ? 1 : 0;
    if (!E8Enabled() || out->category != BCAT_STATUS || out->target != target
     || GetMoveAdditionalEffectCount(move) != additional)
        return UNSUP_EFFECT;
    switch (effect)
    {
    case EFFECT_ROOST:
        if (B_ROOST_PURE_FLYING < GEN_5)
            return UNSUP_EFFECT;
        PushEffect(out, (BattleEffect){.kind = BEFF_HEAL, .who = BWHO_USER, .arg0 = 1, .arg2 = 2});
        PushEffect(out, (BattleEffect){.kind = BEFF_ROOST, .who = BWHO_USER, .arg0 = TYPE_FLYING, .arg2 = TYPE_NORMAL});
        break;
    case EFFECT_WISH:
        if (GetConfig(B_WISH_HP_SOURCE) < GEN_5)
            return UNSUP_EFFECT;
        PushEffect(out, (BattleEffect){.kind = BEFF_WISH, .who = BWHO_USER, .arg0 = 1, .arg1 = 2, .arg2 = 2});
        break;
    case EFFECT_PAIN_SPLIT:
        PushEffect(out, (BattleEffect){.kind = BEFF_PAIN_SPLIT, .who = BWHO_TARGET});
        break;
    case EFFECT_STRENGTH_SAP:
        PushEffect(out, (BattleEffect){.kind = BEFF_STAT_HEAL, .who = BWHO_USER, .arg0 = BSTAT_ATK});
        break;
    case EFFECT_LEECH_SEED:
        PushEffect(out, (BattleEffect){.kind = BEFF_SEED, .who = BWHO_TARGET, .arg0 = TYPE_GRASS, .arg2 = 8});
        break;
    case EFFECT_REST:
        if (!E8SleepEnabled())
            return UNSUP_EFFECT;
        PushEffect(out, (BattleEffect){.kind = BEFF_REST, .who = BWHO_USER, .arg2 = 3});
        break;
    case EFFECT_SLEEP_TALK:
        if (!E8SleepEnabled() || sMoveMon == NULL || GetMoveTarget(move) != TARGET_DEPENDS)
            return UNSUP_EFFECT;
        out->target = BTARGET_SELF;
        PushEffect(out, (BattleEffect){.kind = BEFF_SLEEP_TALK, .who = BWHO_USER, .arg0 = SleepTalkSlots()});
        break;
    default:
        return UNSUP_EFFECT;
    }
    return 0;
}

// ResolveMove turned this move into a plain hit (ResolveEffects lets it through).
static EWRAM_DATA bool8 sE1PlainHit = FALSE;

// E1 moves: their power or type as this build computes it in battle, from data
// that cannot change during a GC battle (gc_e1_reference.c):
//  - Hidden Power: power 60 (B_HIDDEN_POWER_DMG >= GEN_6), special, the type of
//    the IVs (GetDynamicMoveType returns it before any ability or field is looked at);
//  - Return / Frustration: 10 * friendship / 25 (or 255 - friendship), floored, at
//    least 1 (B_RETURN_FRUSTRATION_DMG >= GEN_3); friendship changes in battle only
//    through an X item from the bag, which a GC battle has not.
// Under other configs the move stays unsupported.
static void ResolveE1Move(enum Move move, BattleMove *out)
{
    const enum BattleMoveEffects effect = GetMoveEffect(move);
    u32 power;

    if (sMoveMon == NULL || !E1Enabled())
        return;
    // Only the three moves E1 names: other moves with these effects (Pika Papow,
    // Veevee Volley: EFFECT_RETURN) stay unsupported until checked on their own.
    if (move != MOVE_HIDDEN_POWER && move != MOVE_RETURN && move != MOVE_FRUSTRATION)
        return;
    switch (effect)
    {
    case EFFECT_HIDDEN_POWER:
    {
        const enum Type type = GetDynamicMoveType(sMoveMon, move, 0, ABILITY_NONE, HOLD_EFFECT_NONE, MON_OUTSIDE_BATTLE);
        if (GetConfig(B_HIDDEN_POWER_DMG) < GEN_6 || out->category != BCAT_SPECIAL || GetMovePower(move) != 60
         || type == TYPE_NONE || type >= NUMBER_OF_MON_TYPES || !gTypesInfo[type].isHiddenPowerType)
            return;
        out->type = type;
        out->power = 60;
        break;
    }
    case EFFECT_RETURN:
    case EFFECT_FRUSTRATION:
    {
        const u32 friendship = GetMonData(sMoveMon, MON_DATA_FRIENDSHIP);
        if (GetConfig(B_RETURN_FRUSTRATION_DMG) < GEN_3 || out->category != BCAT_PHYSICAL)
            return;
        power = 10 * (effect == EFFECT_RETURN ? friendship : MAX_FRIENDSHIP - friendship) / 25;
        out->power = power ? power : 1;
        break;
    }
    default:
        return;
    }
    sE1PlainHit = TRUE;
}

static u8 UnmodelledMoveFlags(enum Move move)
{
    if (LEGACY_EXPORT())
        return 0;
    if (gMovesInfo[move].shadowMove || gMovesInfo[move].ignoresTargetDefenseEvasionStages
     || gMovesInfo[move].ignoreTypeIfFlyingAndUngrounded || (move >= FIRST_Z_MOVE && move < FIRST_SHADOW_MOVE)
     || (sBattle->roster >= BATTLE_APP_VERSION_ABILITIES && gMovesInfo[move].ignoresTargetAbility))
        return UNSUP_OTHER;
    return 0;
}

static u8 ResolveEffects(enum Move move, BattleMove *out)
{
    const enum BattleMoveEffects effect = GetMoveEffect(move);
    const bool8 damaging = out->category != BCAT_STATUS;
    u8 unsupported = 0;

    out->effect = BME_HIT;
    out->source_effect = effect;
    out->move_flags = gMovesInfo[move].ignoresProtect ? BMF_IGNORES_PROTECT : 0;
    sEffectOverflow = FALSE;
    if (VolatilesEnabled())
    {
        // Substitute and semi-invulnerable reach, from this build's move flags.
        // Moves that damage underground targets also double against them here.
        if (gMovesInfo[move].ignoresSubstitute)
            out->move_flags |= BMF_IGNORES_SUBSTITUTE;
        if (MoveDamagesAirborneDoubleDamage(move))
            out->move_flags |= BMF_DOUBLE_AIRBORNE;
        else if (MoveDamagesAirborne(move))
            out->move_flags |= BMF_HITS_AIRBORNE;
        if (MoveDamagesUnderground(move))
            out->move_flags |= BMF_DOUBLE_UNDERGROUND;
    }
    // V11: contact, for the GC's contact abilities (Static, Rough Skin ...).
    if (sBattle->roster >= BATTLE_APP_VERSION_ABILITIES && MoveMakesContact(move))
        out->move_flags |= BMF_CONTACT;
    if (damaging)
    {
        BattleEffect damage = {.kind = BEFF_DAMAGE, .arg0 = 1, .arg2 = 1};
        if (out->power == 0)
            return UNSUP_EFFECT;
        if (gMovesInfo[move].multiHit)
        {
            damage.arg0 = 2;
            damage.arg2 = 5;
            damage.arg1 = GetConfig(B_MULTI_HIT_CHANCE) >= GEN_5 ? BHITS_2TO5_GEN5 : BHITS_2TO5_GEN1;
        }
        else if (GetMoveStrikeCount(move) > 1)
        {
            if (GetMoveStrikeCount(move) > BATTLE_MAX_HITS)
                return UNSUP_MULTI_HIT;
            damage.arg0 = damage.arg2 = GetMoveStrikeCount(move);
        }
        PushEffect(out, damage);
    }
    switch (effect)
    {
    case EFFECT_HIT:
    case EFFECT_STAT_CHANGE:
        break;
    case EFFECT_HIDDEN_POWER:  // E1: power and type fixed by ResolveE1Move, else unsupported
    case EFFECT_RETURN:
    case EFFECT_FRUSTRATION:
        if (!sE1PlainHit)
            return UNSUP_EFFECT;
        break;
    case EFFECT_TAUNT:  // E7 (V24, generation 3), else unsupported
    case EFFECT_ENCORE:
    case EFFECT_DISABLE:
    case EFFECT_TORMENT:
        unsupported = ResolveLimitMove(move, effect, out);
        if (unsupported)
            return unsupported;
        break;
    case EFFECT_ROOST:  // E8 (V26, generation 4), else unsupported
    case EFFECT_WISH:
    case EFFECT_PAIN_SPLIT:
    case EFFECT_STRENGTH_SAP:
    case EFFECT_LEECH_SEED:
    case EFFECT_REST:
    case EFFECT_SLEEP_TALK:
        unsupported = ResolveRecoveryMove(move, effect, out);
        if (unsupported)
            return unsupported;
        break;
    case EFFECT_DOUBLE_POWER_ON_ARG_STATUS:  // Hex (V13+)
    case EFFECT_BRINE:                       // V14+
        if (!damaging || !ExportMoveModifier(move, effect, out))
            return UNSUP_EFFECT;
        break;
    case EFFECT_EARTHQUAKE:
        // A plain hit that also reaches (and doubles against) an underground
        // target. Its Grassy Terrain halving (CalcMoveBasePowerAfterModifiers:
        // the terrain, and the target not semi-invulnerable) is sent from V16;
        // before V16 there is no terrain.
        if (!VolatilesEnabled())
            return UNSUP_EFFECT;
        if (TerrainEnabled()
         && !PushEffect(out, ModifierEffect(MODIFIER(BMOD_POWER, 50, BPRED_TERRAIN, T_GRASS,
                                                     BPRED_EXPOSED | BPRED_DEFENDER, 0))))
            return UNSUP_OTHER;
        break;
    case EFFECT_TERRAIN:  // V16: Electric / Grassy / Misty / Psychic Terrain
    {
        const u8 kind = TerrainEnabled() ? ExportTerrain(GetMoveTerrainType(move)) : BTERRAIN_NONE;
        if (damaging || kind == BTERRAIN_NONE)
            return UNSUP_EFFECT;
        out->target = BTARGET_SELF;  // a field move (TARGET_FIELD)
        PushEffect(out, (BattleEffect){.kind = BEFF_TERRAIN, .who = BWHO_USER, .arg0 = kind, .arg2 = 5});
        break;
    }
    case EFFECT_RECOIL:
        PushEffect(out, (BattleEffect){.kind = BEFF_RECOIL, .who = BWHO_USER, .arg0 = GetMoveRecoil(move)});
        break;
    case EFFECT_HIT_ESCAPE:
        PushEffect(out, (BattleEffect){.kind = BEFF_PIVOT});
        break;
    case EFFECT_HIT_SWITCH_TARGET:
    case EFFECT_ROAR:
        PushEffect(out, (BattleEffect){.kind = BEFF_FORCE_OUT});
        break;
    case EFFECT_RESTORE_HP:  // the move script heals max HP / 2
        PushEffect(out, (BattleEffect){.kind = BEFF_HEAL, .who = BWHO_USER, .arg0 = 1, .arg2 = 2});
        break;
    // V15 weather (the rules above the request builder).
    case EFFECT_WEATHER:
    {
        const u8 kind = WeatherEnabled() ? ExportWeather(GetMoveWeatherType(move)) : BWEATHER_NONE;
        if (damaging || kind == BWEATHER_NONE)
            return UNSUP_EFFECT;
        out->target = BTARGET_SELF;  // a field move (TARGET_FIELD): no Pokemon is its target
        PushEffect(out, (BattleEffect){.kind = BEFF_WEATHER, .who = BWHO_USER, .arg0 = kind, .arg2 = 5});
        break;
    }
    case EFFECT_WEATHER_BALL:
        if (!WeatherEnabled() || !damaging || !ExportWeatherBall(out))
            return UNSUP_EFFECT;
        break;
    case EFFECT_MOONLIGHT:
    case EFFECT_MORNING_SUN:
    case EFFECT_SYNTHESIS:
    case EFFECT_SHORE_UP:
        if (!WeatherEnabled() || damaging || (effect != EFFECT_SHORE_UP && GetConfig(B_TIME_OF_DAY_HEALING_MOVES) == GEN_2)
         || !ExportWeatherHeal(effect, out))
            return UNSUP_EFFECT;
        break;
    case EFFECT_PROTECT:
        if (GetMoveProtectMethod(move) != PROTECT_NORMAL)
            return UNSUP_EFFECT;
        PushEffect(out, (BattleEffect){.kind = BEFF_PROTECT, .who = BWHO_USER,
                                       .arg0 = B_PROTECT_FAILURE_RATE >= GEN_5 ? 3 : 2});
        break;
    case EFFECT_NON_VOLATILE_STATUS:
    {
        const u8 status = ExportMoveStatus(GetMoveNonVolatileStatus(move));
        // Status moves ignore the type chart except Thunder Wave (as in the game's type calc).
        if (status == BST_NONE || gMovesInfo[move].powderMove)
            return UNSUP_EFFECT;
        PushEffect(out, (BattleEffect){.kind = BEFF_STATUS, .arg0 = status,
                                       .flags = move == MOVE_THUNDER_WAVE ? BEFL_TYPE_CHART : 0});
        break;
    }
    case EFFECT_REFRESH:
        PushEffect(out, (BattleEffect){.kind = BEFF_CURE,
            .arg0 = 1u << BST_POISON | 1u << BST_TOXIC | 1u << BST_BURN | 1u << BST_PARALYSIS});
        break;
    case EFFECT_CONFUSE:
        if (!VolatilesEnabled())
            return UNSUP_EFFECT;
        PushEffect(out, (BattleEffect){.kind = BEFF_CONFUSE, .who = BWHO_TARGET});
        break;
    case EFFECT_SWAGGER:  // the +2 Attack comes from the additional effects; confusion follows it
        if (!VolatilesEnabled())
            return UNSUP_EFFECT;
        break;
    case EFFECT_SUBSTITUTE:
        if (!VolatilesEnabled())
            return UNSUP_EFFECT;
        PushEffect(out, (BattleEffect){.kind = BEFF_SUBSTITUTE, .who = BWHO_USER});
        break;
    case EFFECT_SOLAR_BEAM:
    case EFFECT_TWO_TURNS_ATTACK:
    case EFFECT_SEMI_INVULNERABLE:
    {
        // Charge on the first turn, hit on the second. Before V15 GC battles
        // have no weather, so a weather shortcut (Solar Beam in sun) never
        // applies; V15 sends it (and Solar Beam's power in other weathers).
        u8 semi = BSEMI_NONE, skip = 0;
        if (!VolatilesEnabled() || !damaging)
            return UNSUP_EFFECT;
        if (effect == EFFECT_SEMI_INVULNERABLE)
        {
            switch (gMovesInfo[move].argument.twoTurnAttack.state)
            {
            case STATE_ON_AIR: semi = BSEMI_AIR; break;
            case STATE_UNDERGROUND: semi = BSEMI_UNDERGROUND; break;
            default: return UNSUP_EFFECT;  // underwater, Phantom Force, Sky Drop
            }
        }
        if (WeatherEnabled() && effect != EFFECT_SEMI_INVULNERABLE && GetTwoTurnMoveWeather(move))
        {
            skip = ExportWeather(GetTwoTurnMoveWeather(move));
            if (skip == BWEATHER_NONE)
                return UNSUP_EFFECT;
            skip = BWEATHER_BIT(skip);
        }
        // CHARGE leads the list, before DAMAGE.
        out->effects[1] = out->effects[0];
        out->effects[0] = (BattleEffect){.kind = BEFF_CHARGE, .who = BWHO_USER, .arg0 = semi, .arg2 = skip};
        out->effect_count = 2;
        if (WeatherEnabled() && effect == EFFECT_SOLAR_BEAM && !ExportSolarBeamPower(out))
            return UNSUP_OTHER;
        break;
    }
    default:
        return UNSUP_EFFECT;
    }
    unsupported = ResolveAdditionalEffects(move, out, damaging);
    if (unsupported)
        return unsupported;
    if (WeatherEnabled())
    {
        // Powder moves: Grass types, Overcoat and Safety Goggles block them (not modelled).
        if (gMovesInfo[move].powderMove)
            return UNSUP_EFFECT;
        ExportWeatherAccuracy(move, out);
    }
    if (effect == EFFECT_SWAGGER)
        PushEffect(out, (BattleEffect){.kind = BEFF_CONFUSE, .who = BWHO_TARGET});
    if (sEffectOverflow)
        return UNSUP_OTHER;
    if (effect == EFFECT_STAT_CHANGE && out->effect_count == 0)
        return UNSUP_EFFECT;
    if (IsExplosionMove(move) || gMovesInfo[move].alwaysCriticalHit || gMovesInfo[move].cantUseTwice
     || gMovesInfo[move].noAffectOnSameTypeTarget || gMovesInfo[move].accDecreaseIfUserNotSameType
     || MoveThawsUser(move) || out->accuracy > 100 || out->type >= NUMBER_OF_MON_TYPES
     || UnmodelledMoveFlags(move))
        return UNSUP_OTHER;
    if ((out->target & BTARGET_CLASS_MASK) == BTARGET_OTHER)
        return UNSUP_TARGET;
    return battle_move_effects_valid_for(out, E8Enabled() ? FGC_E8_MIN_VERSION : BATTLE_REQUEST_VERSION_SWITCH_ORDER)
         ? 0 : UNSUP_EFFECT;
}

static u32 ExportCondition(u32 status)
{
    if (status & STATUS1_SLEEP) return BATTLE_CONDITION(BST_SLEEP, status & STATUS1_SLEEP);
    if (status & STATUS1_TOXIC_POISON) return BATTLE_CONDITION(BST_TOXIC, (status & STATUS1_TOXIC_COUNTER) >> 8);
    if (status & STATUS1_POISON) return BST_POISON;
    if (status & STATUS1_BURN) return BST_BURN;
    if (status & STATUS1_PARALYSIS) return BST_PARALYSIS;
    if (status & STATUS1_FREEZE) return BST_FREEZE;
    if (status & STATUS1_FROSTBITE) return BST_FROSTBITE;
    return BST_NONE;
}

static void ResolveMove(enum Move move, BattleMove *out)
{
    memset(out, 0, sizeof(*out));
    sE1PlainHit = FALSE;
    if (move == MOVE_NONE || move >= MOVES_COUNT_ALL)
    {
        out->unsupported = UNSUP_EMPTY;
        return;
    }
    out->power = GetMovePower(move);
    out->type = GetMoveType(move);
    switch (GetMoveCategory(move))
    {
    case DAMAGE_CATEGORY_PHYSICAL: out->category = BCAT_PHYSICAL; break;
    case DAMAGE_CATEGORY_SPECIAL:  out->category = BCAT_SPECIAL; break;
    default:                       out->category = BCAT_STATUS; break;
    }
    out->accuracy = GetMoveAccuracy(move);
    out->priority = GetMovePriority(move);
    switch (GetMoveTarget(move))
    {
    case TARGET_SELECTED:      out->target = BTARGET_SINGLE; break;
    case TARGET_BOTH:          out->target = BTARGET_ALL_FOES; break;
    case TARGET_FOES_AND_ALLY:
        out->target = sBattle->format == BATTLE_FORMAT_SINGLE ? BTARGET_ALL_FOES : BTARGET_ALL_ADJACENT;
        break;
    case TARGET_USER:          out->target = BTARGET_SELF; break;
    default:                   out->target = BTARGET_OTHER; break;
    }
    if (sBattle->roster >= BATTLE_APP_VERSION_EFFECTS)
    {
        if (sBattle->format == BATTLE_FORMAT_TRIPLE && move == MOVE_WING_ATTACK)
            out->target |= BTARGET_IGNORE_DISTANCE;
        ResolveE1Move(move, out);  // M4-B1d-0c (V23+ at generation 2 only)
        out->unsupported = ResolveEffects(move, out);
        return;
    }
    const u16 effect = GetMoveEffect(move);
    if (sBattle->roster >= BATTLE_APP_VERSION_DRAG)
    {
        if (effect == EFFECT_ROAR)
            out->effect = BME_FORCE_OUT;
        else if (effect == EFFECT_HIT_SWITCH_TARGET)
            out->effect = BME_FORCE_OUT_ON_HIT;
        else if (sBattle->roster >= BATTLE_APP_VERSION_PIVOT && effect == EFFECT_HIT_ESCAPE)
            out->effect = BME_PIVOT;
    }
    if (sBattle->roster >= BATTLE_APP_VERSION_CONDITIONS && out->effect == BME_HIT && out->category == BCAT_STATUS)
        out->effect = ResolveConditionEffect(move, effect);
    const bool8 conditionMove = out->effect >= BME_STAGE_BASE;
    // Move flags are resolved here so the host can remain game-independent.
    if (sBattle->format == BATTLE_FORMAT_TRIPLE && move == MOVE_WING_ATTACK)
        out->target |= BTARGET_IGNORE_DISTANCE;
    if (effect != EFFECT_HIT && out->effect == BME_HIT)
        out->unsupported |= UNSUP_EFFECT;
    if (GetMoveAdditionalEffectCount(move) != 0 && !(conditionMove && effect == EFFECT_STAT_CHANGE))
        out->unsupported |= UNSUP_SECONDARY;
    if (out->priority != 0 && out->effect == BME_HIT)
        out->unsupported |= UNSUP_PRIORITY;
    if ((out->target & BTARGET_CLASS_MASK) == BTARGET_OTHER ||
        (sBattle->format == BATTLE_FORMAT_SINGLE && out->target == BTARGET_SELF && !conditionMove))
        out->unsupported |= UNSUP_TARGET;
    if ((out->category == BCAT_STATUS || out->power == 0) && out->effect != BME_FORCE_OUT && !conditionMove)
        out->unsupported |= UNSUP_STATUS_MOVE;
    if (GetMoveStrikeCount(move) > 1 || gMovesInfo[move].multiHit)
        out->unsupported |= UNSUP_MULTI_HIT;
    if (IsExplosionMove(move) || gMovesInfo[move].alwaysCriticalHit || gMovesInfo[move].cantUseTwice
     || gMovesInfo[move].noAffectOnSameTypeTarget || gMovesInfo[move].accDecreaseIfUserNotSameType
     || (sBattle->roster >= BATTLE_APP_VERSION_CONDITIONS && MoveThawsUser(move))
     || out->accuracy > 100 || out->type >= NUMBER_OF_MON_TYPES || UnmodelledMoveFlags(move))
        out->unsupported |= UNSUP_OTHER;
}

// Requests V11/V12: the Pokemon's ability as generic hooks, read from this
// build's ability code and configs (gba-gc-extension docs/abilities.md).
// Any ability with a battle effect the GC core does not run is sent as
// UNSUPPORTED (the GC shows it as not simulated), never as NONE. V11 carries
// one hook with a percent chance; abilities that need more are UNSUPPORTED there.
#define HOOK(kind, arg0, arg1, arg2, num, den, percent, flags) \
    ((BattleAbilityHook){kind, {{arg0, arg1, arg2, num, den, percent}}, flags})

static bool8 AddHook(BattleAbility *a, BattleAbilityHook hook)
{
    if (a->count >= BATTLE_MAX_ABILITY_HOOKS)
        return FALSE;
    a->hooks[a->count++] = hook;
    a->cls = BACLASS_HOOKS;
    return TRUE;
}

// The weather abilities (AbilityBattleEffects, GetBattlerTotalSpeedStat,
// GetTotalAccuracy, CalcMoveBasePowerAfterModifiers, CalcAttackStat,
// HandleEndTurnWeatherDamage). FALSE: not a weather ability this request has.
static bool8 ResolveWeatherAbility(enum Ability ability, BattleAbility *a)
{
    if (!WeatherEnabled())
        return FALSE;
    if (TerrainEnabled())
    {
        switch (ability)  // V16 terrain abilities (AbilityBattleEffects, GetBattlerTotalSpeedStat, CalcDefenseStat)
        {
        case ABILITY_ELECTRIC_SURGE: AddHook(a, HOOK(BABIL_ENTRY_TERRAIN, BTERRAIN_ELECTRIC, 0, 5, 0, 0, 0, 0)); return TRUE;
        case ABILITY_GRASSY_SURGE:   AddHook(a, HOOK(BABIL_ENTRY_TERRAIN, BTERRAIN_GRASSY, 0, 5, 0, 0, 0, 0)); return TRUE;
        case ABILITY_MISTY_SURGE:    AddHook(a, HOOK(BABIL_ENTRY_TERRAIN, BTERRAIN_MISTY, 0, 5, 0, 0, 0, 0)); return TRUE;
        case ABILITY_PSYCHIC_SURGE:  AddHook(a, HOOK(BABIL_ENTRY_TERRAIN, BTERRAIN_PSYCHIC, 0, 5, 0, 0, 0, 0)); return TRUE;
        case ABILITY_SURGE_SURFER:   // speed x2 on Electric Terrain (the terrain only, grounded or not)
            AddHook(a, ModifierHook(MODIFIER(BMOD_SPEED, 200, BPRED_TERRAIN, T_ELEC, 0, 0)));
            return TRUE;
        case ABILITY_GRASS_PELT:     // the holder's Defense x1.5 on Grassy Terrain
            AddHook(a, ModifierHook(MODIFIER(BATTLE_MODIFIER_STAGE(BMOD_DEFENSE, BCAT_PHYSICAL) | BMODF_DEFENDER, 150,
                                             BPRED_TERRAIN, T_GRASS, 0, 0)));
            return TRUE;
        default:
            break;
        }
    }
    switch (ability)
    {
    case ABILITY_DRIZZLE:     AddHook(a, HOOK(BABIL_ENTRY_WEATHER, BWEATHER_RAIN, 0, AbilityWeatherTurns(), 0, 0, 0, 0)); break;
    case ABILITY_DROUGHT:     AddHook(a, HOOK(BABIL_ENTRY_WEATHER, BWEATHER_SUN, 0, AbilityWeatherTurns(), 0, 0, 0, 0)); break;
    case ABILITY_SAND_STREAM: AddHook(a, HOOK(BABIL_ENTRY_WEATHER, BWEATHER_SANDSTORM, 0, AbilityWeatherTurns(), 0, 0, 0, 0)); break;
    case ABILITY_SNOW_WARNING:
        AddHook(a, HOOK(BABIL_ENTRY_WEATHER, SnowWarningWeather(), 0, AbilityWeatherTurns(), 0, 0, 0, 0));
        break;
    case ABILITY_CLOUD_NINE:
    case ABILITY_AIR_LOCK:
        AddHook(a, HOOK(BABIL_WEATHER_SUPPRESS, 0, 0, 0, 0, 0, 0, 0));
        break;
    case ABILITY_SWIFT_SWIM:  AddHook(a, ModifierHook(MODIFIER(BMOD_SPEED, 200, BPRED_WEATHER, W_RAIN, 0, 0))); break;
    case ABILITY_CHLOROPHYLL: AddHook(a, ModifierHook(MODIFIER(BMOD_SPEED, 200, BPRED_WEATHER, W_SUN, 0, 0))); break;
    case ABILITY_SLUSH_RUSH:  AddHook(a, ModifierHook(MODIFIER(BMOD_SPEED, 200, BPRED_WEATHER, W_HAIL | W_SNOW, 0, 0))); break;
    case ABILITY_SAND_RUSH:
        AddHook(a, HOOK(BABIL_WEATHER_IMMUNE, W_SAND, 0, 0, 0, 0, 0, 0));
        AddHook(a, ModifierHook(MODIFIER(BMOD_SPEED, 200, BPRED_WEATHER, W_SAND, 0, 0)));
        break;
    case ABILITY_SAND_VEIL:   // accuracy x80/100 against the holder (target's ability step)
        AddHook(a, HOOK(BABIL_WEATHER_IMMUNE, W_SAND, 0, 0, 0, 0, 0, 0));
        AddHook(a, ModifierHook(MODIFIER(BATTLE_MODIFIER_STAGE(BMOD_ACCURACY, 0) | BMODF_DEFENDER, 80,
                                         BPRED_WEATHER, W_SAND, 0, 0)));
        break;
    case ABILITY_SNOW_CLOAK:
        AddHook(a, HOOK(BABIL_WEATHER_IMMUNE, W_HAIL, 0, 0, 0, 0, 0, 0));
        AddHook(a, ModifierHook(MODIFIER(BATTLE_MODIFIER_STAGE(BMOD_ACCURACY, 0) | BMODF_DEFENDER, 80,
                                         BPRED_WEATHER, W_HAIL | W_SNOW, 0, 0)));
        break;
    case ABILITY_SAND_FORCE:  // power x1.3 for Rock, Ground and Steel moves
        AddHook(a, HOOK(BABIL_WEATHER_IMMUNE, W_SAND, 0, 0, 0, 0, 0, 0));
        AddHook(a, ModifierHook(MODIFIER(BMOD_POWER, 130, BPRED_WEATHER, W_SAND, BPRED_MOVE_TYPE, TYPE_ROCK)));
        AddHook(a, ModifierHook(MODIFIER(BMOD_POWER, 130, BPRED_WEATHER, W_SAND, BPRED_MOVE_TYPE, TYPE_GROUND)));
        AddHook(a, ModifierHook(MODIFIER(BMOD_POWER, 130, BPRED_WEATHER, W_SAND, BPRED_MOVE_TYPE, TYPE_STEEL)));
        break;
    case ABILITY_OVERCOAT:    // its powder immunity: powder moves are unsupported in V15
        AddHook(a, HOOK(BABIL_WEATHER_IMMUNE, W_SAND | W_HAIL, 0, 0, 0, 0, 0, 0));
        break;
    case ABILITY_RAIN_DISH:
        AddHook(a, HOOK(BABIL_WEATHER_RESIDUAL, W_RAIN, 1, 16, 0, 0, 0, 0));
        break;
    case ABILITY_ICE_BODY:    // instead of the hail damage; not underground
        AddHook(a, HOOK(BABIL_WEATHER_RESIDUAL, W_HAIL | W_SNOW, 1, 16, 0, 0, 0, BAHF_NOT_UNDERGROUND));
        break;
    case ABILITY_DRY_SKIN:    // Water absorbed (1/4); Fire power x1.25; 1/8 in rain and sun
        AddHook(a, HOOK(BABIL_TYPE_ABSORB, TYPE_WATER, 0, 0, 0, 0, 25, 0));
        AddHook(a, ModifierHook(MODIFIER(BATTLE_MODIFIER_STAGE(BMOD_POWER, 0) | BMODF_DEFENDER, 125,
                                         BPRED_MOVE_TYPE, TYPE_FIRE, 0, 0)));
        AddHook(a, HOOK(BABIL_WEATHER_RESIDUAL, W_RAIN, 1, 8, 0, 0, 0, 0));
        AddHook(a, HOOK(BABIL_WEATHER_RESIDUAL, W_SUN, -1, 8, 0, 0, 0, 0));
        break;
    case ABILITY_SOLAR_POWER: // special attacking stat x1.5 in sun; 1/8 at the end of each sunny turn
        AddHook(a, ModifierHook(MODIFIER(BATTLE_MODIFIER_STAGE(BMOD_ATTACK, BCAT_SPECIAL), 150,
                                         BPRED_WEATHER, W_SUN, 0, 0)));
        AddHook(a, HOOK(BABIL_WEATHER_RESIDUAL, W_SUN, -1, 8, 0, 0, 0, 0));
        break;
    default:
        return FALSE;
    }
    return TRUE;
}

static BattleAbility ResolveAbility(enum Ability ability)
{
    BattleAbility a = {.cls = BACLASS_UNSUPPORTED, .source = ability};
    const bool8 v12 = sBattle->roster >= BATTLE_APP_VERSION_ABILITY_HOOKS;
    // Contact statuses: 30% from Gen 4, 1/3 before (V12 only: V11 chances are percentages).
    const bool8 percentChance = GetConfig(B_ABILITY_TRIGGER_CHANCE) >= GEN_4;
    const u8 contactNum = percentChance ? 30 : 1, contactDen = percentChance ? 100 : 3;
    const u8 intimidate = GetConfig(B_UPDATED_INTIMIDATE) >= GEN_8 ? BABIL_VOL_INTIMIDATE : 0;
    const u8 breakable = v12 && ability < ABILITIES_COUNT && gAbilitiesInfo[ability].breakable ? BAHF_BREAKABLE : 0;

    if (ResolveWeatherAbility(ability, &a))  // V15
    {
        for (u32 i = 0; i < a.count; i++)
            a.hooks[i].flags |= breakable;
        return a;
    }
    switch (ability)
    {
    // No battle effect in a GC trainer battle (escape, after-battle, items not simulated).
    case ABILITY_NONE:
    case ABILITY_RUN_AWAY:
    case ABILITY_PICKUP:
    case ABILITY_HONEY_GATHER:
    case ABILITY_BALL_FETCH:
        a.cls = BACLASS_NONE;
        return a;
    case ABILITY_HUGE_POWER:
    case ABILITY_PURE_POWER:
        AddHook(&a, HOOK(BABIL_ATTACK_MULT, BCAT_PHYSICAL, 0, 0, 0, 0, 200, 0));
        break;
    case ABILITY_BLAZE:    AddHook(&a, HOOK(BABIL_PINCH, TYPE_FIRE, 0, 3, 0, 0, 150, 0)); break;
    case ABILITY_TORRENT:  AddHook(&a, HOOK(BABIL_PINCH, TYPE_WATER, 0, 3, 0, 0, 150, 0)); break;
    case ABILITY_OVERGROW: AddHook(&a, HOOK(BABIL_PINCH, TYPE_GRASS, 0, 3, 0, 0, 150, 0)); break;
    case ABILITY_SWARM:    AddHook(&a, HOOK(BABIL_PINCH, TYPE_BUG, 0, 3, 0, 0, 150, 0)); break;
    case ABILITY_TECHNICIAN:
        AddHook(&a, HOOK(BABIL_LOW_POWER, 60, 0, 0, 0, 0, 150, 0));
        break;
    case ABILITY_THICK_FAT:
        AddHook(&a, HOOK(BABIL_RESIST, TYPE_FIRE, 0, TYPE_ICE, 0, 0, 50, 0));
        break;
    case ABILITY_LEVITATE:
        AddHook(&a, HOOK(BABIL_TYPE_IMMUNE, TYPE_GROUND, 0, 0, 0, 0, 0, 0));
        if (TerrainEnabled())  // V16: not grounded (IsBattlerUngroundedByAbilityItemOrEffect)
            AddHook(&a, HOOK(BABIL_UNGROUNDED, 0, 0, 0, 0, 0, 0, 0));
        break;
    case ABILITY_VOLT_ABSORB:
        AddHook(&a, HOOK(BABIL_TYPE_ABSORB, TYPE_ELECTRIC, 0, 0, 0, 0, 25, 0));
        break;
    case ABILITY_WATER_ABSORB:
        AddHook(&a, HOOK(BABIL_TYPE_ABSORB, TYPE_WATER, 0, 0, 0, 0, 25, 0));
        break;
    case ABILITY_LIMBER:
        AddHook(&a, HOOK(BABIL_STATUS_IMMUNE, 1u << BST_PARALYSIS, 0, 0, 0, 0, 0, 0));
        break;
    case ABILITY_INSOMNIA:
    case ABILITY_VITAL_SPIRIT:
        AddHook(&a, HOOK(BABIL_STATUS_IMMUNE, 1u << BST_SLEEP, 0, 0, 0, 0, 0, 0));
        break;
    case ABILITY_WATER_VEIL:
        AddHook(&a, HOOK(BABIL_STATUS_IMMUNE, 1u << BST_BURN, 0, 0, 0, 0, 0, 0));
        break;
    case ABILITY_IMMUNITY:
        AddHook(&a, HOOK(BABIL_STATUS_IMMUNE, (1u << BST_POISON) | (1u << BST_TOXIC), 0, 0, 0, 0, 0, 0));
        break;
    case ABILITY_INNER_FOCUS:
        AddHook(&a, HOOK(BABIL_VOLATILE_IMMUNE, BABIL_VOL_FLINCH | intimidate, 0, 0, 0, 0, 0, 0));
        break;
    case ABILITY_OWN_TEMPO:
        AddHook(&a, HOOK(BABIL_VOLATILE_IMMUNE, BABIL_VOL_CONFUSION | intimidate, 0, 0, 0, 0, 0, 0));
        break;
    case ABILITY_CLEAR_BODY:
    case ABILITY_WHITE_SMOKE:
    case ABILITY_FULL_METAL_BODY:
        AddHook(&a, HOOK(BABIL_STAT_DROP_IMMUNE, 0x7f, 0, 0, 0, 0, 0, 0));
        break;
    case ABILITY_HYPER_CUTTER:
        AddHook(&a, HOOK(BABIL_STAT_DROP_IMMUNE, 1u << BSTAT_ATK, 0, 0, 0, 0, 0, 0));
        break;
    case ABILITY_BIG_PECKS:
        AddHook(&a, HOOK(BABIL_STAT_DROP_IMMUNE, 1u << BSTAT_DEF, 0, 0, 0, 0, 0, 0));
        break;
    case ABILITY_ILLUMINATE:
        if (B_ILLUMINATE_EFFECT < GEN_9)
        {
            a.cls = BACLASS_NONE;  // wild encounter rate only
            return a;
        }
        // fallthrough
    case ABILITY_KEEN_EYE:
        AddHook(&a, HOOK(BABIL_STAT_DROP_IMMUNE, 1u << BSTAT_ACC, 0, BABIL_IGNORE_EVASION, 0, 0, 0, 0));
        break;
    case ABILITY_COMPOUND_EYES:
        AddHook(&a, HOOK(BABIL_ACCURACY, 0, 0, 0, 0, 0, 130, 0));
        break;
    case ABILITY_NO_GUARD:
        AddHook(&a, HOOK(BABIL_NO_GUARD, 0, 0, 0, 0, 0, 0, 0));
        break;
    case ABILITY_STATIC:
    case ABILITY_FLAME_BODY:
    case ABILITY_POISON_POINT:
        if (percentChance || v12)
            AddHook(&a, HOOK(BABIL_CONTACT_STATUS,
                             ability == ABILITY_STATIC ? BST_PARALYSIS : ability == ABILITY_FLAME_BODY ? BST_BURN : BST_POISON,
                             0, 0, contactNum, contactDen, 0, 0));
        break;
    case ABILITY_ROUGH_SKIN:
    case ABILITY_IRON_BARBS:
        AddHook(&a, HOOK(BABIL_CONTACT_DAMAGE, 0, 0, B_ROUGH_SKIN_DMG >= GEN_4 ? 8 : 16, 0, 0, 0, 0));
        break;
    case ABILITY_INTIMIDATE:
        // V12: adjacent foes (Gen 5/6 Triple); V11 has no range (every foe).
        AddHook(&a, HOOK(BABIL_ENTRY_STAT, BSTAT_ATK, -1, v12 ? BRANGE_ADJACENT_FOES : BRANGE_ALL_FOES, 0, 0, 0, 0));
        break;
    case ABILITY_SPEED_BOOST:
        AddHook(&a, HOOK(BABIL_END_TURN_STAT, BSTAT_SPE, 1, 0, 0, 0, 0, 0));
        break;
    case ABILITY_STURDY:
        if (GetConfig(B_STURDY) >= GEN_5)  // the older one only stops OHKO moves, which are refused
            AddHook(&a, HOOK(BABIL_STURDY, 0, 0, 0, 0, 0, 0, 0));
        break;
    case ABILITY_ROCK_HEAD:
        AddHook(&a, HOOK(BABIL_NO_RECOIL, 0, 0, 0, 0, 0, 0, 0));
        break;
    case ABILITY_SHIELD_DUST:
        AddHook(&a, HOOK(BABIL_SHIELD_DUST, 0, 0, 0, 0, 0, 0, 0));
        break;
    case ABILITY_SERENE_GRACE:
        AddHook(&a, HOOK(BABIL_SECONDARY_CHANCE, 0, 0, 0, 0, 0, 200, 0));
        break;
    case ABILITY_INFILTRATOR:
        if (GetConfig(B_INFILTRATOR_SUBSTITUTE) >= GEN_6)
            AddHook(&a, HOOK(BABIL_INFILTRATOR, 0, 0, 0, 0, 0, 0, 0));
        break;
    // Milestone 4-A2 (V12 only).
    case ABILITY_GUTS:
        if (!v12)
            break;
        AddHook(&a, HOOK(BABIL_ATTACK_MULT, BCAT_PHYSICAL, 0, 0, 0, 0, 150, BAHF_REQUIRES_STATUS));
        AddHook(&a, HOOK(BABIL_IGNORE_BURN, 0, 0, 0, 0, 0, 0, 0));
        break;
    case ABILITY_MARVEL_SCALE:
        if (v12)
            AddHook(&a, HOOK(BABIL_DEFENSE_MULT, BCAT_PHYSICAL, 0, 0, 0, 0, 150, BAHF_REQUIRES_STATUS));
        break;
    case ABILITY_ADAPTABILITY:
        if (v12)
            AddHook(&a, HOOK(BABIL_STAB_MULT, 0, 0, 0, 0, 0, 200, 0));
        break;
    case ABILITY_MOXIE:
        if (v12)
            AddHook(&a, HOOK(BABIL_KO_STAT, BSTAT_ATK, 1, 0, 0, 0, 0, 0));
        break;
    case ABILITY_SHED_SKIN:
        // 30% only under the Gen 4 setting, 1/3 otherwise (as in this build's end-of-turn code).
        if (v12)
            AddHook(&a, HOOK(BABIL_END_TURN_CURE, 0xfe, 0, 0,
                             GetConfig(B_ABILITY_TRIGGER_CHANCE) == GEN_4 ? 30 : 1,
                             GetConfig(B_ABILITY_TRIGGER_CHANCE) == GEN_4 ? 100 : 3, 0, 0));
        break;
    case ABILITY_FLASH_FIRE:
        if (!v12)
            break;
        AddHook(&a, HOOK(BABIL_ABSORB_STATE, TYPE_FIRE, 0, 0, 0, 0, 0, B_FLASH_FIRE_FROZEN >= GEN_5 ? 0 : BAHF_NOT_FROZEN));
        AddHook(&a, HOOK(BABIL_ATTACK_MULT, 0, 0, TYPE_FIRE, 0, 0, 150, BAHF_REQUIRES_STATE | BAHF_TYPE_FILTER));
        break;
    case ABILITY_SCRAPPY:
        if (!v12)
            break;
        AddHook(&a, HOOK(BABIL_TYPE_PASS, TYPE_NORMAL, 0, TYPE_GHOST, 0, 0, 0, 0));
        AddHook(&a, HOOK(BABIL_TYPE_PASS, TYPE_FIGHTING, 0, TYPE_GHOST, 0, 0, 0, 0));
        if (intimidate)
            AddHook(&a, HOOK(BABIL_VOLATILE_IMMUNE, intimidate, 0, 0, 0, 0, 0, 0));
        break;
    case ABILITY_OBLIVIOUS:
        // Its other effects (infatuation, Taunt, Captivate) have no move or ability here that
        // the GC runs; before Gen 8 it therefore does nothing in a GC battle.
        if (!v12)
            break;
        if (!intimidate)
        {
            a.cls = BACLASS_NONE;
            return a;
        }
        AddHook(&a, HOOK(BABIL_VOLATILE_IMMUNE, intimidate, 0, 0, 0, 0, 0, 0));
        break;
    case ABILITY_SYNCHRONIZE:
        if (v12)
            AddHook(&a, HOOK(BABIL_STATUS_MIRROR, (1u << BST_POISON) | (1u << BST_TOXIC) | (1u << BST_PARALYSIS) | (1u << BST_BURN),
                             0, 0, 0, 0, 0, GetConfig(B_SYNCHRONIZE_TOXIC) >= GEN_5 ? 0 : BAHF_TOXIC_TO_POISON));
        break;
    default:
        ExportAbilityModifiers(ability, &a);  // V14: abilities that are modifier records only
        break;
    }
    for (u32 i = 0; i < a.count; i++)
        a.hooks[i].flags |= breakable;
    return a;
}

static void ExportAbilityModifiers(enum Ability ability, BattleAbility *a)
{
    if (sBattle->roster < BATTLE_APP_VERSION_FIXED_POINT)
        return;
    for (u32 i = 0; i < ARRAY_COUNT(sAbilityModifiers); i++)
    {
        if (sAbilityModifiers[i].ability == ability)
            AddHook(a, ModifierHook(sAbilityModifiers[i].mod));
    }
}

// ---------------------------------------------------------------------------
// Request V17 held items (gba-gc-extension docs/items.md): each Pokemon's item
// as the GC's item block, read from this build's item data and battle code
// (CalcMoveBasePowerAfterModifiers, TryChangeWeather, TryChangeBattleTerrain).
// An item is NONE only if it has no effect in a GC trainer battle, a block of
// records only if the GC runs all of its effect, and UNSUPPORTED otherwise
// (the default). A definition is the item's: nothing of its holder goes in.
static bool8 ItemsEnabled(void)
{
    return sBattle->roster >= BATTLE_APP_VERSION_ITEMS;
}

// The holder's species changes form in battle because of this item (Zacian's
// Rusted Sword at the battle start, primal reversion, Mega Evolution): the GC
// keeps a Pokemon's species, so the item is not simulated for this holder.
// Item-hold and item-use forms are applied outside battles.
static bool8 ItemChangesFormInBattle(u16 species, u16 item)
{
    const struct FormChange *f = GetSpeciesFormChanges(species);
    for (; f != NULL && f->method != FORM_CHANGE_TERMINATOR; f++)
    {
        if (f->method != FORM_CHANGE_ITEM_HOLD && f->method != FORM_CHANGE_ITEM_USE && f->param1 == item)
            return TRUE;
    }
    return FALSE;
}

// ---------------------------------------------------------------------------
// M4-B1a+ (V18): audited Z-Crystals and Mega Stones (gba-gc-extension
// docs/items.md 11). Their battle effect is a gimmick (a Z-Move, Mega
// Evolution) that a request with RULE_NO_GIMMICKS never runs, so they are
// held with no effect: class NONE with the item's id kept (Knock Off, Trick,
// Poltergeist and Acrobatics see a held item; the GC runs none of them).
// Each item below was checked in this build: its hold effect, no parameter,
// and every form change that names it is Mega Evolution with its own stone.
// Not listed, so UNSUPPORTED as before: Ultranecrozium Z (Ultra Burst), the
// Primal orbs (an automatic form change), and any item added later.
// ResolveItem leaves a candidate UNSUPPORTED; AcceptGimmickItems makes it
// NONE once the battle's rules are final, for the whole battle or not at all.
static const u16 sAuditedGimmickItems[] = {
    // The 18 type Z-Crystals.
    ITEM_NORMALIUM_Z, ITEM_FIRIUM_Z, ITEM_WATERIUM_Z, ITEM_ELECTRIUM_Z, ITEM_GRASSIUM_Z, ITEM_ICIUM_Z,
    ITEM_FIGHTINIUM_Z, ITEM_POISONIUM_Z, ITEM_GROUNDIUM_Z, ITEM_FLYINIUM_Z, ITEM_PSYCHIUM_Z, ITEM_BUGINIUM_Z,
    ITEM_ROCKIUM_Z, ITEM_GHOSTIUM_Z, ITEM_DRAGONIUM_Z, ITEM_DARKINIUM_Z, ITEM_STEELIUM_Z, ITEM_FAIRIUM_Z,
    // The signature Z-Crystals but Ultranecrozium Z.
    ITEM_PIKANIUM_Z, ITEM_EEVIUM_Z, ITEM_SNORLIUM_Z, ITEM_MEWNIUM_Z, ITEM_DECIDIUM_Z, ITEM_INCINIUM_Z,
    ITEM_PRIMARIUM_Z, ITEM_LYCANIUM_Z, ITEM_MIMIKIUM_Z, ITEM_KOMMONIUM_Z, ITEM_TAPUNIUM_Z, ITEM_SOLGANIUM_Z,
    ITEM_LUNALIUM_Z, ITEM_MARSHADIUM_Z, ITEM_ALORAICHIUM_Z, ITEM_PIKASHUNIUM_Z,
    // The 92 Mega Stones of this build.
    ITEM_VENUSAURITE, ITEM_CHARIZARDITE_X, ITEM_CHARIZARDITE_Y, ITEM_BLASTOISINITE, ITEM_BEEDRILLITE,
    ITEM_PIDGEOTITE, ITEM_ALAKAZITE, ITEM_SLOWBRONITE, ITEM_GENGARITE, ITEM_KANGASKHANITE,
    ITEM_PINSIRITE, ITEM_GYARADOSITE, ITEM_AERODACTYLITE, ITEM_MEWTWONITE_X, ITEM_MEWTWONITE_Y,
    ITEM_AMPHAROSITE, ITEM_STEELIXITE, ITEM_SCIZORITE, ITEM_HERACRONITE, ITEM_HOUNDOOMINITE,
    ITEM_TYRANITARITE, ITEM_SCEPTILITE, ITEM_BLAZIKENITE, ITEM_SWAMPERTITE, ITEM_GARDEVOIRITE,
    ITEM_SABLENITE, ITEM_MAWILITE, ITEM_AGGRONITE, ITEM_MEDICHAMITE, ITEM_MANECTITE,
    ITEM_SHARPEDONITE, ITEM_CAMERUPTITE, ITEM_ALTARIANITE, ITEM_BANETTITE, ITEM_ABSOLITE,
    ITEM_GLALITITE, ITEM_SALAMENCITE, ITEM_METAGROSSITE, ITEM_LATIASITE, ITEM_LATIOSITE,
    ITEM_LOPUNNITE, ITEM_GARCHOMPITE, ITEM_LUCARIONITE, ITEM_ABOMASITE, ITEM_GALLADITE,
    ITEM_AUDINITE, ITEM_DIANCITE, ITEM_CLEFABLITE, ITEM_VICTREEBELITE, ITEM_STARMINITE,
    ITEM_DRAGONINITE, ITEM_MEGANIUMITE, ITEM_FERALIGITE, ITEM_SKARMORITE, ITEM_FROSLASSITE,
    ITEM_EMBOARITE, ITEM_EXCADRITE, ITEM_SCOLIPITE, ITEM_SCRAFTINITE, ITEM_EELEKTROSSITE,
    ITEM_CHANDELURITE, ITEM_CHESNAUGHTITE, ITEM_DELPHOXITE, ITEM_GRENINJITE, ITEM_PYROARITE,
    ITEM_FLOETTITE, ITEM_MALAMARITE, ITEM_BARBARACITE, ITEM_DRAGALGITE, ITEM_HAWLUCHANITE,
    ITEM_ZYGARDITE, ITEM_DRAMPANITE, ITEM_FALINKSITE, ITEM_HEATRANITE, ITEM_DARKRANITE,
    ITEM_ZERAORITE, ITEM_RAICHUNITE_X, ITEM_RAICHUNITE_Y, ITEM_CHIMECHITE, ITEM_ABSOLITE_Z,
    ITEM_STARAPTITE, ITEM_GARCHOMPITE_Z, ITEM_LUCARIONITE_Z, ITEM_GOLURKITE, ITEM_MEOWSTICITE,
    ITEM_CRABOMINITE, ITEM_GOLISOPITE, ITEM_MAGEARNITE, ITEM_SCOVILLAINITE, ITEM_BAXCALIBRITE,
    ITEM_TATSUGIRINITE, ITEM_GLIMMORANITE,
};

enum { GIMMICK_ITEM_NONE, GIMMICK_ITEM_Z_CRYSTAL, GIMMICK_ITEM_MEGA_STONE };

// The kind of audited gimmick item `item` is for this holder, or NONE: not
// for a Mega, Primal, Ultra Burst, Gigantamax or Tera form (a gimmick form),
// not a Z-Crystal for Arceus (its type Z-Crystals are Multitype form items),
// and not if any form change of the holder's species names the item, but
// Mega Evolution with a Mega Stone.
static u8 GimmickItemCandidate(u16 item, u16 species)
{
    const struct FormChange *f;
    const struct SpeciesInfo *info;
    enum HoldEffect hold;
    u32 i;
    u8 kind;

    if (item == ITEM_NONE || item >= ITEMS_COUNT || species == SPECIES_NONE || species >= NUM_SPECIES
     || !IsSpeciesEnabled(species))
        return GIMMICK_ITEM_NONE;
    for (i = 0; i < ARRAY_COUNT(sAuditedGimmickItems) && sAuditedGimmickItems[i] != item; i++)
        ;
    if (i == ARRAY_COUNT(sAuditedGimmickItems) || GetItemHoldEffectParam(item) != 0)
        return GIMMICK_ITEM_NONE;
    hold = GetItemHoldEffect(item);
    kind = hold == HOLD_EFFECT_Z_CRYSTAL ? GIMMICK_ITEM_Z_CRYSTAL
         : hold == HOLD_EFFECT_MEGA_STONE ? GIMMICK_ITEM_MEGA_STONE : GIMMICK_ITEM_NONE;
    info = &gSpeciesInfo[species];
    if (kind == GIMMICK_ITEM_NONE || info->isMegaEvolution || info->isPrimalReversion || info->isUltraBurst
     || info->isGigantamax || info->isTeraForm
     || (kind == GIMMICK_ITEM_Z_CRYSTAL && GET_BASE_SPECIES_ID(species) == SPECIES_ARCEUS))
        return GIMMICK_ITEM_NONE;
    for (f = GetSpeciesFormChanges(species); f != NULL && f->method != FORM_CHANGE_TERMINATOR; f++)
    {
        if (f->param1 == item && !(kind == GIMMICK_ITEM_MEGA_STONE && f->method == FORM_CHANGE_BATTLE_MEGA_EVOLUTION_ITEM))
            return GIMMICK_ITEM_NONE;
    }
    return kind;
}

// A form change this build makes by itself in a battle without gimmicks: at
// the battle start or on entry, by HP, weather, status, a move, a hit, the
// turn end or Battle Bond, or Primal Reversion with its orb held. The GC
// keeps every Pokemon's species, so a battle with such a Pokemon (either
// side, the bench too) keeps every gimmick item UNSUPPORTED. Outside battle,
// faint and end-of-battle reverts and the gimmicks themselves do not count.
static bool8 ChangesFormByItself(u16 species, u16 item)
{
    const struct FormChange *f;
    for (f = GetSpeciesFormChanges(species); f != NULL && f->method != FORM_CHANGE_TERMINATOR; f++)
    {
        switch (f->method)
        {
        case FORM_CHANGE_BEGIN_BATTLE:
        case FORM_CHANGE_BATTLE_SWITCH_OUT:
        case FORM_CHANGE_BATTLE_SWITCH_IN:
        case FORM_CHANGE_BATTLE_HP_PERCENT_TURN_END:
        case FORM_CHANGE_BATTLE_HP_PERCENT_SEND_OUT:
        case FORM_CHANGE_BATTLE_HP_PERCENT_DURING_MOVE:
        case FORM_CHANGE_BATTLE_WEATHER:
        case FORM_CHANGE_BATTLE_TURN_END:
        case FORM_CHANGE_STATUS:
        case FORM_CHANGE_BATTLE_HIT_BY_MOVE_CATEGORY:
        case FORM_CHANGE_BATTLE_HIT_BY_CONFUSION_SELF_DMG:
        case FORM_CHANGE_BATTLE_BEFORE_MOVE:
        case FORM_CHANGE_BATTLE_AFTER_MOVE:
        case FORM_CHANGE_BATTLE_BOND:
        case FORM_CHANGE_BATTLE_BEFORE_MOVE_CATEGORY:
            return TRUE;
        case FORM_CHANGE_BATTLE_PRIMAL_REVERSION:
            if (f->param1 == item)
                return TRUE;
            break;
        default:
            break;
        }
    }
    return FALSE;
}

// Moves that read, take, swap, remove or use held items, and the gimmick
// moves (Z-Moves, Max Moves). All are unsupported moves (the GC never runs
// them), but in this build they would see a held Z-Crystal or Mega Stone
// (Knock Off, Trick, Poltergeist, Acrobatics ...): a battle where any
// Pokemon knows one keeps gimmick items UNSUPPORTED.
static bool8 MoveUsesHeldItems(u16 move)
{
    u32 i;
    if (move >= FIRST_Z_MOVE && move < FIRST_SHADOW_MOVE)
        return TRUE;
    switch (GetMoveEffect(move))
    {
    case EFFECT_KNOCK_OFF:
    case EFFECT_STEAL_ITEM:
    case EFFECT_TRICK:
    case EFFECT_BESTOW:
    case EFFECT_FLING:
    case EFFECT_ACROBATICS:
    case EFFECT_POLTERGEIST:
    case EFFECT_CORROSIVE_GAS:
    case EFFECT_EMBARGO:
    case EFFECT_MAGIC_ROOM:
    case EFFECT_RECYCLE:
    case EFFECT_NATURAL_GIFT:
    case EFFECT_CHANGE_TYPE_ON_ITEM:
    case EFFECT_BELCH:
    case EFFECT_STUFF_CHEEKS:
    case EFFECT_TEATIME:
        return TRUE;
    default:
        break;
    }
    for (i = 0; i < GetMoveAdditionalEffectCount(move); i++)
    {
        const enum MoveEffect effect = GetMoveAdditionalEffectById(move, i)->moveEffect;
        if (effect == MOVE_EFFECT_BUG_BITE || effect == MOVE_EFFECT_INCINERATE)
            return TRUE;
    }
    return FALSE;
}

// Once the battle's rules are final, before CheckItems: every candidate of
// the battle becomes NONE (held, no effect) only if the request is V18,
// forbids gimmicks, no Pokemon changes form by itself and no Pokemon knows
// a move that uses held items (supported or not); otherwise every one stays UNSUPPORTED, so CheckItems
// turns every item off (strict: refuses), as for any unsupported item. Item
// abilities (Klutz, Frisk ...) are CheckItems' as before: they turn every
// item off, accepted gimmick items with them.
static u8 AcceptGimmickItems(BattleRequest *r)
{
    bool8 any = FALSE;
    u32 side, i, m;
    if (LEGACY_EXPORT())
        return FGC_GIMMICK_ITEMS_NONE;
    for (side = 0; side < 2; side++)
    {
        BattleEntry *e = side ? r->opponent : r->player;
        const u32 count = side ? r->opponent_count : r->player_count;
        for (i = 0; i < count; i++)
        {
            if (e[i].mon.item.cls == BICLASS_UNSUPPORTED
             && GimmickItemCandidate(e[i].record.held_item, SanitizeSpeciesId(e[i].record.species)))
                any = TRUE;
        }
    }
    if (!any)
        return FGC_GIMMICK_ITEMS_NONE;
    if (r->version < BATTLE_REQUEST_VERSION_END_TURN_ITEMS)
        return FGC_GIMMICK_ITEMS_OFF_VERSION;
    if (!(r->rules & RULE_NO_GIMMICKS))
        return FGC_GIMMICK_ITEMS_OFF_RULES;
    for (side = 0; side < 2; side++)
    {
        const BattleEntry *e = side ? r->opponent : r->player;
        const u32 count = side ? r->opponent_count : r->player_count;
        for (i = 0; i < count; i++)
        {
            if (ChangesFormByItself(SanitizeSpeciesId(e[i].record.species), e[i].record.held_item))
                return FGC_GIMMICK_ITEMS_OFF_FORM;
            for (m = 0; m < MAX_MON_MOVES; m++)
            {
                if (e[i].record.moves[m] != MOVE_NONE && MoveUsesHeldItems(e[i].record.moves[m]))
                    return FGC_GIMMICK_ITEMS_OFF_MOVE;
            }
        }
    }
    for (side = 0; side < 2; side++)
    {
        BattleEntry *e = side ? r->opponent : r->player;
        const u32 count = side ? r->opponent_count : r->player_count;
        for (i = 0; i < count; i++)
        {
            if (e[i].mon.item.cls == BICLASS_UNSUPPORTED
             && GimmickItemCandidate(e[i].record.held_item, SanitizeSpeciesId(e[i].record.species)))
            {
                e[i].mon.item.cls = BICLASS_NONE;  // the id stays (source = held_item)
                e[i].mon.item.count = 0;
            }
        }
    }
    return FGC_GIMMICK_ITEMS_ACCEPTED;
}

#define ITEM_FIELD_TURNS 8  // TryChangeWeather / TryChangeBattleTerrain with the rock or Terrain Extender

// Request V18: end-of-turn HP records (FIRST_EVENT_BLOCK_HEAL_ITEMS). The
// divisors are this build's code, not item data: TryLeftovers heals
// GetNonDynamaxMaxHP / 16, TryBlackSludgeDamage hurts by / 8 (both at least 1:
// SetHealAmount, SetPassiveDamageAmount). GC battles have no Dynamax
// (RULE_NO_GIMMICKS), so that max HP is the max HP.
static bool8 EndTurnItemsEnabled(void)
{
    return sBattle->roster >= BATTLE_APP_VERSION_END_TURN_ITEMS;
}

#define ITEM_LEFTOVERS_DIVISOR 16
#define ITEM_BLACK_SLUDGE_DIVISOR 8

static BattleItemRecord ItemHp(u8 op, u8 divisor, u8 pred, u8 arg)
{
    BattleItemRecord x = {.kind = BITEM_HP};
    x.hp.timing = BITIME_END_TURN;
    x.hp.op = op;
    x.hp.divisor = divisor;
    x.hp.pred = (BattlePredicate){pred, arg};
    return x;
}

static void AddItemRecord(BattleItem *it, BattleItemRecord record)
{
    it->records[it->count++] = record;
    it->cls = BICLASS_RECORDS;
}

static BattleItemRecord ItemModifier(BattleModifier mod)
{
    BattleItemRecord x = {.kind = BITEM_MODIFIER};
    x.mod = mod;
    return x;
}

// Request V19 consumable items (gba-gc-extension docs/items.md section 12),
// from this build's ItemBattleEffects: the HP berries (ItemHealHp) and the
// status berries (TryCure*), each used up when it acts. Every other berry
// (stat, pinch, type-resist, confusion-heal, Leppa ...) stays UNSUPPORTED,
// except Kee and Maranga Berry from V23.
static bool8 ConsumableItemsEnabled(void)
{
    return sBattle->roster >= BATTLE_APP_VERSION_CONSUMABLE_ITEMS;
}

// HasEnoughHpToEatBerry(battler, ability, 2, item): HP at most max HP / 2.
#define ITEM_BERRY_HP_FRACTION 2

// Request V20 after-move items (gba-gc-extension docs/items.md section 14):
// Life Orb's final damage factor and its HP loss after the holder's move.
static bool8 MoveItemsEnabled(void)
{
    return sBattle->roster >= BATTLE_APP_VERSION_MOVE_ITEMS;
}

// TryLifeOrb: GetNonDynamaxMaxHP / 10 (SetPassiveDamageAmount: at least 1).
#define ITEM_LIFE_ORB_DIVISOR 10

// Request V21 (gba-gc-extension docs/shell-bell.md): the after-move heal of the
// HP the holder's move took (Shell Bell).
static bool8 AfterMoveHealEnabled(void)
{
    return sBattle->roster >= BATTLE_APP_VERSION_AFTER_MOVE_HEAL;
}

// Request V22 (gba-gc-extension docs/rocky-helmet.md): the holder's item
// hurting the Pokemon whose contact strike took HP from it (Rocky Helmet).
static bool8 OnHitItemsEnabled(void)
{
    return sBattle->roster >= BATTLE_APP_VERSION_ON_HIT_ITEMS;
}

// Request V23 (gba-gc-extension docs/weakness-policy.md): the holder's stages
// change when it is hit (Weakness Policy, Kee Berry, Maranga Berry).
static bool8 HitStatItemsEnabled(void)
{
    return sBattle->roster >= BATTLE_APP_VERSION_HIT_STAT_ITEMS;
}

// TryRockyHelmet: GetNonDynamaxMaxHP(battlerAtk) / 6 (SetPassiveDamageAmount:
// at least 1). The 6 is in the code, not the item's holdEffectParam (0).
#define ITEM_ROCKY_HELMET_DIVISOR 6

static void ResolveConsumable(u16 item, BattleItem *it)
{
    const u32 param = GetItemHoldEffectParam(item);
    BattleItemRecord x = {.flags = BIREC_CONSUMED};
    switch (GetItemHoldEffect(item))
    {
    // ItemHealHp: a fixed amount (Oran Berry), or max HP * percent / 100
    // (Sitrus Berry), which is max HP / (100 / percent) when that divides 100.
    case HOLD_EFFECT_RESTORE_HP:
    case HOLD_EFFECT_RESTORE_PCT_HP:
        if (param == 0 || param > 255
         || (GetItemHoldEffect(item) == HOLD_EFFECT_RESTORE_PCT_HP && (param > 100 || 100 % param != 0)))
            return;
        x.kind = BITEM_HP;
        x.hp.timing = BITIME_HP_THRESHOLD;
        x.hp.op = GetItemHoldEffect(item) == HOLD_EFFECT_RESTORE_HP ? BIHP_HEAL_FIXED : BIHP_HEAL;
        x.hp.divisor = GetItemHoldEffect(item) == HOLD_EFFECT_RESTORE_HP ? param : 100 / param;
        x.hp.pred = (BattlePredicate){BPRED_HP_AT_MOST, ITEM_BERRY_HP_FRACTION};
        break;
    // TryCureParalysis / TryCurePoison (and bad poison) / TryCureBurn /
    // TryCureFreezeOrFrostbite / TryCureSleep / TryCureConfusion /
    // TryCureAnyStatus (every status, then confusion).
    case HOLD_EFFECT_CURE_PAR:       x.cure.status = 1u << BST_PARALYSIS; break;
    case HOLD_EFFECT_CURE_PSN:       x.cure.status = 1u << BST_POISON | 1u << BST_TOXIC; break;
    case HOLD_EFFECT_CURE_BRN:       x.cure.status = 1u << BST_BURN; break;
    case HOLD_EFFECT_CURE_FRZ:       x.cure.status = 1u << BST_FREEZE | 1u << BST_FROSTBITE; break;
    case HOLD_EFFECT_CURE_SLP:       x.cure.status = 1u << BST_SLEEP; break;
    case HOLD_EFFECT_CURE_CONFUSION: x.cure.volatiles = BIVOL_CONFUSION; break;
    case HOLD_EFFECT_CURE_STATUS:
        x.cure.status = 1u << BST_POISON | 1u << BST_TOXIC | 1u << BST_BURN | 1u << BST_PARALYSIS
                      | 1u << BST_SLEEP | 1u << BST_FREEZE | 1u << BST_FROSTBITE;
        x.cure.volatiles = BIVOL_CONFUSION;
        break;
    // V23: DamagedStatBoostBerryEffect at MOVEEND_KEE_MARANGA_HP_THRESHOLD_ITEM_TARGET,
    // once after a move of the berry's category hit the holder: +1 unless the
    // stat is at +6 (then it is kept). What the GC cannot follow: HitStatGate.
    case HOLD_EFFECT_KEE_BERRY:
    case HOLD_EFFECT_MARANGA_BERRY:
        if (!HitStatItemsEnabled())
            return;
        x.kind = BITEM_STAGE;
        x.stage.timing = BITIME_MOVE_DAMAGED;
        x.stage.condition = BISTG_MOVE_CATEGORY;
        x.stage.arg = GetItemHoldEffect(item) == HOLD_EFFECT_KEE_BERRY ? BCAT_PHYSICAL : BCAT_SPECIAL;
        x.stage.stats = 1u << (GetItemHoldEffect(item) == HOLD_EFFECT_KEE_BERRY ? BSTAT_DEF : BSTAT_SPD);
        x.stage.delta = 1;
        x.stage.rule = BISTG_NEEDS_ROOM;
        break;
    default:
        return;
    }
    if (x.kind == BITEM_NONE)
    {
        x.kind = BITEM_CURE;
        x.cure.timing = BITIME_STATUS;
    }
    AddItemRecord(it, x);
}

static BattleItem ResolveItem(u16 item, u16 species)
{
    BattleItem it = {.cls = BICLASS_UNSUPPORTED, .source = item};
    enum HoldEffect hold;
    u32 param, i;
    u8 mask = 0;

    if (item == ITEM_NONE)
    {
        it.cls = BICLASS_NONE;
        return it;
    }
    // Berries are consumed: from V19 the HP and status berries of ResolveConsumable
    // (M4-B1b); every other berry stays UNSUPPORTED. The e-Reader Enigma Berry comes
    // from the save.
    if (item >= ITEMS_COUNT || item == ITEM_ENIGMA_BERRY_E_READER || ItemChangesFormInBattle(species, item))
        return it;
    if (GetItemPocket(item) == POCKET_BERRIES)
    {
        if (ConsumableItemsEnabled())
            ResolveConsumable(item, &it);
        return it;
    }
    hold = GetItemHoldEffect(item);
    param = GetItemHoldEffectParam(item);
    if (param > 100)
        param = 100;  // CalcMoveBasePowerAfterModifiers caps the attacker's holdEffectParam
    switch (hold)
    {
    // No effect in a GC trainer battle: prize money, experience, friendship,
    // evolution, wild encounters and fleeing do not exist there.
    case HOLD_EFFECT_NONE:
    case HOLD_EFFECT_DOUBLE_PRIZE:
    case HOLD_EFFECT_EXP_SHARE:
    case HOLD_EFFECT_LUCKY_EGG:
    case HOLD_EFFECT_FRIENDSHIP_UP:
    case HOLD_EFFECT_PREVENT_EVOLVE:
    case HOLD_EFFECT_REPEL:
    case HOLD_EFFECT_CAN_ALWAYS_RUN:
        it.cls = BICLASS_NONE;
        break;
    // Physical / special power x(1 + PercentToUQ4_12_Floored(param)): the truncated factor.
    case HOLD_EFFECT_MUSCLE_BAND:
    case HOLD_EFFECT_WISE_GLASSES:
        AddItemRecord(&it, ItemModifier(MODIFIER(BATTLE_MODIFIER_STAGE(BMOD_POWER, hold == HOLD_EFFECT_MUSCLE_BAND
                                                                       ? BCAT_PHYSICAL : BCAT_SPECIAL) | BMOD_FLOORED,
                                                 100 + param, 0, 0, 0, 0)));
        break;
    // Moves of the item's type x(1 + PercentToUQ4_12(param)): the nearest factor.
    case HOLD_EFFECT_TYPE_POWER:
        if (GetItemSecondaryId(item) >= NUMBER_OF_MON_TYPES)
            break;
        if (sBattle->gen3Items)  // Lab: the Gen 3 values (I_TYPE_BOOST_POWER < GEN_4)
            param = item == ITEM_SEA_INCENSE ? 5 : 10;
        AddItemRecord(&it, ItemModifier(MODIFIER(BMOD_POWER, 100 + param, BPRED_MOVE_TYPE, GetItemSecondaryId(item), 0, 0)));
        break;
    // The weathers whose rock this is (gBattleWeatherInfo), set for a limited time: 8 turns.
    case HOLD_EFFECT_DAMP_ROCK:
    case HOLD_EFFECT_HEAT_ROCK:
    case HOLD_EFFECT_SMOOTH_ROCK:
    case HOLD_EFFECT_ICY_ROCK:
        if (!WeatherEnabled())
            break;
        for (i = 0; i < BATTLE_WEATHER_COUNT; i++)
        {
            if (gBattleWeatherInfo[i].rock == hold && ExportWeather(i) != BWEATHER_NONE)
                mask |= BWEATHER_BIT(ExportWeather(i));
        }
        if (mask)
            AddItemRecord(&it, (BattleItemRecord){.kind = BITEM_WEATHER_TURNS, .arg0 = mask, .arg2 = ITEM_FIELD_TURNS});
        break;
    case HOLD_EFFECT_TERRAIN_EXTENDER:
        if (TerrainEnabled())
            AddItemRecord(&it, (BattleItemRecord){.kind = BITEM_TERRAIN_TURNS, .arg0 = BTERRAIN_ALL,
                                                  .arg2 = ITEM_FIELD_TURNS});
        break;
    // V18, ItemBattleEffects at the end of the turn: TryLeftovers heals below
    // max HP unless Heal Block (a move the GC does not run) is in effect.
    case HOLD_EFFECT_LEFTOVERS:
        if (EndTurnItemsEnabled())
            AddItemRecord(&it, ItemHp(BIHP_HEAL, ITEM_LEFTOVERS_DIVISOR, BPRED_NONE, 0));
        break;
    // A Poison-type holder (IS_BATTLER_OF_TYPE, its types now) heals as with
    // Leftovers; any other is hurt (TryBlackSludgeDamage; Magic Guard: CheckItems).
    case HOLD_EFFECT_BLACK_SLUDGE:
        if (EndTurnItemsEnabled())
        {
            AddItemRecord(&it, ItemHp(BIHP_HEAL, ITEM_LEFTOVERS_DIVISOR, BPRED_HAS_TYPE, TYPE_POISON));
            AddItemRecord(&it, ItemHp(BIHP_DAMAGE, ITEM_BLACK_SLUDGE_DIVISOR, BPRED_NONE, 0));
        }
        break;
    // V19, GetAdjustedDamage: after Sturdy, a hit that would take all the HP
    // of a holder at full HP (IsBattlerAtMaxHp) leaves 1 HP; the sash is used
    // up (BattleScript_HangedOnMsg). Focus Band (a chance) is not this.
    case HOLD_EFFECT_FOCUS_SASH:
        if (ConsumableItemsEnabled())
        {
            BattleItemRecord x = {.kind = BITEM_ENDURE, .flags = BIREC_CONSUMED};
            x.endure.timing = BITIME_LETHAL_HIT;
            x.endure.condition = BIEND_FULL_HP;
            AddItemRecord(&it, x);
        }
        break;
    // V20: GetAttackerItemsModifier gives UQ_4_12_FLOORED(1.3) in the final
    // chain (GetOtherModifiers); TryLifeOrb at MOVEEND_LIFE_ORB_SHELL_BELL takes
    // max HP / 10 after a move that landed. The item is kept. Magic Guard and
    // Sheer Force change what it does: HpItemAbility.
    case HOLD_EFFECT_LIFE_ORB:
        if (MoveItemsEnabled())
        {
            BattleItemRecord x = {.kind = BITEM_HP};
            AddItemRecord(&it, ItemModifier(MODIFIER(BMOD_FINAL | BMOD_FLOORED, 130, 0, 0, 0, 0)));
            x.hp.timing = BITIME_AFTER_MOVE;
            x.hp.op = BIHP_DAMAGE;
            x.hp.divisor = ITEM_LIFE_ORB_DIVISOR;
            AddItemRecord(&it, x);
        }
        break;
    // V21: TryShellBell at MOVEEND_LIFE_ORB_SHELL_BELL heals the HP the holder's
    // move took (gBattleScripting.savedDmg: every target's and substitute's loss,
    // at most the HP it had, over every hit) / GetBattlerHoldEffectParam, at
    // least 1 (SetHealAmount), up to its max HP; nothing at max HP. The divisor
    // is the item's own holdEffectParam (8), not the power cap above. The item
    // is kept. Heal Block and Embargo come only from moves the GC does not run;
    // Sheer Force and the ability copiers: HpItemAbility; Klutz: ItemAbility.
    case HOLD_EFFECT_SHELL_BELL:
        if (AfterMoveHealEnabled() && GetItemHoldEffectParam(item) >= 2 && GetItemHoldEffectParam(item) <= 255)
        {
            BattleItemRecord x = {.kind = BITEM_HP};
            x.hp.timing = BITIME_AFTER_MOVE;
            x.hp.op = BIHP_HEAL_DEALT;
            x.hp.divisor = GetItemHoldEffectParam(item);
            AddItemRecord(&it, x);
        }
        break;
    // V22: TryRockyHelmet at MOVEEND_ITEM_EFFECTS_TARGET, after each strike of a
    // contact move that damaged the holder (a substitute excluded; a fainted
    // holder too), the attacker alive: the attacker loses max HP / 6. The item
    // is kept. Protective Pads and Punching Glove (the attacker's items that
    // avoid it) are unsupported items; Magic Guard, Long Reach and the ability
    // copiers that could bring them, or Klutz to the holder: ContactHitGate.
    case HOLD_EFFECT_ROCKY_HELMET:
        if (OnHitItemsEnabled())
        {
            BattleItemRecord x = {.kind = BITEM_HP};
            x.hp.timing = BITIME_CONTACT_HIT;
            x.hp.op = BIHP_DAMAGE_ATTACKER;
            x.hp.divisor = ITEM_ROCKY_HELMET_DIVISOR;
            AddItemRecord(&it, x);
        }
        break;
    // V23: TryWeaknessPolicy at MOVEEND_ITEM_EFFECTS_TARGET, after each strike
    // on the holder itself, the holder alive: a super-effective one gives
    // Attack and Sp. Atk +2 each and uses the item up, at +6 too. What the GC
    // cannot follow (the types both sides have then): HitStatGate.
    case HOLD_EFFECT_WEAKNESS_POLICY:
        if (HitStatItemsEnabled())
        {
            BattleItemRecord x = {.kind = BITEM_STAGE, .flags = BIREC_CONSUMED};
            x.stage.timing = BITIME_TARGET_HIT;
            x.stage.condition = BISTG_SUPER_EFFECTIVE;
            x.stage.stats = 1u << BSTAT_ATK | 1u << BSTAT_SPA;
            x.stage.delta = 2;
            x.stage.rule = BISTG_ALWAYS;
            AddItemRecord(&it, x);
        }
        break;
    // E7 (V24, generation 3; docs/b1d-e7-design.md 14.3): x1.5 Attack / Sp. Atk
    // (CalcAttackStat, after the abilities), x1.5 Speed (GetBattlerTotalSpeedStat,
    // after the stages and abilities, before paralysis), x1.5 Sp. Def of the holder
    // (CalcDefenseStat, after the abilities, before the sandstorm boost); the
    // choice lock (CancelerChoiceLock) and no status moves (CheckMoveLimitations).
    // The 1.5 is in the code (UQ_4_12(1.5)), not the item's holdEffectParam.
    // Gorilla Tactics, Klutz, Trick, Knock Off, Magic Room ...: FinishE7, CheckItems.
    case HOLD_EFFECT_CHOICE_BAND:
    case HOLD_EFFECT_CHOICE_SPECS:
    case HOLD_EFFECT_CHOICE_SCARF:
    case HOLD_EFFECT_ASSAULT_VEST:
        if (E7Enabled())
        {
            const u8 stage = hold == HOLD_EFFECT_CHOICE_BAND ? BATTLE_MODIFIER_STAGE(BMOD_ATTACK, BCAT_PHYSICAL)
                           : hold == HOLD_EFFECT_CHOICE_SPECS ? BATTLE_MODIFIER_STAGE(BMOD_ATTACK, BCAT_SPECIAL)
                           : hold == HOLD_EFFECT_CHOICE_SCARF ? BATTLE_MODIFIER_STAGE(BMOD_SPEED, 0)
                           : BATTLE_MODIFIER_STAGE(BMOD_DEFENSE, BCAT_SPECIAL) | BMODF_DEFENDER;
            AddItemRecord(&it, ItemModifier(MODIFIER(stage, 150, 0, 0, 0, 0)));
            AddItemRecord(&it, (BattleItemRecord){.kind = BITEM_MOVE_LIMIT,
                                                  .arg0 = hold == HOLD_EFFECT_ASSAULT_VEST ? BIML_NO_STATUS_MOVES
                                                                                           : BIML_CHOICE_LOCK});
        }
        break;
    default:
        break;
    }
    return it;
}

// Abilities whose battle effect involves held items: Klutz turns its holder's
// item off, Pickpocket and Magician take items, Frisk reveals them, the rest
// act on consumed, removed or form items. The GC runs none of them, so with
// any held item in the battle every item is normalised away (strict: refused),
// never just the holder's.
static bool8 ItemAbility(u16 ability)
{
    switch (ability)
    {
    case ABILITY_KLUTZ:
    case ABILITY_PICKPOCKET:
    case ABILITY_MAGICIAN:
    case ABILITY_STICKY_HOLD:
    case ABILITY_FRISK:
    case ABILITY_UNBURDEN:
    case ABILITY_SYMBIOSIS:
    case ABILITY_HARVEST:
    case ABILITY_GLUTTONY:
    case ABILITY_CHEEK_POUCH:
    case ABILITY_RIPEN:
    case ABILITY_UNNERVE:
    case ABILITY_AS_ONE_ICE_RIDER:
    case ABILITY_AS_ONE_SHADOW_RIDER:
    case ABILITY_MULTITYPE:
    case ABILITY_RKS_SYSTEM:
    case ABILITY_PICKUP:
    case ABILITY_BALL_FETCH:
        return TRUE;
    default:
        return FALSE;
    }
}

// V18: abilities of an HP record's own holder that change what the record
// does, read from the records (not the item id). Magic Guard stops the damage
// (TryBlackSludgeDamage); Color Change, Protean, Libero and Imposter change
// the holder's types (the type predicate); Power Construct and Tera Shift
// change its max HP (the amount); Trace, Receiver, Power of Alchemy and
// Wandering Spirit can give the holder Magic Guard or a type changer. The GC
// runs none of them, so such a holder turns every item off (strict: refused).
// V19: Cud Chew eats its used-up berry again the next turn (Cmd_removeitem:
// cudChewTimer). The GC does not, so a holder of a used-up berry with it
// turns every item off (strict: refused).
static bool8 ConsumableItemAbility(u16 ability, u16 item, const BattleItem *it)
{
    u32 i;
    if (ability != ABILITY_CUD_CHEW || GetItemPocket(item) != POCKET_BERRIES)
        return FALSE;
    for (i = 0; i < it->count; i++)
    {
        if (it->records[i].flags & BIREC_CONSUMED)
            return TRUE;
    }
    return FALSE;
}

// V20: Sheer Force skips the after-move stage for the moves it affects
// (MOVEEND_SHEER_FORCE jumps past MOVEEND_LIFE_ORB_SHELL_BELL), which depends
// on each move's effects; Magic Guard stops the loss (TryLifeOrb) but not the
// damage factor. The GC runs neither, so an after-move record's holder with
// one of them turns every item off (strict: refused).
// V21: the same Sheer Force gate keeps Shell Bell's heal (an after-move
// record) off its boosted moves; Magic Guard does not stop a heal, so a Shell
// Bell holder with it stays simulated. The ability copiers could give a
// Shell Bell holder Sheer Force, so they turn every item off beside any
// after-move record too (Life Orb's loss already did).
// M4-B1c-1b-fix: Imposter copies the target's ability (Sheer Force too) on
// entry, so a Shell Bell holder (a heal-dealt record, V21 only) with it turns
// every item off as well; its V20 rule (a type changer) is kept for the other
// records.
// M4-B1c-1b-fix2: Life Orb's loss (an after-move damage record, V20 and V21)
// is skipped after a move a copied Sheer Force boosts and stopped by a copied
// Magic Guard; the copy follows the target and its switches, which the GC
// does not run, so Imposter beside that record turns every item off too.
static bool8 HpItemAbility(u16 ability, const BattleItem *it)
{
    bool8 hp = FALSE, damage = FALSE, typed = FALSE, afterMove = FALSE, healDealt = FALSE, afterMoveLoss = FALSE;
    u32 i;
    for (i = 0; i < it->count; i++)
    {
        if (it->records[i].kind != BITEM_HP)
            continue;
        hp = TRUE;
        damage |= it->records[i].hp.op == BIHP_DAMAGE;
        typed |= it->records[i].hp.pred.kind == BPRED_HAS_TYPE;
        afterMove |= it->records[i].hp.timing == BITIME_AFTER_MOVE;
        healDealt |= it->records[i].hp.op == BIHP_HEAL_DEALT;
        afterMoveLoss |= it->records[i].hp.timing == BITIME_AFTER_MOVE && it->records[i].hp.op == BIHP_DAMAGE;
    }
    if (!hp)
        return FALSE;
    if (afterMove && ability == ABILITY_SHEER_FORCE)
        return TRUE;
    switch (ability)
    {
    case ABILITY_POWER_CONSTRUCT:
    case ABILITY_TERA_SHIFT:
        return TRUE;
    case ABILITY_MAGIC_GUARD:
        return damage;
    case ABILITY_IMPOSTER:
        return typed || healDealt || afterMoveLoss;
    case ABILITY_COLOR_CHANGE:
    case ABILITY_PROTEAN:
    case ABILITY_LIBERO:
        return typed;
    case ABILITY_TRACE:
    case ABILITY_RECEIVER:
    case ABILITY_POWER_OF_ALCHEMY:
    case ABILITY_WANDERING_SPIRIT:
        return damage || typed || afterMove;
    default:
        return FALSE;
    }
}

// V22 (gba-gc-extension docs/rocky-helmet.md 6 and 12, rule B): a contact-hit
// record (Rocky Helmet) acts unless the attacker has Magic Guard
// (TryRockyHelmet), Long Reach (IsMoveMakingContact) or an ability copied
// into it, and not for a holder whose item is off (Klutz, also when a copier
// takes it). The GC runs none of these abilities and no move that changes
// abilities (they are unsupported moves). The attacker's moves are no guide:
// any Pokemon may have to Struggle (contact) and Imposter takes the target's
// moves, so every Pokemon that can strike the holder counts.
static bool8 ContactHitItem(const BattleItem *it)
{
    u32 i;
    if (it->cls != BICLASS_RECORDS)
        return FALSE;
    for (i = 0; i < it->count; i++)
    {
        if (it->records[i].kind == BITEM_HP && it->records[i].hp.timing == BITIME_CONTACT_HIT)
            return TRUE;
    }
    return FALSE;
}

// The holder's own ability copies: it may take Klutz (an Imposter holder that
// copied Klutz does not use the helmet: the M4-B1c-2a reference).
static bool8 ContactHitHolderAbility(u16 ability)
{
    switch (ability)
    {
    case ABILITY_TRACE:
    case ABILITY_IMPOSTER:
    case ABILITY_RECEIVER:
    case ABILITY_POWER_OF_ALCHEMY:
    case ABILITY_WANDERING_SPIRIT:
        return TRUE;
    default:
        return FALSE;
    }
}

// A Pokemon that can strike the holder: Magic Guard and Long Reach stop the
// helmet; Trace, Imposter and Wandering Spirit can bring either. Receiver and
// Power of Alchemy copy a fainted Pokemon of their own side, which needs a
// partner on the field (`partners`: every format but Single).
static bool8 ContactHitStrikerAbility(u16 ability, bool8 partners)
{
    switch (ability)
    {
    case ABILITY_MAGIC_GUARD:
    case ABILITY_LONG_REACH:
    case ABILITY_TRACE:
    case ABILITY_IMPOSTER:
    case ABILITY_WANDERING_SPIRIT:
        return TRUE;
    case ABILITY_RECEIVER:
    case ABILITY_POWER_OF_ALCHEMY:
        return partners;
    default:
        return FALSE;
    }
}

// Per holder, by format: who can strike it is every Pokemon of the other side
// (Single, Rotation: any of them may come in or rotate to the front), and in
// Double and Triple also every other Pokemon of its own side (a partner's
// move that hits every adjacent Pokemon; any of them may come in). Returns the
// first ability that turns every item off, ABILITY_NONE if none does.
static u16 ContactHitGate(const BattleRequest *r)
{
    const bool8 ownSide = r->format == BATTLE_FORMAT_DOUBLE || r->format == BATTLE_FORMAT_TRIPLE;
    const bool8 partners = r->format != BATTLE_FORMAT_SINGLE;
    u32 side, i, other, j;
    for (side = 0; side < 2; side++)
    {
        const BattleEntry *e = side ? r->opponent : r->player;
        const u32 count = side ? r->opponent_count : r->player_count;
        for (i = 0; i < count; i++)
        {
            if (!ContactHitItem(&e[i].mon.item))
                continue;
            if (ContactHitHolderAbility(e[i].record.ability))
                return e[i].record.ability;
            for (other = 0; other < 2; other++)
            {
                const BattleEntry *x = other ? r->opponent : r->player;
                const u32 n = other ? r->opponent_count : r->player_count;
                if (other == side && !ownSide)
                    continue;
                for (j = 0; j < n; j++)
                {
                    if (other == side && j == i)
                        continue;
                    if (ContactHitStrikerAbility(x[j].record.ability, partners))
                        return x[j].record.ability;
                }
            }
        }
    }
    return ABILITY_NONE;
}

// V23 (gba-gc-extension docs/weakness-policy.md 15.4): the abilities with
// which a stage record acts differently here than in ItemBattleEffects on a
// hit that lands in both, each item its own. The GC runs none of them and no
// move that changes abilities or types. An ability that only stops or allows
// the hit itself, or moves a stage at another time, is not in these lists: the
// battle differs there with or without the item. The record of an item that
// changes stages on a hit, or NULL.
static const BattleItemRecord *HitStatRecord(const BattleItem *it)
{
    if (it->cls != BICLASS_RECORDS || it->count != 1 || it->records[0].kind != BITEM_STAGE)
        return NULL;
    return &it->records[0];
}

// The holder's own ability. Every item: Contrary and Simple change the stages,
// the copiers can take one of the others. Weakness Policy: what changes its
// types or the matchup, or blocks the damage without stopping the hit. Kee and
// Maranga Berry: what moves the berry's own stat with the same hit, before the
// berry, so that its +6 test goes the other way.
static bool8 HitStatHolderAbility(u16 ability, const BattleItemRecord *x)
{
    const bool8 policy = x->stage.condition == BISTG_SUPER_EFFECTIVE;
    const bool8 physical = !policy && x->stage.arg == BCAT_PHYSICAL;
    switch (ability)
    {
    case ABILITY_CONTRARY:
    case ABILITY_SIMPLE:
    case ABILITY_TRACE:
    case ABILITY_IMPOSTER:
    case ABILITY_RECEIVER:
    case ABILITY_POWER_OF_ALCHEMY:
    case ABILITY_WANDERING_SPIRIT:
        return TRUE;
    case ABILITY_DISGUISE:
    case ABILITY_ICE_FACE:
    case ABILITY_COLOR_CHANGE:
    case ABILITY_PROTEAN:
    case ABILITY_LIBERO:
    case ABILITY_FORECAST:
    case ABILITY_MIMICRY:
    case ABILITY_ZEN_MODE:    // Galarian: Fire added
    case ABILITY_TERA_SHELL:
    case ABILITY_TERA_SHIFT:  // becomes the form with Tera Shell
        return policy;
    case ABILITY_ANGER_SHELL:
        return !policy;
    case ABILITY_WEAK_ARMOR:
    case ABILITY_STAMINA:
    case ABILITY_WATER_COMPACTION:
        return physical;
    default:
        return FALSE;
    }
}

static bool8 KnowsWeatherBall(const BattleEntry *e)
{
    u32 i;
    for (i = 0; i < MAX_MON_MOVES; i++)
    {
        if (e->record.moves[i] != MOVE_NONE && GetMoveEffect(e->record.moves[i]) == EFFECT_WEATHER_BALL)
            return TRUE;
    }
    return FALSE;
}

// A Pokemon that can strike the holder. Weakness Policy: what gives its moves
// another type or matchup (Scrappy is simulated; Mega Sol changes only
// Weather Ball). Kee and Maranga Berry: Sheer Force skips their stage for the
// moves it boosts. The copiers as in ContactHitStrikerAbility.
static bool8 HitStatStrikerAbility(const BattleEntry *e, const BattleItemRecord *x, bool8 partners)
{
    const bool8 policy = x->stage.condition == BISTG_SUPER_EFFECTIVE;
    switch (e->record.ability)
    {
    case ABILITY_TRACE:
    case ABILITY_IMPOSTER:
    case ABILITY_WANDERING_SPIRIT:
        return TRUE;
    case ABILITY_RECEIVER:
    case ABILITY_POWER_OF_ALCHEMY:
        return partners;
    case ABILITY_NORMALIZE:
    case ABILITY_AERILATE:
    case ABILITY_PIXILATE:
    case ABILITY_REFRIGERATE:
    case ABILITY_GALVANIZE:
    case ABILITY_DRAGONIZE:
    case ABILITY_LIQUID_VOICE:
    case ABILITY_MINDS_EYE:
        return policy;
    case ABILITY_MEGA_SOL:
        return policy && KnowsWeatherBall(e);
    case ABILITY_SHEER_FORCE:
        return !policy;
    default:
        return FALSE;
    }
}

// Weakness Policy, any Pokemon of the battle: Delta Stream takes a Flying
// type's weaknesses away; the other weathers the GC does not run give Weather
// Ball another type, if a Pokemon that can strike the holder knows it.
static bool8 HitStatFieldAbility(u16 ability, bool8 weatherBall)
{
    switch (ability)
    {
    case ABILITY_DELTA_STREAM:
        return TRUE;
    case ABILITY_PRIMORDIAL_SEA:
    case ABILITY_DESOLATE_LAND:
    case ABILITY_ORICHALCUM_PULSE:
    case ABILITY_SAND_SPIT:
        return weatherBall;
    default:
        return FALSE;
    }
}

// Per holder, the strikers by format as in ContactHitGate. Returns the first
// ability that turns every item off, ABILITY_NONE if none does.
static u16 HitStatGate(const BattleRequest *r)
{
    const bool8 ownSide = r->format == BATTLE_FORMAT_DOUBLE || r->format == BATTLE_FORMAT_TRIPLE;
    const bool8 partners = r->format != BATTLE_FORMAT_SINGLE;
    u32 side, i, other, j;
    for (side = 0; side < 2; side++)
    {
        const BattleEntry *e = side ? r->opponent : r->player;
        const u32 count = side ? r->opponent_count : r->player_count;
        for (i = 0; i < count; i++)
        {
            const BattleItemRecord *x = HitStatRecord(&e[i].mon.item);
            bool8 weatherBall = FALSE;
            if (x == NULL)
                continue;
            if (HitStatHolderAbility(e[i].record.ability, x))
                return e[i].record.ability;
            for (other = 0; other < 2; other++)
            {
                const BattleEntry *y = other ? r->opponent : r->player;
                const u32 n = other ? r->opponent_count : r->player_count;
                if (other == side && !ownSide)
                    continue;
                for (j = 0; j < n; j++)
                {
                    if (other == side && j == i)
                        continue;
                    if (HitStatStrikerAbility(&y[j], x, partners))
                        return y[j].record.ability;
                    weatherBall |= KnowsWeatherBall(&y[j]);
                }
            }
            if (x->stage.condition != BISTG_SUPER_EFFECTIVE)
                continue;
            for (other = 0; other < 2; other++)
            {
                const BattleEntry *y = other ? r->opponent : r->player;
                const u32 n = other ? r->opponent_count : r->player_count;
                for (j = 0; j < n; j++)
                {
                    if (HitStatFieldAbility(y[j].record.ability, weatherBall))
                        return y[j].record.ability;
                }
            }
        }
    }
    return ABILITY_NONE;
}

// The whole battle's items: simulated only if every item is simulated (or has
// no effect) and no Pokemon has an item ability; otherwise all are off, never
// a part (RULE_IGNORE_ITEMS). Moves that use items (Knock Off, Thief, Trick,
// Fling, Bug Bite, Incinerate, Acrobatics, Natural Gift, Recycle, Embargo,
// Magic Room ...) are unsupported moves: they are never run.
static u8 CheckItems(const BattleRequest *r, u16 *why)
{
    bool8 held = FALSE;
    u16 ability = ABILITY_NONE;
    u32 side, i;
    for (side = 0; side < 2; side++)
    {
        const BattleEntry *e = side ? r->opponent : r->player;
        const u32 count = side ? r->opponent_count : r->player_count;
        for (i = 0; i < count; i++)
        {
            if (e[i].mon.item.cls == BICLASS_UNSUPPORTED)
            {
                *why = e[i].record.held_item;
                return ITEMS_OFF_ITEM;
            }
            if (e[i].record.held_item)
                held = TRUE;
            if (ItemAbility(e[i].record.ability) || HpItemAbility(e[i].record.ability, &e[i].mon.item)
             || ConsumableItemAbility(e[i].record.ability, e[i].record.held_item, &e[i].mon.item))
                ability = e[i].record.ability;
        }
    }
    // V22: rule B for each Rocky Helmet holder (ContactHitGate).
    if (held && ability == ABILITY_NONE)
        ability = ContactHitGate(r);
    // V23: each Weakness Policy, Kee Berry and Maranga Berry holder (HitStatGate).
    if (held && ability == ABILITY_NONE)
        ability = HitStatGate(r);
    if (held && ability != ABILITY_NONE)
    {
        *why = ability;
        return ITEMS_OFF_ABILITY;
    }
    return ITEMS_SIMULATED;
}

static u8 FillEntry(u32 slot, BattleEntry *entry)
{
    struct Pokemon *mon = GcExtension_GetExportMon(slot);
    enum Species species;
    u32 i;
    u8 mask = 0;

    GcExtension_BuildRecord(slot, &entry->record);
    if (sBattle->roster >= BATTLE_APP_VERSION_CONDITIONS)
        entry->record.status = ExportCondition(entry->record.status);
    species = SanitizeSpeciesId(GetMonData(mon, MON_DATA_SPECIES));
    entry->mon.types[0] = gSpeciesInfo[species].types[0];
    entry->mon.types[1] = gSpeciesInfo[species].types[1];
    entry->mon.type_count = entry->mon.types[0] == entry->mon.types[1] ? 1 : 2;
    if (sBattle->roster >= BATTLE_APP_VERSION_ABILITIES)
        entry->mon.ability = ResolveAbility(entry->record.ability);
    if (ItemsEnabled())
        entry->mon.item = ResolveItem(entry->record.held_item, species);
    sMoveMon = mon;  // E1: Hidden Power's IVs, Return's friendship; E8: Sleep Talk's other moves
    for (i = 0; i < MAX_MON_MOVES; i++)
    {
        ResolveMove(entry->record.moves[i], &entry->mon.moves[i]);
        if (entry->mon.moves[i].unsupported == 0 && entry->record.pp[i] > 0)
            mask |= 1u << i;
    }
    sMoveMon = NULL;
    return mask;
}

// Milestone 4-A2 ability lab (debug menu > Utilities > GC Ability Lab):
// reproducible V12 fixtures. Each one fixes the species and ability slot,
// level, moves, HP and status of every Pokemon, and the GC seeds its RNG
// with the battle id (RULE_FIXED_SEED), so a run with the same inputs
// gives the same battle. gba-gc-extension docs/abilities.md lists what each
// fixture shows and the inputs to use.
struct LabMon
{
    u16 species;
    u8 abilityNum, level, hpPercent;
    u32 status;
    u16 moves[MAX_MON_MOVES];
    u8 custom;  // sLabAbilities index: replaces the resolved ability (V13 PoC)
    u16 item;   // V17: the held item (ITEM_NONE before V17 fixtures)
    u8 pp;      // M4-B1c-2c: every move starts with this PP (0 = full); a Pokemon runs out and Struggles
};

struct LabFixture
{
    u8 format, count;
    bool8 strict;
    struct LabMon mons[2][3];
    u8 version;  // 0 = V12
    u8 seedOf;   // 0 = own; else use that fixture's battle id (same GC seed)
    u8 startWeather, startTurns;  // V15: the battle-start weather (BWEATHER_*, 0 none; turns 0 = no end)
    bool8 gen5Weather;            // V15: send the Gen 5 weather rules instead of this build's
    u8 startTerrain, startTerrainTurns;  // V16: the battle-start terrain (BTERRAIN_*, 0 none)
    bool8 gen7Terrain;            // V16: send the Gen 7 terrain boost (x1.5) instead of this build's
    bool8 strictItems;            // V17: refuse to start rather than normalise items
    bool8 gen3Items;              // V17: send the Gen 3 type item boost (x1.1) instead of this build's
};

// ---------------------------------------------------------------------------
// Ability Lab only (debug fixtures): abilities defined here and nowhere in
// the game data, as modifier records the GC runs without code of its own.
// Only BuildLabEntries reads this table (a LabMon with `custom`); normal
// battles take their records from the game data section above. The holder
// keeps its game ability id.
enum { LAB_CUSTOM_NONE, LAB_CUSTOM_LOW_HP_STATUS, LAB_CUSTOM_LOW_HP };
static const BattleModifier sLabAbilities[] = {
    // Physical power x2 while at half HP or less AND with a major status.
    [LAB_CUSTOM_LOW_HP_STATUS] = MODIFIER(BATTLE_MODIFIER_STAGE(BMOD_POWER, BCAT_PHYSICAL), 200,
                                          BPRED_HP_AT_MOST, 2, BPRED_STATUS, 0xfe),
    // The same ability redefined: x1.5 at half HP or less, status not needed.
    [LAB_CUSTOM_LOW_HP] = MODIFIER(BATTLE_MODIFIER_STAGE(BMOD_POWER, BCAT_PHYSICAL), 150,
                                   BPRED_HP_AT_MOST, 2, 0, 0),
};

#define LM(species, num, level, hp, status, ...) {SPECIES_##species, num, level, hp, status, {__VA_ARGS__}, 0}
#define LMC(custom, species, num, level, hp, status, ...) \
    {SPECIES_##species, num, level, hp, status, {__VA_ARGS__}, LAB_CUSTOM_##custom}
#define LMI(item, species, num, level, hp, status, ...) \
    {SPECIES_##species, num, level, hp, status, {__VA_ARGS__}, 0, ITEM_##item}
#define LMIP(item, species, num, level, hp, status, pp, ...) \
    {SPECIES_##species, num, level, hp, status, {__VA_ARGS__}, 0, ITEM_##item, pp}
#define E1_LAB_VERSION BATTLE_APP_VERSION_HIT_STAT_ITEMS
static const struct LabFixture sLabFixtures[] = {
    [1] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // Sturdy: survives at 1 HP from full, then faints
        {LM(BLASTOISE, 0, 50, 100, 0, MOVE_WATER_GUN)},
        {LM(GEODUDE, 1, 10, 100, 0, MOVE_TACKLE)}}},
    [2] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // Sturdy on the first hit of Double Kick, the second knocks out
        {LM(HITMONLEE, 0, 50, 100, 0, MOVE_DOUBLE_KICK)},
        {LM(GEODUDE, 1, 10, 100, 0, MOVE_TACKLE)}}},
    [3] = {BATTLE_FORMAT_DOUBLE, 3, FALSE, {  // Rough Skin per contact hit; knocks out an attacker; none for Water Gun
        {LM(HITMONLEE, 0, 30, 100, 0, MOVE_DOUBLE_KICK), LM(MACHOP, 0, 30, 5, 0, MOVE_TACKLE),
         LM(BLASTOISE, 0, 30, 100, 0, MOVE_WATER_GUN)},
        {LM(SHARPEDO, 0, 30, 100, 0, MOVE_LEER), LM(SHARPEDO, 0, 30, 100, 0, MOVE_LEER),
         LM(SHARPEDO, 0, 30, 100, 0, MOVE_LEER)}}},
    [4] = {BATTLE_FORMAT_DOUBLE, 2, FALSE, {  // Static per contact hit; an Electric attacker is immune
        {LM(MACHOP, 1, 30, 100, 0, MOVE_DOUBLE_KICK), LM(RAICHU, 0, 30, 100, 0, MOVE_TACKLE)},
        {LM(PIKACHU, 0, 35, 100, 0, MOVE_GROWL), LM(PIKACHU, 0, 35, 100, 0, MOVE_GROWL)}}},
    [5] = {BATTLE_FORMAT_DOUBLE, 2, FALSE, {  // Flame Body; a Fire attacker is immune
        {LM(HITMONLEE, 0, 30, 100, 0, MOVE_DOUBLE_KICK), LM(PONYTA, 0, 30, 100, 0, MOVE_TACKLE)},
        {LM(MAGMAR, 0, 35, 100, 0, MOVE_GROWL), LM(MAGMAR, 0, 35, 100, 0, MOVE_GROWL)}}},
    [6] = {BATTLE_FORMAT_DOUBLE, 2, FALSE, {  // Poison Point; a Poison attacker is immune
        {LM(HITMONLEE, 0, 30, 100, 0, MOVE_DOUBLE_KICK), LM(NIDORAN_M, 0, 30, 100, 0, MOVE_TACKLE)},
        {LM(NIDORAN_F, 0, 35, 100, 0, MOVE_GROWL), LM(NIDORAN_F, 0, 35, 100, 0, MOVE_GROWL)}}},
    [7] = {BATTLE_FORMAT_DOUBLE, 2, FALSE, {  // Volt Absorb heals; Water Absorb at full HP; Surf hits everyone else
        {LM(PIKACHU, 0, 30, 100, 0, MOVE_THUNDERBOLT), LM(BLASTOISE, 0, 30, 100, 0, MOVE_SURF)},
        {LM(LANTURN, 0, 30, 50, 0, MOVE_GROWL), LM(LANTURN, 2, 30, 100, 0, MOVE_GROWL)}}},
    [8] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // Limber: cured on entry, blocks Thunder Wave, Body Slam's chance
        {LM(PIKACHU, 0, 30, 100, 0, MOVE_THUNDER_WAVE, MOVE_BODY_SLAM)},
        {LM(HITMONLEE, 0, 30, 100, STATUS1_PARALYSIS, MOVE_GROWL)}}},
    [9] = {BATTLE_FORMAT_TRIPLE, 3, FALSE, {  // Insomnia, Immunity, Water Veil; then Hypnosis on Immunity works
        {LM(PIKACHU, 0, 40, 100, 0, MOVE_HYPNOSIS), LM(NIDORAN_M, 0, 40, 100, 0, MOVE_TOXIC, MOVE_HYPNOSIS),
         LM(PONYTA, 0, 40, 100, 0, MOVE_WILL_O_WISP)},
        {LM(HOOTHOOT, 0, 30, 100, 0, MOVE_GROWL), LM(SNORLAX, 0, 30, 100, 0, MOVE_GROWL),
         LM(GOLDEEN, 1, 30, 100, 0, MOVE_GROWL)}}},
    [10] = {BATTLE_FORMAT_TRIPLE, 3, FALSE, {  // Intimidate from the left: adjacent foes only (Inner Focus blocks)
        {LM(GYARADOS, 0, 30, 100, 0, MOVE_GROWL), LM(MACHOP, 1, 30, 100, 0, MOVE_GROWL),
         LM(MACHOP, 1, 30, 100, 0, MOVE_GROWL)},
        {LM(GOLBAT, 0, 30, 100, 0, MOVE_GROWL), LM(MACHOP, 0, 30, 100, 0, MOVE_GROWL),
         LM(METAGROSS, 0, 30, 100, 0, MOVE_GROWL)}}},
    [11] = {BATTLE_FORMAT_TRIPLE, 3, FALSE, {  // Own Tempo, Oblivious, Scrappy (and a Normal move without it)
        {LM(KANGASKHAN, 1, 30, 100, 0, MOVE_TACKLE), LM(GYARADOS, 0, 30, 100, 0, MOVE_CONFUSE_RAY),
         LM(PIKACHU, 0, 30, 100, 0, MOVE_TACKLE)},
        {LM(SPINDA, 0, 30, 100, 0, MOVE_GROWL), LM(GASTLY, 0, 30, 100, 0, MOVE_GROWL),
         LM(SLOWPOKE, 0, 30, 100, 0, MOVE_GROWL)}}},
    [12] = {BATTLE_FORMAT_DOUBLE, 2, FALSE, {  // Serene Grace doubles Body Slam's chance; Shield Dust stops it
        {LM(TOGEKISS, 1, 30, 100, 0, MOVE_BODY_SLAM), LM(SNORLAX, 0, 30, 100, 0, MOVE_BODY_SLAM)},
        {LM(DUSTOX, 0, 40, 100, 0, MOVE_GROWL), LM(MACHOP, 1, 40, 100, 0, MOVE_GROWL)}}},
    [13] = {BATTLE_FORMAT_DOUBLE, 2, FALSE, {  // Rock Head: no Double-Edge recoil (the partner takes it)
        {LM(GEODUDE, 0, 30, 100, 0, MOVE_DOUBLE_EDGE), LM(MACHOP, 0, 30, 100, 0, MOVE_DOUBLE_EDGE)},
        {LM(SNORLAX, 0, 30, 100, 0, MOVE_GROWL), LM(SNORLAX, 0, 30, 100, 0, MOVE_GROWL)}}},
    [14] = {BATTLE_FORMAT_DOUBLE, 2, FALSE, {  // Infiltrator through a substitute; No Guard reaches a flying foe
        {LM(GOLBAT, 2, 30, 100, 0, MOVE_BITE), LM(MACHOP, 1, 30, 100, 0, MOVE_ZAP_CANNON)},
        {LM(CROBAT, 0, 40, 100, 0, MOVE_SUBSTITUTE), LM(PIDGEOT, 0, 40, 100, 0, MOVE_FLY)}}},
    [15] = {BATTLE_FORMAT_DOUBLE, 2, FALSE, {  // Guts (burned), Marvel Scale (paralysed), Adaptability
        {LM(MACHOP, 0, 30, 100, STATUS1_BURN, MOVE_TACKLE), LM(PORYGON_Z, 0, 30, 100, 0, MOVE_TACKLE)},
        {LM(MILOTIC, 0, 30, 100, STATUS1_PARALYSIS, MOVE_GROWL), LM(SNORLAX, 0, 30, 100, 0, MOVE_GROWL)}}},
    [16] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // Flash Fire absorbs Ember and boosts its own Fire moves
        {LM(VULPIX, 0, 30, 100, 0, MOVE_EMBER)},
        {LM(MAGMAR, 0, 30, 100, 0, MOVE_EMBER)}}},
    [17] = {BATTLE_FORMAT_DOUBLE, 3, FALSE, {  // Moxie per knock-out, not after the last one
        {LM(GYARADOS, 2, 60, 100, 0, MOVE_TACKLE), LM(MACHOP, 1, 30, 100, 0, MOVE_GROWL),
         LM(MACHOP, 1, 30, 100, 0, MOVE_GROWL)},
        {LM(MACHOP, 1, 5, 100, 0, MOVE_GROWL), LM(MACHOP, 1, 5, 100, 0, MOVE_GROWL),
         LM(MACHOP, 1, 5, 100, 0, MOVE_GROWL)}}},
    [18] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // Shed Skin: 1/3 at the end of each turn, before the burn damage
        {LM(DRATINI, 0, 30, 100, STATUS1_BURN, MOVE_GROWL)},
        {LM(SNORLAX, 0, 30, 100, 0, MOVE_GROWL)}}},
    [19] = {BATTLE_FORMAT_DOUBLE, 2, FALSE, {  // Synchronize: paralysis back to Machop; Pikachu is immune
        {LM(ABRA, 0, 30, 100, 0, MOVE_GROWL), LM(RALTS, 0, 30, 100, 0, MOVE_GROWL)},
        {LM(MACHOP, 1, 30, 100, 0, MOVE_THUNDER_WAVE), LM(PIKACHU, 0, 30, 100, 0, MOVE_THUNDER_WAVE)}}},
    [20] = {BATTLE_FORMAT_DOUBLE, 2, TRUE, {  // strict rules: Early Bird is not simulated, the GC refuses
        {LM(MACHOP, 1, 30, 100, 0, MOVE_TACKLE), LM(MACHOP, 1, 30, 100, 0, MOVE_TACKLE)},
        {LM(KANGASKHAN, 0, 30, 100, 0, MOVE_GROWL), LM(MACHOP, 1, 30, 100, 0, MOVE_GROWL)}}},
    // V13 PoC (docs/rule-poc.md): move and ability modifier records.
    [21] = {BATTLE_FORMAT_SINGLE, 2, FALSE, {  // Hex x2 against a poisoned target, x1 against the next one
        {LM(MISDREAVUS, 0, 30, 100, 0, MOVE_HEX), LM(MISDREAVUS, 0, 30, 100, 0, MOVE_HEX)},
        {LM(MACHOP, 1, 36, 100, STATUS1_POISON, MOVE_LEER), LM(MACHOP, 1, 36, 100, 0, MOVE_LEER)}},
        BATTLE_APP_VERSION_MODIFIERS, 0},
    [22] = {BATTLE_FORMAT_DOUBLE, 2, FALSE, {  // custom ability: HP <= 1/2 AND status
        {LMC(LOW_HP_STATUS, RATTATA, 0, 30, 60, STATUS1_POISON, MOVE_TACKLE),
         LMC(LOW_HP_STATUS, RATTATA, 0, 30, 40, 0, MOVE_TACKLE)},
        {LM(SNORLAX, 0, 30, 100, 0, MOVE_RECOVER), LM(SNORLAX, 0, 30, 100, 0, MOVE_RECOVER)}},
        BATTLE_APP_VERSION_MODIFIERS, 0},
    [23] = {BATTLE_FORMAT_DOUBLE, 2, FALSE, {  // L22 with the ability redefined (HP only, x1.5), same seed
        {LMC(LOW_HP, RATTATA, 0, 30, 60, STATUS1_POISON, MOVE_TACKLE),
         LMC(LOW_HP, RATTATA, 0, 30, 40, 0, MOVE_TACKLE)},
        {LM(SNORLAX, 0, 30, 100, 0, MOVE_RECOVER), LM(SNORLAX, 0, 30, 100, 0, MOVE_RECOVER)}},
        BATTLE_APP_VERSION_MODIFIERS, 22},
    [24] = {BATTLE_FORMAT_TRIPLE, 3, FALSE, {  // Triple: Hex and the custom ability together
        {LM(MISDREAVUS, 0, 30, 100, 0, MOVE_HEX), LMC(LOW_HP_STATUS, RATTATA, 0, 30, 45, STATUS1_POISON, MOVE_TACKLE),
         LM(MISDREAVUS, 0, 30, 100, 0, MOVE_HEX)},
        {LM(MACHOP, 1, 30, 100, STATUS1_BURN, MOVE_LEER), LM(SNORLAX, 0, 30, 100, 0, MOVE_RECOVER),
         LM(MACHOP, 1, 30, 100, 0, MOVE_LEER)}}, BATTLE_APP_VERSION_MODIFIERS, 0},
    [25] = {BATTLE_FORMAT_ROTATION, 3, FALSE, {  // Rotation: the front uses Hex / the custom ability
        {LM(MISDREAVUS, 0, 30, 100, 0, MOVE_HEX), LMC(LOW_HP_STATUS, RATTATA, 0, 30, 45, STATUS1_POISON, MOVE_TACKLE),
         LM(MISDREAVUS, 0, 30, 100, 0, MOVE_HEX)},
        {LM(MACHOP, 1, 30, 100, STATUS1_POISON, MOVE_LEER), LM(MACHOP, 1, 30, 100, 0, MOVE_LEER),
         LM(MACHOP, 1, 30, 100, 0, MOVE_LEER)}}, BATTLE_APP_VERSION_MODIFIERS, 0},
    // V14 (docs/modifiers.md): fixed-point arithmetic and the game-data records.
    [26] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // Guts (poisoned) and Thick Fat: one attack chain, x0.75
        {LM(MACHAMP, 0, 36, 100, STATUS1_POISON, MOVE_ICE_PUNCH)},
        {LM(SNORLAX, 1, 36, 100, 0, MOVE_RECOVER)}}, BATTLE_APP_VERSION_FIXED_POINT, 0},
    [27] = {BATTLE_FORMAT_DOUBLE, 2, FALSE, {  // spread Rock Slide; Brine at half HP with Flare Boost
        {LM(GOLEM, 0, 34, 100, 0, MOVE_ROCK_SLIDE), LM(DRIFBLIM, 2, 34, 100, STATUS1_BURN, MOVE_BRINE)},
        {LM(SNORLAX, 0, 34, 100, 0, MOVE_RECOVER), LM(SNORLAX, 0, 34, 45, 0, MOVE_RECOVER)}},
        BATTLE_APP_VERSION_FIXED_POINT, 0},
    [28] = {BATTLE_FORMAT_TRIPLE, 3, FALSE, {  // Defeatist and Thick Fat (x0.25), Toxic Boost, Technician
        {LM(ARCHEOPS, 0, 34, 45, 0, MOVE_FIRE_PUNCH), LM(ZANGOOSE, 2, 34, 100, STATUS1_POISON, MOVE_ICE_PUNCH),
         LM(SCIZOR, 1, 34, 100, 0, MOVE_DOUBLE_KICK)},
        {LM(SNORLAX, 1, 34, 100, 0, MOVE_RECOVER), LM(SNORLAX, 0, 34, 100, 0, MOVE_RECOVER),
         LM(SNORLAX, 0, 34, 100, 0, MOVE_RECOVER)}}, BATTLE_APP_VERSION_FIXED_POINT, 0},
    [29] = {BATTLE_FORMAT_ROTATION, 3, FALSE, {  // Earthquake on Dig (final x2), Guts and Thick Fat
        {LM(GOLEM, 0, 34, 100, 0, MOVE_EARTHQUAKE), LM(MACHAMP, 0, 34, 100, STATUS1_POISON, MOVE_ICE_PUNCH),
         LM(ZANGOOSE, 2, 34, 100, STATUS1_POISON, MOVE_ICE_PUNCH)},
        {LM(DUGTRIO, 0, 34, 100, 0, MOVE_DIG), LM(SNORLAX, 1, 34, 100, 0, MOVE_RECOVER),
         LM(SNORLAX, 0, 34, 100, 0, MOVE_RECOVER)}}, BATTLE_APP_VERSION_FIXED_POINT, 0},
    // V15 (docs/weather.md): weather, strict abilities and moves.
    [30] = {BATTLE_FORMAT_SINGLE, 2, TRUE, {  // Drizzle (slower) over Drought; Swift Swim; Hurricane, Solar Beam
        {LM(PELIPPER, 1, 40, 100, 0, MOVE_SURF, MOVE_HURRICANE), LM(KINGDRA, 0, 40, 100, 0, MOVE_SURF, MOVE_RAIN_DANCE)},
        {LM(NINETALES, 2, 40, 100, 0, MOVE_FLAMETHROWER, MOVE_SOLAR_BEAM, MOVE_SUNNY_DAY),
         LM(VENUSAUR, 2, 40, 100, 0, MOVE_SOLAR_BEAM, MOVE_SYNTHESIS)}},
        BATTLE_APP_VERSION_WEATHER, 0},
    [31] = {BATTLE_FORMAT_DOUBLE, 3, TRUE, {  // Sand Stream, Sand Force, Sand Veil; Cloud Nine; Weather Ball
        {LM(TYRANITAR, 0, 40, 100, 0, MOVE_ROCK_SLIDE, MOVE_WEATHER_BALL), LM(EXCADRILL, 1, 40, 100, 0, MOVE_ROCK_SLIDE),
         LM(GARCHOMP, 0, 40, 100, 0, MOVE_EARTHQUAKE)},
        {LM(GOLDUCK, 1, 40, 100, 0, MOVE_SURF, MOVE_RAIN_DANCE), LM(PELIPPER, 1, 40, 100, 0, MOVE_WEATHER_BALL),
         LM(LUDICOLO, 1, 40, 100, 0, MOVE_SURF)}},
        BATTLE_APP_VERSION_WEATHER, 0},
    [32] = {BATTLE_FORMAT_TRIPLE, 3, TRUE, {  // Snow Warning, Ice Body, Snow Cloak, Blizzard; Hail; Overcoat
        {LM(ABOMASNOW, 0, 40, 100, 0, MOVE_BLIZZARD), LM(GLALIE, 1, 40, 60, 0, MOVE_ICE_BEAM, MOVE_HAIL),
         LM(MAMOSWINE, 1, 40, 100, 0, MOVE_BODY_SLAM)},
        {LM(CLOYSTER, 2, 40, 100, 0, MOVE_ICE_BEAM), LM(CHARIZARD, 0, 40, 100, 0, MOVE_FLAMETHROWER, MOVE_SUNNY_DAY),
         LM(SNORLAX, 0, 40, 100, 0, MOVE_BODY_SLAM)}},
        BATTLE_APP_VERSION_WEATHER, 0},
    [33] = {BATTLE_FORMAT_ROTATION, 3, TRUE, {  // sun: Chlorophyll, Solar Power, Dry Skin, Moonlight, no-charge Solar Beam
        {LM(NINETALES, 2, 40, 100, 0, MOVE_WEATHER_BALL, MOVE_MOONLIGHT), LM(VENUSAUR, 2, 40, 100, 0, MOVE_SOLAR_BEAM),
         LM(CHARIZARD, 2, 40, 100, 0, MOVE_FLAMETHROWER)},
        {LM(TOXICROAK, 1, 40, 100, 0, MOVE_POISON_JAB), LM(LUDICOLO, 1, 40, 100, 0, MOVE_RAIN_DANCE, MOVE_SURF),
         LM(TORKOAL, 1, 40, 100, 0, MOVE_FLAMETHROWER)}},
        BATTLE_APP_VERSION_WEATHER, 0},
    [34] = {BATTLE_FORMAT_SINGLE, 1, TRUE, {  // strict rules: primal weather (Desolate Land) is not simulated
        {LM(PELIPPER, 1, 40, 100, 0, MOVE_SURF)},
        {LM(GROUDON_PRIMAL, 0, 40, 100, 0, MOVE_EARTHQUAKE)}},
        BATTLE_APP_VERSION_WEATHER, 0},
    [35] = {BATTLE_FORMAT_TRIPLE, 3, TRUE, {  // L32 with the Gen 5 weather rules: Snow Warning makes hail, no end
        {LM(ABOMASNOW, 0, 40, 100, 0, MOVE_BLIZZARD), LM(GLALIE, 1, 40, 60, 0, MOVE_ICE_BEAM, MOVE_HAIL),
         LM(MAMOSWINE, 1, 40, 100, 0, MOVE_BODY_SLAM)},
        {LM(CLOYSTER, 2, 40, 100, 0, MOVE_ICE_BEAM), LM(CHARIZARD, 0, 40, 100, 0, MOVE_FLAMETHROWER, MOVE_SUNNY_DAY),
         LM(SNORLAX, 0, 40, 100, 0, MOVE_BODY_SLAM)}},
        BATTLE_APP_VERSION_WEATHER, 32, BWEATHER_NONE, 0, TRUE},
    [36] = {BATTLE_FORMAT_DOUBLE, 2, TRUE, {  // battle-start rain (no end) from the rules; Swift Swim; Thunder
        {LM(KINGDRA, 0, 40, 100, 0, MOVE_SURF, MOVE_THUNDER), LM(LUDICOLO, 0, 40, 100, 0, MOVE_SURF)},
        {LM(TORKOAL, 1, 40, 100, 0, MOVE_FLAMETHROWER), LM(SNORLAX, 0, 40, 100, 0, MOVE_BODY_SLAM)}},
        BATTLE_APP_VERSION_WEATHER, 0, BWEATHER_RAIN, 0},
    // V16 (docs/terrain.md): terrain, strict abilities and moves.
    [37] = {BATTLE_FORMAT_SINGLE, 2, TRUE, {  // Electric: no sleep for grounded Koko; boost; Psychic Terrain replaces it
        {LM(TAPU_KOKO, 0, 40, 100, 0, MOVE_THUNDERBOLT, MOVE_QUICK_ATTACK),
         LM(RAICHU_ALOLA, 0, 40, 100, 0, MOVE_THUNDERBOLT, MOVE_QUICK_ATTACK)},
        {LM(BRONZONG, 0, 40, 100, 0, MOVE_HYPNOSIS, MOVE_PSYCHIC), LM(TAPU_LELE, 0, 40, 100, 0, MOVE_PSYCHIC, MOVE_HYPNOSIS)}},
        BATTLE_APP_VERSION_TERRAIN, 0},
    [38] = {BATTLE_FORMAT_DOUBLE, 3, TRUE, {  // Grassy: heal, Earthquake / Bulldoze x0.5, Grass Pelt, Levitate / Flying
        {LM(RILLABOOM, 2, 40, 60, 0, MOVE_EARTHQUAKE, MOVE_ENERGY_BALL), LM(GOGOAT, 2, 40, 70, 0, MOVE_BULLDOZE),
         LM(TAPU_BULU, 0, 40, 100, 0, MOVE_ENERGY_BALL)},
        {LM(FLYGON, 0, 40, 80, 0, MOVE_DRAGON_PULSE), LM(PIDGEOT, 0, 40, 80, 0, MOVE_QUICK_ATTACK),
         LM(SNORLAX, 1, 40, 100, 0, MOVE_BODY_SLAM)}},
        BATTLE_APP_VERSION_TERRAIN, 0},
    [39] = {BATTLE_FORMAT_TRIPLE, 3, TRUE, {  // Misty: no status or confusion when grounded; Dragon x0.5 on grounded
        {LM(TAPU_FINI, 0, 40, 100, 0, MOVE_SURF, MOVE_CONFUSE_RAY), LM(DRAGONITE, 0, 40, 100, 0, MOVE_DRAGON_CLAW),
         LM(GARCHOMP, 0, 40, 100, 0, MOVE_DRAGON_CLAW)},
        {LM(JOLTEON, 0, 40, 100, 0, MOVE_THUNDER_WAVE), LM(CROBAT, 0, 40, 100, 0, MOVE_TOXIC, MOVE_CONFUSE_RAY),
         LM(DRAGONITE, 0, 40, 100, 0, MOVE_DRAGON_CLAW)}},
        BATTLE_APP_VERSION_TERRAIN, 0},
    [40] = {BATTLE_FORMAT_ROTATION, 3, TRUE, {  // Psychic: foes' priority moves fail on the grounded front
        {LM(TAPU_LELE, 0, 40, 100, 0, MOVE_PSYCHIC), LM(INDEEDEE_M, 0, 40, 100, 0, MOVE_PSYCHIC),
         LM(PIDGEOT, 0, 40, 100, 0, MOVE_QUICK_ATTACK)},
        {LM(RATICATE, 1, 40, 100, 0, MOVE_QUICK_ATTACK), LM(AZUMARILL, 0, 40, 100, 0, MOVE_AQUA_JET),
         LM(PIDGEOT, 2, 40, 100, 0, MOVE_QUICK_ATTACK)}},
        BATTLE_APP_VERSION_TERRAIN, 0},
    [41] = {BATTLE_FORMAT_DOUBLE, 3, TRUE, {  // L38 with the Gen 7 terrain boost (x1.5), same seed
        {LM(RILLABOOM, 2, 40, 60, 0, MOVE_EARTHQUAKE, MOVE_ENERGY_BALL), LM(GOGOAT, 2, 40, 70, 0, MOVE_BULLDOZE),
         LM(TAPU_BULU, 0, 40, 100, 0, MOVE_ENERGY_BALL)},
        {LM(FLYGON, 0, 40, 80, 0, MOVE_DRAGON_PULSE), LM(PIDGEOT, 0, 40, 80, 0, MOVE_QUICK_ATTACK),
         LM(SNORLAX, 1, 40, 100, 0, MOVE_BODY_SLAM)}},
        BATTLE_APP_VERSION_TERRAIN, 38, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, TRUE},
    [42] = {BATTLE_FORMAT_SINGLE, 1, TRUE, {  // strict rules: Rising Voltage (terrain-dependent power) is not simulated
        {LM(TAPU_KOKO, 0, 40, 100, 0, MOVE_RISING_VOLTAGE)},
        {LM(SNORLAX, 1, 40, 100, 0, MOVE_BODY_SLAM)}},
        BATTLE_APP_VERSION_TERRAIN, 0},
    // V17 (docs/items.md): held items, strict abilities and moves.
    [43] = {BATTLE_FORMAT_SINGLE, 2, TRUE, {  // Muscle Band (truncated x1.1), Charcoal, Drizzle with Damp Rock (8)
        {LMI(MUSCLE_BAND, MACHAMP, 0, 40, 100, 0, MOVE_BODY_SLAM), LMI(DAMP_ROCK, PELIPPER, 1, 40, 100, 0, MOVE_SURF, MOVE_RAIN_DANCE)},
        {LMI(CHARCOAL, CHARIZARD, 0, 40, 100, 0, MOVE_FLAMETHROWER), LMI(AMULET_COIN, SNORLAX, 1, 40, 100, 0, MOVE_BODY_SLAM)}},
        BATTLE_APP_VERSION_ITEMS, 0},
    [44] = {BATTLE_FORMAT_DOUBLE, 3, TRUE, {  // Terrain Extender on Grassy Surge, Miracle Seed, Wise Glasses, type items
        {LMI(TERRAIN_EXTENDER, RILLABOOM, 2, 40, 100, 0, MOVE_ENERGY_BALL, MOVE_EARTHQUAKE),
         LMI(MIRACLE_SEED, TAPU_BULU, 0, 40, 100, 0, MOVE_ENERGY_BALL), LMI(WISE_GLASSES, GOGOAT, 2, 40, 100, 0, MOVE_ENERGY_BALL)},
        {LMI(MAGNET, TAPU_KOKO, 0, 40, 100, 0, MOVE_THUNDERBOLT), LMI(DRAGON_FANG, FLYGON, 0, 40, 100, 0, MOVE_DRAGON_PULSE),
         LMI(SILK_SCARF, SNORLAX, 1, 40, 100, 0, MOVE_BODY_SLAM)}},
        BATTLE_APP_VERSION_ITEMS, 0},
    [45] = {BATTLE_FORMAT_TRIPLE, 3, TRUE, {  // Drought with Heat Rock, Mystic Water, Sea Incense, Damp Rock Rain Dance
        {LMI(HEAT_ROCK, NINETALES, 2, 40, 100, 0, MOVE_FLAMETHROWER, MOVE_SUNNY_DAY),
         LMI(MYSTIC_WATER, KINGDRA, 0, 40, 100, 0, MOVE_SURF), LMI(WISE_GLASSES, VENUSAUR, 2, 40, 100, 0, MOVE_SOLAR_BEAM)},
        {LMI(SEA_INCENSE, GOLDUCK, 1, 40, 100, 0, MOVE_SURF), LMI(DAMP_ROCK, PELIPPER, 0, 40, 100, 0, MOVE_HURRICANE, MOVE_RAIN_DANCE),
         LMI(SILK_SCARF, SNORLAX, 0, 40, 100, 0, MOVE_BODY_SLAM)}},
        BATTLE_APP_VERSION_ITEMS, 0},
    [46] = {BATTLE_FORMAT_ROTATION, 3, TRUE, {  // Sand Stream with Smooth Rock, Snow Warning with Icy Rock, type items
        {LMI(SMOOTH_ROCK, TYRANITAR, 0, 40, 100, 0, MOVE_ROCK_SLIDE), LMI(SOFT_SAND, GARCHOMP, 0, 40, 100, 0, MOVE_EARTHQUAKE),
         LMI(MUSCLE_BAND, EXCADRILL, 1, 40, 100, 0, MOVE_ROCK_SLIDE)},
        {LMI(ICY_ROCK, ABOMASNOW, 0, 40, 100, 0, MOVE_BLIZZARD), LMI(NEVER_MELT_ICE, GLALIE, 1, 40, 100, 0, MOVE_ICE_BEAM),
         LMI(HARD_STONE, MAMOSWINE, 1, 40, 100, 0, MOVE_BODY_SLAM)}},
        BATTLE_APP_VERSION_ITEMS, 0},
    [47] = {BATTLE_FORMAT_SINGLE, 2, TRUE, {  // L43 with Leftovers (not simulated): every item off, same seed
        {LMI(MUSCLE_BAND, MACHAMP, 0, 40, 100, 0, MOVE_BODY_SLAM), LMI(DAMP_ROCK, PELIPPER, 1, 40, 100, 0, MOVE_SURF, MOVE_RAIN_DANCE)},
        {LMI(CHARCOAL, CHARIZARD, 0, 40, 100, 0, MOVE_FLAMETHROWER), LMI(LEFTOVERS, SNORLAX, 1, 40, 100, 0, MOVE_BODY_SLAM)}},
        BATTLE_APP_VERSION_ITEMS, 43},
    [48] = {BATTLE_FORMAT_SINGLE, 2, TRUE, {  // L47 under strict item rules: refused on the GBA
        {LMI(MUSCLE_BAND, MACHAMP, 0, 40, 100, 0, MOVE_BODY_SLAM), LMI(DAMP_ROCK, PELIPPER, 1, 40, 100, 0, MOVE_SURF, MOVE_RAIN_DANCE)},
        {LMI(CHARCOAL, CHARIZARD, 0, 40, 100, 0, MOVE_FLAMETHROWER), LMI(LEFTOVERS, SNORLAX, 1, 40, 100, 0, MOVE_BODY_SLAM)}},
        BATTLE_APP_VERSION_ITEMS, 43, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [49] = {BATTLE_FORMAT_SINGLE, 2, TRUE, {  // L43 with the Gen 3 type item boost (x1.1), same seed
        {LMI(MUSCLE_BAND, MACHAMP, 0, 40, 100, 0, MOVE_BODY_SLAM), LMI(DAMP_ROCK, PELIPPER, 1, 40, 100, 0, MOVE_SURF, MOVE_RAIN_DANCE)},
        {LMI(CHARCOAL, CHARIZARD, 0, 40, 100, 0, MOVE_FLAMETHROWER), LMI(AMULET_COIN, SNORLAX, 1, 40, 100, 0, MOVE_BODY_SLAM)}},
        BATTLE_APP_VERSION_ITEMS, 43, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, FALSE, TRUE},
    [50] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // Klutz (not simulated) holding Muscle Band: every item off
        {LMI(MUSCLE_BAND, LOPUNNY, 1, 40, 100, 0, MOVE_BODY_SLAM)},
        {LMI(CHARCOAL, CHARIZARD, 0, 40, 100, 0, MOVE_FLAMETHROWER)}},
        BATTLE_APP_VERSION_ITEMS, 0},
    // V18 (docs/items.md): end-of-turn Leftovers and Black Sludge.
    [51] = {BATTLE_FORMAT_SINGLE, 2, TRUE, {  // sandstorm then Leftovers; Black Sludge heals Poison, hurts others
        {LMI(LEFTOVERS, SNORLAX, 0, 40, 70, 0, MOVE_BODY_SLAM), LMI(BLACK_SLUDGE, TENTACRUEL, 0, 40, 50, 0, MOVE_SLUDGE_BOMB, MOVE_SURF)},
        {LMI(BLACK_SLUDGE, TYRANITAR, 0, 40, 100, 0, MOVE_ROCK_SLIDE), LMI(BLACK_SLUDGE, TOXICROAK, 1, 40, 60, 0, MOVE_SLUDGE_BOMB)}},
        BATTLE_APP_VERSION_END_TURN_ITEMS, 0},
    [52] = {BATTLE_FORMAT_DOUBLE, 3, TRUE, {  // Grassy Surge: terrain heal then the item, Pokemon by Pokemon; a Black Sludge faint
        {LMI(LEFTOVERS, RILLABOOM, 2, 40, 60, 0, MOVE_SWORDS_DANCE), LMI(BLACK_SLUDGE, AERODACTYL, 0, 40, 10, 0, MOVE_SWORDS_DANCE),
         LMI(BLACK_SLUDGE, VENUSAUR, 0, 40, 50, 0, MOVE_SWORDS_DANCE)},
        {LMI(LEFTOVERS, TOXICROAK, 1, 40, 70, STATUS1_BURN, MOVE_BULK_UP),
         LMI(BLACK_SLUDGE, NIDOKING, 0, 40, 80, 0, MOVE_CALM_MIND), LMI(LEFTOVERS, CROBAT, 0, 40, 60, 0, MOVE_BULK_UP)}},
        BATTLE_APP_VERSION_END_TURN_ITEMS, 0},
    [53] = {BATTLE_FORMAT_TRIPLE, 3, TRUE, {  // six holders in speed order, with sandstorm, poison and burn
        {LMI(LEFTOVERS, SNORLAX, 1, 40, 50, STATUS1_POISON, MOVE_BODY_SLAM), LMI(LEFTOVERS, PELIPPER, 0, 40, 60, STATUS1_BURN, MOVE_SURF),
         LMI(BLACK_SLUDGE, NIDOKING, 0, 40, 70, 0, MOVE_SLUDGE_BOMB)},
        {LMI(LEFTOVERS, TYRANITAR, 0, 40, 80, 0, MOVE_ROCK_SLIDE), LMI(BLACK_SLUDGE, CROBAT, 0, 40, 50, 0, MOVE_WING_ATTACK),
         LMI(BLACK_SLUDGE, LUDICOLO, 0, 40, 100, 0, MOVE_SURF)}},
        BATTLE_APP_VERSION_END_TURN_ITEMS, 0},
    [54] = {BATTLE_FORMAT_ROTATION, 3, TRUE, {  // only the front Pokemon; Shed Skin, Rain Dish (Drizzle) and Leftovers
        {LMI(AMULET_COIN, SNORLAX, 1, 40, 100, 0, MOVE_BODY_SLAM), LMI(BLACK_SLUDGE, TENTACRUEL, 0, 40, 60, 0, MOVE_SURF),
         LMI(LEFTOVERS, DRAGONAIR, 0, 40, 60, STATUS1_POISON, MOVE_BODY_SLAM)},
        {LMI(LEFTOVERS, LUDICOLO, 1, 40, 70, 0, MOVE_SURF), LMI(BLACK_SLUDGE, PELIPPER, 1, 40, 100, 0, MOVE_SURF),
         LMI(BLACK_SLUDGE, TOXICROAK, 1, 40, 50, 0, MOVE_SLUDGE_BOMB)}},
        BATTLE_APP_VERSION_END_TURN_ITEMS, 0},
    [55] = {BATTLE_FORMAT_SINGLE, 2, TRUE, {  // L51 with Life Orb (not simulated): every item off, same seed
        {LMI(LEFTOVERS, SNORLAX, 0, 40, 70, 0, MOVE_BODY_SLAM), LMI(BLACK_SLUDGE, TENTACRUEL, 0, 40, 50, 0, MOVE_SLUDGE_BOMB, MOVE_SURF)},
        {LMI(LIFE_ORB, TYRANITAR, 0, 40, 100, 0, MOVE_ROCK_SLIDE), LMI(BLACK_SLUDGE, TOXICROAK, 1, 40, 60, 0, MOVE_SLUDGE_BOMB)}},
        BATTLE_APP_VERSION_END_TURN_ITEMS, 51},
    [56] = {BATTLE_FORMAT_SINGLE, 2, TRUE, {  // L55 under strict item rules: refused on the GBA
        {LMI(LEFTOVERS, SNORLAX, 0, 40, 70, 0, MOVE_BODY_SLAM), LMI(BLACK_SLUDGE, TENTACRUEL, 0, 40, 50, 0, MOVE_SLUDGE_BOMB, MOVE_SURF)},
        {LMI(LIFE_ORB, TYRANITAR, 0, 40, 100, 0, MOVE_ROCK_SLIDE), LMI(BLACK_SLUDGE, TOXICROAK, 1, 40, 60, 0, MOVE_SLUDGE_BOMB)}},
        BATTLE_APP_VERSION_END_TURN_ITEMS, 51, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [57] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // Magic Guard (not simulated) holding Black Sludge: every item off
        {LMI(BLACK_SLUDGE, CLEFABLE, 1, 40, 100, 0, MOVE_BODY_SLAM)},
        {LMI(LEFTOVERS, SNORLAX, 1, 40, 70, 0, MOVE_BODY_SLAM)}},
        BATTLE_APP_VERSION_END_TURN_ITEMS, 0},
    // M4-B1a+ (docs/items.md 11): audited Z-Crystals and Mega Stones held with
    // no effect (no gimmicks); Leftovers and Black Sludge beside them as in L51-L54.
    [58] = {BATTLE_FORMAT_SINGLE, 2, TRUE, {  // Snorlium Z, Venusaurite; sandstorm, Leftovers, Black Sludge
        {LMI(SNORLIUM_Z, SNORLAX, 0, 40, 70, 0, MOVE_BODY_SLAM), LMI(VENUSAURITE, VENUSAUR, 0, 40, 60, 0, MOVE_SLUDGE_BOMB)},
        {LMI(LEFTOVERS, TYRANITAR, 0, 40, 70, 0, MOVE_ROCK_SLIDE), LMI(BLACK_SLUDGE, TOXICROAK, 1, 40, 60, 0, MOVE_SLUDGE_BOMB)}},
        BATTLE_APP_VERSION_END_TURN_ITEMS, 0},
    [59] = {BATTLE_FORMAT_DOUBLE, 3, TRUE, {  // Mega Stones of both sides and Z-Crystals beside Leftovers / Black Sludge
        {LMI(CHARIZARDITE_Y, CHARIZARD, 0, 40, 100, 0, MOVE_FLAMETHROWER), LMI(LEFTOVERS, SNORLAX, 0, 40, 60, 0, MOVE_BODY_SLAM),
         LMI(AMPHAROSITE, AMPHAROS, 0, 40, 100, 0, MOVE_THUNDERBOLT)},
        {LMI(GYARADOSITE, GYARADOS, 0, 40, 100, 0, MOVE_SURF), LMI(BLACK_SLUDGE, VENUSAUR, 0, 40, 60, 0, MOVE_SLUDGE_BOMB),
         LMI(STEELIUM_Z, SCIZOR, 1, 40, 100, 0, MOVE_WING_ATTACK)}},
        BATTLE_APP_VERSION_END_TURN_ITEMS, 0},
    [60] = {BATTLE_FORMAT_TRIPLE, 3, TRUE, {  // six holders: three Z-Crystals, two Mega Stones, Black Sludge; sandstorm
        {LMI(NORMALIUM_Z, SNORLAX, 0, 40, 60, 0, MOVE_BODY_SLAM), LMI(DARKINIUM_Z, TYRANITAR, 0, 40, 100, 0, MOVE_ROCK_SLIDE),
         LMI(AMPHAROSITE, AMPHAROS, 0, 40, 100, 0, MOVE_THUNDERBOLT)},
        {LMI(SWAMPERTITE, SWAMPERT, 0, 40, 100, 0, MOVE_SURF), LMI(FLYINIUM_Z, CROBAT, 0, 40, 100, 0, MOVE_WING_ATTACK),
         LMI(BLACK_SLUDGE, NIDOKING, 0, 40, 60, 0, MOVE_SLUDGE_BOMB)}},
        BATTLE_APP_VERSION_END_TURN_ITEMS, 0},
    [61] = {BATTLE_FORMAT_ROTATION, 3, TRUE, {  // Rotation: Firium Z, Venusaurite, Leftovers / Blastoisinite, Waterium Z, Black Sludge
        {LMI(FIRIUM_Z, CHARIZARD, 0, 40, 100, 0, MOVE_FLAMETHROWER), LMI(VENUSAURITE, VENUSAUR, 0, 40, 100, 0, MOVE_SLUDGE_BOMB),
         LMI(LEFTOVERS, SNORLAX, 0, 40, 60, 0, MOVE_BODY_SLAM)},
        {LMI(BLASTOISINITE, BLASTOISE, 0, 40, 100, 0, MOVE_SURF), LMI(WATERIUM_Z, GYARADOS, 0, 40, 100, 0, MOVE_SURF),
         LMI(BLACK_SLUDGE, TENTACRUEL, 0, 40, 60, 0, MOVE_SLUDGE_BOMB)}},
        BATTLE_APP_VERSION_END_TURN_ITEMS, 0},
    [62] = {BATTLE_FORMAT_SINGLE, 2, TRUE, {  // L58 with Life Orb (not simulated): every item off, same seed
        {LMI(SNORLIUM_Z, SNORLAX, 0, 40, 70, 0, MOVE_BODY_SLAM), LMI(VENUSAURITE, VENUSAUR, 0, 40, 60, 0, MOVE_SLUDGE_BOMB)},
        {LMI(LIFE_ORB, TYRANITAR, 0, 40, 70, 0, MOVE_ROCK_SLIDE), LMI(BLACK_SLUDGE, TOXICROAK, 1, 40, 60, 0, MOVE_SLUDGE_BOMB)}},
        BATTLE_APP_VERSION_END_TURN_ITEMS, 58},
    [63] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // Ultranecrozium Z under strict item rules: refused on the GBA
        {LMI(ULTRANECROZIUM_Z, NECROZMA_DUSK_MANE, 0, 40, 100, 0, MOVE_IRON_HEAD)},
        {LMI(LEFTOVERS, SNORLAX, 0, 40, 70, 0, MOVE_BODY_SLAM)}},
        BATTLE_APP_VERSION_END_TURN_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [64] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // the Red Orb (Primal Reversion by itself) beside a Z-Crystal: every item off
        {LMI(RED_ORB, GROUDON, 0, 40, 100, 0, MOVE_EARTHQUAKE)},
        {LMI(SNORLIUM_Z, SNORLAX, 0, 40, 100, 0, MOVE_BODY_SLAM)}},
        BATTLE_APP_VERSION_END_TURN_ITEMS, 0},
    // M4-B1b, V19 (docs/items.md 12): consumable items, used up when they act.
    [65] = {BATTLE_FORMAT_SINGLE, 2, TRUE, {  // Sitrus after a hit, Lum against Thunder Wave, Focus Sash (sand)
        {LMI(LUM_BERRY, SNORLAX, 0, 40, 100, 0, MOVE_BODY_SLAM), LMI(SITRUS_BERRY, RAICHU, 0, 40, 60, 0, MOVE_THUNDERBOLT)},
        {LMI(SITRUS_BERRY, JOLTEON, 0, 40, 100, 0, MOVE_THUNDER_WAVE), LMI(FOCUS_SASH, TYRANITAR, 0, 8, 100, 0, MOVE_ROCK_SLIDE)}},
        BATTLE_APP_VERSION_CONSUMABLE_ITEMS, 0},
    [66] = {BATTLE_FORMAT_DOUBLE, 3, TRUE, {  // a spread hit, then Focus Sash; Chesto against Hypnosis, Pecha against Toxic
        {LMI(ORAN_BERRY, TYRANITAR, 0, 40, 70, 0, MOVE_ROCK_SLIDE), LMI(CHESTO_BERRY, SNORLAX, 0, 40, 100, 0, MOVE_BODY_SLAM),
         LMI(PECHA_BERRY, MACHAMP, 0, 40, 100, 0, MOVE_CROSS_CHOP)},
        {LMI(SITRUS_BERRY, HYPNO, 2, 40, 60, 0, MOVE_HYPNOSIS), LMI(FOCUS_SASH, ARBOK, 0, 15, 100, 0, MOVE_TOXIC),
         LMI(LUM_BERRY, NIDOKING, 0, 40, 100, 0, MOVE_SLUDGE_BOMB)}},
        BATTLE_APP_VERSION_CONSUMABLE_ITEMS, 0},
    [67] = {BATTLE_FORMAT_TRIPLE, 3, TRUE, {  // status berries against paralysis, burn and confusion
        {LMI(RAWST_BERRY, SNORLAX, 0, 40, 100, 0, MOVE_BODY_SLAM), LMI(CHERI_BERRY, RAICHU, 0, 40, 100, 0, MOVE_THUNDERBOLT),
         LMI(PERSIM_BERRY, MACHAMP, 0, 40, 100, 0, MOVE_CROSS_CHOP)},
        {LMI(SITRUS_BERRY, JOLTEON, 0, 40, 60, 0, MOVE_THUNDER_WAVE), LMI(ORAN_BERRY, RAPIDASH, 1, 40, 70, 0, MOVE_WILL_O_WISP),
         LMI(LUM_BERRY, HYPNO, 2, 40, 100, 0, MOVE_CONFUSE_RAY)}},
        BATTLE_APP_VERSION_CONSUMABLE_ITEMS, 0},
    [68] = {BATTLE_FORMAT_ROTATION, 3, TRUE, {  // only the front: Sitrus, Lum, Chesto, Persim across rotations
        {LMI(SITRUS_BERRY, SNORLAX, 0, 40, 55, 0, MOVE_BODY_SLAM), LMI(LUM_BERRY, RAICHU, 0, 40, 100, 0, MOVE_THUNDERBOLT),
         LMI(FOCUS_SASH, MACHAMP, 0, 15, 100, 0, MOVE_CROSS_CHOP)},
        {LMI(ORAN_BERRY, TYRANITAR, 0, 40, 60, 0, MOVE_ROCK_SLIDE), LMI(PERSIM_BERRY, JOLTEON, 0, 40, 100, 0, MOVE_THUNDER_WAVE),
         LMI(CHESTO_BERRY, HYPNO, 2, 40, 100, 0, MOVE_HYPNOSIS)}},
        BATTLE_APP_VERSION_CONSUMABLE_ITEMS, 0},
    [69] = {BATTLE_FORMAT_SINGLE, 2, TRUE, {  // L65 with Life Orb (not simulated): every item off, same seed
        {LMI(LUM_BERRY, SNORLAX, 0, 40, 100, 0, MOVE_BODY_SLAM), LMI(SITRUS_BERRY, RAICHU, 0, 40, 60, 0, MOVE_THUNDERBOLT)},
        {LMI(SITRUS_BERRY, JOLTEON, 0, 40, 100, 0, MOVE_THUNDER_WAVE), LMI(LIFE_ORB, TYRANITAR, 0, 8, 100, 0, MOVE_ROCK_SLIDE)}},
        BATTLE_APP_VERSION_CONSUMABLE_ITEMS, 65},
    [70] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // Cud Chew (not simulated) holding Sitrus Berry: every item off
        {LMI(SITRUS_BERRY, FARIGIRAF, 0, 40, 60, 0, MOVE_TACKLE)},
        {LMI(LUM_BERRY, SNORLAX, 0, 40, 100, 0, MOVE_BODY_SLAM)}},
        BATTLE_APP_VERSION_CONSUMABLE_ITEMS, 0},
    [71] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // Figy Berry (not simulated) under strict item rules: refused on the GBA
        {LMI(FIGY_BERRY, SNORLAX, 0, 40, 100, 0, MOVE_BODY_SLAM)},
        {LMI(SITRUS_BERRY, TYRANITAR, 0, 40, 100, 0, MOVE_ROCK_SLIDE)}},
        BATTLE_APP_VERSION_CONSUMABLE_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    // ACT-002 (M4-B1b repair, docs/battle-reference): a turn lost to recharging
    // ends with the move end's item checks.
    [72] = {BATTLE_FORMAT_SINGLE, 1, TRUE, {  // Solar Power leaves Sitrus due; it acts after the recharge, before the foe
        {LMI(SITRUS_BERRY, CHARIZARD, 2, 40, 60, 0, MOVE_HYPER_BEAM)},
        {LMI(NONE, SNORLAX, 0, 40, 100, 0, MOVE_SUNNY_DAY)}},
        BATTLE_APP_VERSION_CONSUMABLE_ITEMS, 0, BWEATHER_SUN, 0},
    // M4-B1c-0c, V20 (docs/items.md 15): Life Orb on the GBA -> GC path, from
    // their own debug list (GC V20 Lab...; the list above is full). Each foe
    // that should not act only raises its Attack.
    [73] = {BATTLE_FORMAT_SINGLE, 2, TRUE, {  // a hit, a two-hit move, a status move, a drain
        {LMI(LIFE_ORB, SNORLAX, 1, 50, 100, 0, MOVE_BODY_SLAM, MOVE_DOUBLE_HIT, MOVE_SWORDS_DANCE, MOVE_GIGA_DRAIN),
         LMI(NONE, CHANSEY, 1, 50, 100, 0, MOVE_BODY_SLAM)},
        {LMI(NONE, BLISSEY, 1, 50, 100, 0, MOVE_SWORDS_DANCE), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE)}},
        BATTLE_APP_VERSION_MOVE_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [74] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // a Ghost that protects (and Substitute): protected hits, a miss
        {LMI(LIFE_ORB, MACHAMP, 0, 50, 100, 0, MOVE_BODY_SLAM, MOVE_SHADOW_BALL, MOVE_ZAP_CANNON, MOVE_BULK_UP)},
        {LMI(NONE, MISDREAVUS, 0, 70, 100, 0, MOVE_SUBSTITUTE, MOVE_PROTECT)}},
        BATTLE_APP_VERSION_MOVE_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [75] = {BATTLE_FORMAT_DOUBLE, 3, TRUE, {  // a spread hit: a Sitrus target, a foe that faints, Leftovers beside
        {LMI(LIFE_ORB, AERODACTYL, 0, 50, 100, 0, MOVE_ROCK_SLIDE), LMI(LEFTOVERS, SNORLAX, 1, 50, 80, 0, MOVE_BODY_SLAM),
         LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_BODY_SLAM)},
        {LMI(SITRUS_BERRY, SNORLAX, 0, 50, 60, 0, MOVE_SWORDS_DANCE), LMI(NONE, CHANSEY, 1, 50, 3, 0, MOVE_SWORDS_DANCE),
         LMI(NONE, BLISSEY, 1, 50, 100, 0, MOVE_SWORDS_DANCE)}},
        BATTLE_APP_VERSION_MOVE_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [76] = {BATTLE_FORMAT_TRIPLE, 3, TRUE, {  // Rock Slide from the left, Earthquake from the centre (allies too), a foe's Life Orb
        {LMI(LIFE_ORB, AERODACTYL, 0, 50, 100, 0, MOVE_ROCK_SLIDE), LMI(LIFE_ORB, RHYDON, 1, 50, 100, 0, MOVE_EARTHQUAKE),
         LMI(NONE, SNORLAX, 1, 50, 100, 0, MOVE_BODY_SLAM)},
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE), LMI(NONE, CHANSEY, 1, 50, 5, 0, MOVE_SWORDS_DANCE),
         LMI(LIFE_ORB, MACHAMP, 0, 50, 100, 0, MOVE_CROSS_CHOP)}},
        BATTLE_APP_VERSION_MOVE_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [77] = {BATTLE_FORMAT_ROTATION, 3, TRUE, {  // two holders on each side; only the one that acts loses HP
        {LMI(LIFE_ORB, SNORLAX, 1, 50, 100, 0, MOVE_BODY_SLAM), LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_CROSS_CHOP),
         LMI(LIFE_ORB, AERODACTYL, 0, 50, 100, 0, MOVE_ROCK_SLIDE)},
        {LMI(LIFE_ORB, RHYDON, 1, 50, 100, 0, MOVE_ROCK_SLIDE), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_BODY_SLAM),
         LMI(LIFE_ORB, BLISSEY, 1, 50, 100, 0, MOVE_SWORDS_DANCE)}},
        BATTLE_APP_VERSION_MOVE_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [78] = {BATTLE_FORMAT_SINGLE, 2, TRUE, {  // recoil + Moxie on a KO, Hyper Beam and its recharge, U-turn
        {LMI(LIFE_ORB, SALAMENCE, 2, 50, 100, 0, MOVE_DOUBLE_EDGE, MOVE_HYPER_BEAM, MOVE_U_TURN, MOVE_DRAGON_CLAW),
         LMI(NONE, SNORLAX, 1, 50, 100, 0, MOVE_BODY_SLAM)},
        {LMI(NONE, SNORLAX, 0, 50, 0, 0, MOVE_SWORDS_DANCE), LMI(NONE, BLISSEY, 1, 50, 100, 0, MOVE_SWORDS_DANCE)}},
        BATTLE_APP_VERSION_MOVE_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [79] = {BATTLE_FORMAT_SINGLE, 2, TRUE, {  // the holder faints to its own Life Orb, then a replacement
        {LMI(LIFE_ORB, SNORLAX, 1, 50, 5, 0, MOVE_BODY_SLAM), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_BODY_SLAM)},
        {LMI(NONE, BLISSEY, 1, 50, 100, 0, MOVE_SWORDS_DANCE), LMI(NONE, CHANSEY, 1, 50, 100, 0, MOVE_SWORDS_DANCE)}},
        BATTLE_APP_VERSION_MOVE_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [80] = {BATTLE_FORMAT_SINGLE, 1, TRUE, {  // the last foe faints, then the holder to its Life Orb: a draw on the GC
        {LMI(LIFE_ORB, SNORLAX, 1, 50, 5, 0, MOVE_BODY_SLAM)},
        {LMI(NONE, SNORLAX, 0, 50, 0, 0, MOVE_SWORDS_DANCE)}},
        BATTLE_APP_VERSION_MOVE_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [81] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // Sheer Force and Magic Guard holders (not simulated): every item off
        {LMI(LIFE_ORB, NIDOKING, 2, 50, 100, 0, MOVE_BODY_SLAM)},
        {LMI(LIFE_ORB, CLEFABLE, 1, 50, 100, 0, MOVE_BODY_SLAM)}},
        BATTLE_APP_VERSION_MOVE_ITEMS, 0},
    [82] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // Klutz holding Life Orb under strict item rules: refused on the GBA
        {LMI(LIFE_ORB, LOPUNNY, 1, 50, 100, 0, MOVE_BODY_SLAM)},
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE)}},
        BATTLE_APP_VERSION_MOVE_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [83] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // a Ghost behind Substitute only: a Normal move has no effect, then the substitute is hit
        {LMI(LIFE_ORB, MACHAMP, 0, 50, 100, 0, MOVE_BODY_SLAM, MOVE_SHADOW_BALL)},
        {LMI(NONE, MISDREAVUS, 0, 70, 100, 0, MOVE_SUBSTITUTE)}},
        BATTLE_APP_VERSION_MOVE_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    // M4-B1c-1c (docs/items.md section 20): Imposter beside Life Orb (V20,
    // V21) and Shell Bell on the GBA -> GC path, and the controls. Imposter is
    // not run by the GC (abilities non-strict: normalised); items as the
    // exporter decides (M4-B1c-1b-fix2): strict items refuse on the GBA,
    // otherwise every item is off. Foes that should not act raise their Attack.
    [84] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // V20 Imposter + Life Orb against Sheer Force: every item off
        {LMI(LIFE_ORB, DITTO, 2, 50, 100, 0, MOVE_FLAMETHROWER, MOVE_TACKLE)},
        {LMI(NONE, NIDOKING, 2, 50, 100, 0, MOVE_SWORDS_DANCE)}},
        BATTLE_APP_VERSION_MOVE_ITEMS, 0},
    [85] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // the same in V21
        {LMI(LIFE_ORB, DITTO, 2, 50, 100, 0, MOVE_FLAMETHROWER, MOVE_TACKLE)},
        {LMI(NONE, NIDOKING, 2, 50, 100, 0, MOVE_SWORDS_DANCE)}},
        BATTLE_APP_VERSION_AFTER_MOVE_HEAL, 0},
    [86] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // V20, strict items: refused on the GBA
        {LMI(LIFE_ORB, DITTO, 2, 50, 100, 0, MOVE_FLAMETHROWER, MOVE_TACKLE)},
        {LMI(NONE, NIDOKING, 2, 50, 100, 0, MOVE_SWORDS_DANCE)}},
        BATTLE_APP_VERSION_MOVE_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [87] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // V21, strict items: refused on the GBA
        {LMI(LIFE_ORB, DITTO, 2, 50, 100, 0, MOVE_FLAMETHROWER, MOVE_TACKLE)},
        {LMI(NONE, NIDOKING, 2, 50, 100, 0, MOVE_SWORDS_DANCE)}},
        BATTLE_APP_VERSION_AFTER_MOVE_HEAL, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [88] = {BATTLE_FORMAT_DOUBLE, 3, FALSE, {  // V21 Double: the Imposter holder in the player's reserve; Aerodactyl's Life Orb is off too
        {LMI(LIFE_ORB, AERODACTYL, 0, 50, 100, 0, MOVE_ROCK_SLIDE), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE),
         LMI(LIFE_ORB, DITTO, 2, 50, 100, 0, MOVE_TACKLE)},
        {LMI(NONE, BLISSEY, 1, 50, 100, 0, MOVE_SWORDS_DANCE), LMI(NONE, CHANSEY, 1, 50, 100, 0, MOVE_SWORDS_DANCE),
         LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE)}},
        BATTLE_APP_VERSION_AFTER_MOVE_HEAL, 0},
    [89] = {BATTLE_FORMAT_DOUBLE, 3, FALSE, {  // V20 Double, strict items: the holder in the opponent's reserve: refused
        {LMI(LIFE_ORB, AERODACTYL, 0, 50, 100, 0, MOVE_ROCK_SLIDE), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE),
         LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE)},
        {LMI(NONE, BLISSEY, 1, 50, 100, 0, MOVE_SWORDS_DANCE), LMI(NONE, CHANSEY, 1, 50, 100, 0, MOVE_SWORDS_DANCE),
         LMI(LIFE_ORB, DITTO, 2, 50, 100, 0, MOVE_TACKLE)}},
        BATTLE_APP_VERSION_MOVE_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [90] = {BATTLE_FORMAT_TRIPLE, 3, FALSE, {  // V21 Triple: the opponent's centre holds it; the foe Rhydon's Life Orb is off too
        {LMI(LIFE_ORB, AERODACTYL, 0, 50, 100, 0, MOVE_ROCK_SLIDE), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE),
         LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE)},
        {LMI(LIFE_ORB, RHYDON, 1, 50, 100, 0, MOVE_ROCK_SLIDE), LMI(LIFE_ORB, DITTO, 2, 50, 100, 0, MOVE_TACKLE),
         LMI(NONE, CHANSEY, 1, 50, 100, 0, MOVE_SWORDS_DANCE)}},
        BATTLE_APP_VERSION_AFTER_MOVE_HEAL, 0},
    [91] = {BATTLE_FORMAT_TRIPLE, 3, FALSE, {  // V21 Triple, strict items: the player's right holds it: refused
        {LMI(LIFE_ORB, AERODACTYL, 0, 50, 100, 0, MOVE_ROCK_SLIDE), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE),
         LMI(LIFE_ORB, DITTO, 2, 50, 100, 0, MOVE_TACKLE)},
        {LMI(NONE, BLISSEY, 1, 50, 100, 0, MOVE_SWORDS_DANCE), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE),
         LMI(NONE, CHANSEY, 1, 50, 100, 0, MOVE_SWORDS_DANCE)}},
        BATTLE_APP_VERSION_AFTER_MOVE_HEAL, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [92] = {BATTLE_FORMAT_ROTATION, 3, FALSE, {  // V21 Rotation: the player's third holds it; both fronts' Life Orbs are off too
        {LMI(LIFE_ORB, SNORLAX, 1, 50, 100, 0, MOVE_BODY_SLAM), LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_CROSS_CHOP),
         LMI(LIFE_ORB, DITTO, 2, 50, 100, 0, MOVE_TACKLE)},
        {LMI(LIFE_ORB, RHYDON, 1, 50, 100, 0, MOVE_ROCK_SLIDE), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_BODY_SLAM),
         LMI(NONE, BLISSEY, 1, 50, 100, 0, MOVE_SWORDS_DANCE)}},
        BATTLE_APP_VERSION_AFTER_MOVE_HEAL, 0},
    [93] = {BATTLE_FORMAT_ROTATION, 3, FALSE, {  // V20 Rotation, strict items: the opponent's second holds it: refused
        {LMI(LIFE_ORB, SNORLAX, 1, 50, 100, 0, MOVE_BODY_SLAM), LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_CROSS_CHOP),
         LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_BODY_SLAM)},
        {LMI(NONE, RHYDON, 1, 50, 100, 0, MOVE_ROCK_SLIDE), LMI(LIFE_ORB, DITTO, 2, 50, 100, 0, MOVE_TACKLE),
         LMI(NONE, BLISSEY, 1, 50, 100, 0, MOVE_SWORDS_DANCE)}},
        BATTLE_APP_VERSION_MOVE_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [94] = {BATTLE_FORMAT_TRIPLE, 3, FALSE, {  // V21, strict items accepted: Imposter with Leftovers, Sitrus, Focus Sash, nothing; Life Orb on Snorlax and Color Change
        {LMI(LEFTOVERS, DITTO, 2, 50, 50, 0, MOVE_SWORDS_DANCE), LMI(SITRUS_BERRY, DITTO, 2, 50, 40, 0, MOVE_SWORDS_DANCE),
         LMI(FOCUS_SASH, DITTO, 2, 50, 100, 0, MOVE_SWORDS_DANCE)},
        {LMI(NONE, DITTO, 2, 50, 100, 0, MOVE_SWORDS_DANCE), LMI(LIFE_ORB, SNORLAX, 1, 50, 100, 0, MOVE_BODY_SLAM),
         LMI(LIFE_ORB, KECLEON, 0, 50, 100, 0, MOVE_BODY_SLAM)}},
        BATTLE_APP_VERSION_AFTER_MOVE_HEAL, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [95] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // V21 Imposter + Shell Bell (the M4-B1c-1b-fix gate): every item off
        {LMI(SHELL_BELL, DITTO, 2, 50, 60, 0, MOVE_TACKLE)},
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE)}},
        BATTLE_APP_VERSION_AFTER_MOVE_HEAL, 0},
    [96] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // V21 Shell Bell, strict items accepted: Snorlax, and Magic Guard keeps its bell
        {LMI(SHELL_BELL, SNORLAX, 1, 50, 60, 0, MOVE_BODY_SLAM)},
        {LMI(SHELL_BELL, CLEFABLE, 1, 50, 60, 0, MOVE_BODY_SLAM)}},
        BATTLE_APP_VERSION_AFTER_MOVE_HEAL, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [97] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // V21 Magic Guard and Sheer Force holders of Life Orb (L81 in V21): every item off
        {LMI(LIFE_ORB, CLEFABLE, 1, 50, 100, 0, MOVE_BODY_SLAM)},
        {LMI(LIFE_ORB, NIDOKING, 2, 50, 100, 0, MOVE_BODY_SLAM)}},
        BATTLE_APP_VERSION_AFTER_MOVE_HEAL, 0},
    [98] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // V19 Imposter + Life Orb: Life Orb unsupported (every item off for the item), as before
        {LMI(LIFE_ORB, DITTO, 2, 50, 100, 0, MOVE_TACKLE)},
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE)}},
        BATTLE_APP_VERSION_CONSUMABLE_ITEMS, 0},
    // M4-B1c-2c (gba-gc-extension docs/rocky-helmet.md section 13): Rocky
    // Helmet (request V22) on the GBA -> GC path. Strict items where the
    // exporter must accept; the gates of rule B in every format, strict
    // (refused on the GBA) and not (every item off). Machamp is Guts (ability
    // 0), Snorlax Immunity, Ferrothorn Iron Barbs, Sharpedo Rough Skin,
    // Clefable Magic Guard (1), Decidueye Long Reach (2), Ditto Imposter (2),
    // Porygon2 Trace, Passimian Receiver, Cofagrigus Mummy.
    [99] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // both hold it: Machamp's Tackle, then Snorlax's Body Slam, each loses max HP / 6
        {LMI(ROCKY_HELMET, MACHAMP, 0, 50, 100, 0, MOVE_TACKLE)},
        {LMI(ROCKY_HELMET, SNORLAX, 0, 50, 100, 0, MOVE_BODY_SLAM)}},
        BATTLE_APP_VERSION_ON_HIT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [100] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // Iron Barbs (max HP / 8), then the helmet
        {LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_TACKLE)},
        {LMI(ROCKY_HELMET, FERROTHORN, 0, 50, 100, 0, MOVE_SWORDS_DANCE)}},
        BATTLE_APP_VERSION_ON_HIT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [101] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // Rough Skin, then the helmet
        {LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_TACKLE)},
        {LMI(ROCKY_HELMET, SHARPEDO, 0, 50, 100, 0, MOVE_SWORDS_DANCE)}},
        BATTLE_APP_VERSION_ON_HIT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [102] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // Rough Skin knocks the attacker (10 %) out: no helmet
        {LMI(NONE, MACHAMP, 0, 50, 10, 0, MOVE_TACKLE)},
        {LMI(ROCKY_HELMET, SHARPEDO, 0, 50, 100, 0, MOVE_SWORDS_DANCE)}},
        BATTLE_APP_VERSION_ON_HIT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [103] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // Double Kick: one helmet per strike
        {LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_DOUBLE_KICK)},
        {LMI(ROCKY_HELMET, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE)}},
        BATTLE_APP_VERSION_ON_HIT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [104] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // Double Kick at 15 %: the helmet knocks Machamp out after strike 1, no strike 2
        {LMI(NONE, MACHAMP, 0, 50, 15, 0, MOVE_DOUBLE_KICK)},
        {LMI(ROCKY_HELMET, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE)}},
        BATTLE_APP_VERSION_ON_HIT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [105] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // the hit knocks the holder (5 %) out: the helmet still fires
        {LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_TACKLE)},
        {LMI(ROCKY_HELMET, SNORLAX, 0, 50, 5, 0, MOVE_SWORDS_DANCE)}},
        BATTLE_APP_VERSION_ON_HIT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [106] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // Tackle, Snorlax's substitute takes the next Tackle (no helmet), Double Kick breaks it and hits (one)
        {LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_TACKLE, MOVE_DOUBLE_KICK)},
        {LMI(ROCKY_HELMET, SNORLAX, 0, 50, 100, 0, MOVE_SUBSTITUTE)}},
        BATTLE_APP_VERSION_ON_HIT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [107] = {BATTLE_FORMAT_DOUBLE, 2, FALSE, {  // Breaking Swipe (contact, both foes) into Ferrothorn (Iron Barbs) and Snorlax, both holders
        {LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_BREAKING_SWIPE), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE)},
        {LMI(ROCKY_HELMET, FERROTHORN, 0, 50, 100, 0, MOVE_SWORDS_DANCE), LMI(ROCKY_HELMET, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE)}},
        BATTLE_APP_VERSION_ON_HIT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [108] = {BATTLE_FORMAT_TRIPLE, 3, FALSE, {  // three holders: the left Machamp's Breaking Swipe reaches two, the centre's Tackle one
        {LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_BREAKING_SWIPE), LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_TACKLE), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE)},
        {LMI(ROCKY_HELMET, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE), LMI(ROCKY_HELMET, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE), LMI(ROCKY_HELMET, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE)}},
        BATTLE_APP_VERSION_ON_HIT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [109] = {BATTLE_FORMAT_ROTATION, 3, FALSE, {  // three holders: the front Machamp's Tackle into whichever holder is in front
        {LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_TACKLE), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE)},
        {LMI(ROCKY_HELMET, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE), LMI(ROCKY_HELMET, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE), LMI(ROCKY_HELMET, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE)}},
        BATTLE_APP_VERSION_ON_HIT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [110] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // Machamp has 1 PP: Tackle, then Struggle: hit, recoil, Rough Skin, helmet (V22)
        {LMI(ROCKY_HELMET, SHARPEDO, 0, 50, 100, 0, MOVE_SWORDS_DANCE)},
        {LMIP(NONE, MACHAMP, 0, 50, 100, 0, 1, MOVE_TACKLE)}},
        BATTLE_APP_VERSION_ON_HIT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [111] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // the same at 50 %: Struggle's recoil knocks Machamp out, no Rough Skin, no helmet
        {LMI(ROCKY_HELMET, SHARPEDO, 0, 50, 100, 0, MOVE_SWORDS_DANCE)},
        {LMIP(NONE, MACHAMP, 0, 50, 50, 0, 1, MOVE_TACKLE)}},
        BATTLE_APP_VERSION_ON_HIT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [112] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // gate: the foe's Magic Guard: every item off
        {LMI(ROCKY_HELMET, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE)},
        {LMI(NONE, CLEFABLE, 1, 50, 100, 0, MOVE_BODY_SLAM)}},
        BATTLE_APP_VERSION_ON_HIT_ITEMS, 0},
    [113] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // gate, strict items: the foe's Long Reach: refused
        {LMI(ROCKY_HELMET, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE)},
        {LMI(NONE, DECIDUEYE, 2, 50, 100, 0, MOVE_TACKLE)}},
        BATTLE_APP_VERSION_ON_HIT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [114] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // the attacker's Protective Pads (unsupported item): every item off
        {LMI(PROTECTIVE_PADS, MACHAMP, 0, 50, 100, 0, MOVE_TACKLE)},
        {LMI(ROCKY_HELMET, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE)}},
        BATTLE_APP_VERSION_ON_HIT_ITEMS, 0},
    [115] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // the holder's own Magic Guard is no gate: accepted, the helmet fires
        {LMI(ROCKY_HELMET, CLEFABLE, 1, 50, 100, 0, MOVE_SWORDS_DANCE)},
        {LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_TACKLE)}},
        BATTLE_APP_VERSION_ON_HIT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [116] = {BATTLE_FORMAT_DOUBLE, 2, FALSE, {  // gate, strict items: the partner's Magic Guard: refused
        {LMI(ROCKY_HELMET, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE), LMI(NONE, CLEFABLE, 1, 50, 100, 0, MOVE_SWORDS_DANCE)},
        {LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_TACKLE), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE)}},
        BATTLE_APP_VERSION_ON_HIT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [117] = {BATTLE_FORMAT_DOUBLE, 3, FALSE, {  // gate: Imposter in the foe's reserve: every item off
        {LMI(ROCKY_HELMET, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE)},
        {LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_TACKLE), LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_TACKLE), LMI(NONE, DITTO, 2, 50, 100, 0, MOVE_TACKLE)}},
        BATTLE_APP_VERSION_ON_HIT_ITEMS, 0},
    [118] = {BATTLE_FORMAT_DOUBLE, 2, FALSE, {  // Mummy beside the holders is no gate: accepted, each Bite (contact; Cofagrigus is a Ghost) into a holder fires
        {LMI(ROCKY_HELMET, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE), LMI(ROCKY_HELMET, COFAGRIGUS, 0, 50, 100, 0, MOVE_SWORDS_DANCE)},
        {LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_BITE), LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_BITE)}},
        BATTLE_APP_VERSION_ON_HIT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [119] = {BATTLE_FORMAT_TRIPLE, 3, FALSE, {  // gate, strict items: the far foe's Trace: refused
        {LMI(ROCKY_HELMET, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE)},
        {LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_TACKLE), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE), LMI(NONE, PORYGON2, 0, 50, 100, 0, MOVE_TACKLE)}},
        BATTLE_APP_VERSION_ON_HIT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [120] = {BATTLE_FORMAT_TRIPLE, 3, FALSE, {  // gate: the partner's Long Reach: every item off
        {LMI(ROCKY_HELMET, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE), LMI(NONE, DECIDUEYE, 2, 50, 100, 0, MOVE_SWORDS_DANCE), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE)},
        {LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_TACKLE), LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_TACKLE), LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_TACKLE)}},
        BATTLE_APP_VERSION_ON_HIT_ITEMS, 0},
    [121] = {BATTLE_FORMAT_ROTATION, 3, FALSE, {  // Magic Guard and Receiver beside the holder are no gate: accepted
        {LMI(ROCKY_HELMET, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE), LMI(NONE, CLEFABLE, 1, 50, 100, 0, MOVE_SWORDS_DANCE), LMI(NONE, PASSIMIAN, 0, 50, 100, 0, MOVE_SWORDS_DANCE)},
        {LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_TACKLE), LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_TACKLE), LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_TACKLE)}},
        BATTLE_APP_VERSION_ON_HIT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [122] = {BATTLE_FORMAT_ROTATION, 3, FALSE, {  // gate: the foe's Receiver: every item off
        {LMI(ROCKY_HELMET, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE)},
        {LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_TACKLE), LMI(NONE, PASSIMIAN, 0, 50, 100, 0, MOVE_TACKLE), LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_TACKLE)}},
        BATTLE_APP_VERSION_ON_HIT_ITEMS, 0},
    [123] = {BATTLE_FORMAT_ROTATION, 3, FALSE, {  // gate, strict items: Magic Guard third on the foe's side: refused
        {LMI(ROCKY_HELMET, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE)},
        {LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_TACKLE), LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_TACKLE), LMI(NONE, CLEFABLE, 1, 50, 100, 0, MOVE_TACKLE)}},
        BATTLE_APP_VERSION_ON_HIT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [124] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // V21: the helmet is unsupported: every item off
        {LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_TACKLE)},
        {LMI(ROCKY_HELMET, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE)}},
        BATTLE_APP_VERSION_AFTER_MOVE_HEAL, 0},
    [125] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // V21, strict items: refused
        {LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_TACKLE)},
        {LMI(ROCKY_HELMET, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE)}},
        BATTLE_APP_VERSION_AFTER_MOVE_HEAL, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    // M4-B1c-3c (gba-gc-extension docs/weakness-policy.md section 16): Weakness
    // Policy, Kee Berry and Maranga Berry (request V23) on the GBA -> GC path.
    // Strict items where the exporter must accept; V22 controls; abilities that
    // gate another item only; the gates, strict (refused on the GBA) and not
    // (every item off).
    [126] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // x2: +2 / +2, used up; the second x2 hit does nothing more
        {LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_KARATE_CHOP)},
        {LMI(WEAKNESS_POLICY, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [127] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // x4
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_MAGICAL_LEAF)},
        {LMI(WEAKNESS_POLICY, SWAMPERT, 0, 50, 100, 0, MOVE_HARDEN)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [128] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // neutral, resisted and immune keep it; then x2
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_WATER_GUN, MOVE_TACKLE, MOVE_EARTHQUAKE, MOVE_SHOCK_WAVE)},
        {LMI(WEAKNESS_POLICY, SKARMORY, 0, 50, 100, 0, MOVE_HARDEN)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [129] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // Attack at +6 already: Sp. Atk +2 only
        {LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_HARDEN, MOVE_KARATE_CHOP)},
        {LMI(WEAKNESS_POLICY, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [130] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // Attack at +5 (Growl): trimmed to +6, Sp. Atk +2
        {LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_HARDEN, MOVE_GROWL, MOVE_KARATE_CHOP)},
        {LMI(WEAKNESS_POLICY, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [131] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // both at +6 (Work Up): no stage, still used up
        {LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_HARDEN, MOVE_KARATE_CHOP)},
        {LMI(WEAKNESS_POLICY, SNORLAX, 0, 50, 100, 0, MOVE_WORK_UP)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [132] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // Double Kick: after the first strike, once
        {LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_DOUBLE_KICK)},
        {LMI(WEAKNESS_POLICY, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [133] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // the substitute takes a x2 hit: kept; Double Kick breaks it and hits: used
        {LMI(NONE, EEVEE, 0, 50, 100, 0, MOVE_HARDEN, MOVE_KARATE_CHOP, MOVE_DOUBLE_KICK)},
        {LMI(WEAKNESS_POLICY, SNORLAX, 0, 50, 100, 0, MOVE_SUBSTITUTE)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [134] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // the hit knocks the holder out: nothing
        {LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_KARATE_CHOP)},
        {LMI(WEAKNESS_POLICY, SNORLAX, 0, 50, 5, 0, MOVE_HARDEN)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [135] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // Sturdy leaves 1 HP: used
        {LMI(NONE, BLASTOISE, 0, 50, 100, 0, MOVE_SURF)},
        {LMI(WEAKNESS_POLICY, GOLEM, 1, 50, 100, 0, MOVE_HARDEN)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [136] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // Rough Skin knocks the attacker out first: still used
        {LMI(NONE, SNORLAX, 0, 50, 10, 0, MOVE_KARATE_CHOP)},
        {LMI(WEAKNESS_POLICY, SHARPEDO, 0, 50, 100, 0, MOVE_HARDEN)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [137] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // Iron Barbs, then the policy
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_KARATE_CHOP)},
        {LMI(WEAKNESS_POLICY, FERROTHORN, 0, 50, 100, 0, MOVE_HARDEN)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [138] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // the foe has 1 PP, then Struggles: kept
        {LMI(WEAKNESS_POLICY, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN)},
        {LMIP(NONE, MACHAMP, 0, 50, 100, 0, 1, MOVE_HARDEN)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [139] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // Struggle is physical: eaten
        {LMI(KEE_BERRY, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE)},
        {LMIP(NONE, MACHAMP, 0, 50, 100, 0, 1, MOVE_HARDEN)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [140] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // Struggle is physical: kept
        {LMI(MARANGA_BERRY, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE)},
        {LMIP(NONE, MACHAMP, 0, 50, 100, 0, 1, MOVE_HARDEN)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [141] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // a special hit keeps it, a physical one: Def +1, once
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_WATER_GUN, MOVE_TACKLE)},
        {LMI(KEE_BERRY, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [142] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // a physical hit keeps it, a special one: Sp. Def +1, once
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE, MOVE_WATER_GUN)},
        {LMI(MARANGA_BERRY, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [143] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // Double Kick into Iron Barbs: eaten after both strikes
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_DOUBLE_KICK)},
        {LMI(KEE_BERRY, FERROTHORN, 0, 50, 100, 0, MOVE_SWORDS_DANCE)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [144] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // Twin Beam (special): eaten after the last strike
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TWIN_BEAM)},
        {LMI(MARANGA_BERRY, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [145] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // Def at +6 (Iron Defense): kept
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN, MOVE_TACKLE)},
        {LMI(KEE_BERRY, SNORLAX, 0, 50, 100, 0, MOVE_IRON_DEFENSE)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [146] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // Sp. Def at +6 (Amnesia): kept
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN, MOVE_WATER_GUN)},
        {LMI(MARANGA_BERRY, SNORLAX, 0, 50, 100, 0, MOVE_AMNESIA)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [147] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // a hit on the substitute keeps it; Double Kick breaks it and hits: eaten
        {LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_HARDEN, MOVE_TACKLE, MOVE_DOUBLE_KICK)},
        {LMI(KEE_BERRY, SNORLAX, 0, 50, 100, 0, MOVE_SUBSTITUTE)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [148] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // the same with Water Gun and Twin Beam
        {LMI(NONE, ALAKAZAM, 0, 50, 100, 0, MOVE_HARDEN, MOVE_WATER_GUN, MOVE_TWIN_BEAM)},
        {LMI(MARANGA_BERRY, SNORLAX, 0, 50, 100, 0, MOVE_SUBSTITUTE)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [149] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // the hit knocks the holder out: nothing
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)},
        {LMI(KEE_BERRY, SNORLAX, 0, 50, 5, 0, MOVE_SWORDS_DANCE)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [150] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // the same
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_WATER_GUN)},
        {LMI(MARANGA_BERRY, SNORLAX, 0, 50, 5, 0, MOVE_SWORDS_DANCE)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [151] = {BATTLE_FORMAT_SINGLE, 2, FALSE, {  // Dragon Tail: neither the holder that left nor the one that came eats; Tackle: that one does
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_DRAGON_TAIL, MOVE_TACKLE),
         LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN)},
        {LMI(KEE_BERRY, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE),
         LMI(KEE_BERRY, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [152] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // Disguise is not run: the hit costs HP, the berry is eaten (Expansion: no HP, eaten)
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_SHADOW_CLAW)},
        {LMI(KEE_BERRY, MIMIKYU_DISGUISED, 0, 50, 100, 0, MOVE_SWORDS_DANCE)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [153] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // the boundary: the hit knocks the holder out here, Expansion's stands and eats
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_SHADOW_CLAW)},
        {LMI(KEE_BERRY, MIMIKYU_DISGUISED, 0, 50, 10, 0, MOVE_SWORDS_DANCE)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [154] = {BATTLE_FORMAT_DOUBLE, 2, FALSE, {  // Surf into the partner (x2), a foe (x2) and a foe (neutral): per target
        {LMI(NONE, BLASTOISE, 0, 50, 100, 0, MOVE_SURF),
         LMI(WEAKNESS_POLICY, TYPHLOSION, 0, 50, 100, 0, MOVE_HARDEN)},
        {LMI(WEAKNESS_POLICY, TYPHLOSION, 0, 50, 100, 0, MOVE_HARDEN),
         LMI(WEAKNESS_POLICY, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [155] = {BATTLE_FORMAT_DOUBLE, 2, FALSE, {  // the partner and a foe eat Maranga, a foe keeps Kee
        {LMI(NONE, BLASTOISE, 0, 50, 100, 0, MOVE_SURF),
         LMI(MARANGA_BERRY, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE)},
        {LMI(KEE_BERRY, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE),
         LMI(MARANGA_BERRY, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [156] = {BATTLE_FORMAT_DOUBLE, 2, FALSE, {  // the partner and a foe eat Kee, a foe keeps Maranga
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_EARTHQUAKE),
         LMI(KEE_BERRY, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE)},
        {LMI(KEE_BERRY, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE),
         LMI(MARANGA_BERRY, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [157] = {BATTLE_FORMAT_DOUBLE, 2, FALSE, {  // battler order: foe left Sitrus, partner Maranga, foe right Sitrus
        {LMI(NONE, BLASTOISE, 0, 50, 100, 0, MOVE_SURF),
         LMI(MARANGA_BERRY, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE)},
        {LMI(SITRUS_BERRY, SNORLAX, 0, 50, 55, 0, MOVE_SWORDS_DANCE),
         LMI(SITRUS_BERRY, SNORLAX, 0, 50, 55, 0, MOVE_SWORDS_DANCE)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [158] = {BATTLE_FORMAT_DOUBLE, 2, FALSE, {  // Earthquake: each policy with its strike, then Kee, then the user's Life Orb
        {LMI(LIFE_ORB, SNORLAX, 0, 50, 100, 0, MOVE_EARTHQUAKE),
         LMI(WEAKNESS_POLICY, TYPHLOSION, 0, 50, 100, 0, MOVE_HARDEN)},
        {LMI(KEE_BERRY, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE),
         LMI(WEAKNESS_POLICY, TYPHLOSION, 0, 50, 100, 0, MOVE_HARDEN)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [159] = {BATTLE_FORMAT_TRIPLE, 3, FALSE, {  // both allies and three foes, five items
        {LMI(MARANGA_BERRY, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE),
         LMI(NONE, BLASTOISE, 0, 50, 100, 0, MOVE_SURF),
         LMI(KEE_BERRY, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE)},
        {LMI(WEAKNESS_POLICY, TYPHLOSION, 0, 50, 100, 0, MOVE_HARDEN),
         LMI(MARANGA_BERRY, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE),
         LMI(SITRUS_BERRY, SNORLAX, 0, 50, 55, 0, MOVE_SWORDS_DANCE)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [160] = {BATTLE_FORMAT_TRIPLE, 3, FALSE, {  // out of reach (the far ally and foe): kept
        {LMI(NONE, BLASTOISE, 0, 50, 100, 0, MOVE_SURF),
         LMI(MARANGA_BERRY, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE),
         LMI(MARANGA_BERRY, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE)},
        {LMI(MARANGA_BERRY, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE),
         LMI(MARANGA_BERRY, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE),
         LMI(MARANGA_BERRY, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [161] = {BATTLE_FORMAT_ROTATION, 3, FALSE, {  // Karate Chop into whichever holder is in front; the back keeps its items
        {LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_KARATE_CHOP),
         LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN),
         LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN)},
        {LMI(KEE_BERRY, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE),
         LMI(WEAKNESS_POLICY, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN),
         LMI(MARANGA_BERRY, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [162] = {BATTLE_FORMAT_ROTATION, 3, FALSE, {  // every front is knocked out: it keeps its item, and so does the next one
        {LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_KARATE_CHOP),
         LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN),
         LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN)},
        {LMI(KEE_BERRY, SNORLAX, 0, 50, 5, 0, MOVE_SWORDS_DANCE),
         LMI(WEAKNESS_POLICY, SNORLAX, 0, 50, 5, 0, MOVE_SWORDS_DANCE),
         LMI(KEE_BERRY, SNORLAX, 0, 50, 5, 0, MOVE_SWORDS_DANCE)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [163] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // V22: unsupported: every item off
        {LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_KARATE_CHOP)},
        {LMI(WEAKNESS_POLICY, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN)}},
        BATTLE_APP_VERSION_ON_HIT_ITEMS, 0},
    [164] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // V22, strict items: refused
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)},
        {LMI(KEE_BERRY, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN)}},
        BATTLE_APP_VERSION_ON_HIT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [165] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // Stamina gates Kee only: accepted, Maranga eaten
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_WATER_GUN)},
        {LMI(MARANGA_BERRY, MUDSDALE, 1, 50, 100, 0, MOVE_SWORDS_DANCE)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [166] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // Weak Armor (holder) and Sheer Force (striker) gate the berries only: accepted, used
        {LMI(NONE, NIDOKING, 2, 50, 100, 0, MOVE_SHOCK_WAVE)},
        {LMI(WEAKNESS_POLICY, SKARMORY, 2, 50, 100, 0, MOVE_HARDEN)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [167] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // Orichalcum Pulse, and only the holder itself knows Weather Ball: accepted, used
        {LMI(WEAKNESS_POLICY, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN, MOVE_WEATHER_BALL)},
        {LMI(NONE, KORAIDON, 0, 50, 100, 0, MOVE_ROCK_SMASH)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [168] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // Weather Ball in a sun the GC runs (Fire x2 on Ice): accepted, used
        {LMI(WEAKNESS_POLICY, GLALIE, 0, 50, 100, 0, MOVE_HARDEN)},
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_WEATHER_BALL)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_SUN, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [169] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // gate: the holder's Contrary
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_DAZZLING_GLEAM)},
        {LMI(WEAKNESS_POLICY, MALAMAR, 0, 50, 100, 0, MOVE_HARDEN)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0},
    [170] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // gate: the holder's Simple
        {LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_KARATE_CHOP)},
        {LMI(WEAKNESS_POLICY, BIBAREL, 0, 50, 100, 0, MOVE_HARDEN)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [171] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // gate: the holder's Trace
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)},
        {LMI(KEE_BERRY, PORYGON2, 0, 50, 100, 0, MOVE_HARDEN)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0},
    [172] = {BATTLE_FORMAT_DOUBLE, 3, FALSE, {  // gate: Imposter in the foe's reserve
        {LMI(MARANGA_BERRY, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN),
         LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN),
         LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN)},
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_WATER_GUN),
         LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN),
         LMI(NONE, DITTO, 2, 50, 100, 0, MOVE_TACKLE)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [173] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // gate: the holder's Color Change
        {LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_KARATE_CHOP)},
        {LMI(WEAKNESS_POLICY, KECLEON, 0, 50, 100, 0, MOVE_HARDEN)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [174] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // gate: the holder's Protean
        {LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_KARATE_CHOP)},
        {LMI(WEAKNESS_POLICY, GRENINJA, 2, 50, 100, 0, MOVE_HARDEN)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0},
    [175] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // gate: the foe's Pixilate (it would turn Tackle into a x2 hit)
        {LMI(WEAKNESS_POLICY, MACHAMP, 0, 50, 100, 0, MOVE_HARDEN)},
        {LMI(NONE, SYLVEON, 2, 50, 100, 0, MOVE_TACKLE)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0},
    [176] = {BATTLE_FORMAT_ROTATION, 3, FALSE, {  // gate: Refrigerate third on the foe's side
        {LMI(WEAKNESS_POLICY, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN),
         LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN),
         LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN)},
        {LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_KARATE_CHOP),
         LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN),
         LMI(NONE, AURORUS, 0, 50, 100, 0, MOVE_TACKLE)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [177] = {BATTLE_FORMAT_TRIPLE, 3, FALSE, {  // gate: Delta Stream third on the foe's side
        {LMI(WEAKNESS_POLICY, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN),
         LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN),
         LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN)},
        {LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_KARATE_CHOP),
         LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN),
         LMI(NONE, RAYQUAZA_MEGA, 0, 50, 100, 0, MOVE_HARDEN)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [178] = {BATTLE_FORMAT_DOUBLE, 2, FALSE, {  // gate: the partner's Delta Stream; the Flying holder is hit by Rock Slide
        {LMI(WEAKNESS_POLICY, DRAGONITE, 0, 50, 100, 0, MOVE_HARDEN),
         LMI(NONE, RAYQUAZA_MEGA, 0, 50, 100, 0, MOVE_HARDEN)},
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_ROCK_SLIDE),
         LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0},
    [179] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // gate: the foe has Orichalcum Pulse and Weather Ball
        {LMI(WEAKNESS_POLICY, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN)},
        {LMI(NONE, KORAIDON, 0, 50, 100, 0, MOVE_WEATHER_BALL)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [180] = {BATTLE_FORMAT_DOUBLE, 3, FALSE, {  // gate: the partner's Primordial Sea, Weather Ball in the foe's reserve
        {LMI(WEAKNESS_POLICY, TYPHLOSION, 0, 50, 100, 0, MOVE_HARDEN),
         LMI(NONE, KYOGRE_PRIMAL, 0, 50, 100, 0, MOVE_HARDEN),
         LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN)},
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_SURF),
         LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN),
         LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_WEATHER_BALL)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0},
    [181] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // gate: the foe's Sheer Force
        {LMI(KEE_BERRY, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN)},
        {LMI(NONE, NIDOKING, 2, 50, 100, 0, MOVE_TACKLE)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0},
    [182] = {BATTLE_FORMAT_DOUBLE, 2, FALSE, {  // gate: the partner's Sheer Force
        {LMI(MARANGA_BERRY, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN),
         LMI(NONE, NIDOKING, 2, 50, 100, 0, MOVE_SURF)},
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN),
         LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [183] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // gate: the holder's Weak Armor
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)},
        {LMI(KEE_BERRY, SKARMORY, 2, 50, 100, 0, MOVE_HARDEN)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0},
    [184] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // gate: the holder's Stamina
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)},
        {LMI(KEE_BERRY, MUDSDALE, 1, 50, 100, 0, MOVE_HARDEN)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [185] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // gate: the holder's Water Compaction
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_SHADOW_CLAW)},
        {LMI(KEE_BERRY, SANDYGAST, 0, 50, 100, 0, MOVE_HARDEN)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0},
    [186] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // gate: the holder's Anger Shell
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_WATER_GUN)},
        {LMI(MARANGA_BERRY, KLAWF, 0, 50, 100, 0, MOVE_HARDEN)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [187] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // existing gate: the foe's Unnerve
        {LMI(KEE_BERRY, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN)},
        {LMI(NONE, AERODACTYL, 2, 50, 100, 0, MOVE_TACKLE)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [188] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // existing gate: the holder's Harvest
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)},
        {LMI(KEE_BERRY, EXEGGUTOR, 2, 50, 100, 0, MOVE_HARDEN)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0},
    [189] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // gate: the holder's Disguise
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_SHADOW_CLAW)},
        {LMI(WEAKNESS_POLICY, MIMIKYU_DISGUISED, 0, 50, 100, 0, MOVE_HARDEN)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [190] = {BATTLE_FORMAT_ROTATION, 3, FALSE, {  // gate: the foe's Receiver
        {LMI(KEE_BERRY, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN),
         LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN),
         LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN)},
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE),
         LMI(NONE, PASSIMIAN, 0, 50, 100, 0, MOVE_TACKLE),
         LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0},
    [191] = {BATTLE_FORMAT_TRIPLE, 3, FALSE, {  // gate: the partner's Pixilate
        {LMI(WEAKNESS_POLICY, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN),
         LMI(NONE, SYLVEON, 2, 50, 100, 0, MOVE_HARDEN),
         LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN)},
        {LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_KARATE_CHOP),
         LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_KARATE_CHOP),
         LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_KARATE_CHOP)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0},
    [192] = {BATTLE_FORMAT_ROTATION, 3, FALSE, {  // the player turns Kee, Policy and Maranga to the front; x2 physical hits: the last one keeps it
        {LMI(KEE_BERRY, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE),
         LMI(WEAKNESS_POLICY, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN),
         LMI(MARANGA_BERRY, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE)},
        {LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_KARATE_CHOP),
         LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_KARATE_CHOP),
         LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_KARATE_CHOP)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [193] = {BATTLE_FORMAT_DOUBLE, 3, FALSE, {  // the front holder is knocked out with its berry; the reserve in its place uses its own policy
        {LMI(NONE, MACHAMP, 0, 50, 100, 0, MOVE_KARATE_CHOP),
         LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN),
         LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN)},
        {LMI(KEE_BERRY, SNORLAX, 0, 50, 5, 0, MOVE_SWORDS_DANCE),
         LMI(KEE_BERRY, SNORLAX, 0, 50, 100, 0, MOVE_SWORDS_DANCE),
         LMI(WEAKNESS_POLICY, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN)}},
        BATTLE_APP_VERSION_HIT_STAT_ITEMS, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    // M4-B1d-0d: E1 (Hidden Power, Return, Frustration, Beast Boost, the
    // critical-hit abilities) on the GBA -> GC path. IVs, friendship, stats,
    // Frontier sets and the exporter generation come from sLabE1 (below).
    // Hidden Power: the IVs' type, 60, special.
    [194] = {BATTLE_FORMAT_SINGLE, 1, TRUE, {  // Fire, neutral on Snorlax
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_HIDDEN_POWER)},
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)}}, E1_LAB_VERSION, 0},
    [195] = {BATTLE_FORMAT_SINGLE, 1, TRUE, {  // Fighting, x2 on Snorlax
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_HIDDEN_POWER)},
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)}}, E1_LAB_VERSION, 0},
    [196] = {BATTLE_FORMAT_SINGLE, 1, TRUE, {  // Fire from a Fire type: STAB
        {LMI(NONE, CHARMANDER, 0, 50, 100, 0, MOVE_HIDDEN_POWER)},
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)}}, E1_LAB_VERSION, 0},
    [197] = {BATTLE_FORMAT_SINGLE, 1, TRUE, {  // Fire on Squirtle: resisted
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_HIDDEN_POWER)},
        {LMI(NONE, SQUIRTLE, 0, 50, 100, 0, MOVE_TACKLE)}}, E1_LAB_VERSION, 0},
    [198] = {BATTLE_FORMAT_SINGLE, 1, TRUE, {  // Ghost on Snorlax: no effect
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_HIDDEN_POWER)},
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)}}, E1_LAB_VERSION, 0},
    [199] = {BATTLE_FORMAT_SINGLE, 1, TRUE, {  // every IV 3 (a Frontier fixed IV): Dark
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_HIDDEN_POWER)},
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)}}, E1_LAB_VERSION, 0},
    [200] = {BATTLE_FORMAT_SINGLE, 1, TRUE, {  // Normalize (unsupported): the strict GC refuses
        {LMI(NONE, DELCATTY, 1, 50, 100, 0, MOVE_HIDDEN_POWER)},
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)}}, E1_LAB_VERSION, 0},
    [201] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // the same, not strict: Normalize not run, Fire stays
        {LMI(NONE, DELCATTY, 1, 50, 100, 0, MOVE_HIDDEN_POWER)},
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)}}, E1_LAB_VERSION, 0},
    // Return / Frustration: power from friendship, Normal, physical, contact.
    [202] = {BATTLE_FORMAT_SINGLE, 1, TRUE, {  // Return, 255: 102
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_RETURN)},
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)}}, E1_LAB_VERSION, 0},
    [203] = {BATTLE_FORMAT_SINGLE, 1, TRUE, {  // Return, 0: 1
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_RETURN)},
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)}}, E1_LAB_VERSION, 0},
    [204] = {BATTLE_FORMAT_SINGLE, 1, TRUE, {  // Frustration, 0: 102
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_FRUSTRATION)},
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)}}, E1_LAB_VERSION, 0},
    [205] = {BATTLE_FORMAT_SINGLE, 1, TRUE, {  // Frustration, 255: 1
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_FRUSTRATION)},
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)}}, E1_LAB_VERSION, 0},
    [206] = {BATTLE_FORMAT_SINGLE, 1, TRUE, {  // Return, 127: 50 (1270 / 25, rounded down)
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_RETURN)},
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)}}, E1_LAB_VERSION, 0},
    [207] = {BATTLE_FORMAT_SINGLE, 1, TRUE, {  // Frustration, 55: 80
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_FRUSTRATION)},
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)}}, E1_LAB_VERSION, 0},
    [208] = {BATTLE_FORMAT_SINGLE, 1, TRUE, {  // Return, 2: 20 / 25 = 0, at least 1
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_RETURN)},
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)}}, E1_LAB_VERSION, 0},
    [209] = {BATTLE_FORMAT_SINGLE, 1, TRUE, {  // Return makes contact: Rough Skin, 1/8 of the user's HP
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_RETURN)},
        {LMI(NONE, CARVANHA, 0, 50, 100, 0, MOVE_TACKLE)}}, E1_LAB_VERSION, 0},
    // Beast Boost: the highest raw stat (Atk, Def, SpA, SpD on a tie, Speed only
    // if higher), one stage per Pokemon knocked out, not once the battle is won.
    [210] = {BATTLE_FORMAT_SINGLE, 2, TRUE, {  // all equal: Attack
        {LMI(NONE, NIHILEGO, 0, 50, 100, 0, MOVE_SCRATCH), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)},
        {LMI(NONE, SNORLAX, 0, 50, 0, 0, MOVE_TACKLE), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)}}, E1_LAB_VERSION, 0},
    [211] = {BATTLE_FORMAT_SINGLE, 2, TRUE, {  // Defense = Sp. Atk: Defense
        {LMI(NONE, NIHILEGO, 0, 50, 100, 0, MOVE_SCRATCH), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)},
        {LMI(NONE, SNORLAX, 0, 50, 0, 0, MOVE_TACKLE), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)}}, E1_LAB_VERSION, 0},
    [212] = {BATTLE_FORMAT_SINGLE, 2, TRUE, {  // Sp. Atk = Sp. Def: Sp. Atk
        {LMI(NONE, NIHILEGO, 0, 50, 100, 0, MOVE_SCRATCH), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)},
        {LMI(NONE, SNORLAX, 0, 50, 0, 0, MOVE_TACKLE), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)}}, E1_LAB_VERSION, 0},
    [213] = {BATTLE_FORMAT_SINGLE, 2, TRUE, {  // Attack = Speed: Attack
        {LMI(NONE, NIHILEGO, 0, 50, 100, 0, MOVE_SCRATCH), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)},
        {LMI(NONE, SNORLAX, 0, 50, 0, 0, MOVE_TACKLE), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)}}, E1_LAB_VERSION, 0},
    [214] = {BATTLE_FORMAT_SINGLE, 2, TRUE, {  // Speed one higher: Speed
        {LMI(NONE, NIHILEGO, 0, 50, 100, 0, MOVE_SCRATCH), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)},
        {LMI(NONE, SNORLAX, 0, 50, 0, 0, MOVE_TACKLE), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)}}, E1_LAB_VERSION, 0},
    [215] = {BATTLE_FORMAT_SINGLE, 2, TRUE, {  // Sp. Def highest: Sp. Def
        {LMI(NONE, NIHILEGO, 0, 50, 100, 0, MOVE_SCRATCH), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)},
        {LMI(NONE, SNORLAX, 0, 50, 0, 0, MOVE_TACKLE), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)}}, E1_LAB_VERSION, 0},
    [216] = {BATTLE_FORMAT_SINGLE, 2, TRUE, {  // Swords Dance first: the raw Sp. Atk still goes up
        {LMI(NONE, NIHILEGO, 0, 50, 100, 0, MOVE_SCRATCH, MOVE_SWORDS_DANCE), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)},
        {LMI(NONE, SNORLAX, 0, 50, 0, 0, MOVE_TACKLE), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)}}, E1_LAB_VERSION, 0},
    [217] = {BATTLE_FORMAT_SINGLE, 3, TRUE, {  // +5, a knockout: +6; at +6 nothing; the last knockout: nothing
        {LMI(NONE, NIHILEGO, 0, 50, 100, 0, MOVE_SCRATCH, MOVE_SWORDS_DANCE, MOVE_MEDITATE),
         LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)},
        {LMI(NONE, SNORLAX, 0, 50, 0, 0, MOVE_TACKLE), LMI(NONE, SNORLAX, 0, 50, 0, 0, MOVE_TACKLE),
         LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)}}, E1_LAB_VERSION, 0},
    [218] = {BATTLE_FORMAT_DOUBLE, 3, TRUE, {  // Dazzling Gleam knocks out both foes: +2
        {LMI(NONE, NIHILEGO, 0, 50, 100, 0, MOVE_DAZZLING_GLEAM, MOVE_SWORDS_DANCE, MOVE_MEDITATE),
         LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN)},
        {LMI(NONE, SNORLAX, 0, 50, 0, 0, MOVE_HARDEN), LMI(NONE, SNORLAX, 0, 50, 0, 0, MOVE_HARDEN),
         LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN)}}, E1_LAB_VERSION, 0},
    [219] = {BATTLE_FORMAT_DOUBLE, 3, TRUE, {  // +5, then both foes: +6
        {LMI(NONE, NIHILEGO, 0, 50, 100, 0, MOVE_DAZZLING_GLEAM, MOVE_SWORDS_DANCE, MOVE_MEDITATE),
         LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN)},
        {LMI(NONE, SNORLAX, 0, 50, 0, 0, MOVE_HARDEN), LMI(NONE, SNORLAX, 0, 50, 0, 0, MOVE_HARDEN),
         LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN)}}, E1_LAB_VERSION, 0},
    [220] = {BATTLE_FORMAT_DOUBLE, 3, TRUE, {  // Earthquake: two foes and the partner: +3
        {LMI(NONE, NIHILEGO, 0, 50, 100, 0, MOVE_EARTHQUAKE),
         LMI(NONE, SNORLAX, 0, 50, 0, 0, MOVE_HARDEN), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN)},
        {LMI(NONE, SNORLAX, 0, 50, 0, 0, MOVE_HARDEN), LMI(NONE, SNORLAX, 0, 50, 0, 0, MOVE_HARDEN),
         LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN)}}, E1_LAB_VERSION, 0},
    // The Beast Boost gate: stays UNSUPPORTED (strict: refused as before).
    [221] = {BATTLE_FORMAT_SINGLE, 2, TRUE, {  // Skill Swap in the foe's reserve: refused
        {LMI(NONE, NIHILEGO, 0, 50, 100, 0, MOVE_SCRATCH), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)},
        {LMI(NONE, SNORLAX, 0, 50, 0, 0, MOVE_TACKLE), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE, MOVE_SKILL_SWAP)}},
        E1_LAB_VERSION, 0},
    [222] = {BATTLE_FORMAT_SINGLE, 2, FALSE, {  // the same, not strict: no stage
        {LMI(NONE, NIHILEGO, 0, 50, 100, 0, MOVE_SCRATCH), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)},
        {LMI(NONE, SNORLAX, 0, 50, 0, 0, MOVE_TACKLE), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE, MOVE_SKILL_SWAP)}},
        E1_LAB_VERSION, 0},
    [223] = {BATTLE_FORMAT_SINGLE, 2, FALSE, {  // the holder knows Power Trick
        {LMI(NONE, NIHILEGO, 0, 50, 100, 0, MOVE_SCRATCH, MOVE_POWER_TRICK), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)},
        {LMI(NONE, SNORLAX, 0, 50, 0, 0, MOVE_TACKLE), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)}}, E1_LAB_VERSION, 0},
    [224] = {BATTLE_FORMAT_SINGLE, 2, FALSE, {  // the foe's Trace
        {LMI(NONE, NIHILEGO, 0, 50, 100, 0, MOVE_SCRATCH), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)},
        {LMI(NONE, RALTS, 1, 50, 0, 0, MOVE_TACKLE), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)}}, E1_LAB_VERSION, 0},
    [225] = {BATTLE_FORMAT_SINGLE, 2, FALSE, {  // Neutralizing Gas in the foe's reserve
        {LMI(NONE, NIHILEGO, 0, 50, 100, 0, MOVE_SCRATCH), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)},
        {LMI(NONE, SNORLAX, 0, 50, 0, 0, MOVE_TACKLE), LMI(NONE, KOFFING, 1, 50, 100, 0, MOVE_TACKLE)}}, E1_LAB_VERSION, 0},
    [226] = {BATTLE_FORMAT_DOUBLE, 3, FALSE, {  // the partner knows Skill Swap
        {LMI(NONE, NIHILEGO, 0, 50, 100, 0, MOVE_DAZZLING_GLEAM),
         LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN, MOVE_SKILL_SWAP), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN)},
        {LMI(NONE, SNORLAX, 0, 50, 0, 0, MOVE_HARDEN), LMI(NONE, SNORLAX, 0, 50, 0, 0, MOVE_HARDEN),
         LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_HARDEN)}}, E1_LAB_VERSION, 0},
    [227] = {BATTLE_FORMAT_SINGLE, 2, TRUE, {  // the foe's Trace, strict: refused
        {LMI(NONE, NIHILEGO, 0, 50, 100, 0, MOVE_SCRATCH), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)},
        {LMI(NONE, RALTS, 1, 50, 0, 0, MOVE_TACKLE), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)}}, E1_LAB_VERSION, 0},
    // The critical-hit abilities: NONE under RULE_NO_CRITICAL_HITS (every GC battle has it).
    [228] = {BATTLE_FORMAT_SINGLE, 1, TRUE, {  // Sniper
        {LMI(NONE, HORSEA, 1, 50, 100, 0, MOVE_SCRATCH)},
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)}}, E1_LAB_VERSION, 0},
    [229] = {BATTLE_FORMAT_SINGLE, 1, TRUE, {  // Super Luck
        {LMI(NONE, ABSOL, 1, 50, 100, 0, MOVE_SCRATCH)},
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)}}, E1_LAB_VERSION, 0},
    [230] = {BATTLE_FORMAT_SINGLE, 1, TRUE, {  // the foe's Battle Armor
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_SCRATCH)},
        {LMI(NONE, KABUTO, 1, 50, 100, 0, MOVE_TACKLE)}}, E1_LAB_VERSION, 0},
    [231] = {BATTLE_FORMAT_SINGLE, 1, TRUE, {  // the foe's Shell Armor
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_SCRATCH)},
        {LMI(NONE, SHELLDER, 0, 50, 100, 0, MOVE_TACKLE)}}, E1_LAB_VERSION, 0},
    [232] = {BATTLE_FORMAT_SINGLE, 1, TRUE, {  // Frost Breath (always a critical hit) stays unsupported: refused
        {LMI(NONE, HORSEA, 1, 50, 100, 0, MOVE_SCRATCH, MOVE_FROST_BREATH)},
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)}}, E1_LAB_VERSION, 0},
    [233] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // the same, not strict: Frost Breath cannot be chosen
        {LMI(NONE, HORSEA, 1, 50, 100, 0, MOVE_SCRATCH, MOVE_FROST_BREATH)},
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)}}, E1_LAB_VERSION, 0},
    // Request version and exporter generation: the same Pokemon four ways.
    [234] = {BATTLE_FORMAT_SINGLE, 2, FALSE, {  // V22: E1 off
        {LMI(NONE, ABSOL, 1, 50, 100, 0, MOVE_HIDDEN_POWER, MOVE_SCRATCH), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)},
        {LMI(NONE, NIHILEGO, 0, 50, 100, 0, MOVE_SCRATCH), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)}},
        BATTLE_APP_VERSION_ON_HIT_ITEMS, 0},
    [235] = {BATTLE_FORMAT_SINGLE, 2, FALSE, {  // V23, generation 1: E1 off (the B1c-3 output)
        {LMI(NONE, ABSOL, 1, 50, 100, 0, MOVE_HIDDEN_POWER, MOVE_SCRATCH), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)},
        {LMI(NONE, NIHILEGO, 0, 50, 100, 0, MOVE_SCRATCH), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)}},
        E1_LAB_VERSION, 0},
    [236] = {BATTLE_FORMAT_SINGLE, 2, FALSE, {  // V23, generation 2: E1 on
        {LMI(NONE, ABSOL, 1, 50, 100, 0, MOVE_HIDDEN_POWER, MOVE_SCRATCH), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)},
        {LMI(NONE, NIHILEGO, 0, 50, 100, 0, MOVE_SCRATCH), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)}},
        E1_LAB_VERSION, 0},
    [237] = {BATTLE_FORMAT_SINGLE, 2, TRUE, {  // V22 strict: refused
        {LMI(NONE, ABSOL, 1, 50, 100, 0, MOVE_HIDDEN_POWER, MOVE_SCRATCH), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)},
        {LMI(NONE, NIHILEGO, 0, 50, 100, 0, MOVE_SCRATCH), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)}},
        BATTLE_APP_VERSION_ON_HIT_ITEMS, 0},
    [238] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // Veevee Volley and Pika Papow stay unsupported
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_VEEVEE_VOLLEY, MOVE_PIKA_PAPOW, MOVE_TACKLE)},
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)}}, E1_LAB_VERSION, 0},
    // Battle Frontier sets (CreateFacilityMon, level 50, fixed IV 31) against
    // the coverage count's foe; strict abilities, moves and items.
    [239] = {BATTLE_FORMAT_SINGLE, 1, TRUE, {  // set 0, Venusaur: Hidden Power (its IVs)
        {LMI(NONE, VENUSAUR, 0, 50, 100, 0)},
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)}}, E1_LAB_VERSION, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [240] = {BATTLE_FORMAT_SINGLE, 1, TRUE, {  // set 880, Klinklang: Return, 255
        {LMI(NONE, KLINKLANG, 0, 50, 100, 0)},
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)}}, E1_LAB_VERSION, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [241] = {BATTLE_FORMAT_SINGLE, 1, TRUE, {  // set 880 in the Battle Factory: Frustration, 0
        {LMI(NONE, KLINKLANG, 0, 50, 100, 0)},
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)}}, E1_LAB_VERSION, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [242] = {BATTLE_FORMAT_SINGLE, 2, TRUE, {  // set 1174, Buzzwole: Beast Boost
        {LMI(NONE, BUZZWOLE, 0, 50, 100, 0), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)},
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE), LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)}},
        E1_LAB_VERSION, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [243] = {BATTLE_FORMAT_SINGLE, 1, TRUE, {  // set 1208, Inteleon: Sniper
        {LMI(NONE, INTELEON, 0, 50, 100, 0)},
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)}}, E1_LAB_VERSION, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [244] = {BATTLE_FORMAT_SINGLE, 1, TRUE, {  // set 1132, Type: Null: Battle Armor and Return
        {LMI(NONE, TYPE_NULL, 0, 50, 100, 0)},
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)}}, E1_LAB_VERSION, 0, BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [245] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // set 159, Pinsir: built since E1 (Frustration), not strict
        {LMI(NONE, PINSIR, 0, 50, 100, 0)},
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)}}, E1_LAB_VERSION, 0},
    [246] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // set 605, Ambipom: built since E1 (Return), not strict
        {LMI(NONE, AMBIPOM, 0, 50, 100, 0)},
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)}}, E1_LAB_VERSION, 0},
    [247] = {BATTLE_FORMAT_SINGLE, 1, TRUE, {  // set 159, strict: refused (its other moves)
        {LMI(NONE, PINSIR, 0, 50, 100, 0)},
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)}}, E1_LAB_VERSION, 0},
    [248] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // set 159 in V22: no move it can use, refused on the GBA
        {LMI(NONE, PINSIR, 0, 50, 100, 0)},
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)}}, BATTLE_APP_VERSION_ON_HIT_ITEMS, 0},
    [249] = {BATTLE_FORMAT_SINGLE, 1, FALSE, {  // set 605 in V22: the same
        {LMI(NONE, AMBIPOM, 0, 50, 100, 0)},
        {LMI(NONE, SNORLAX, 0, 50, 100, 0, MOVE_TACKLE)}}, BATTLE_APP_VERSION_ON_HIT_ITEMS, 0},
    // M4-B1d-c: the E7 Labs (gba-gc-extension docs/b1d-e7-design.md 18): request V24,
    // exporter generation 3. Everyone is Snorlax (Immunity, which the GC runs)
    // unless named; stats in sLabE1. A Single Lab whose foe knows one move is
    // played to a written plan (docs/verification/e7-lab-expected.json), so
    // the same turns run in this build's battle engine (gc_e7_lab_reference.c).
#define E7_LAB(fmt, n, strict_, items_, ...) {.format = BATTLE_FORMAT_##fmt, .count = n, .strict = strict_, \
    .version = BATTLE_APP_VERSION_ACTION_LIMITS, .strictItems = items_, .mons = {__VA_ARGS__}}
#define E7M(item, ...) LMIP(item, SNORLAX, 0, 50, 100, 0, 0, __VA_ARGS__)
#define E7MP(item, pp, ...) LMIP(item, SNORLAX, 0, 50, 100, 0, pp, __VA_ARGS__)
    // The eight elements, Single, strict (abilities, moves, items).
    [250] = E7_LAB(SINGLE, 1, TRUE, TRUE,  // Choice Band: Scratch x1.5, then locked (Growl dimmed)
        {E7M(CHOICE_BAND, MOVE_SCRATCH, MOVE_GROWL)}, {E7M(NONE, MOVE_TACKLE)}),
    [251] = E7_LAB(SINGLE, 1, TRUE, TRUE,  // Choice Specs: Water Gun x1.5, then locked
        {E7M(CHOICE_SPECS, MOVE_WATER_GUN, MOVE_GROWL)}, {E7M(NONE, MOVE_TACKLE)}),
    [252] = E7_LAB(SINGLE, 1, TRUE, TRUE,  // Choice Scarf: Speed 60 x1.5 = 90 outruns 80, then locked
        {E7M(CHOICE_SCARF, MOVE_SCRATCH, MOVE_GROWL)}, {E7M(NONE, MOVE_TACKLE)}),
    [253] = E7_LAB(SINGLE, 1, TRUE, TRUE,  // Assault Vest: Growl never selectable; the foe's Water Gun on Sp. Def x1.5
        {E7M(ASSAULT_VEST, MOVE_GROWL, MOVE_SCRATCH)}, {E7M(NONE, MOVE_WATER_GUN)}),
    [254] = E7_LAB(SINGLE, 1, TRUE, TRUE,  // Taunt before the player acts: its Growl fails, then dimmed 2 turns
        {E7M(NONE, MOVE_GROWL, MOVE_SCRATCH)}, {E7MP(NONE, 1, MOVE_TAUNT)}),  // 1 PP: Taunt once
    [255] = E7_LAB(SINGLE, 1, TRUE, TRUE,  // Encore before the player acts: its Scratch replaced by Growl
        {E7M(NONE, MOVE_GROWL, MOVE_SCRATCH)}, {E7M(NONE, MOVE_ENCORE)}),
    [256] = E7_LAB(SINGLE, 1, TRUE, TRUE,  // Disable before the player acts: its Growl fails, then dimmed
        {E7M(NONE, MOVE_GROWL, MOVE_SCRATCH)}, {E7M(NONE, MOVE_DISABLE)}),
    [257] = E7_LAB(SINGLE, 1, TRUE, TRUE,  // Torment: Growl and Scratch by turns, until it leaves
        {E7M(NONE, MOVE_GROWL, MOVE_SCRATCH)}, {E7M(NONE, MOVE_TORMENT)}),
    // The nine combinations of M4-B1d-a.
    [258] = E7_LAB(SINGLE, 1, TRUE, TRUE,  // Choice + Taunt: locked on Growl, taunted: Struggle
        {E7M(CHOICE_BAND, MOVE_GROWL, MOVE_SCRATCH)}, {E7M(NONE, MOVE_TAUNT)}),
    [259] = E7_LAB(SINGLE, 1, TRUE, TRUE,  // Choice + Disable: the locked move disabled: Struggle
        {E7M(CHOICE_BAND, MOVE_SCRATCH, MOVE_GROWL)}, {E7M(NONE, MOVE_DISABLE)}),
    [260] = E7_LAB(SINGLE, 1, TRUE, TRUE,  // Choice + Encore: the lock and the encore on the same move
        {E7M(CHOICE_SCARF, MOVE_SCRATCH, MOVE_GROWL)}, {E7M(NONE, MOVE_ENCORE)}),
    [261] = E7_LAB(SINGLE, 1, TRUE, TRUE,  // Choice + Torment: the locked move every other turn, Struggle between
        {E7M(CHOICE_BAND, MOVE_SCRATCH, MOVE_GROWL)}, {E7M(NONE, MOVE_TORMENT)}),
    [262] = E7_LAB(SINGLE, 1, TRUE, TRUE,  // Encore + Disable on the foe's only move: Struggle
        {E7M(NONE, MOVE_ENCORE, MOVE_DISABLE, MOVE_SCRATCH)}, {E7M(NONE, MOVE_GROWL)}),
    [263] = E7_LAB(SINGLE, 1, TRUE, TRUE,  // Encore + Taunt on the foe's only (status) move: Struggle
        {E7M(NONE, MOVE_ENCORE, MOVE_TAUNT, MOVE_SCRATCH)}, {E7M(NONE, MOVE_GROWL)}),
    [264] = E7_LAB(SINGLE, 1, TRUE, TRUE,  // Encore while the move runs out of PP (2 PP): Encore ends, Struggle
        {E7M(NONE, MOVE_ENCORE, MOVE_SCRATCH)}, {E7MP(NONE, 2, MOVE_GROWL)}),
    [265] = E7_LAB(SINGLE, 1, TRUE, TRUE,  // Assault Vest with status moves only: Struggle from the first turn
        {E7M(ASSAULT_VEST, MOVE_GROWL, MOVE_HARDEN)}, {E7M(NONE, MOVE_TACKLE)}),
    [266] = E7_LAB(SINGLE, 1, TRUE, TRUE,  // Assault Vest + Encore
        {E7M(ASSAULT_VEST, MOVE_SCRATCH, MOVE_GROWL)}, {E7M(NONE, MOVE_ENCORE)}),
    // Leaving the field clears the limits.
    [267] = E7_LAB(SINGLE, 2, TRUE, TRUE,  // the Choice lock ends when Roar takes the holder out
        {E7M(CHOICE_BAND, MOVE_SCRATCH, MOVE_GROWL), E7M(NONE, MOVE_SCRATCH)},
        {E7M(NONE, MOVE_ROAR), E7M(NONE, MOVE_TACKLE)}),
    [268] = E7_LAB(SINGLE, 2, TRUE, TRUE,  // Taunt ends when the player switches out (the foe's 1 PP: once)
        {E7M(NONE, MOVE_GROWL, MOVE_SCRATCH), E7M(NONE, MOVE_SCRATCH)},
        {E7MP(NONE, 1, MOVE_TAUNT), E7M(NONE, MOVE_TACKLE)}),
    // Double and Triple: several commands in a row (the GC's AI picks the foes' targets).
    [269] = E7_LAB(DOUBLE, 2, TRUE, TRUE,
        {E7M(CHOICE_BAND, MOVE_SCRATCH, MOVE_GROWL), E7M(NONE, MOVE_GROWL, MOVE_SCRATCH)},
        {E7M(NONE, MOVE_TAUNT), E7M(NONE, MOVE_ENCORE)}),
    [270] = E7_LAB(TRIPLE, 3, TRUE, TRUE,
        {E7M(CHOICE_SPECS, MOVE_WATER_GUN, MOVE_GROWL), E7M(NONE, MOVE_GROWL, MOVE_SCRATCH),
         E7M(ASSAULT_VEST, MOVE_SCRATCH, MOVE_GROWL)},
        {E7M(NONE, MOVE_TAUNT), E7M(NONE, MOVE_DISABLE), E7M(NONE, MOVE_TORMENT)}),
    // The gate, Rotation, older versions and refusals.
    [271] = E7_LAB(SINGLE, 1, TRUE, TRUE,  // Oblivious on the foe closes the gate: Taunt not simulated, strict refuses
        {E7M(NONE, MOVE_TAUNT, MOVE_SCRATCH)}, {LMI(NONE, SLOWPOKE, 0, 50, 100, 0, MOVE_TACKLE)}),
    [272] = E7_LAB(SINGLE, 1, FALSE, FALSE,  // the same, not strict: Taunt cannot be chosen
        {E7M(NONE, MOVE_TAUNT, MOVE_SCRATCH)}, {LMI(NONE, SLOWPOKE, 0, 50, 100, 0, MOVE_TACKLE)}),
    [273] = E7_LAB(ROTATION, 3, TRUE, TRUE,  // Rotation: E7 never sent; strict refuses
        {E7M(NONE, MOVE_TAUNT, MOVE_SCRATCH), E7M(NONE, MOVE_SCRATCH), E7M(NONE, MOVE_SCRATCH)},
        {E7M(NONE, MOVE_TACKLE), E7M(NONE, MOVE_TACKLE), E7M(NONE, MOVE_TACKLE)}),
    [274] = E7_LAB(ROTATION, 3, FALSE, FALSE,  // the same, not strict: Taunt cannot be chosen
        {E7M(NONE, MOVE_TAUNT, MOVE_SCRATCH), E7M(NONE, MOVE_SCRATCH), E7M(NONE, MOVE_SCRATCH)},
        {E7M(NONE, MOVE_TACKLE), E7M(NONE, MOVE_TACKLE), E7M(NONE, MOVE_TACKLE)}),
    [275] = {BATTLE_FORMAT_SINGLE, 1, TRUE, {  // V23 with Choice Band, strict items: refused on the GBA
        {E7M(CHOICE_BAND, MOVE_SCRATCH, MOVE_GROWL)}, {E7M(NONE, MOVE_TACKLE)}}, E1_LAB_VERSION, 0,
        BWEATHER_NONE, 0, FALSE, BTERRAIN_NONE, 0, FALSE, TRUE},
    [276] = E7_LAB(SINGLE, 1, FALSE, FALSE,  // only Taunt behind a closed gate: no move the GC runs, refused on the GBA
        {E7M(NONE, MOVE_TAUNT)}, {LMI(NONE, SLOWPOKE, 0, 50, 100, 0, MOVE_TACKLE)}),
    [277] = E7_LAB(SINGLE, 1, FALSE, FALSE,  // Mental Herb on the foe closes the gate: the Band is not run, no lock
        {E7M(CHOICE_BAND, MOVE_SCRATCH, MOVE_GROWL)}, {E7M(MENTAL_HERB, MOVE_TACKLE)}),
    // Battle Frontier sets strict since E7 (CreateFacilityMon, sLabE1) against the coverage count's foe.
    [278] = E7_LAB(SINGLE, 1, TRUE, TRUE, {E7M(NONE, MOVE_NONE)}, {E7M(NONE, MOVE_TACKLE)}),  // set 491: Choice Band
    [279] = E7_LAB(SINGLE, 1, TRUE, TRUE, {E7M(NONE, MOVE_NONE)}, {E7M(NONE, MOVE_TACKLE)}),  // set 180: Choice Specs
    [280] = E7_LAB(SINGLE, 1, TRUE, TRUE, {E7M(NONE, MOVE_NONE)}, {E7M(NONE, MOVE_TACKLE)}),  // set 418: Choice Scarf
    [281] = E7_LAB(SINGLE, 1, TRUE, TRUE, {E7M(NONE, MOVE_NONE)}, {E7M(NONE, MOVE_TACKLE)}),  // set 279: Assault Vest
    [282] = E7_LAB(SINGLE, 1, TRUE, TRUE, {E7M(NONE, MOVE_NONE)}, {E7M(NONE, MOVE_TACKLE)}),  // set 316: Taunt
    [283] = E7_LAB(SINGLE, 1, TRUE, TRUE, {E7M(NONE, MOVE_NONE)}, {E7M(NONE, MOVE_TACKLE)}),  // set 426: Encore
    [284] = E7_LAB(SINGLE, 1, TRUE, TRUE, {E7M(NONE, MOVE_NONE)}, {E7M(NONE, MOVE_TACKLE)}),  // set 25: Disable
#undef E7_LAB
#undef E7M
#undef E7MP
    // M4-B1g (gba-gc-extension docs/b1g-switch-order.md): several switches chosen in
    // one turn. Doubles hold two reserves a side, the Triple too (Pokemon 4 and 5:
    // sLabReserves). The player's left switches to the first reserve, its right to
    // the second; the GC's AI never chooses a switch, so the foe's stay in. V25 but L286.
#define SW_LAB(fmt, n, version_, ...) {.format = BATTLE_FORMAT_##fmt, .count = n, .strict = TRUE, \
    .version = version_, .strictItems = TRUE, .mons = {__VA_ARGS__}}
#define V24 BATTLE_APP_VERSION_ACTION_LIMITS
#define V25 BATTLE_APP_VERSION_SWITCH_ORDER
#define SWM(species, num, ...) LMI(NONE, species, num, 50, 100, 0, __VA_ARGS__)
#define SW_LEAD SWM(SNORLAX, 0, MOVE_HARDEN)
#define SW_FOES {SW_LEAD, SW_LEAD, SW_LEAD}
    [285] = SW_LAB(DOUBLE, 4, V25,  // left (Speed 50) to Drizzle, right (100) to Drought: left first, sun stays
        {SW_LEAD, SW_LEAD, SWM(POLITOED, 2, MOVE_HARDEN)}, SW_FOES),
    [286] = SW_LAB(DOUBLE, 4, V24,  // the same in V24: right first, rain stays
        {SW_LEAD, SW_LEAD, SWM(POLITOED, 2, MOVE_HARDEN)}, SW_FOES),
    [287] = SW_LAB(DOUBLE, 4, V25,  // left faster: left first in either version
        {SW_LEAD, SW_LEAD, SWM(POLITOED, 2, MOVE_HARDEN)}, SW_FOES),
    [288] = SW_LAB(DOUBLE, 4, V25,  // Electric Surge, then Psychic Surge from the faster right
        {SW_LEAD, SW_LEAD, SWM(TAPU_KOKO, 0, MOVE_HARDEN)}, SW_FOES),
    [289] = SW_LAB(DOUBLE, 4, V25,  // two Intimidates: both foes at -2
        {SW_LEAD, SW_LEAD, SWM(GYARADOS, 0, MOVE_HARDEN)}, SW_FOES),
    [290] = SW_LAB(DOUBLE, 4, V25,  // equal Speeds: left first, nothing drawn for it
        {SW_LEAD, SW_LEAD, SWM(POLITOED, 2, MOVE_HARDEN)}, SW_FOES),
    [291] = SW_LAB(DOUBLE, 4, V25,  // one switch: its rain lets the Swift Swim foe (40) move before the other (60)
        {SW_LEAD, SW_LEAD, SWM(POLITOED, 2, MOVE_HARDEN)}, {SWM(LUDICOLO, 0, MOVE_HARDEN), SW_LEAD, SW_LEAD}),
    [292] = SW_LAB(DOUBLE, 4, V25,  // both leads faint: the replacements' abilities by their Speed (Drought 90, Drizzle 60)
        {LMI(NONE, MAGIKARP, 0, 50, 1, STATUS1_POISON, MOVE_HARDEN), LMI(NONE, MAGIKARP, 0, 50, 1, STATUS1_POISON, MOVE_HARDEN),
         SWM(POLITOED, 2, MOVE_HARDEN)}, SW_FOES),
    [293] = SW_LAB(SINGLE, 2, V25,  // a pivot move is a move: U-turn, then Drizzle
        {SWM(SNORLAX, 0, MOVE_U_TURN), SWM(POLITOED, 2, MOVE_HARDEN)}, {SW_LEAD, SW_LEAD}),
    [294] = SW_LAB(SINGLE, 3, V25,  // the player's switch, then the foe's Roar takes the entrant out again
        {SW_LEAD, SWM(POLITOED, 2, MOVE_HARDEN), SW_LEAD}, {SWM(SNORLAX, 0, MOVE_ROAR), SW_LEAD, SW_LEAD}),
    [295] = SW_LAB(TRIPLE, 5, V25,  // Triple keeps the Speed order (no Expansion reference): right first, rain stays
        {SW_LEAD, SW_LEAD, SW_LEAD}, SW_FOES),
    [296] = SW_LAB(DOUBLE, 4, V25,  // Choice Scarf at V25: locked, both switch, back in: free again
        {LMI(CHOICE_SCARF, SNORLAX, 0, 50, 100, 0, MOVE_SCRATCH, MOVE_GROWL), SW_LEAD, SWM(POLITOED, 2, MOVE_HARDEN)}, SW_FOES),
#undef SW_LAB
#undef V24
#undef V25
#undef SW_FOES
    // M4-B1k (gba-gc-extension docs/b1k-v26-dolphin.md): the E8 Labs. Request V26 and
    // exporter generation 4 (sLabE1). Everyone is Snorlax
    // (Immunity) unless named; stats in sLabE1; the written plans are in
    // test/battle/gc_e8_lab_reference.c, which plays them in this build. A foe knows
    // one move (or one with PP), so that its turns are known. Nobody's attack is
    // rolled: it misses its mark by type or ability, or knocks out.
#define E8_LAB(fmt, n, strict_, ...) {.format = BATTLE_FORMAT_##fmt, .count = n, .strict = strict_, \
    .version = BATTLE_APP_VERSION_RECOVERY, .strictItems = strict_, .mons = {__VA_ARGS__}}
#define E8M(hp, status, ...) LMI(NONE, SNORLAX, 0, 50, hp, status, __VA_ARGS__)
#define E8I(item, status, ...) LMI(item, SNORLAX, 0, 50, 100, status, __VA_ARGS__)
#define E8H E8M(100, 0, MOVE_HARDEN)
#define SLP(n) STATUS1_SLEEP_TURN(n)
    // The seven moves.
    [297] = E8_LAB(SINGLE, 2, TRUE,  // Roost: healed and grounded: knocked out by Earthquake; the next one heals twice
        {LMI(NONE, SKARMORY, 0, 50, 25, 0, MOVE_ROOST, MOVE_HARDEN),
         LMI(NONE, SKARMORY, 0, 50, 25, 0, MOVE_ROOST, MOVE_HARDEN, MOVE_EARTHQUAKE)},
        {E8M(100, 0, MOVE_EARTHQUAKE), E8H}),
    [298] = E8_LAB(SINGLE, 1, TRUE,  // Rest: two turns lost, the third acts
        {E8M(25, 0, MOVE_REST, MOVE_EARTHQUAKE)}, {E8H}),
    [299] = E8_LAB(SINGLE, 2, TRUE,  // Wish: the one who switched in gets it, then the user itself
        {E8M(25, 0, MOVE_WISH, MOVE_HARDEN), E8M(10, 0, MOVE_HARDEN, MOVE_EARTHQUAKE)}, {E8H, E8H}),
    [300] = E8_LAB(SINGLE, 1, TRUE,  // Pain Split: both HP bars
        {E8M(10, 0, MOVE_PAIN_SPLIT, MOVE_EARTHQUAKE)}, {E8H}),
    [301] = E8_LAB(SINGLE, 1, TRUE,  // Strength Sap: Attack 101, then 67
        {E8M(25, 0, MOVE_STRENGTH_SAP, MOVE_EARTHQUAKE)}, {E8H}),
    [302] = E8_LAB(SINGLE, 2, TRUE,  // Leech Seed: the seeder heals, then whoever took its place
        {E8M(25, 0, MOVE_LEECH_SEED, MOVE_HARDEN), E8M(10, 0, MOVE_HARDEN, MOVE_EARTHQUAKE)}, {E8H, E8H}),
    [303] = E8_LAB(SINGLE, 2, TRUE,  // Sleep Talk: Earthquake called twice, the PP its own
        {E8M(100, SLP(4), MOVE_SLEEP_TALK, MOVE_EARTHQUAKE), E8H}, {E8H, E8H}),
    // Rest.
    [304] = E8_LAB(SINGLE, 1, TRUE,  // over a burn
        {E8M(25, STATUS1_BURN, MOVE_REST, MOVE_EARTHQUAKE)}, {E8H}),
    [305] = E8_LAB(SINGLE, 1, TRUE,  // over poison; the waking turn acts (Pain Split), and Rest again
        {LMI(NONE, PIDGEOT, 0, 50, 25, STATUS1_POISON, MOVE_REST, MOVE_PAIN_SPLIT, MOVE_EARTHQUAKE)},
        {E8M(10, 0, MOVE_HARDEN)}),
    [306] = E8_LAB(SINGLE, 2, TRUE,  // out and back while asleep
        {E8M(25, 0, MOVE_REST, MOVE_EARTHQUAKE), E8H}, {E8H, E8H}),
    [307] = E8_LAB(SINGLE, 3, TRUE,  // Rest fails: full HP, Insomnia, Electric Terrain; then it works
        {E8M(100, 0, MOVE_REST, MOVE_HARDEN), LMI(NONE, HOOTHOOT, 0, 50, 25, 0, MOVE_REST, MOVE_HARDEN),
         E8M(25, 0, MOVE_REST, MOVE_HARDEN)},
        {E8M(100, 0, MOVE_ELECTRIC_TERRAIN), E8H, E8H}),
    // Sleep Talk calls each move of the first half.
    [308] = E8_LAB(SINGLE, 1, TRUE, {LMI(NONE, SKARMORY, 0, 50, 10, SLP(4), MOVE_SLEEP_TALK, MOVE_ROOST)}, {E8H}),
    [309] = E8_LAB(SINGLE, 1, TRUE, {E8M(10, SLP(4), MOVE_SLEEP_TALK, MOVE_WISH)}, {E8H}),
    [310] = E8_LAB(SINGLE, 1, TRUE, {E8M(10, SLP(4), MOVE_SLEEP_TALK, MOVE_PAIN_SPLIT)}, {E8H}),
    [311] = E8_LAB(SINGLE, 1, TRUE, {E8M(10, SLP(4), MOVE_SLEEP_TALK, MOVE_STRENGTH_SAP)}, {E8H}),
    [312] = E8_LAB(SINGLE, 1, TRUE, {E8M(10, SLP(4), MOVE_SLEEP_TALK, MOVE_LEECH_SEED)}, {E8H}),
    [313] = E8_LAB(SINGLE, 3, TRUE,  // nothing to call; a move without PP (sLabNoPP); awake
        {E8M(100, SLP(4), MOVE_SLEEP_TALK), E8M(100, SLP(4), MOVE_SLEEP_TALK, MOVE_HARDEN),
         E8M(100, SLP(2), MOVE_SLEEP_TALK, MOVE_HARDEN)}, {E8H, E8H, E8H}),
    // Sleep Talk with each of E7's eight limits. Latias (Levitate): Earthquake never lands.
    [314] = E8_LAB(SINGLE, 1, TRUE, {E8I(CHOICE_BAND, SLP(3), MOVE_SLEEP_TALK, MOVE_HARDEN)}, {E8H}),
    [315] = E8_LAB(SINGLE, 1, TRUE, {E8I(CHOICE_SPECS, SLP(3), MOVE_SLEEP_TALK, MOVE_HARDEN)}, {E8H}),
    [316] = E8_LAB(SINGLE, 1, TRUE, {E8I(CHOICE_SCARF, SLP(3), MOVE_SLEEP_TALK, MOVE_HARDEN)}, {E8H}),
    [317] = E8_LAB(SINGLE, 1, TRUE, {E8I(ASSAULT_VEST, SLP(3), MOVE_SLEEP_TALK, MOVE_EARTHQUAKE)},
        {LMI(NONE, LATIAS, 0, 50, 100, 0, MOVE_HARDEN)}),
    [318] = E8_LAB(SINGLE, 1, TRUE, {E8M(100, SLP(4), MOVE_SLEEP_TALK, MOVE_EARTHQUAKE)},
        {LMI(NONE, LATIAS, 0, 50, 100, 0, MOVE_TAUNT)}),
    // Encore does not take Sleep Talk (turn 1); awake, it holds the user on Harden and closes Sleep Talk.
    [319] = E8_LAB(SINGLE, 1, TRUE, {E8M(100, SLP(2), MOVE_SLEEP_TALK, MOVE_HARDEN)}, {E8M(100, 0, MOVE_ENCORE)}),
    [320] = E8_LAB(SINGLE, 1, TRUE, {E8M(100, SLP(4), MOVE_SLEEP_TALK, MOVE_HARDEN)}, {E8M(100, 0, MOVE_DISABLE)}),
    [321] = E8_LAB(SINGLE, 1, TRUE, {E8M(100, SLP(4), MOVE_SLEEP_TALK, MOVE_HARDEN)}, {E8M(100, 0, MOVE_TORMENT)}),
    // Doubles.
    [322] = E8_LAB(DOUBLE, 2, TRUE,  // which foe the called Pain Split takes is drawn
        {E8M(10, SLP(4), MOVE_SLEEP_TALK, MOVE_PAIN_SPLIT), E8H}, {E8H, E8M(50, 0, MOVE_HARDEN)}),
    [323] = E8_LAB(DOUBLE, 2, TRUE,  // all seven moves on both sides (the GC's AI chooses the foes')
        {LMI(NONE, SKARMORY, 0, 50, 50, 0, MOVE_REST, MOVE_SLEEP_TALK, MOVE_ROOST, MOVE_WISH),
         E8M(50, 0, MOVE_PAIN_SPLIT, MOVE_STRENGTH_SAP, MOVE_LEECH_SEED, MOVE_HARDEN)},
        {LMI(NONE, SKARMORY, 0, 50, 50, 0, MOVE_REST, MOVE_SLEEP_TALK, MOVE_ROOST, MOVE_WISH),
         E8M(50, 0, MOVE_PAIN_SPLIT, MOVE_STRENGTH_SAP, MOVE_LEECH_SEED, MOVE_HARDEN)}),
    // A candidate the GC does not run (Snore): strict refuses the battle; L327, not strict, draws it.
    [324] = E8_LAB(SINGLE, 1, TRUE, {E8M(100, SLP(4), MOVE_SLEEP_TALK, MOVE_SNORE, MOVE_HARDEN)}, {E8H}),
    [325] = E8_LAB(SINGLE, 3, TRUE,  // a long battle: PP by PP
        {E8M(100, 0, MOVE_REST, MOVE_SLEEP_TALK, MOVE_STRENGTH_SAP, MOVE_LEECH_SEED),
         LMI(NONE, SKARMORY, 0, 50, 100, 0, MOVE_ROOST, MOVE_REST, MOVE_SLEEP_TALK, MOVE_SCRATCH),
         E8M(100, 0, MOVE_WISH, MOVE_PAIN_SPLIT, MOVE_REST, MOVE_SCRATCH)},
        {E8M(100, 0, MOVE_REST, MOVE_SLEEP_TALK, MOVE_STRENGTH_SAP, MOVE_LEECH_SEED),
         LMI(NONE, SKARMORY, 0, 50, 100, 0, MOVE_ROOST, MOVE_REST, MOVE_SLEEP_TALK, MOVE_SCRATCH),
         E8M(100, 0, MOVE_WISH, MOVE_PAIN_SPLIT, MOVE_REST, MOVE_SCRATCH)}),
    [326] = {.format = BATTLE_FORMAT_DOUBLE, .count = 4, .strict = TRUE, .version = BATTLE_APP_VERSION_RECOVERY,
        .strictItems = TRUE, .mons = {  // L296 (V25's switch order, E7's Choice lock) at V26
        {LMI(CHOICE_SCARF, SNORLAX, 0, 50, 100, 0, MOVE_SCRATCH, MOVE_GROWL), SW_LEAD, SWM(POLITOED, 2, MOVE_HARDEN)},
        {SW_LEAD, SW_LEAD, SW_LEAD}}},
    // Added to the 30 planned Labs.
    [327] = E8_LAB(SINGLE, 2, FALSE,  // two sleepers: six draws
        {E8M(100, SLP(4), MOVE_SLEEP_TALK, MOVE_SNORE, MOVE_HARDEN), E8M(100, SLP(4), MOVE_SLEEP_TALK, MOVE_SNORE, MOVE_HARDEN)},
        {E8H, E8H}),
    [328] = E8_LAB(SINGLE, 1, TRUE,  // three moves to draw from
        {LMI(NONE, SKARMORY, 0, 50, 10, SLP(3), MOVE_SLEEP_TALK, MOVE_ROOST, MOVE_WISH, MOVE_HARDEN)}, {E8H}),
    [329] = E8_LAB(SINGLE, 1, TRUE,  // the foe's Sleep Talk (Strength Sap has no PP: sLabNoPP)
        {E8H}, {E8M(10, SLP(4), MOVE_SLEEP_TALK, MOVE_STRENGTH_SAP)}),
#undef E8_LAB
#undef E8M
#undef E8I
#undef E8H
#undef SLP
};
#undef LM
#undef LMC
#undef E1_LAB_VERSION
#define LAB_FIXTURE_COUNT (ARRAY_COUNT(sLabFixtures) - 1)
// "LAB" + fixture: the GC's seed. M4-B1d-c: Labs past 255 (the E7 Labs, L250 on)
// go on counting from the same base (0x4C414300 = L256), so L01-L255 keep their ids.
#define LAB_BATTLE_ID(fixture) (0x4C414200u + (fixture))

// M4-B1d-0d: what the E1 Labs (L194 on) need and a LabMon cannot say. The
// table is read only for those Labs; L01-L193 are built as before.
#define LAB_E1_FIRST 194
#define LAB_E1_OT_ID 0x12345678  // the coverage count's Frontier sets use it too
struct LabE1Mon
{
    bool8 hasIvs, hasFriendship, isSet, factory;
    u8 ivs[NUM_STATS];   // HP, Atk, Def, SpA, SpD, Spe
    u8 friendship;
    u16 maxHp, atk, def, spa, spd, spe;  // 0: as calculated
    u16 set;             // isSet: gBattleFrontierMons[set] by CreateFacilityMon, the facility's own generator
};
struct LabE1
{
    u8 generation;       // 0: FGC_EXPORT_GENERATION
    struct LabE1Mon mons[2][3];
};
#define ST(h, a, d, sa, sd, s) .maxHp = h, .atk = a, .def = d, .spa = sa, .spd = sd, .spe = s
#define IV(h, a, d, sa, sd, s) .hasIvs = TRUE, .ivs = {h, a, d, sa, sd, s}
#define FR(f) .hasFriendship = TRUE, .friendship = f
#define SET(n) .isSet = TRUE, .set = n
#define IV_FIRE IV(30, 31, 30, 30, 31, 30)
#define PLAYER_STATS ST(200, 100, 100, 100, 100, 100)
#define FOE_STATS ST(120, 60, 100, 100, 100, 1)
#define LOW_FOE ST(100, 60, 100, 100, 100, 1)    // Beast Boost Labs: knocked out at 1 HP
#define LAST_FOE ST(60, 60, 100, 100, 100, 1)    // Beast Boost Labs: the foe's reserve
#define PARTNER ST(200, 100, 100, 100, 100, 1)
#define BEAST(a, d, sa, sd, s) {{{ST(200, a, d, sa, sd, s)}, {PARTNER}}, {{LOW_FOE}, {LAST_FOE}}}
static const struct LabE1 sLabE1[] = {
    [194 - LAB_E1_FIRST] = {0, {{{IV_FIRE, PLAYER_STATS}}, {{FOE_STATS}}}},
    [195 - LAB_E1_FIRST] = {0, {{{IV(30, 30, 30, 30, 30, 30), PLAYER_STATS}}, {{FOE_STATS}}}},
    [196 - LAB_E1_FIRST] = {0, {{{IV_FIRE, PLAYER_STATS}}, {{FOE_STATS}}}},
    [197 - LAB_E1_FIRST] = {0, {{{IV_FIRE, PLAYER_STATS}}, {{FOE_STATS}}}},
    [198 - LAB_E1_FIRST] = {0, {{{IV(30, 31, 30, 31, 30, 31), ST(60, 100, 50, 100, 100, 100)}},
                                {{ST(120, 100, 100, 100, 100, 1)}}}},
    [199 - LAB_E1_FIRST] = {0, {{{IV(3, 3, 3, 3, 3, 3), PLAYER_STATS}}, {{FOE_STATS}}}},
    [200 - LAB_E1_FIRST] = {0, {{{IV_FIRE, PLAYER_STATS}}, {{FOE_STATS}}}},
    [201 - LAB_E1_FIRST] = {0, {{{IV_FIRE, PLAYER_STATS}}, {{FOE_STATS}}}},
    [202 - LAB_E1_FIRST] = {0, {{{FR(255), PLAYER_STATS}}, {{FOE_STATS}}}},
    [203 - LAB_E1_FIRST] = {0, {{{FR(0), PLAYER_STATS}}, {{ST(20, 60, 100, 100, 100, 1)}}}},
    [204 - LAB_E1_FIRST] = {0, {{{FR(0), PLAYER_STATS}}, {{FOE_STATS}}}},
    [205 - LAB_E1_FIRST] = {0, {{{FR(255), PLAYER_STATS}}, {{ST(20, 60, 100, 100, 100, 1)}}}},
    [206 - LAB_E1_FIRST] = {0, {{{FR(127), PLAYER_STATS}}, {{FOE_STATS}}}},
    [207 - LAB_E1_FIRST] = {0, {{{FR(55), PLAYER_STATS}}, {{FOE_STATS}}}},
    [208 - LAB_E1_FIRST] = {0, {{{FR(2), PLAYER_STATS}}, {{ST(20, 60, 100, 100, 100, 1)}}}},
    [209 - LAB_E1_FIRST] = {0, {{{FR(255), PLAYER_STATS}}, {{ST(160, 60, 100, 100, 100, 1)}}}},
    [210 - LAB_E1_FIRST] = {0, BEAST(100, 100, 100, 100, 100)},
    [211 - LAB_E1_FIRST] = {0, BEAST(100, 120, 120, 100, 100)},
    [212 - LAB_E1_FIRST] = {0, BEAST(100, 100, 120, 120, 100)},
    [213 - LAB_E1_FIRST] = {0, BEAST(120, 100, 100, 100, 120)},
    [214 - LAB_E1_FIRST] = {0, BEAST(120, 100, 100, 100, 121)},
    [215 - LAB_E1_FIRST] = {0, BEAST(100, 100, 100, 130, 100)},
    [216 - LAB_E1_FIRST] = {0, BEAST(100, 80, 120, 80, 80)},
    [217 - LAB_E1_FIRST] = {0, {{{ST(200, 150, 80, 80, 80, 100)}, {PARTNER}, {PARTNER}}, {{LOW_FOE}, {LOW_FOE}, {LAST_FOE}}}},
    [218 - LAB_E1_FIRST] = {0, {{{ST(200, 200, 50, 150, 50, 100)}, {PARTNER}, {PARTNER}}, {{LOW_FOE}, {LOW_FOE}, {LAST_FOE}}}},
    [219 - LAB_E1_FIRST] = {0, {{{ST(200, 200, 50, 150, 50, 100)}, {PARTNER}, {PARTNER}}, {{LOW_FOE}, {LOW_FOE}, {LAST_FOE}}}},
    [220 - LAB_E1_FIRST] = {0, {{{ST(200, 200, 50, 150, 50, 100)}, {PARTNER}, {PARTNER}}, {{LOW_FOE}, {LOW_FOE}, {LAST_FOE}}}},
    [221 - LAB_E1_FIRST] = {0, BEAST(100, 100, 100, 100, 100)},
    [222 - LAB_E1_FIRST] = {0, BEAST(100, 100, 100, 100, 100)},
    [223 - LAB_E1_FIRST] = {0, BEAST(100, 100, 100, 100, 100)},
    [224 - LAB_E1_FIRST] = {0, BEAST(100, 100, 100, 100, 100)},
    [225 - LAB_E1_FIRST] = {0, BEAST(100, 100, 100, 100, 100)},
    [226 - LAB_E1_FIRST] = {0, {{{ST(200, 200, 50, 150, 50, 100)}, {PARTNER}, {PARTNER}}, {{LOW_FOE}, {LOW_FOE}, {LAST_FOE}}}},
    [227 - LAB_E1_FIRST] = {0, BEAST(100, 100, 100, 100, 100)},
    [228 - LAB_E1_FIRST] = {0, {{{PLAYER_STATS}}, {{FOE_STATS}}}},
    [229 - LAB_E1_FIRST] = {0, {{{PLAYER_STATS}}, {{FOE_STATS}}}},
    [230 - LAB_E1_FIRST] = {0, {{{PLAYER_STATS}}, {{FOE_STATS}}}},
    [231 - LAB_E1_FIRST] = {0, {{{PLAYER_STATS}}, {{FOE_STATS}}}},
    [232 - LAB_E1_FIRST] = {0, {{{PLAYER_STATS}}, {{FOE_STATS}}}},
    [233 - LAB_E1_FIRST] = {0, {{{PLAYER_STATS}}, {{FOE_STATS}}}},
#define GENERATIONS {{{IV_FIRE, PLAYER_STATS}, {PARTNER}}, {{ST(150, 200, 100, 100, 100, 1)}, {ST(100, 60, 100, 100, 100, 1)}}}
    [234 - LAB_E1_FIRST] = {0, GENERATIONS},
    [235 - LAB_E1_FIRST] = {FGC_EXPORT_GENERATION_BASE, GENERATIONS},
    [236 - LAB_E1_FIRST] = {FGC_EXPORT_GENERATION_E1, GENERATIONS},
    [237 - LAB_E1_FIRST] = {0, GENERATIONS},
#undef GENERATIONS
    [238 - LAB_E1_FIRST] = {0, {{{FR(255), PLAYER_STATS}}, {{FOE_STATS}}}},
    [239 - LAB_E1_FIRST] = {0, {{{SET(0)}}}},
    [240 - LAB_E1_FIRST] = {0, {{{SET(880)}}}},
    [241 - LAB_E1_FIRST] = {0, {{{SET(880), .factory = TRUE}}}},
    [242 - LAB_E1_FIRST] = {0, {{{SET(1174)}}}},
    [243 - LAB_E1_FIRST] = {0, {{{SET(1208)}}}},
    [244 - LAB_E1_FIRST] = {0, {{{SET(1132)}}}},
    [245 - LAB_E1_FIRST] = {0, {{{SET(159)}}}},
    [246 - LAB_E1_FIRST] = {0, {{{SET(605)}}}},
    [247 - LAB_E1_FIRST] = {0, {{{SET(159)}}}},
    [248 - LAB_E1_FIRST] = {0, {{{SET(159)}}}},
    [249 - LAB_E1_FIRST] = {0, {{{SET(605)}}}},
    // M4-B1d-c: the E7 Labs. 999 HP: no knockout in the planned turns (the
    // plan ends with a forfeit); Attack, Defense, Sp. Atk, Sp. Def 100. The
    // player at Speed 100 and the foe at 50 unless named.
#define E7S(speed) ST(999, 100, 100, 100, 100, speed)
#define E7P E7S(100)
#define E7F E7S(50)
#define E7_PAIR {{{E7P}}, {{E7F}}}
#define E7_SLOW {{{E7S(50)}}, {{E7S(100)}}}  // the foe moves first
#define SET_FOE ST(150, 100, 100, 100, 100, 50)               // a set's foe: the battle ends
    [250 - LAB_E1_FIRST] = {0, E7_PAIR},
    [251 - LAB_E1_FIRST] = {0, E7_PAIR},
    [252 - LAB_E1_FIRST] = {0, {{{E7S(60)}}, {{E7S(80)}}}},
    [253 - LAB_E1_FIRST] = {0, E7_PAIR},
    [254 - LAB_E1_FIRST] = {0, E7_SLOW},
    [255 - LAB_E1_FIRST] = {0, E7_SLOW},
    [256 - LAB_E1_FIRST] = {0, E7_SLOW},
    [257 - LAB_E1_FIRST] = {0, E7_SLOW},
    [258 - LAB_E1_FIRST] = {0, E7_PAIR},
    [259 - LAB_E1_FIRST] = {0, E7_PAIR},
    [260 - LAB_E1_FIRST] = {0, E7_SLOW},
    [261 - LAB_E1_FIRST] = {0, E7_PAIR},
    [262 - LAB_E1_FIRST] = {0, E7_PAIR},
    [263 - LAB_E1_FIRST] = {0, E7_PAIR},
    [264 - LAB_E1_FIRST] = {0, E7_PAIR},
    [265 - LAB_E1_FIRST] = {0, E7_PAIR},
    [266 - LAB_E1_FIRST] = {0, E7_SLOW},
    [267 - LAB_E1_FIRST] = {0, {{{E7P}, {E7P}}, {{E7F}, {E7F}}}},
    [268 - LAB_E1_FIRST] = {0, {{{E7S(50)}, {E7S(50)}}, {{E7S(100)}, {E7F}}}},
    [269 - LAB_E1_FIRST] = {0, {{{E7P}, {E7S(90)}}, {{E7F}, {E7S(40)}}}},
    [270 - LAB_E1_FIRST] = {0, {{{E7P}, {E7S(90)}, {E7S(80)}}, {{E7F}, {E7S(40)}, {E7S(30)}}}},
    [271 - LAB_E1_FIRST] = {0, E7_PAIR},
    [272 - LAB_E1_FIRST] = {0, E7_PAIR},
    [273 - LAB_E1_FIRST] = {0, {{{E7P}, {E7P}, {E7P}}, {{E7F}, {E7F}, {E7F}}}},
    [274 - LAB_E1_FIRST] = {0, {{{E7P}, {E7P}, {E7P}}, {{E7F}, {E7F}, {E7F}}}},
    [275 - LAB_E1_FIRST] = {0, E7_PAIR},
    [276 - LAB_E1_FIRST] = {0, E7_PAIR},
    [277 - LAB_E1_FIRST] = {0, E7_PAIR},
    [278 - LAB_E1_FIRST] = {0, {{{SET(491)}}, {{SET_FOE}}}},
    [279 - LAB_E1_FIRST] = {0, {{{SET(180)}}, {{SET_FOE}}}},
    [280 - LAB_E1_FIRST] = {0, {{{SET(418)}}, {{SET_FOE}}}},
    [281 - LAB_E1_FIRST] = {0, {{{SET(279)}}, {{SET_FOE}}}},
    [282 - LAB_E1_FIRST] = {0, {{{SET(316)}}, {{SET_FOE}}}},
    [283 - LAB_E1_FIRST] = {0, {{{SET(426)}}, {{SET_FOE}}}},
    [284 - LAB_E1_FIRST] = {0, {{{SET(25)}}, {{SET_FOE}}}},
    // M4-B1g: the switch order Labs (their fourth and fifth Pokemon: sLabReserves).
#define SW_SPEEDS(left, right) {{{E7S(left)}, {E7S(right)}, {E7F}}, {{E7S(40)}, {E7S(60)}, {E7F}}}
    [285 - LAB_E1_FIRST] = {0, SW_SPEEDS(50, 100)},
    [286 - LAB_E1_FIRST] = {0, SW_SPEEDS(50, 100)},
    [287 - LAB_E1_FIRST] = {0, SW_SPEEDS(100, 50)},
    [288 - LAB_E1_FIRST] = {0, SW_SPEEDS(50, 100)},
    [289 - LAB_E1_FIRST] = {0, SW_SPEEDS(50, 100)},
    [290 - LAB_E1_FIRST] = {0, SW_SPEEDS(100, 100)},
    [291 - LAB_E1_FIRST] = {0, SW_SPEEDS(50, 30)},
    [292 - LAB_E1_FIRST] = {0, {{{E7S(50)}, {E7S(100)}, {E7S(60)}}, {{E7S(40)}, {E7S(60)}, {E7F}}}},
    [293 - LAB_E1_FIRST] = {0, {{{E7P}, {E7F}}, {{E7F}, {E7F}}}},
    [294 - LAB_E1_FIRST] = {0, {{{E7F}, {E7F}, {E7F}}, {{E7P}, {E7F}, {E7F}}}},
    [295 - LAB_E1_FIRST] = {0, {{{E7S(50)}, {E7S(70)}, {E7S(100)}}, {{E7S(40)}, {E7S(60)}, {E7F}}}},
    [296 - LAB_E1_FIRST] = {0, SW_SPEEDS(50, 100)},
#undef SW_SPEEDS
    // M4-B1k: the E8 Labs, exporter generation 4 (FGC_EXPORT_GENERATION_E8).
    // Attack 300 against E8G's Defense 1: Earthquake knocks out at any roll.
#define E8S(hp, a, d, speed) {ST(hp, a, d, 100, 100, speed)}
#define E8G(hp) E8S(hp, 100, 1, 50)
#define E8_L(...) {FGC_EXPORT_GENERATION_E8, {__VA_ARGS__}}
    [297 - LAB_E1_FIRST] = E8_L({E8S(400, 100, 1, 100), E8S(400, 300, 100, 100)}, {E8S(400, 300, 1, 10), E8G(600)}),
    [298 - LAB_E1_FIRST] = E8_L({E8S(400, 300, 100, 100)}, {E8G(600)}),
    [299 - LAB_E1_FIRST] = E8_L({E8S(401, 100, 100, 100), E8S(900, 300, 100, 100)}, {E8G(600), E8G(600)}),
    [300 - LAB_E1_FIRST] = E8_L({E8S(700, 300, 100, 100)}, {E8G(601)}),
    [301 - LAB_E1_FIRST] = E8_L({E8S(400, 300, 100, 100)}, {E8S(600, 101, 1, 50)}),
    [302 - LAB_E1_FIRST] = E8_L({E8S(400, 100, 100, 100), E8S(500, 300, 100, 100)}, {E8G(600), E8G(600)}),
    [303 - LAB_E1_FIRST] = E8_L({E8S(400, 300, 100, 100), E8S(400, 100, 100, 100)}, {E8G(600), E8G(600)}),
    [304 - LAB_E1_FIRST] = E8_L({E8S(400, 300, 100, 100)}, {E8G(600)}),
    [305 - LAB_E1_FIRST] = E8_L({E8S(320, 300, 100, 100)}, {E8G(600)}),
    [306 - LAB_E1_FIRST] = E8_L({E8S(400, 300, 100, 100), E8S(400, 100, 100, 100)}, {E8G(600), E8G(600)}),
    [307 - LAB_E1_FIRST] = E8_L({E8S(400, 100, 100, 100), E8S(320, 100, 100, 100), E8S(400, 100, 100, 100)},
                                {E8G(600), E8G(600), E8G(600)}),
    [308 - LAB_E1_FIRST] = E8_L({E8S(400, 100, 100, 100)}, {E8G(600)}),
    [309 - LAB_E1_FIRST] = E8_L({E8S(400, 100, 100, 100)}, {E8G(600)}),
    [310 - LAB_E1_FIRST] = E8_L({E8S(400, 100, 100, 100)}, {E8G(600)}),
    [311 - LAB_E1_FIRST] = E8_L({E8S(400, 100, 100, 100)}, {E8S(600, 101, 1, 50)}),
    [312 - LAB_E1_FIRST] = E8_L({E8S(400, 100, 100, 100)}, {E8G(600)}),
    [313 - LAB_E1_FIRST] = E8_L({E8S(400, 100, 100, 100), E8S(400, 100, 100, 100), E8S(400, 100, 100, 100)},
                                {E8G(600), E8G(600), E8G(600)}),
    [314 - LAB_E1_FIRST] = E8_L({E8S(400, 100, 100, 100)}, {E8G(600)}),
    [315 - LAB_E1_FIRST] = E8_L({E8S(400, 100, 100, 100)}, {E8G(600)}),
    [316 - LAB_E1_FIRST] = E8_L({E8S(400, 100, 100, 60)}, {E8S(600, 100, 1, 80)}),
    [317 - LAB_E1_FIRST] = E8_L({E8S(400, 100, 100, 100)}, {E8G(600)}),
    [318 - LAB_E1_FIRST] = E8_L({E8S(400, 100, 100, 100)}, {E8G(600)}),
    [319 - LAB_E1_FIRST] = E8_L({E8S(400, 100, 100, 100)}, {E8G(600)}),
    [320 - LAB_E1_FIRST] = E8_L({E8S(400, 100, 100, 100)}, {E8G(600)}),
    [321 - LAB_E1_FIRST] = E8_L({E8S(400, 100, 100, 100)}, {E8G(600)}),
    [322 - LAB_E1_FIRST] = E8_L({E8S(400, 100, 100, 100), E8S(400, 100, 100, 90)}, {E8G(600), E8S(600, 100, 1, 40)}),
    [323 - LAB_E1_FIRST] = E8_L({E8S(400, 100, 100, 100), E8S(400, 100, 100, 90)},
                                {E8S(600, 101, 100, 80), E8S(600, 120, 100, 70)}),
    [324 - LAB_E1_FIRST] = E8_L({E8S(400, 100, 100, 100)}, {E8G(600)}),
    [325 - LAB_E1_FIRST] = E8_L({E8S(300, 100, 100, 100), E8S(300, 100, 100, 100), E8S(300, 100, 100, 100)},
                                {E8S(300, 100, 100, 50), E8S(300, 100, 100, 50), E8S(300, 100, 100, 50)}),
    [326 - LAB_E1_FIRST] = E8_L({{E7S(50)}, {E7S(100)}, {E7F}}, {{E7S(40)}, {E7S(60)}, {E7F}}),
    [327 - LAB_E1_FIRST] = E8_L({E8S(400, 100, 100, 100), E8S(400, 100, 100, 100)}, {E8G(600), E8G(600)}),
    [328 - LAB_E1_FIRST] = E8_L({E8S(400, 100, 100, 100)}, {E8G(600)}),
    [329 - LAB_E1_FIRST] = E8_L({E8S(400, 101, 100, 100)}, {E8G(600)}),
#undef E8S
#undef E8G
#undef E8_L
#undef E7S
#undef E7P
#undef E7F
#undef E7_PAIR
#undef E7_SLOW
#undef SET_FOE
};
#undef ST
#undef IV
#undef FR
#undef SET
#undef IV_FIRE
#undef PLAYER_STATS
#undef FOE_STATS
#undef LOW_FOE
#undef LAST_FOE
#undef PARTNER
#undef BEAST
STATIC_ASSERT(LAB_E1_FIRST + ARRAY_COUNT(sLabE1) - 1 == LAB_FIXTURE_COUNT, LabE1CoversTheE1Labs);
STATIC_ASSERT(LAB_FIXTURE_COUNT < 0x1000, LabBattleIdHoldsTheLab);

// M4-B1g: the Labs' fourth and fifth Pokemon of a side (a LabFixture holds three).
static const struct LabReserve
{
    u16 lab;
    u8 side, index;
    struct LabMon mon;
    struct LabE1Mon stats;
} sLabReserves[] = {
#define SWS(speed) {.maxHp = 999, .atk = 100, .def = 100, .spa = 100, .spd = 100, .spe = speed}
#define SW_FOE_RESERVE(lab) {lab, 1, 3, SW_LEAD, SWS(50)}
    {285, 0, 3, SWM(NINETALES, 2, MOVE_HARDEN), SWS(50)}, SW_FOE_RESERVE(285),
    {286, 0, 3, SWM(NINETALES, 2, MOVE_HARDEN), SWS(50)}, SW_FOE_RESERVE(286),
    {287, 0, 3, SWM(NINETALES, 2, MOVE_HARDEN), SWS(50)}, SW_FOE_RESERVE(287),
    {288, 0, 3, SWM(TAPU_LELE, 0, MOVE_HARDEN), SWS(50)}, SW_FOE_RESERVE(288),
    {289, 0, 3, SWM(GYARADOS, 0, MOVE_HARDEN), SWS(50)}, SW_FOE_RESERVE(289),
    {290, 0, 3, SWM(NINETALES, 2, MOVE_HARDEN), SWS(50)}, SW_FOE_RESERVE(290),
    {291, 0, 3, SWM(NINETALES, 2, MOVE_HARDEN), SWS(50)}, SW_FOE_RESERVE(291),
    {292, 0, 3, SWM(NINETALES, 2, MOVE_HARDEN), SWS(90)}, SW_FOE_RESERVE(292),
    {295, 0, 3, SWM(POLITOED, 2, MOVE_HARDEN), SWS(50)}, SW_FOE_RESERVE(295),
    {295, 0, 4, SWM(NINETALES, 2, MOVE_HARDEN), SWS(50)}, {295, 1, 4, SW_LEAD, SWS(50)},
    {296, 0, 3, SWM(NINETALES, 2, MOVE_HARDEN), SWS(50)}, SW_FOE_RESERVE(296),
    {326, 0, 3, SWM(NINETALES, 2, MOVE_HARDEN), SWS(50)}, SW_FOE_RESERVE(326),
#undef SWS
#undef SW_FOE_RESERVE
};
#undef SWM
#undef SW_LEAD
#undef LMI
#undef LMIP

static const struct LabReserve *LabReserveOf(u16 lab, u32 side, u32 index)
{
    u32 i;
    for (i = 0; i < ARRAY_COUNT(sLabReserves); i++)
        if (sLabReserves[i].lab == lab && sLabReserves[i].side == side && sLabReserves[i].index == index)
            return &sLabReserves[i];
    return NULL;
}

// M4-B1k: the move slots (bits) of a Lab's Pokemon that start without PP.
static const struct { u16 lab; u8 side, index, slots; } sLabNoPP[] = {
    {313, 0, 1, 1 << 1},
    {329, 1, 0, 1 << 1},
};

static bool8 LabStartsWithoutPP(u16 lab, u32 side, u32 index, u32 slot)
{
    u32 i;
    for (i = 0; i < ARRAY_COUNT(sLabNoPP); i++)
        if (sLabNoPP[i].lab == lab && sLabNoPP[i].side == side && sLabNoPP[i].index == index)
            return (sLabNoPP[i].slots >> slot) & 1;
    return FALSE;
}

static const struct LabE1 *LabE1Of(u16 lab)
{
    return lab >= LAB_E1_FIRST && lab - LAB_E1_FIRST < ARRAY_COUNT(sLabE1) ? &sLabE1[lab - LAB_E1_FIRST] : NULL;
}

// A Frontier set, generated as the facility does (seeded: the same Pokemon each time).
static void CreateLabSetMon(struct Pokemon *mon, const struct LabE1Mon *x, u8 level, u32 index)
{
    rng_value_t saved = gRngValue;
    SeedRng(LAB_BATTLE_ID(sBattle->lab) + (index << 16));
    CreateFacilityMon(&gBattleFrontierMons[x->set], level, MAX_PER_STAT_IVS, LAB_E1_OT_ID,
                      x->factory ? FLAG_FRONTIER_MON_FACTORY : 0, mon);
    gRngValue = saved;
}

// IVs (and the stats they give), then the stats the Lab names, then friendship.
static void ApplyLabE1(struct Pokemon *mon, const struct LabE1Mon *x)
{
    static const u8 order[NUM_STATS] = {0, 1, 2, 5, 3, 4};  // MON_DATA_*_IV: HP, Atk, Def, Speed, SpA, SpD
    u32 k, v;
    if (x->hasIvs)
    {
        for (k = 0; k < NUM_STATS; k++)
        {
            v = x->ivs[order[k]];
            SetMonData(mon, MON_DATA_HP_IV + k, &v);
        }
        CalculateMonStats(mon);
    }
#define LAB_STAT(field, data) if (x->field) { v = x->field; SetMonData(mon, data, &v); }
    LAB_STAT(maxHp, MON_DATA_MAX_HP)
    LAB_STAT(atk, MON_DATA_ATK)
    LAB_STAT(def, MON_DATA_DEF)
    LAB_STAT(spa, MON_DATA_SPATK)
    LAB_STAT(spd, MON_DATA_SPDEF)
    LAB_STAT(spe, MON_DATA_SPEED)
#undef LAB_STAT
    if (x->hasFriendship)
    {
        v = x->friendship;
        SetMonData(mon, MON_DATA_FRIENDSHIP, &v);
    }
}

static bool8 BuildLabEntries(BattleRequest *request, const u8 **reason)
{
    const struct LabFixture *fixture = &sLabFixtures[sBattle->lab];
    const struct LabE1 *e1Lab = LabE1Of(sBattle->lab);
    u32 side, i, m;
    GcExtension_SetExtraMons(sBattle->opponent, 2 * sBattle->count);
    for (side = 0; side < 2; side++)
    {
        BattleEntry *entries = side ? request->opponent : request->player;
        for (i = 0; i < sBattle->count; i++)
        {
            const struct LabReserve *reserve = i < ARRAY_COUNT(fixture->mons[side]) ? NULL : LabReserveOf(sBattle->lab, side, i);
            const struct LabMon *spec = reserve ? &reserve->mon : &fixture->mons[side][i];
            const struct LabE1Mon *e1 = reserve ? &reserve->stats : e1Lab ? &e1Lab->mons[side][i] : NULL;
            const u32 index = side * sBattle->count + i;
            struct Pokemon *mon = &sBattle->opponent[index];
            u8 abilityNum = spec->abilityNum;
            u32 status = spec->status;
            u16 hp;
            if (e1 != NULL && e1->isSet)
                CreateLabSetMon(mon, e1, spec->level, index);  // its own moves, ability and item
            else
                CreateMonWithIVs(mon, spec->species, spec->level, 0x4C410000 + index, OTID_STRUCT_PLAYER_ID, 15);
            if (e1 != NULL)
                ApplyLabE1(mon, e1);
            if (e1 == NULL || !e1->isSet)
                SetMonData(mon, MON_DATA_ABILITY_NUM, &abilityNum);
            for (m = 0; m < MAX_MON_MOVES && (e1 == NULL || !e1->isSet); m++)
            {
                SetMonMoveSlot(mon, spec->moves[m], m);
                if (spec->moves[m] == MOVE_NONE || LabStartsWithoutPP(sBattle->lab, side, i, m))
                {
                    u8 pp = 0;
                    SetMonData(mon, MON_DATA_PP1 + m, &pp);
                }
                else if (spec->pp)
                {
                    SetMonData(mon, MON_DATA_PP1 + m, &spec->pp);
                }
            }
            hp = GetMonData(mon, MON_DATA_MAX_HP) * spec->hpPercent / 100;
            if (hp == 0)
                hp = 1;
            SetMonData(mon, MON_DATA_HP, &hp);
            SetMonData(mon, MON_DATA_STATUS, &status);
            if (e1 == NULL || !e1->isSet)
                SetMonData(mon, MON_DATA_HELD_ITEM, &spec->item);
            if (FillEntry(GC_EXTRA_SLOT_BASE + index, &entries[i]) == 0)
            {
                *reason = side ? sText_NoOpponentMoves : sText_NoMoves;
                return FALSE;
            }
            if (spec->custom)
            {
                BattleAbility *a = &entries[i].mon.ability;
                *a = (BattleAbility){.cls = BACLASS_HOOKS, .source = entries[i].record.ability};
                AddHook(a, ModifierHook(sLabAbilities[spec->custom]));
            }
        }
    }
    return TRUE;
}

// Test rule: the player's battler is the first party member that can battle
// and knows at least one move the GC battle core supports.
static s32 FindLead(BattleEntry *scratch)
{
    u32 i;
    for (i = 0; i < gPartiesCount[B_TRAINER_PLAYER]; i++)
    {
        struct Pokemon *mon = &gParties[B_TRAINER_PLAYER][i];
        if (GetMonData(mon, MON_DATA_SPECIES) != SPECIES_NONE && !GetMonData(mon, MON_DATA_IS_EGG)
         && GetMonData(mon, MON_DATA_HP) != 0 && FillEntry(i, scratch) != 0)
            return i;
    }
    return -1;
}

// Mode-owned fixtures use the same export path as a normal party. They
// never enter gPlayerParty or the save. Slot IDs remain stable as they move.
static void SetConditionFixture(struct Pokemon *mon, u32 side, u32 index)
{
    static const enum Move moves[][3] = {
        {MOVE_SWORDS_DANCE, MOVE_HARDEN, MOVE_NASTY_PLOT},
        {MOVE_GROWL, MOVE_THUNDER_WAVE, MOVE_AMNESIA},
    };
    if (side)
    {
        if (sBattle->format == BATTLE_FORMAT_DOUBLE && index < 2)
        {
            u16 hp = 1;
            u32 status = index ? STATUS1_POISON : STATUS1_BURN;
            SetMonData(mon, MON_DATA_HP, &hp);
            SetMonData(mon, MON_DATA_STATUS, &status);
        }
        else if (sBattle->format == BATTLE_FORMAT_TRIPLE)
        {
            u32 status = index == 2 ? (B_USE_FROSTBITE ? STATUS1_FROSTBITE : STATUS1_FREEZE) : STATUS1_BURN;
            SetMonData(mon, MON_DATA_STATUS, &status);
        }
        return;
    }

    const enum Move setup = moves[sBattle->format == BATTLE_FORMAT_DOUBLE][index];
    const enum Move attack = GetMonData(mon, MON_DATA_MOVE1);
    SetMonMoveSlot(mon, setup, 0);
    SetMonMoveSlot(mon, attack, 1);
    SetMonMoveSlot(mon, sBattle->format == BATTLE_FORMAT_TRIPLE ? MOVE_POISON_GAS : MOVE_TOXIC, 2);
    SetMonMoveSlot(mon, MOVE_REFRESH, 3);
    if (sBattle->format == BATTLE_FORMAT_SINGLE || sBattle->format == BATTLE_FORMAT_TRIPLE
     || sBattle->format == BATTLE_FORMAT_ROTATION)
    {
        static const u32 initial[] = {STATUS1_BURN, STATUS1_POISON, STATUS1_PARALYSIS};
        u32 status = initial[index];
        SetMonData(mon, MON_DATA_STATUS, &status);
    }
}

// Milestone 3 move effect fixtures: each format carries representative
// stat, status, heal, drain, recoil, secondary, priority, Protect,
// multi-hit and switch moves. Temporary Pokemon only; display-only results.
static void SetEffectFixture(struct Pokemon *mon, u32 side, u32 index)
{
    static const enum Move sets[4][2][3][MAX_MON_MOVES] = {
        [0] = { // Single
            {{MOVE_SWORDS_DANCE, MOVE_HYPNOSIS, MOVE_RECOVER, MOVE_QUICK_ATTACK}},
            {{MOVE_SCREECH, MOVE_PROTECT, MOVE_FURY_SWIPES, MOVE_GIGA_DRAIN}},
        },
        [1] = { // Double (third member in reserve)
            {{MOVE_ICY_WIND, MOVE_PROTECT, MOVE_U_TURN, MOVE_AGILITY},
             {MOVE_THUNDERBOLT, MOVE_TOXIC, MOVE_GROWL, MOVE_DRAGON_TAIL},
             {MOVE_GIGA_DRAIN, MOVE_DOUBLE_EDGE, MOVE_WILL_O_WISP, MOVE_RECOVER}},
            {{MOVE_TACKLE, MOVE_PROTECT, MOVE_FLAMETHROWER, MOVE_SCREECH},
             {MOVE_ICE_BEAM, MOVE_FURY_SWIPES, MOVE_GROWL, MOVE_TACKLE},
             {MOVE_TACKLE, MOVE_THUNDER_WAVE, MOVE_NONE, MOVE_NONE}},
        },
        [2] = { // Triple
            {{MOVE_SCREECH, MOVE_WILL_O_WISP, MOVE_HEAT_WAVE, MOVE_PROTECT},
             {MOVE_SURF, MOVE_ICE_BEAM, MOVE_RECOVER, MOVE_QUICK_ATTACK},
             {MOVE_THUNDERBOLT, MOVE_DOUBLE_KICK, MOVE_AGILITY, MOVE_GIGA_DRAIN}},
            {{MOVE_TACKLE, MOVE_GROWL, MOVE_PROTECT, MOVE_NONE},
             {MOVE_TACKLE, MOVE_FLAMETHROWER, MOVE_NONE, MOVE_NONE},
             {MOVE_TACKLE, MOVE_THUNDER_WAVE, MOVE_NONE, MOVE_NONE}},
        },
        [3] = { // Rotation
            {{MOVE_SWORDS_DANCE, MOVE_QUICK_ATTACK, MOVE_PROTECT, MOVE_DOUBLE_EDGE},
             {MOVE_AGILITY, MOVE_THUNDERBOLT, MOVE_TOXIC, MOVE_RECOVER},
             {MOVE_GIGA_DRAIN, MOVE_FURY_SWIPES, MOVE_HYPNOSIS, MOVE_U_TURN}},
            {{MOVE_TACKLE, MOVE_GROWL, MOVE_NONE, MOVE_NONE},
             {MOVE_TACKLE, MOVE_EMBER, MOVE_NONE, MOVE_NONE},
             {MOVE_TACKLE, MOVE_SCREECH, MOVE_NONE, MOVE_NONE}},
        },
    };
    const enum Move *moves = sets[sBattle->format - BATTLE_FORMAT_SINGLE][side][index];
    u32 m;
    for (m = 0; m < MAX_MON_MOVES; m++)
    {
        SetMonMoveSlot(mon, moves[m], m);
        if (moves[m] == MOVE_NONE)
        {
            u8 pp = 0;
            SetMonData(mon, MON_DATA_PP1 + m, &pp);
        }
    }
}

// Milestone 3.5 volatile fixtures: flinch, confusion (Confuse Ray,
// Supersonic, Swagger), Substitute, Solar Beam, Fly, Dig, Hyper Beam,
// Giga Impact and the moves that reach semi-invulnerable targets.
// Temporary Pokemon only; display-only results.
static void SetVolatileFixture(struct Pokemon *mon, u32 side, u32 index)
{
    static const enum Move sets[4][2][3][MAX_MON_MOVES] = {
        [0] = { // Single
            {{MOVE_AIR_SLASH, MOVE_CONFUSE_RAY, MOVE_SUBSTITUTE, MOVE_HYPER_BEAM}},
            {{MOVE_BITE, MOVE_SOLAR_BEAM, MOVE_SUPERSONIC, MOVE_DIG}},
        },
        [1] = { // Double (third member in reserve)
            {{MOVE_FLY, MOVE_ROCK_SLIDE, MOVE_PROTECT, MOVE_SWAGGER},
             {MOVE_EARTHQUAKE, MOVE_SUBSTITUTE, MOVE_GIGA_IMPACT, MOVE_CONFUSE_RAY},
             {MOVE_SOLAR_BEAM, MOVE_U_TURN, MOVE_DOUBLE_KICK, MOVE_RECOVER}},
            {{MOVE_GUST, MOVE_BITE, MOVE_TACKLE, MOVE_NONE},
             {MOVE_SUPERSONIC, MOVE_TACKLE, MOVE_SUBSTITUTE, MOVE_NONE},
             {MOVE_TACKLE, MOVE_DIG, MOVE_NONE, MOVE_NONE}},
        },
        [2] = { // Triple
            {{MOVE_TWISTER, MOVE_SUBSTITUTE, MOVE_HYPER_BEAM, MOVE_PROTECT},
             {MOVE_DIG, MOVE_SURF, MOVE_CONFUSE_RAY, MOVE_EARTHQUAKE},
             {MOVE_SOLAR_BEAM, MOVE_DOUBLE_KICK, MOVE_SWAGGER, MOVE_ROCK_SLIDE}},
            {{MOVE_TACKLE, MOVE_BITE, MOVE_NONE, MOVE_NONE},
             {MOVE_TACKLE, MOVE_FLY, MOVE_NONE, MOVE_NONE},
             {MOVE_TACKLE, MOVE_SUPERSONIC, MOVE_NONE, MOVE_NONE}},
        },
        [3] = { // Rotation
            {{MOVE_SOLAR_BEAM, MOVE_SUBSTITUTE, MOVE_AIR_SLASH, MOVE_PROTECT},
             {MOVE_DIG, MOVE_HYPER_BEAM, MOVE_CONFUSE_RAY, MOVE_EARTHQUAKE},
             {MOVE_FLY, MOVE_SWAGGER, MOVE_DOUBLE_KICK, MOVE_RECOVER}},
            {{MOVE_TACKLE, MOVE_BITE, MOVE_NONE, MOVE_NONE},
             {MOVE_TACKLE, MOVE_GUST, MOVE_NONE, MOVE_NONE},
             {MOVE_TACKLE, MOVE_SUPERSONIC, MOVE_NONE, MOVE_NONE}},
        },
    };
    // Endurance (debug): the player only uses non-damaging volatile moves,
    // so the level-5 foes' charge, flinch, confusion and Substitute play out
    // over a long battle that ends by forfeit.
    static const enum Move endurance[3][MAX_MON_MOVES] = {
        {MOVE_PROTECT, MOVE_SUBSTITUTE, MOVE_CONFUSE_RAY, MOVE_SUPERSONIC},
        {MOVE_SUBSTITUTE, MOVE_CONFUSE_RAY, MOVE_PROTECT, MOVE_SUPERSONIC},
        {MOVE_RECOVER, MOVE_PROTECT, MOVE_SUBSTITUTE, MOVE_CONFUSE_RAY},
    };
    const enum Move *moves = sBattle->endurance && side == 0 ? endurance[index]
                           : sets[sBattle->format - BATTLE_FORMAT_SINGLE][side][index];
    u32 m;
    for (m = 0; m < MAX_MON_MOVES; m++)
    {
        SetMonMoveSlot(mon, moves[m], m);
        if (moves[m] == MOVE_NONE)
        {
            u8 pp = 0;
            SetMonData(mon, MON_DATA_PP1 + m, &pp);
        }
    }
    // V10: Clanging Scales (hits both foes, then the user's Defense -1 once).
    if (sBattle->roster >= BATTLE_APP_VERSION_TIMING && !sBattle->endurance && side == 0 && index == 0
     && sBattle->format == BATTLE_FORMAT_DOUBLE)
        SetMonMoveSlot(mon, MOVE_CLANGING_SCALES, 3);
}

// Milestone 4-A: the V9/V10 volatile move sets on Pokemon whose abilities
// exercise every hook kind (ability slot in the species data). One holder
// per side of an UNSUPPORTED ability (Guts) shows the not-simulated notice.
static const struct AbilityFixture
{
    enum Species species;
    u8 abilityNum;
} sAbilityFixtures[4][2][3] = {
    [0] = { // Single: Intimidate vs Sturdy
        {{SPECIES_GYARADOS, 0}},
        {{SPECIES_GEODUDE, 1}},
    },
    [1] = { // Double (third in reserve): Serene Grace, No Guard, Speed Boost vs Levitate, Rough Skin, Own Tempo
        {{SPECIES_TOGEKISS, 1}, {SPECIES_MACHOP, 1}, {SPECIES_NINJASK, 0}},
        {{SPECIES_BRONZONG, 0}, {SPECIES_CARVANHA, 0}, {SPECIES_SPINDA, 0}},
    },
    [2] = { // Triple: Technician, Huge Power, Compound Eyes vs Limber, Water Absorb, Shield Dust
        {{SPECIES_SCIZOR, 1}, {SPECIES_AZUMARILL, 1}, {SPECIES_BUTTERFREE, 0}},
        {{SPECIES_HITMONLEE, 0}, {SPECIES_LANTURN, 2}, {SPECIES_DUSTOX, 0}},
    },
    [3] = { // Rotation: Clear Body, Immunity, Infiltrator vs Static, Intimidate, Guts (not simulated)
        {{SPECIES_METAGROSS, 0}, {SPECIES_SNORLAX, 0}, {SPECIES_GOLBAT, 2}},
        {{SPECIES_PIKACHU, 0}, {SPECIES_GYARADOS, 0}, {SPECIES_TAILLOW, 0}},
    },
};

static bool8 BuildFixtureEntries(BattleRequest *request, const u8 **reason)
{
    static const struct BattleFixture
    {
        enum Species species;
        enum Move move1, move2;
    } player[] = {
        {SPECIES_TAILLOW, MOVE_WING_ATTACK, MOVE_TACKLE},
        {SPECIES_MARSHTOMP, MOVE_WATER_GUN, MOVE_SURF},
        {SPECIES_GROVYLE, MOVE_STRENGTH, MOVE_ABSORB},
    }, foe[] = {
        {SPECIES_MAKUHITA, MOVE_TACKLE, MOVE_POUND},
        {SPECIES_GEODUDE, MOVE_ROCK_THROW, MOVE_TACKLE},
        {SPECIES_NUMEL, MOVE_TACKLE, MOVE_EMBER},
    };
    u32 side, i;
    // V9 fixtures face an equal-level team so charge, recharge and volatile
    // states have turns to play out.
    const u8 foeLevel = sBattle->trainerId == TRAINER_STEVEN ? 45
                      : sBattle->endurance ? 5
                      : sBattle->roster >= BATTLE_APP_VERSION_VOLATILES ? 23 : 13;
    GcExtension_SetExtraMons(sBattle->opponent, 2 * sBattle->count);
    for (side = 0; side < 2; side++)
    {
        BattleEntry *entries = side ? request->opponent : request->player;
        for (i = 0; i < sBattle->count; i++)
        {
            u32 index = side * sBattle->count + i;
            const struct BattleFixture *fixture = side ? &foe[i] : &player[i];
            struct Pokemon *mon = &sBattle->opponent[index];
            const bool8 abilities = sBattle->roster >= BATTLE_APP_VERSION_ABILITIES;
            const struct AbilityFixture *withAbility = &sAbilityFixtures[sBattle->format - BATTLE_FORMAT_SINGLE][side][i];
            CreateMonWithIVs(mon, abilities ? withAbility->species : fixture->species, side ? foeLevel : 23,
                             0x48210000 + index, OTID_STRUCT_PLAYER_ID, 15);
            if (abilities)
            {
                u8 abilityNum = withAbility->abilityNum;
                SetMonData(mon, MON_DATA_ABILITY_NUM, &abilityNum);
            }
            SetMonMoveSlot(mon, fixture->move1, 0);
            SetMonMoveSlot(mon, fixture->move2, 1);
            SetMonMoveSlot(mon, MOVE_NONE, 2);
            SetMonMoveSlot(mon, MOVE_NONE, 3);
            if (sBattle->roster == BATTLE_APP_VERSION_DRAG)
            {
                if (side == 0 && i == 0)
                    SetMonMoveSlot(mon, MOVE_DRAGON_TAIL, 1);
                else if (side == 0 && i == 1)
                {
                    SetMonMoveSlot(mon, MOVE_ROAR, 0);
                    SetMonMoveSlot(mon, MOVE_WATER_GUN, 1);
                }
                else if (side == 1 && i == 1)
                    SetMonMoveSlot(mon, MOVE_TACKLE, 0);
            }
            if (sBattle->roster == BATTLE_APP_VERSION_PIVOT && side == 0 && i == 0)
            {
                SetMonMoveSlot(mon, MOVE_U_TURN, 0);
                SetMonMoveSlot(mon, MOVE_WING_ATTACK, 1);
            }
            if (sBattle->roster && sBattle->roster < BATTLE_APP_VERSION_DRAG && side == 0 && i == 0)
            {
                u16 hp = 1;
                SetMonData(mon, MON_DATA_HP, &hp);
            }
            if (sBattle->roster == BATTLE_APP_VERSION_CONDITIONS)
                SetConditionFixture(mon, side, i);
            else if (sBattle->roster == BATTLE_APP_VERSION_EFFECTS)
                SetEffectFixture(mon, side, i);
            else if (sBattle->roster >= BATTLE_APP_VERSION_VOLATILES)
                SetVolatileFixture(mon, side, i);
            const bool8 dry = sBattle->roster == BATTLE_APP_VERSION_STRUGGLE && side == 0 && i == 0;
            if (dry)
            {
                u8 pp = 0;
                for (u32 m = 0; m < MAX_MON_MOVES; m++)
                    SetMonData(mon, MON_DATA_PP1 + m, &pp);
            }
            if (FillEntry(GC_EXTRA_SLOT_BASE + index, &entries[i]) == 0 && !dry)
            {
                *reason = side ? sText_NoOpponentMoves : sText_NoMoves;
                return FALSE;
            }
        }
    }
    return TRUE;
}

// M4-B1n: the teams of frontier_gc_rental.c.
static bool8 BuildRentalEntries(BattleRequest *request, const u8 **reason)
{
    u32 side, i;
    GcExtension_SetExtraMons(sBattle->opponent, 2 * sBattle->count);
    for (side = 0; side < 2; side++)
    {
        for (i = 0; i < sBattle->count; i++)
        {
            const u32 index = side * sBattle->count + i;
            FrontierGcRental_CreateBattleMon(side, i, &sBattle->opponent[index]);
#if TESTING
            if (sBattle->testMons != NULL)
                sBattle->opponent[index] = sBattle->testMons[index];
#endif
            if (FillEntry(GC_EXTRA_SLOT_BASE + index, side ? &request->opponent[i] : &request->player[i]) == 0)
            {
                *reason = side ? sText_NoOpponentMoves : sText_NoMoves;
                return FALSE;
            }
        }
    }
    return TRUE;
}

// The GameCube refuses an ability or a move it cannot run (RULE_STRICT_ABILITIES,
// RULE_STRICT_MOVES). A rental battle is refused here already, before the link,
// once E1 and E7 have settled what each one is sent as.
static bool8 RentalAllRun(const BattleRequest *r, const u8 **reason)
{
    static const u8 noAbility[] = _("{ENG}Strict: ability not simulated: ");
    static const u8 noMove[] = _("{ENG}Strict: move not simulated: ");
    u32 side, i, m;
    for (side = 0; side < 2; side++)
    {
        const BattleEntry *e = side ? r->opponent : r->player;
        for (i = 0; i < (side ? r->opponent_count : r->player_count); i++)
        {
            const u8 *name = NULL;
            if (e[i].mon.ability.cls == BACLASS_UNSUPPORTED)
            {
                StringCopy(sItemRefusal, noAbility);
                name = gAbilitiesInfo[e[i].record.ability].name;
            }
            for (m = 0; m < MAX_MON_MOVES && name == NULL; m++)
            {
                if (e[i].record.moves[m] == MOVE_NONE || e[i].mon.moves[m].unsupported == 0)
                    continue;
                StringCopy(sItemRefusal, noMove);
                name = GetMoveName(e[i].record.moves[m]);
            }
            if (name == NULL)
                continue;
            StringAppend(sItemRefusal, sText_Jpn);
            StringAppend(sItemRefusal, name);
            *reason = sItemRefusal;
            return FALSE;
        }
    }
    return TRUE;
}

static bool8 BuildSingleEntries(BattleRequest *request, const struct Trainer *trainer, const u8 **reason)
{
    s32 lead = FindLead(&request->player[0]);
    if (lead < 0)
    {
        *reason = sText_NoLead;
        return FALSE;
    }
    CreateNPCTrainerPartyFromTrainer(sBattle->opponent, trainer);
    if (GetMonData(&sBattle->opponent[0], MON_DATA_SPECIES) == SPECIES_NONE)
    {
        *reason = sText_NoOpponent;
        return FALSE;
    }
    GcExtension_SetExtraMons(sBattle->opponent, 1);
    sBattle->leadSlot = lead;
    sBattle->leadPersonality = GetMonData(&gParties[B_TRAINER_PLAYER][lead], MON_DATA_PERSONALITY);
    sBattle->supportedMask = FillEntry(lead, &request->player[0]);
    if (FillEntry(GC_EXTRA_SLOT_BASE, &request->opponent[0]) == 0)
    {
        *reason = sText_NoOpponentMoves;
        return FALSE;
    }
    return TRUE;
}

static bool32 ResolveConditionRules(BattleConditionRules *rules)
{
    // Older type/status rules and Champions' weighted sleep and freeze
    // guarantees require a separate ruleset. Sleep Clause is also separate.
    if (GetConfig(B_STATUS_TYPE_IMMUNITY) < GEN_3 || GetConfig(B_SLEEP_TURNS) < GEN_3
     || GetConfig(B_SLEEP_TURNS) >= GEN_CHAMPIONS || GetConfig(B_FREEZE_TURNS) >= GEN_CHAMPIONS
     || B_SLEEP_CLAUSE || FlagGet(B_FLAG_SLEEP_CLAUSE))
        return FALSE;
    *rules = (BattleConditionRules){
        .flags = (GetConfig(B_PARALYZE_ELECTRIC) >= GEN_6 ? BCR_ELECTRIC_IMMUNE : 0)
               | (GetConfig(B_TOXIC_NEVER_MISS) >= GEN_6 ? BCR_POISON_TOXIC_ALWAYS_HITS : 0)
               | (B_USE_FROSTBITE ? BCR_FROSTBITE : 0)
               | (GetConfig(B_RECALC_TURN_AFTER_ACTIONS) >= GEN_8 ? BCR_DYNAMIC_SPEED : 0)
               | (GetConfig(B_HIT_THAW) >= GEN_3 ? BCR_THAW_ON_FIRE_HIT : 0),
        .poison_type = TYPE_POISON,
        .steel_type = TYPE_STEEL,
        .fire_type = TYPE_FIRE,
        .electric_type = TYPE_ELECTRIC,
        .ice_type = TYPE_ICE,
        .paralysis_speed_divisor = GetConfig(B_PARALYSIS_SPEED) >= GEN_7 ? 2 : 4,
        .paralysis_block_divisor = GetConfig(B_PARALYSIS_CHANCE) >= GEN_CHAMPIONS ? 8 : 4,
        .burn_residual_divisor = GetConfig(B_BURN_DAMAGE) >= GEN_7 || GetConfig(B_BURN_DAMAGE) == GEN_1 ? 16 : 8,
        .sleep_min = 2,
        .sleep_max = GetConfig(B_SLEEP_TURNS) >= GEN_5 ? 4 : 5,
        .thaw_percent = 20,
    };
    return TRUE;
}

// Volatile rules of this build, as read from its battle code and config:
// confusion lasts 2..B_CONFUSION_TURNS actions, hits itself 1/3 (Gen 7+)
// or 1/2 with a typeless 40-power physical hit that burn halves;
// Substitute costs max HP / 4; a multi-hit move keeps hitting after it
// breaks a substitute; only the Gen 1 rule skips the recharge after a KO.
static bool32 ResolveVolatileRules(BattleVolatileRules *rules)
{
    *rules = (BattleVolatileRules){
        .flags = BVR_SUBSTITUTE_MULTI_HIT_CONTINUES | BVR_CONFUSION_BURN
               | (B_SKIP_RECHARGE == GEN_1 ? BVR_RECHARGE_SKIP_ON_KO : 0),
        .confusion_hit_percent = GetConfig(B_CONFUSION_SELF_DMG_CHANCE) >= GEN_7 ? 33 : 50,
        .confusion_min = 2,
        .confusion_max = B_CONFUSION_TURNS,
        .confusion_power = 40,
        .substitute_divisor = 4,
    };
    return battle_volatile_rules_valid(rules);
}

// ---------------------------------------------------------------------------
// M4-B1d-0c, E1 abilities (gba-gc-extension docs/b1d0-e1-spec.md 3.3, 3.4). Their
// blocks depend on the whole battle and its final rules, so FillEntry leaves
// them UNSUPPORTED (ResolveAbility) and BuildRequest decides here.

// Beast Boost (AbilityBattleEffects, GetHighestStatId): after a move of the
// holder knocks out Pokemon (allies too) and either side has one left, the
// highest of its Attack, Defense, Sp. Atk and Sp. Def, the first in that order
// on a tie, or Speed if strictly higher, rises one stage per Pokemon, unless
// it is at +6. The stats are gBattleMons' own (no stage, no item): those of the
// record unless something changes them or the ability in the battle. Then the
// stat is fixed for the battle and the block is Moxie's with that stat.
static u8 BeastBoostStat(const PokemonRecord *r)
{
    u8 stat = BSTAT_ATK;
    u32 highest = r->attack;
    if (r->defense > highest)
        highest = r->defense, stat = BSTAT_DEF;
    if (r->sp_attack > highest)
        highest = r->sp_attack, stat = BSTAT_SPA;
    if (r->sp_defense > highest)
        highest = r->sp_defense, stat = BSTAT_SPD;
    if (r->speed > highest)
        stat = BSTAT_SPE;
    return stat;
}

// Moves that change a Pokemon's stats (not stages) or ability in this build,
// whoever uses them: Power Trick, Power Split, Guard Split, Speed Swap and
// Transform its stats; Wonder Room which stats GetHighestStatId compares;
// Skill Swap, Entrainment, Role Play, Simple Beam and Worry Seed, Gastro
// Acid, Doodle and Core Enforcer its ability. All are unsupported moves today;
// each closes the gate for every Beast Boost holder of the battle.
static bool8 BeastBoostGateMove(u16 move)
{
    u32 i;
    if (move == MOVE_NONE || move >= MOVES_COUNT)
        return FALSE;
    switch (GetMoveEffect(move))
    {
    case EFFECT_POWER_TRICK:
    case EFFECT_POWER_SPLIT:
    case EFFECT_GUARD_SPLIT:
    case EFFECT_SPEED_SWAP:
    case EFFECT_TRANSFORM:
    case EFFECT_WONDER_ROOM:
    case EFFECT_SKILL_SWAP:
    case EFFECT_ENTRAINMENT:
    case EFFECT_ROLE_PLAY:
    case EFFECT_OVERWRITE_ABILITY:
    case EFFECT_GASTRO_ACID:
    case EFFECT_DOODLE:
        return TRUE;
    default:
        break;
    }
    for (i = 0; i < GetMoveAdditionalEffectCount(move); i++)
    {
        if (GetMoveAdditionalEffectById(move, i)->moveEffect == MOVE_EFFECT_CORE_ENFORCER)
            return TRUE;
    }
    return FALSE;
}

// Abilities that change or suppress another Pokemon's ability (Mummy,
// Lingering Aroma, Wandering Spirit on contact; Neutralizing Gas), or copy
// one (Trace, Receiver, Power of Alchemy, Imposter, which would then hold a
// Beast Boost the GC does not run). The GC runs none of them.
static bool8 BeastBoostGateAbility(u16 ability)
{
    switch (ability)
    {
    case ABILITY_MUMMY:
    case ABILITY_LINGERING_AROMA:
    case ABILITY_WANDERING_SPIRIT:
    case ABILITY_NEUTRALIZING_GAS:
    case ABILITY_TRACE:
    case ABILITY_RECEIVER:
    case ABILITY_POWER_OF_ALCHEMY:
    case ABILITY_IMPOSTER:
        return TRUE;
    default:
        return FALSE;
    }
}

// The gate is the battle's: every Pokemon of both sides, the bench too (any
// may come in; in Double and Triple an ally acts beside the holder).
static u8 BeastBoostGate(const BattleRequest *r, const BattleEntry *holder, u16 *by)
{
    u32 side, i, m;
    *by = 0;
    if (!(r->rules & RULE_NO_GIMMICKS))
        return FGC_BEAST_BOOST_OFF_RULES;
    if (ChangesFormByItself(SanitizeSpeciesId(holder->record.species), holder->record.held_item)
     || ItemChangesFormInBattle(SanitizeSpeciesId(holder->record.species), holder->record.held_item))
    {
        *by = holder->record.species;
        return FGC_BEAST_BOOST_OFF_FORM;
    }
    for (side = 0; side < 2; side++)
    {
        const BattleEntry *e = side ? r->opponent : r->player;
        const u32 count = side ? r->opponent_count : r->player_count;
        for (i = 0; i < count; i++)
        {
            if (BeastBoostGateAbility(e[i].record.ability))
            {
                *by = e[i].record.ability;
                return FGC_BEAST_BOOST_OFF_ABILITY;
            }
            for (m = 0; m < MAX_MON_MOVES; m++)
            {
                if (BeastBoostGateMove(e[i].record.moves[m]))
                {
                    *by = e[i].record.moves[m];
                    return FGC_BEAST_BOOST_OFF_MOVE;
                }
            }
        }
    }
    return FGC_BEAST_BOOST_SENT;
}

// Battle Armor, Shell Armor, Sniper and Super Luck act only through critical
// hits (CalcCritChanceStage, the critical-hit multiplier). The GC core has no
// critical hits and every request it gets says RULE_NO_CRITICAL_HITS: under
// that rule they have no effect, so they are sent as NONE ("no effect under
// the current rules": neither implemented nor approximated). Without the rule
// they stay UNSUPPORTED, and moves that always land a critical hit stay
// unsupported moves either way (UnmodelledMoveFlags, ResolveEffects).
static bool8 CritOnlyAbility(u16 ability)
{
    switch (ability)
    {
    case ABILITY_BATTLE_ARMOR:
    case ABILITY_SHELL_ARMOR:
    case ABILITY_SNIPER:
    case ABILITY_SUPER_LUCK:
        return TRUE;
    default:
        return FALSE;
    }
}

// After the rules are final; generation 1 and requests before V23 are left as they were.
static void ExportE1Abilities(BattleRequest *r)
{
    u32 side, i;
    u8 beastBoost = FGC_BEAST_BOOST_NONE;
    u16 beastBoostBy = 0;
    for (side = 0; side < 2; side++)
    {
        BattleEntry *e = side ? r->opponent : r->player;
        const u32 count = side ? r->opponent_count : r->player_count;
        for (i = 0; i < count; i++)
        {
            BattleAbility *a = &e[i].mon.ability;
            if (a->cls != BACLASS_UNSUPPORTED || a->source != e[i].record.ability)
                continue;
            if (e[i].record.ability == ABILITY_BEAST_BOOST)
            {
                u16 by = 0;
                u8 state = !E1Enabled() || r->version < BATTLE_REQUEST_VERSION_ABILITY_HOOKS
                         ? FGC_BEAST_BOOST_OFF_E1 : BeastBoostGate(r, &e[i], &by);
                if (state == FGC_BEAST_BOOST_SENT)
                    AddHook(a, HOOK(BABIL_KO_STAT, BeastBoostStat(&e[i].record), 1, 0, 0, 0, 0, 0));
                if (beastBoost == FGC_BEAST_BOOST_NONE)
                    beastBoost = state, beastBoostBy = by;
            }
            else if (CritOnlyAbility(e[i].record.ability) && E1Enabled() && (r->rules & RULE_NO_CRITICAL_HITS))
            {
                a->cls = BACLASS_NONE;
                a->count = 0;
            }
        }
    }
#if TESTING
    sBattle->testBeastBoost = beastBoost;
    sBattle->testBeastBoostBy = beastBoostBy;
#else
    (void)beastBoost;
    (void)beastBoostBy;
#endif
}

// ---------------------------------------------------------------------------
// M4-B1d-b: the E7 gate (gba-gc-extension docs/b1d-e7-design.md 7). The GC
// runs the four limits and the four items only as the reference does with
// nothing else involved. These change that, whoever has them (both sides,
// the bench too); with one in the battle every E7 element is built as at
// generation 2 (strict items, strict moves: refused through those rules).

// Moves that move or remove held items (MoveUsesHeldItems: Trick, Switcheroo,
// Knock Off, Thief, Covet, Embargo, Magic Room ...); that reflect or steal the
// limits (Magic Coat, Snatch); that call or repeat another move, which the
// lock and the last move follow by other rules (Sleep Talk, Metronome, Mirror
// Move, Copycat, Instruct, Assist, Me First, Nature Power); that read the move
// the target chose (Sucker Punch, Upper Hand); that take PP (Spite, Grudge:
// Encore ends at 0 PP); that change a Pokemon's moves (Mimic, Sketch,
// Transform) or ability (Skill Swap, Role Play, Entrainment, Simple Beam,
// Worry Seed, Gastro Acid, Doodle, Core Enforcer: Oblivious, Prankster ...).
// The GC runs none of them today but Sleep Talk, whose lock, last move and
// calls under the limits were measured (gc_e8_sleep_reference.c Z9 to Z12): it
// is a gate move only where it is not sent (before V26, Triple).
static bool8 E7GateMove(u16 move)
{
    u32 i;
    if (move == MOVE_NONE || move >= MOVES_COUNT)
        return FALSE;
    if (MoveUsesHeldItems(move))
        return TRUE;
    switch (GetMoveEffect(move))
    {
    case EFFECT_SLEEP_TALK:
        return !E8SleepEnabled();
    case EFFECT_MAGIC_COAT:
    case EFFECT_SNATCH:
    case EFFECT_METRONOME:
    case EFFECT_MIRROR_MOVE:
    case EFFECT_COPYCAT:
    case EFFECT_INSTRUCT:
    case EFFECT_ASSIST:
    case EFFECT_ME_FIRST:
    case EFFECT_NATURE_POWER:
    case EFFECT_SUCKER_PUNCH:
    case EFFECT_UPPER_HAND:
    case EFFECT_SPITE:
    case EFFECT_GRUDGE:
    case EFFECT_MIMIC:
    case EFFECT_SKETCH:
    case EFFECT_TRANSFORM:
    case EFFECT_SKILL_SWAP:
    case EFFECT_ROLE_PLAY:
    case EFFECT_ENTRAINMENT:
    case EFFECT_OVERWRITE_ABILITY:
    case EFFECT_GASTRO_ACID:
    case EFFECT_DOODLE:
        return TRUE;
    default:
        break;
    }
    for (i = 0; i < GetMoveAdditionalEffectCount(move); i++)
    {
        if (GetMoveAdditionalEffectById(move, i)->moveEffect == MOVE_EFFECT_CORE_ENFORCER)
            return TRUE;
    }
    return FALSE;
}

// Abilities that stop or bounce the limits (Oblivious: Taunt; Aroma Veil: all
// four on its side; Magic Bounce), make one fail on a Dark type (Prankster),
// set Disable (Cursed Body), lock without an item (Gorilla Tactics), turn the
// item off (Klutz), repeat a move (Dancer), take PP (Pressure), or copy or
// change abilities (Trace, Receiver, Power of Alchemy, Imposter, Mummy,
// Lingering Aroma, Wandering Spirit, Neutralizing Gas).
static bool8 E7GateAbility(u16 ability)
{
    switch (ability)
    {
    case ABILITY_OBLIVIOUS:
    case ABILITY_AROMA_VEIL:
    case ABILITY_MAGIC_BOUNCE:
    case ABILITY_PRANKSTER:
    case ABILITY_CURSED_BODY:
    case ABILITY_GORILLA_TACTICS:
    case ABILITY_KLUTZ:
    case ABILITY_DANCER:
    case ABILITY_PRESSURE:
    case ABILITY_TRACE:
    case ABILITY_RECEIVER:
    case ABILITY_POWER_OF_ALCHEMY:
    case ABILITY_IMPOSTER:
    case ABILITY_MUMMY:
    case ABILITY_LINGERING_AROMA:
    case ABILITY_WANDERING_SPIRIT:
    case ABILITY_NEUTRALIZING_GAS:
        return TRUE;
    default:
        return FALSE;
    }
}

static bool8 HasLimitEffect(const BattleMove *m)
{
    u32 i;
    for (i = 0; i < m->effect_count && i < BATTLE_MAX_EFFECTS; i++)
    {
        if (m->effects[i].kind == BEFF_LIMIT)
            return TRUE;
    }
    return FALSE;
}

static bool8 HasMoveLimitItem(const BattleItem *it)
{
    u32 i;
    for (i = 0; it->cls == BICLASS_RECORDS && i < it->count && i < BATTLE_MAX_ITEM_RECORDS; i++)
    {
        if (it->records[i].kind == BITEM_MOVE_LIMIT)
            return TRUE;
    }
    return FALSE;
}

// An E7 move or item by its id, whatever it was built as (for Rotation's state).
static bool8 IsE7MoveId(u16 move)
{
    if (move == MOVE_NONE || move >= MOVES_COUNT)
        return FALSE;
    switch (GetMoveEffect(move))
    {
    case EFFECT_TAUNT:
    case EFFECT_ENCORE:
    case EFFECT_DISABLE:
    case EFFECT_TORMENT:
        return TRUE;
    default:
        return FALSE;
    }
}

static bool8 IsE7ItemId(u16 item)
{
    if (item == ITEM_NONE || item >= ITEMS_COUNT)
        return FALSE;
    switch (GetItemHoldEffect(item))
    {
    case HOLD_EFFECT_CHOICE_BAND:
    case HOLD_EFFECT_CHOICE_SPECS:
    case HOLD_EFFECT_CHOICE_SCARF:
    case HOLD_EFFECT_ASSAULT_VEST:
        return TRUE;
    default:
        return FALSE;
    }
}

static u8 E7Gate(const BattleRequest *r, u16 *by)
{
    u32 side, i, m;
    for (side = 0; side < 2; side++)
    {
        const BattleEntry *e = side ? r->opponent : r->player;
        const u32 count = side ? r->opponent_count : r->player_count;
        for (i = 0; i < count; i++)
        {
            if (E7GateAbility(e[i].record.ability))
            {
                *by = e[i].record.ability;
                return FGC_E7_OFF_ABILITY;
            }
            if (e[i].record.held_item != ITEM_NONE && e[i].record.held_item < ITEMS_COUNT
             && GetItemHoldEffect(e[i].record.held_item) == HOLD_EFFECT_MENTAL_HERB)
            {
                *by = e[i].record.held_item;
                return FGC_E7_OFF_ITEM;
            }
            for (m = 0; m < MAX_MON_MOVES; m++)
            {
                if (E7GateMove(e[i].record.moves[m]))
                {
                    *by = e[i].record.moves[m];
                    return FGC_E7_OFF_MOVE;
                }
            }
        }
    }
    return FGC_E7_SENT;
}

// After the rules are final, before CheckItems. With E7 in the battle and the
// gate open: Encore's banned moves get BMF_NO_ENCORE (only when an Encore is
// sent, so a battle without one keeps V23's bytes). Gate closed: the E7 moves
// and items are resolved again as at generation 2; a Pokemon left with no move
// the GC can run refuses the battle, as it would have at generation 2.
static bool8 FinishE7(BattleRequest *r, const u8 **reason)
{
    u32 side, i, m;
    bool8 used = FALSE, encore = FALSE;
    u16 by = 0;
    u8 state;
    sBattle->e7State = FGC_E7_NONE;
    sBattle->e7GateBy = 0;
    if (ExportGeneration() < FGC_EXPORT_GENERATION_E7 || sBattle->roster < FGC_E7_MIN_VERSION)
        return TRUE;
    for (side = 0; side < 2; side++)
    {
        const BattleEntry *e = side ? r->opponent : r->player;
        const u32 count = side ? r->opponent_count : r->player_count;
        for (i = 0; i < count; i++)
        {
            if (sBattle->format == BATTLE_FORMAT_ROTATION)
                used |= IsE7ItemId(e[i].record.held_item);
            else
                used |= HasMoveLimitItem(&e[i].mon.item);
            for (m = 0; m < MAX_MON_MOVES; m++)
            {
                if (sBattle->format == BATTLE_FORMAT_ROTATION ? IsE7MoveId(e[i].record.moves[m])
                                                              : HasLimitEffect(&e[i].mon.moves[m]))
                    used = TRUE;
                if (HasLimitEffect(&e[i].mon.moves[m]) && e[i].mon.moves[m].effects[0].arg0 == BLIMIT_ENCORE)
                    encore = TRUE;
            }
        }
    }
    if (!used)
        return TRUE;
    if (sBattle->format == BATTLE_FORMAT_ROTATION)
    {
        sBattle->e7State = FGC_E7_OFF_ROTATION;
        return TRUE;
    }
    state = E7Gate(r, &by);
    sBattle->e7State = state;
    sBattle->e7GateBy = by;
    if (state == FGC_E7_SENT)
    {
        for (side = 0; side < 2 && encore; side++)
        {
            BattleEntry *e = side ? r->opponent : r->player;
            const u32 count = side ? r->opponent_count : r->player_count;
            for (i = 0; i < count; i++)
                for (m = 0; m < MAX_MON_MOVES; m++)
                {
                    const u16 move = e[i].record.moves[m];
                    if (move != MOVE_NONE && move < MOVES_COUNT && IsMoveEncoreBanned(move))
                        e[i].mon.moves[m].move_flags |= BMF_NO_ENCORE;
                }
        }
        return TRUE;
    }
    sBattle->e7Off = TRUE;
    for (side = 0; side < 2; side++)
    {
        BattleEntry *e = side ? r->opponent : r->player;
        const u32 count = side ? r->opponent_count : r->player_count;
        for (i = 0; i < count; i++)
        {
            bool8 usable = FALSE;
            if (HasMoveLimitItem(&e[i].mon.item))
                e[i].mon.item = ResolveItem(e[i].record.held_item, SanitizeSpeciesId(e[i].record.species));
            for (m = 0; m < MAX_MON_MOVES; m++)
            {
                if (HasLimitEffect(&e[i].mon.moves[m]))
                    ResolveMove(e[i].record.moves[m], &e[i].mon.moves[m]);
                if (e[i].mon.moves[m].unsupported == 0 && e[i].record.pp[m] > 0)
                    usable = TRUE;
            }
            if (!usable)
            {
                *reason = side ? sText_NoOpponentMoves : sText_NoMoves;
                return FALSE;
            }
        }
    }
    return TRUE;
}

static bool8 IsLegacySingle(void)
{
    return sBattle->format == BATTLE_FORMAT_SINGLE && !sBattle->roster;
}

#if TESTING
static bool8 BuildTestEntries(BattleRequest *request, const u8 **reason);
static EWRAM_DATA struct Pokemon *sTestRentalMons = NULL;
#endif

static bool8 BuildRequest(const u8 **reason)
{
    BattleRequest *request = AllocZeroedUnchecked(sizeof(*request));
    const struct Trainer *trainer = GetTrainerStructFromId(sBattle->trainerId);
    u32 a, d;

    if (request == NULL)
    {
        *reason = sText_NoMemory;
        return FALSE;
    }
    // A Lab may ask for a version in development, which only a BATTLE_DEVELOPMENT build encodes.
    if (sBattle->roster > BATTLE_REQUEST_VERSION_ACCEPTED)
    {
        *reason = sText_InDevelopment;
        Free(request);
        return FALSE;
    }
#if TESTING
    if (sBattle->testMons && !sBattle->rental ? !BuildTestEntries(request, reason) :
#else
    if (
#endif
        !(IsLegacySingle() ? BuildSingleEntries(request, trainer, reason)
          : sBattle->lab ? BuildLabEntries(request, reason)
          : sBattle->rental ? BuildRentalEntries(request, reason)
                         : BuildFixtureEntries(request, reason)))
    {
        Free(request);
        return FALSE;
    }
    sBattle->battleId = !sBattle->lab ? Random32() | 1
                      : LAB_BATTLE_ID(sLabFixtures[sBattle->lab].seedOf ? sLabFixtures[sBattle->lab].seedOf : sBattle->lab);
    request->format = sBattle->format;
    request->battle_type = BTYPE_TRAINER;
    request->player_count = sBattle->count;
    request->opponent_count = sBattle->count;
    request->active_per_side = sBattle->fieldCount;
    request->version = sBattle->roster ? sBattle->roster : BATTLE_REQUEST_VERSION;
    if (request->version >= BATTLE_REQUEST_VERSION_STRUGGLE)
    {
        const u32 recoil = GetConfig(B_STRUGGLE_RECOIL);
        const u32 power = GetMovePower(MOVE_STRUGGLE);
        if (recoil < GEN_4 || GetMoveType(MOVE_STRUGGLE) != TYPE_MYSTERY || power == 0 || power > 255)
        {
            *reason = sText_StruggleRules;
            Free(request);
            return FALSE;
        }
        request->struggle_power = power;
        request->struggle_accuracy = GetMoveAccuracy(MOVE_STRUGGLE);
        request->struggle_recoil = recoil >= GEN_5 ? BSTRUGGLE_MAX_HP_NEAREST : BSTRUGGLE_MAX_HP_FLOOR;
    }
    request->rules = RULE_IGNORE_ABILITIES | RULE_IGNORE_ITEMS | RULE_IGNORE_STATUS | RULE_NO_GIMMICKS
                   | RULE_NO_CRITICAL_HITS | RULE_SUPPORTED_MOVES_ONLY;
    if (request->version >= BATTLE_REQUEST_VERSION_ABILITIES)
        request->rules &= ~RULE_IGNORE_ABILITIES;
#if TESTING
    if (sBattle->testAllowGimmicks)
        request->rules &= ~RULE_NO_GIMMICKS;
    if (sBattle->testStrictAll)
        request->rules |= RULE_STRICT_ABILITIES | (request->version >= BATTLE_REQUEST_VERSION_WEATHER ? RULE_STRICT_MOVES : 0);
    if (sBattle->testAllowCriticalHits)
        request->rules &= ~RULE_NO_CRITICAL_HITS;
#endif
    // Ability lab: the battle id seeds the GC (repeatable runs); one fixture checks strict rules.
    // V15 fixtures are strict for moves too: every move must be simulated.
    if (sBattle->lab)
        request->rules |= RULE_FIXED_SEED | (sLabFixtures[sBattle->lab].strict ? RULE_STRICT_ABILITIES : 0)
                        | (sLabFixtures[sBattle->lab].strict && request->version >= BATTLE_REQUEST_VERSION_WEATHER
                           ? RULE_STRICT_MOVES : 0);
    if (sBattle->rental)
        request->rules |= RULE_STRICT_ABILITIES | RULE_STRICT_MOVES;  // RULE_STRICT_ITEMS below
    // M4-B1d-0c: E1 abilities, once the rules that decide them are final.
    if (request->version >= BATTLE_REQUEST_VERSION_ABILITIES)
        ExportE1Abilities(request);
    if (request->version >= BATTLE_REQUEST_VERSION_CONDITIONS)
    {
        if (!ResolveConditionRules(&request->conditions))
        {
            static const u8 unsupported[] = _("{ENG}Unsupported GC condition rules.");
            *reason = unsupported;
            Free(request);
            return FALSE;
        }
        request->rules &= ~RULE_IGNORE_STATUS;
    }
    if (request->version >= BATTLE_REQUEST_VERSION_VOLATILES && !ResolveVolatileRules(&request->volatiles))
    {
        static const u8 unsupported[] = _("{ENG}Unsupported GC volatile rules.");
        *reason = unsupported;
        Free(request);
        return FALSE;
    }
    if (request->version >= BATTLE_REQUEST_VERSION_WEATHER)
    {
        ResolveFieldRules(&request->field);
        if (sBattle->lab)
        {
            request->field.start_weather = sLabFixtures[sBattle->lab].startWeather;
            request->field.start_turns = sLabFixtures[sBattle->lab].startTurns;
        }
        if (request->version >= BATTLE_REQUEST_VERSION_TERRAIN)
        {
            ResolveTerrainRules(&request->terrain);
            if (sBattle->lab)
            {
                request->terrain.start_terrain = sLabFixtures[sBattle->lab].startTerrain;
                request->terrain.start_turns = sLabFixtures[sBattle->lab].startTerrainTurns;
            }
        }
        else if (MapBringsWeather())
        {
            // The overworld weather this build would bring into the battle is not exported yet.
            static const u8 unsupported[] = _("{ENG}Map weather is not supported in GC battles.");
            *reason = unsupported;
            Free(request);
            return FALSE;
        }
    }
    // M4-B1d-b: E7 once the rules are final, before the items are checked.
    if (!FinishE7(request, reason) || (sBattle->rental && !RentalAllRun(request, reason)))
    {
        Free(request);
        return FALSE;
    }
    // V17: the items take part only if all of them can (else none does, said on
    // both screens); the strict rule refuses the battle instead.
    if (request->version >= BATTLE_REQUEST_VERSION_ITEMS)
    {
        if (sBattle->strictItems)
            request->rules |= RULE_STRICT_ITEMS;
        // M4-B1a+: the rules are final here; audited Z-Crystals and Mega
        // Stones are held with no effect only if the whole battle allows it.
        sBattle->gimmickState = AcceptGimmickItems(request);
        sBattle->itemState = CheckItems(request, &sBattle->itemReason);
        if (sBattle->itemState == ITEMS_SIMULATED)
        {
            request->rules &= ~RULE_IGNORE_ITEMS;
        }
        else if (sBattle->strictItems)
        {
            static const u8 notSimulated[] = _("{ENG}Strict items: not simulated: ");
            static const u8 itemAbility[] = _("{ENG}Strict items: item ability: ");
            StringCopy(sItemRefusal, sBattle->itemState == ITEMS_OFF_ITEM ? notSimulated : itemAbility);
            StringAppend(sItemRefusal, sText_Jpn);
            StringAppend(sItemRefusal, sBattle->itemState == ITEMS_OFF_ITEM ? GetItemName(sBattle->itemReason)
                                                                           : gAbilitiesInfo[sBattle->itemReason].name);
            *reason = sItemRefusal;
            Free(request);
            return FALSE;
        }
    }
    request->trainer_id = sBattle->trainerId;
    request->trainer_class = trainer->trainerClass;
    request->reward_mode = 0;
    request->result_policy = sBattle->policy;
    request->type_count = NUMBER_OF_MON_TYPES;
    request->battle_id = sBattle->battleId;
    request->environment = sBattle->environment;
    for (a = 0; a < NUMBER_OF_MON_TYPES; a++)
        for (d = 0; d < NUMBER_OF_MON_TYPES; d++)
            request->type_chart[a * NUMBER_OF_MON_TYPES + d] = TypeQuarters(a, d);
    sBattle->requestLength = battle_request_encode(request, sBattle->request, sizeof(sBattle->request));
    Free(request);
    if (sBattle->requestLength == 0)
    {
        // Cannot happen with REQUEST_CAPACITY and three Pokemon a side (a Lab with
        // more has few moves); the battle is refused rather than sent cut.
        *reason = sText_RequestTooLarge;
        return FALSE;
    }
    return TRUE;
}

// ------------------------------------------------------------- handler

static void FreeBattle(void)
{
    FrontierGcBattle_FreeGfx();
    GcExtension_SetExtraMons(NULL, 0);
    TRY_FREE_AND_SET_NULL(sBattle);
}

static bool8 Init(const u8 **reason)
{
    sBattle = AllocZeroedUnchecked(sizeof(*sBattle));
    if (sBattle == NULL)
    {
        *reason = sText_NoMemory;
        return FALSE;
    }
    sBattle->format = sPendingFormat;
    sBattle->fieldCount = sPendingFormat == BATTLE_FORMAT_SINGLE ? 1 : sPendingFormat == BATTLE_FORMAT_DOUBLE ? 2 : 3;
    sBattle->roster = sPendingRoster;
    sBattle->endurance = sPendingEndurance;
    sBattle->lab = sPendingLab;
    sBattle->gen5Weather = sBattle->lab && sLabFixtures[sBattle->lab].gen5Weather;
    sBattle->gen7Terrain = sBattle->lab && sLabFixtures[sBattle->lab].gen7Terrain;
    sBattle->strictItems = sBattle->lab ? sLabFixtures[sBattle->lab].strictItems : sPendingStrictItems;
    sBattle->rental = sPendingRental;
    if (sBattle->rental)
        sBattle->strictItems = TRUE;
    sBattle->gen3Items = sBattle->lab && sLabFixtures[sBattle->lab].gen3Items;
    sBattle->labGeneration = LabE1Of(sBattle->lab) != NULL ? LabE1Of(sBattle->lab)->generation : 0;
    sPendingStrictItems = FALSE;  // one battle only
    sPendingRental = FALSE;
    sBattle->count = sBattle->roster && sBattle->format == BATTLE_FORMAT_DOUBLE ? 3 : sBattle->fieldCount;
    if (sBattle->lab)
        sBattle->count = sLabFixtures[sBattle->lab].count;
    if (sBattle->rental)
        sBattle->count = GC_RENTAL_TEAM;
#if TESTING
    if (sBattle->rental)
        sBattle->testMons = sTestRentalMons;
#endif
    sBattle->policy = IsLegacySingle() ? sPendingPolicy : RESULT_POLICY_DISPLAY_ONLY;
    sBattle->trainerId = sPendingTrainer;
    sBattle->environment = BattleSetup_GetEnvironmentId();
    sBattle->screen = SCREEN_PREPARE;
    if (BuildRequest(reason))
        return TRUE;
    FreeBattle();
    return FALSE;
}

static const u8 *GetRequest(u32 *length)
{
    *length = sBattle->requestLength;
    return sBattle->request;
}

static u16 HandleMultiApp(u16 opcode, const u8 *args, u16 argLength, u8 *out, u16 *outLength)
{
    BattleMultiState state;
    BattleRosterState received;
    BattleMultiAction action = sBattle->multiAction;
    u32 side, pos;
    u8 mask = 0, struggle = 0;
    const bool8 roster = sBattle->roster != 0;

    switch (opcode)
    {
    case BATTLE_OP_STATE_ROSTER:
    case BATTLE_OP_STATE_MULTI:
        if (roster)
        {
            if (opcode != BATTLE_OP_STATE_ROSTER)
                return APP_BAD_ARGS;
            if (sBattle->roster >= BATTLE_APP_VERSION_VOLATILES)
            {
                if (!battle_volatile_state_decode(args, argLength, &received))
                    return APP_BAD_ARGS;
            }
            else if (sBattle->roster >= BATTLE_APP_VERSION_CONDITIONS)
            {
                if (!battle_condition_state_decode(args, argLength, &received))
                    return APP_BAD_ARGS;
            }
            else if (sBattle->roster == BATTLE_APP_VERSION_PIVOT)
            {
                if (!battle_pivot_state_decode(args, argLength, &received))
                    return APP_BAD_ARGS;
            }
            else if (sBattle->roster >= BATTLE_APP_VERSION_STRUGGLE)
            {
                if (!battle_struggle_state_decode(args, argLength, &received))
                    return APP_BAD_ARGS;
            }
            else if (!battle_roster_state_decode(args, argLength, &received))
            {
                return APP_BAD_ARGS;
            }
            state = received.field_state;
            mask = received.reserves;
            struggle = received.struggle_mask;
            if (struggle >= (1u << sBattle->fieldCount))
                return APP_BAD_ARGS;
            if ((state.phase >= BPHASE_REPLACE && !mask) || mask >= (1u << sBattle->count)
             || (state.phase >= BPHASE_REPLACE && (state.actor >= sBattle->fieldCount
                 || ((state.phase == BPHASE_REPLACE) != (state.field[0][state.actor].party_slot == BATTLE_SLOT_NONE)))))
                return APP_BAD_ARGS;
            for (pos = 0; pos < BATTLE_MAX_PER_SIDE; pos++)
                if (received.player[pos].party_slot != (pos < sBattle->count ? GC_EXTRA_SLOT_BASE + pos : BATTLE_SLOT_NONE))
                    return APP_BAD_ARGS;
        }
        else if (opcode != BATTLE_OP_STATE_MULTI || !battle_multi_state_decode(args, argLength, &state))
            return APP_BAD_ARGS;
        for (side = 0; side < 2; side++)
            for (pos = 0; pos < BATTLE_FIELD_SLOTS; pos++)
            {
                u8 slot = state.field[side][pos].party_slot;
                if (slot == BATTLE_SLOT_NONE && (roster || pos >= sBattle->fieldCount || state.outcome == OUTCOME_UNSUPPORTED))
                    continue;
                if (slot < GC_EXTRA_SLOT_BASE + side * sBattle->count
                 || slot >= GC_EXTRA_SLOT_BASE + (side + 1) * sBattle->count)
                    return APP_BAD_ARGS;
            }
        if (sBattle->roster >= BATTLE_APP_VERSION_CONDITIONS)
        {
            memcpy(sBattle->status, received.status, sizeof(sBattle->status));
            memcpy(sBattle->stages, received.stages, sizeof(sBattle->stages));
            memcpy(sBattle->volatiles, received.volatiles, sizeof(sBattle->volatiles));
        }
        sBattle->multiState = state;
        sBattle->reserveMask = mask;
        sBattle->struggleMask = struggle;
        sBattle->haveState = TRUE;
        sBattle->multiAction = (BattleMultiAction){.token = state.token, .actor = state.actor};
        sBattle->screen = state.phase == BPHASE_CHOOSE ? SCREEN_COMMAND
                        : state.phase == BPHASE_ENDED ? SCREEN_ENDED
                        : state.phase == BPHASE_REPLACE ? SCREEN_REPLACE
                        : state.phase == BPHASE_PIVOT ? SCREEN_PIVOT : SCREEN_WAIT;
        sBattle->cursor = 0;
        if (state.phase >= BPHASE_REPLACE)
            while (!(mask & (1u << sBattle->cursor)))
                sBattle->cursor++;
        sBattle->rotation = BROT_KEEP;
        if (sBattle->format == BATTLE_FORMAT_ROTATION && state.phase == BPHASE_CHOOSE && !state.field[0][BPOS_CENTER].hp)
            sBattle->rotation = state.field[0][BPOS_LEFT].hp ? BROT_LEFT : BROT_RIGHT;
        GcExtension_Redraw();
        return APP_OK;
    case BATTLE_OP_ACTION_ROSTER:
    case BATTLE_OP_ACTION_MULTI:
        if (argLength != 0 || (opcode == BATTLE_OP_ACTION_ROSTER) != roster)
            return APP_BAD_ARGS;
        if (GcExtension_IsExitRequested())
            action.flags |= BACTION_FLAG_EXIT;
        *outLength = battle_multi_action_encode(&action, out);
        return APP_OK;
    }
    return APP_UNKNOWN_OP;
}

static u16 HandleApp(u16 opcode, const u8 *args, u16 argLength, u8 *out, u16 *outLength)
{
    BattleState state;
    BattleAction action = {0};

    if (!IsLegacySingle())
        return HandleMultiApp(opcode, args, argLength, out, outLength);
    switch (opcode)
    {
    case BATTLE_OP_STATE:
        if (!battle_state_decode(args, argLength, &state))
            return APP_BAD_ARGS;
        sBattle->state = state;
        sBattle->haveState = TRUE;
        memset(&sBattle->pending, 0, sizeof(sBattle->pending));
        if (state.phase == BPHASE_CHOOSE)
        {
            sBattle->screen = SCREEN_COMMAND;
            sBattle->cursor = 0;
        }
        else
        {
            sBattle->screen = state.phase == BPHASE_ENDED ? SCREEN_ENDED : SCREEN_WAIT;
        }
        GcExtension_Redraw();
        return APP_OK;
    case BATTLE_OP_ACTION:
        if (sBattle->pending.action != BACTION_NONE)
            action = sBattle->pending;
        else
            action.turn = sBattle->state.turn;
        if (GcExtension_IsExitRequested())
            action.flags |= BACTION_FLAG_EXIT;
        *outLength = battle_action_encode(&action, out);
        return APP_OK;
    }
    return APP_UNKNOWN_OP;
}

static u16 OnResult(u16 version, const u8 *data, u16 length)
{
    BattleResult result;
    u32 i, m;

    if (version != BATTLE_RESULT_VERSION || !battle_result_decode(data, length, &result))
        return RESULT_REJECTED;
    if (result.battle_id != sBattle->battleId || result.player_count != sBattle->count
     || result.opponent_count != sBattle->count)
        return RESULT_REJECTED;
    for (i = 0; i < result.player_count; i++)
    {
        u8 slot = IsLegacySingle() ? sBattle->leadSlot : GC_EXTRA_SLOT_BASE + i;
        struct Pokemon *mon = GcExtension_GetExportMon(slot);
        if (result.player[i].slot != slot || result.player[i].hp > GetMonData(mon, MON_DATA_MAX_HP))
            return RESULT_REJECTED;
        for (m = 0; m < MAX_MON_MOVES; m++)
        {
            u16 move = GetMonData(mon, MON_DATA_MOVE1 + m);
            u8 maxPp = move != MOVE_NONE ? CalculatePPWithBonus(move, GetMonData(mon, MON_DATA_PP_BONUSES), m) : 0;
            if (result.player[i].pp[m] > maxPp)
                return RESULT_REJECTED;
        }
    }
    sBattle->result = result;
    sBattle->resultAccepted = TRUE;
    return RESULT_ACCEPTED;
}

static void AppendNumber(u8 *dest, s32 value)
{
    u8 digits[8];
    ConvertIntToDecimalStringN(digits, value, STR_CONV_MODE_LEFT_ALIGN, 3);
    StringAppend(dest, sText_Eng);
    StringAppend(dest, digits);
}

// M4-B1n: what the reception is told. Leaving, a lost link and a refusal are
// never a loss.
static u8 RentalOutcome(void)
{
    if (sBattle->resultAccepted)
    {
        switch (sBattle->result.outcome)
        {
        case OUTCOME_WIN:       return GC_RENTAL_WIN;
        case OUTCOME_LOSE:      return GC_RENTAL_LOSE;
        case OUTCOME_DRAW:      return GC_RENTAL_DRAW;
        case OUTCOME_CANCELLED: return GC_RENTAL_CANCELLED;
        default:                return GC_RENTAL_NOT_STARTED;  // the GameCube refused the battle
        }
    }
    if (!sBattle->haveState || sBattle->multiState.outcome == OUTCOME_UNSUPPORTED)
        return GC_RENTAL_NOT_STARTED;
    return GC_RENTAL_NO_RESULT;
}

// Runs once, after the link is closed. Only the "apply" policy writes HP/PP,
// only for a validated result, only to the same lead Pokemon, only once.
static const u8 *Finish(bool8 *changedParty)
{
    struct Pokemon *lead = &gParties[B_TRAINER_PLAYER][sBattle->leadSlot];
    u32 i, before;

    if (sBattle->rental)
        FrontierGcRental_SetOutcome(RentalOutcome());
    if (!sBattle->resultAccepted)
        return sText_NoResult;
    if (sBattle->policy != RESULT_POLICY_APPLY_HP_PP || sBattle->applied
     || sBattle->result.outcome == OUTCOME_CANCELLED || sBattle->result.outcome == OUTCOME_UNSUPPORTED)
        return sText_NotApplied;
    if (GetMonData(lead, MON_DATA_PERSONALITY) != sBattle->leadPersonality)
        return sText_ApplyRefused;
    before = GetMonData(lead, MON_DATA_HP);
    SetMonData(lead, MON_DATA_HP, &sBattle->result.player[0].hp);
    for (i = 0; i < MAX_MON_MOVES; i++)
        SetMonData(lead, MON_DATA_PP1 + i, &sBattle->result.player[0].pp[i]);
    sBattle->applied = TRUE;
    *changedParty = TRUE;
    StringCopy(sBattle->message, sText_AppliedHp);
    AppendNumber(sBattle->message, before);
    StringAppend(sBattle->message, sText_Slash);
    AppendNumber(sBattle->message, sBattle->result.player[0].hp);
    return sBattle->message;
}

void FrontierGcBattle_GetScene(struct FrontierGcBattleScene *scene)
{
    scene->player = sBattle != NULL ? &gParties[B_TRAINER_PLAYER][sBattle->leadSlot] : NULL;
    scene->opponent = sBattle != NULL ? &sBattle->opponent[0] : NULL;
    scene->trainerId = sBattle != NULL ? sBattle->trainerId : 0;
    scene->environment = sBattle != NULL ? sBattle->environment : 0;
}

// ------------------------------------------------------------- GBA screen

static void AppendMonLine(u8 *text, struct Pokemon *mon)
{
    u8 name[POKEMON_NAME_BUFFER_SIZE];
    GetMonData(mon, MON_DATA_NICKNAME, name);
    StringAppend(text, sText_Jpn);
    StringAppend(text, name);
    StringAppend(text, sText_Lv);
    AppendNumber(text, GetMonData(mon, MON_DATA_LEVEL));
}

static void DrawHp(u8 body, u8 line, u16 hp, u16 max)
{
    u8 text[32];
    StringCopy(text, sText_Hp);
    AppendNumber(text, hp);
    StringAppend(text, sText_Slash);
    AppendNumber(text, max);
    GcExtension_PrintLine(body, text, 136, line, GC_COLOR_NORMAL);
}

// V17: before the battle, whether held items take part; when every item is
// off, why (the item that is not simulated, or the item ability).
static void DrawItemState(u8 body, u8 row)
{
    static const u8 simulated[] = _("{ENG}Held items: simulated");
    static const u8 off[] = _("{ENG}ALL HELD ITEM EFFECTS ARE OFF");
    static const u8 notSimulated[] = _("{ENG}Not simulated: ");
    static const u8 itemAbility[] = _("{ENG}Item ability: ");
    u8 text[64];
    if (sBattle->itemState == ITEMS_NOT_SENT)
        return;
    if (sBattle->itemState == ITEMS_SIMULATED)
    {
        GcExtension_PrintLine(body, simulated, 0, row, GC_COLOR_DIM);
        return;
    }
    GcExtension_PrintLine(body, off, 0, row, GC_COLOR_ERROR);
    StringCopy(text, sBattle->itemState == ITEMS_OFF_ITEM ? notSimulated : itemAbility);
    StringAppend(text, sText_Jpn);
    StringAppend(text, sBattle->itemState == ITEMS_OFF_ITEM ? GetItemName(sBattle->itemReason)
                                                           : gAbilitiesInfo[sBattle->itemReason].name);
    GcExtension_PrintLine(body, text, 0, row + 1, GC_COLOR_ERROR);
}

// V17, during the battle: the last body row of every screen that is not a list
// says that every item is off (the first command prompt comes before any action).
static void DrawItemNotice(u8 body)
{
    static const u8 off[] = _("{ENG}ALL ITEMS OFF: ");
    u8 text[64];
    if (sBattle->itemState != ITEMS_OFF_ITEM && sBattle->itemState != ITEMS_OFF_ABILITY)
        return;
    StringCopy(text, off);
    StringAppend(text, sText_Jpn);
    StringAppend(text, sBattle->itemState == ITEMS_OFF_ITEM ? GetItemName(sBattle->itemReason)
                                                           : gAbilitiesInfo[sBattle->itemReason].name);
    GcExtension_PrintLine(body, text, 0, 5, GC_COLOR_ERROR);
}

static void DrawSingle(u8 body, u8 help)
{
    struct Pokemon *lead = &gParties[B_TRAINER_PLAYER][sBattle->leadSlot];
    u8 text[64];
    u32 i;

    if (!sBattle->haveState)
    {
        GcExtension_PrintLine(body, sText_Prepare, 0, 0, GC_COLOR_NORMAL);
        DrawItemState(body, 2);
        return;
    }
    StringCopy(text, sText_Vs);
    AppendMonLine(text, &sBattle->opponent[0]);
    GcExtension_PrintLine(body, text, 0, 0, GC_COLOR_DIM);
    DrawHp(body, 0, sBattle->state.opponent_hp, sBattle->state.opponent_max_hp);
    text[0] = EOS;
    AppendMonLine(text, lead);
    GcExtension_PrintLine(body, text, 0, 1, GC_COLOR_NORMAL);
    DrawHp(body, 1, sBattle->state.player_hp, sBattle->state.player_max_hp);

    switch (sBattle->screen)
    {
    case SCREEN_COMMAND:
        GcExtension_PrintLine(body, sText_Cursor, 0, 3, GC_COLOR_HIGHLIGHT);
        GcExtension_PrintLine(body, sText_Fight, 12, 3, GC_COLOR_HIGHLIGHT);
        GcExtension_PrintLine(help, sText_HelpCommand, 0, 0, GC_COLOR_NORMAL);
        break;
    case SCREEN_MOVES:
        for (i = 0; i < MAX_MON_MOVES; i++)
        {
            u16 move = GetMonData(lead, MON_DATA_MOVE1 + i);
            bool8 usable = (sBattle->supportedMask & (1u << i)) && sBattle->state.pp[i] > 0;
            u8 color = !usable ? GC_COLOR_DIM : i == sBattle->cursor ? GC_COLOR_HIGHLIGHT : GC_COLOR_NORMAL;
            if (move == MOVE_NONE)
                continue;
            if (i == sBattle->cursor)
                GcExtension_PrintLine(body, sText_Cursor, 0, 2 + i, color);
            StringCopy(text, sText_Jpn);
            StringAppend(text, GetMoveName(move));
            GcExtension_PrintLine(body, text, 12, 2 + i, color);
            if (!(sBattle->supportedMask & (1u << i)))
            {
                GcExtension_PrintLine(body, sText_Unsupported, 120, 2 + i, GC_COLOR_DIM);
            }
            else
            {
                StringCopy(text, sText_Pp);
                AppendNumber(text, sBattle->state.pp[i]);
                StringAppend(text, sText_Slash);
                AppendNumber(text, CalculatePPWithBonus(move, GetMonData(lead, MON_DATA_PP_BONUSES), i));
                GcExtension_PrintLine(body, text, 150, 2 + i, color);
            }
        }
        GcExtension_PrintLine(help, sText_HelpMoves, 0, 0, GC_COLOR_NORMAL);
        break;
    case SCREEN_QUIT:
        GcExtension_DrawQuitPrompt(body, help, sBattle->quitYes);
        break;
    case SCREEN_TARGET:
    case SCREEN_REPLACE:
    case SCREEN_SWITCH:
    case SCREEN_PIVOT:
    case SCREEN_WAIT:
        GcExtension_PrintLine(body, sText_Wait, 0, 3, GC_COLOR_DIM);
        break;
    case SCREEN_ENDED:
        switch (sBattle->state.outcome)
        {
        case OUTCOME_WIN:  GcExtension_PrintLine(body, sText_Win, 0, 3, GC_COLOR_HIGHLIGHT); break;
        case OUTCOME_LOSE: GcExtension_PrintLine(body, sText_Lose, 0, 3, GC_COLOR_ERROR); break;
        case OUTCOME_CANCELLED: GcExtension_PrintLine(body, sText_Cancelled, 0, 3, GC_COLOR_NORMAL); break;
        default: GcExtension_PrintLine(body, sText_Refused, 0, 3, GC_COLOR_ERROR); break;
        }
        GcExtension_PrintLine(help, sText_HelpEnded, 0, 0, GC_COLOR_NORMAL);
        break;
    }
}

// The screens where B gives the battle up ask first. Nothing is sent and
// nothing chosen changes before Yes: the GameCube keeps waiting for the same
// command, with the commands already given for this turn.
static void OpenQuitPrompt(void)
{
    sBattle->quitFrom = sBattle->screen;
    sBattle->quitYes = FALSE;
    sBattle->screen = SCREEN_QUIT;
}

// TRUE on Yes. No and B go back to the screen B was pressed on.
static bool8 InputQuitPrompt(void)
{
    const enum GcQuitAnswer answer = GcExtension_QuitPromptKey(&sBattle->quitYes);
    if (answer == GC_QUIT_IDLE)
        return FALSE;
    if (answer != GC_QUIT_MOVED)
        sBattle->screen = sBattle->quitFrom;
    PlaySE(SE_SELECT);
    GcExtension_Redraw();
    return answer == GC_QUIT_YES;
}

static bool8 MoveUsable(u8 slot)
{
    return (sBattle->supportedMask & (1u << slot)) && sBattle->state.pp[slot] > 0;
}

static void InputSingle(void)
{
    u32 i;
    switch (sBattle->screen)
    {
    case SCREEN_COMMAND:
        if (JOY_NEW(A_BUTTON))
        {
            PlaySE(SE_SELECT);
            sBattle->screen = SCREEN_MOVES;
            for (sBattle->cursor = 0; sBattle->cursor < MAX_MON_MOVES && !MoveUsable(sBattle->cursor); sBattle->cursor++)
                ;
            if (sBattle->cursor == MAX_MON_MOVES)
                sBattle->cursor = 0;
            GcExtension_Redraw();
        }
        else if (JOY_NEW(B_BUTTON))
        {
            PlaySE(SE_SELECT);
            OpenQuitPrompt();
            GcExtension_Redraw();
        }
        break;
    case SCREEN_QUIT:
        if (InputQuitPrompt())
        {
            sBattle->pending.turn = sBattle->state.turn;
            sBattle->pending.action = BACTION_FORFEIT;
            sBattle->screen = SCREEN_WAIT;
        }
        break;
    case SCREEN_MOVES:
        if (JOY_REPEAT(DPAD_UP) || JOY_REPEAT(DPAD_DOWN))
        {
            s32 step = JOY_REPEAT(DPAD_UP) ? MAX_MON_MOVES - 1 : 1;
            for (i = 0; i < MAX_MON_MOVES; i++)
            {
                sBattle->cursor = (sBattle->cursor + step) % MAX_MON_MOVES;
                if (GetMonData(&gParties[B_TRAINER_PLAYER][sBattle->leadSlot], MON_DATA_MOVE1 + sBattle->cursor) != MOVE_NONE)
                    break;
            }
            PlaySE(SE_SELECT);
            GcExtension_Redraw();
        }
        else if (JOY_NEW(A_BUTTON) && MoveUsable(sBattle->cursor))
        {
            PlaySE(SE_SELECT);
            sBattle->pending.turn = sBattle->state.turn;
            sBattle->pending.action = BACTION_MOVE;
            sBattle->pending.move_slot = sBattle->cursor;
            sBattle->screen = SCREEN_WAIT;
            GcExtension_Redraw();
        }
        else if (JOY_NEW(A_BUTTON))
        {
            PlaySE(SE_FAILURE);
        }
        else if (JOY_NEW(B_BUTTON))
        {
            PlaySE(SE_SELECT);
            sBattle->screen = SCREEN_COMMAND;
            GcExtension_Redraw();
        }
        break;
    case SCREEN_ENDED:
        if (JOY_NEW(A_BUTTON))
        {
            PlaySE(SE_SELECT);
            GcExtension_RequestExit();
        }
        break;
    }
}

static const u8 sText_PositionHp[] = _("{ENG} HP ");
static const u8 sText_Left[] = _("{ENG}L");
static const u8 sText_Center[] = _("{ENG}C");
static const u8 sText_Right[] = _("{ENG}R");
static const u8 sText_Front[] = _("{ENG}FRONT");
static const u8 sText_Target[] = _("{ENG}Choose enemy position");
static const u8 sText_TargetHelp[] = _("{ENG}D-Pad: Target  A: OK  B: Back");
static const u8 sText_ShiftHelp[] = _("{ENG}A: Fight  SELECT: Shift  B: Quit");
static const u8 sText_RotateHelp[] = _("{ENG}L/R: Rotate  A: Fight  B: Quit");
static const u8 sText_Empty[] = _("{ENG}--");

static u8 SelectedPosition(void)
{
    if (sBattle->format != BATTLE_FORMAT_ROTATION)
        return sBattle->multiState.actor;
    if (sBattle->rotation == BROT_LEFT)
        return BPOS_LEFT;
    if (sBattle->rotation == BROT_RIGHT)
        return BPOS_RIGHT;
    return BPOS_CENTER;
}

static const u8 *PositionName(u8 pos)
{
    if (pos == BPOS_LEFT)
        return sText_Left;
    if (pos == BPOS_RIGHT || sBattle->format == BATTLE_FORMAT_DOUBLE)
        return sText_Right;
    return sBattle->format == BATTLE_FORMAT_ROTATION ? sText_Front : sText_Center;
}

static u8 FirstChoice(u8 mask)
{
    u8 i;
    for (i = 0; i < MAX_MON_MOVES; i++)
        if (mask & (1 << i))
            return i;
    return 0;
}

static u8 ChoiceAfter(u8 mask, u8 current, u8 count, bool8 backward)
{
    u8 i;
    for (i = 0; i < count; i++)
    {
        current = (current + (backward ? count - 1 : 1)) % count;
        if (mask & (1u << current))
            return current;
    }
    return current;
}

static u8 AvailableMoves(u8 pos)
{
    u8 mask = 0, i;
    for (i = 0; i < MAX_MON_MOVES; i++)
        if (sBattle->multiState.targets[pos][i])
            mask |= 1u << i;
    return mask;
}

static const u8 *ConditionLabel(u8 kind)
{
    static const u8 *const labels[] = {
        COMPOUND_STRING("{ENG}"),
        COMPOUND_STRING("{ENG} PSN"),
        COMPOUND_STRING("{ENG} TOX"),
        COMPOUND_STRING("{ENG} BRN"),
        COMPOUND_STRING("{ENG} PAR"),
        COMPOUND_STRING("{ENG} SLP"),
        COMPOUND_STRING("{ENG} FRZ"),
        COMPOUND_STRING("{ENG} FRB"),
    };
    return labels[kind];
}

// Short volatile marks for the field rows (APP V9): c confused, s substitute,
// ! charging or out of reach, r recharging.
static void AppendVolatileMarks(u8 *text, u8 flags)
{
    static const u8 confused[] = _("{ENG}c");
    static const u8 substitute[] = _("{ENG}s");
    static const u8 charging[] = _("{ENG}!");
    static const u8 recharging[] = _("{ENG}r");
    if (flags & BVF_CONFUSED)
        StringAppend(text, confused);
    if (flags & BVF_SUBSTITUTE)
        StringAppend(text, substitute);
    if (flags & BVF_CHARGING)
        StringAppend(text, charging);
    if (flags & BVF_RECHARGING)
        StringAppend(text, recharging);
}

static void DrawConditionSummary(u8 body, u8 pos)
{
    static const u8 *const stats[] = {
        COMPOUND_STRING("{ENG} A"), COMPOUND_STRING("{ENG} D"), COMPOUND_STRING("{ENG} SA"),
        COMPOUND_STRING("{ENG} SD"), COMPOUND_STRING("{ENG} S"), COMPOUND_STRING("{ENG} AC"),
        COMPOUND_STRING("{ENG} EV"),
    };
    static const u8 plus[] = _("{ENG}+");
    static const u8 minus[] = _("{ENG}-");
    u8 text[96];
    StringCopy(text, ConditionLabel(sBattle->status[0][pos]));
    if (sBattle->volatiles[0][pos] & BVF_CONFUSED)
        StringAppend(text, COMPOUND_STRING("{ENG} CNF"));
    if (sBattle->volatiles[0][pos] & BVF_SUBSTITUTE)
        StringAppend(text, COMPOUND_STRING("{ENG} SUB"));
    for (u32 i = 0; i < BSTAT_COUNT; i++)
    {
        s8 stage = sBattle->stages[0][pos][i];
        if (!stage)
            continue;
        StringAppend(text, stats[i]);
        StringAppend(text, stage > 0 ? plus : minus);
        AppendNumber(text, stage > 0 ? stage : -stage);
    }
    GcExtension_PrintLine(body, text, 0, 2, GC_COLOR_NORMAL);
}

static void DrawPositions(u8 body, u8 side, u8 row, u8 selected, u8 legal)
{
    const BattleMultiState *state = &sBattle->multiState;
    u8 slot, text[32];
    for (slot = 0; slot < sBattle->fieldCount; slot++)
    {
        const BattleFieldMon *mon = &state->field[side][slot];
        u8 color = !(legal & (1 << slot)) || !mon->hp ? GC_COLOR_DIM
                 : slot == selected ? GC_COLOR_HIGHLIGHT : GC_COLOR_NORMAL;
        static const u8 shortFront[] = _("{ENG}F");
        static const u8 colon[] = _("{ENG}:");
        const bool8 conditions = sBattle->roster >= BATTLE_APP_VERSION_CONDITIONS;
        const u8 *name = PositionName(slot);
        StringCopy(text, conditions && name == sText_Front ? shortFront : name);
        StringAppend(text, conditions ? colon : sText_PositionHp);
        if (mon->hp)
        {
            AppendNumber(text, mon->hp);
            if (conditions)
                StringAppend(text, ConditionLabel(sBattle->status[side][slot]));
            AppendVolatileMarks(text, sBattle->volatiles[side][slot]);
        }
        else
            StringAppend(text, sText_Empty);
        if (slot == selected)
            GcExtension_PrintLine(body, sText_Cursor, slot * 74, row, color);
        GcExtension_PrintLine(body, text, slot * 74 + 9, row, color);
    }
}

static void DrawMulti(u8 body, u8 help)
{
    const BattleMultiState *state = &sBattle->multiState;
    const bool8 rotation = sBattle->format == BATTLE_FORMAT_ROTATION;
    const u8 pos = SelectedPosition();
    const BattleFieldMon *mon = &state->field[0][pos];
    u8 text[64], i;

    if (!sBattle->haveState)
    {
        GcExtension_PrintLine(body, sText_Prepare, 0, 0, GC_COLOR_NORMAL);
        DrawItemState(body, 2);
        return;
    }
    DrawPositions(body, 1, 0, sBattle->screen == SCREEN_TARGET ? sBattle->target : BATTLE_SLOT_NONE,
                  sBattle->screen == SCREEN_TARGET ? state->targets[pos][sBattle->cursor] : 7);
    if (sBattle->screen == SCREEN_QUIT)
    {
        GcExtension_DrawQuitPrompt(body, help, sBattle->quitYes);
        DrawItemNotice(body);
        return;
    }
    if (sBattle->screen == SCREEN_REPLACE || sBattle->screen == SCREEN_SWITCH || sBattle->screen == SCREEN_PIVOT)
    {
        static const u8 choose[] = _("{ENG}Choose a reserve for ");
        static const u8 switchOut[] = _("{ENG}Switch out position ");
        static const u8 replaceHelp[] = _("{ENG}A: Send out   B: Quit?");
        static const u8 switchHelp[] = _("{ENG}A: Switch   B: Back");
        const bool8 switching = sBattle->screen == SCREEN_SWITCH;
        StringCopy(text, switching ? switchOut : choose);
        StringAppend(text, PositionName(state->actor));
        GcExtension_PrintLine(body, text, 0, 1, GC_COLOR_HIGHLIGHT);
        u8 row = 2;
        for (i = 0; i < sBattle->count; i++)
        {
            if (!(sBattle->reserveMask & (1u << i)))
                continue;
            u8 color = i == sBattle->cursor ? GC_COLOR_HIGHLIGHT : GC_COLOR_NORMAL;
            if (i == sBattle->cursor)
                GcExtension_PrintLine(body, sText_Cursor, 0, row, color);
            text[0] = EOS;
            AppendMonLine(text, GcExtension_GetExportMon(GC_EXTRA_SLOT_BASE + i));
            GcExtension_PrintLine(body, text, 12, row++, color);
        }
        GcExtension_PrintLine(help, switching ? switchHelp : replaceHelp, 0, 0, GC_COLOR_NORMAL);
        return;
    }
    if (sBattle->screen == SCREEN_ENDED)
    {
        const u8 *result = state->outcome == OUTCOME_WIN ? sText_Win : state->outcome == OUTCOME_LOSE ? sText_Lose
                         : state->outcome == OUTCOME_DRAW ? sText_Draw
                         : state->outcome == OUTCOME_CANCELLED ? sText_Cancelled : sText_Refused;
        GcExtension_PrintLine(body, result, 0, 3, GC_COLOR_HIGHLIGHT);
        GcExtension_PrintLine(help, sText_HelpEnded, 0, 0, GC_COLOR_NORMAL);
        DrawItemNotice(body);
        return;
    }
    if (sBattle->screen == SCREEN_WAIT)
    {
        GcExtension_PrintLine(body, sText_Wait, 0, 3, GC_COLOR_DIM);
        DrawItemNotice(body);
        return;
    }

    StringCopy(text, PositionName(pos));
    StringAppend(text, sText_Cursor);
    AppendMonLine(text, GcExtension_GetExportMon(mon->party_slot));
    GcExtension_PrintLine(body, text, 0, 1, GC_COLOR_HIGHLIGHT);
    DrawHp(body, 1, mon->hp, mon->max_hp);

    if (sBattle->screen == SCREEN_COMMAND)
    {
        if (sBattle->roster >= BATTLE_APP_VERSION_CONDITIONS)
            DrawConditionSummary(body, pos);
        DrawPositions(body, 0, 3, pos, 7);
        static const u8 switchHint[] = _("{ENG}START: Party");
        static const u8 struggleText[] = _("{ENG}Struggle");
        GcExtension_PrintLine(body, sBattle->struggleMask & (1u << pos) ? struggleText : sText_Fight,
                              0, 4, GC_COLOR_HIGHLIGHT);
        GcExtension_PrintLine(help, rotation ? sText_RotateHelp
                            : state->flags & BATTLE_MULTI_SHIFT ? sText_ShiftHelp : sText_HelpCommand,
                              0, 0, GC_COLOR_NORMAL);
        if (sBattle->reserveMask)
            GcExtension_PrintLine(body, switchHint, 88, 4, GC_COLOR_NORMAL);
        DrawItemNotice(body);
        return;
    }
    if (sBattle->screen == SCREEN_TARGET)
    {
        GcExtension_PrintLine(body, sText_Target, 0, 3, GC_COLOR_HIGHLIGHT);
        GcExtension_PrintLine(help, sText_TargetHelp, 0, 0, GC_COLOR_NORMAL);
        DrawItemNotice(body);
        return;
    }

    for (i = 0; i < MAX_MON_MOVES; i++)
    {
        u16 move = GetMonData(GcExtension_GetExportMon(mon->party_slot), MON_DATA_MOVE1 + i);
        u8 color = !state->targets[pos][i] ? GC_COLOR_DIM : i == sBattle->cursor ? GC_COLOR_HIGHLIGHT : GC_COLOR_NORMAL;
        if (move == MOVE_NONE)
            continue;
        if (i == sBattle->cursor)
            GcExtension_PrintLine(body, sText_Cursor, 0, 2 + i, color);
        StringCopy(text, sText_Jpn);
        StringAppend(text, GetMoveName(move));
        GcExtension_PrintLine(body, text, 12, 2 + i, color);
        StringCopy(text, sText_Pp);
        AppendNumber(text, state->pp[pos][i]);
        GcExtension_PrintLine(body, text, 150, 2 + i, color);
    }
    GcExtension_PrintLine(help, sText_HelpMoves, 0, 0, GC_COLOR_NORMAL);
}

static void QueueMultiAction(u8 kind, u8 target)
{
    sBattle->multiAction.action = kind;
    sBattle->multiAction.move_slot = kind == BACTION_MOVE ? sBattle->cursor : 0;
    sBattle->multiAction.target = target;
    sBattle->multiAction.rotation = kind == BACTION_MOVE || kind == BACTION_STRUGGLE ? sBattle->rotation : BROT_KEEP;
    sBattle->screen = SCREEN_WAIT;
}

static void InputMulti(void)
{
    const BattleMultiState *state = &sBattle->multiState;
    const u8 pos = SelectedPosition();
    const u8 mask = AvailableMoves(pos);
    switch (sBattle->screen)
    {
    case SCREEN_COMMAND:
        if (sBattle->format == BATTLE_FORMAT_ROTATION && (JOY_NEW(L_BUTTON) || JOY_NEW(R_BUTTON)))
        {
            const bool8 left = JOY_NEW(L_BUTTON) != 0;
            const u8 next = left ? BROT_LEFT : BROT_RIGHT;
            const u8 rotation = sBattle->rotation == next ? BROT_KEEP : next;
            const u8 slot = rotation == BROT_KEEP ? BPOS_CENTER : left ? BPOS_LEFT : BPOS_RIGHT;
            if (!AvailableMoves(slot) && !(sBattle->struggleMask & (1u << slot)))
            {
                PlaySE(SE_FAILURE);
                return;
            }
            sBattle->rotation = rotation;
        }
        else if (JOY_NEW(START_BUTTON) && sBattle->reserveMask)
        {
            sBattle->cursor = ChoiceAfter(sBattle->reserveMask, sBattle->count - 1, sBattle->count, FALSE);
            sBattle->screen = SCREEN_SWITCH;
        }
        else if (JOY_NEW(SELECT_BUTTON) && (state->flags & BATTLE_MULTI_SHIFT))
            QueueMultiAction(BACTION_SHIFT, 0);
        else if (JOY_NEW(B_BUTTON))
            OpenQuitPrompt();
        else if (JOY_NEW(A_BUTTON) && (sBattle->struggleMask & (1u << pos)))
            QueueMultiAction(BACTION_STRUGGLE, 0);
        else if (JOY_NEW(A_BUTTON) && mask)
        {
            sBattle->cursor = FirstChoice(mask);
            sBattle->screen = SCREEN_MOVES;
        }
        else
            return;
        break;
    case SCREEN_MOVES:
        if (JOY_REPEAT(DPAD_UP) || JOY_REPEAT(DPAD_DOWN))
            sBattle->cursor = ChoiceAfter(mask, sBattle->cursor, MAX_MON_MOVES, JOY_REPEAT(DPAD_UP));
        else if (JOY_NEW(B_BUTTON))
            sBattle->screen = SCREEN_COMMAND;
        else if (JOY_NEW(A_BUTTON) && (mask & (1 << sBattle->cursor)))
        {
            u8 targets = state->targets[pos][sBattle->cursor];
            sBattle->target = FirstChoice(targets & 7);
            if ((targets & BATTLE_TARGET_AUTO) || sBattle->format == BATTLE_FORMAT_ROTATION)
                QueueMultiAction(BACTION_MOVE, sBattle->target);
            else
                sBattle->screen = SCREEN_TARGET;
        }
        else
            return;
        break;
    case SCREEN_TARGET:
        if (JOY_REPEAT(DPAD_LEFT) || JOY_REPEAT(DPAD_RIGHT))
            sBattle->target = ChoiceAfter(state->targets[pos][sBattle->cursor] & 7,
                                         sBattle->target, sBattle->fieldCount, JOY_REPEAT(DPAD_LEFT));
        else if (JOY_NEW(B_BUTTON))
            sBattle->screen = SCREEN_MOVES;
        else if (JOY_NEW(A_BUTTON))
            QueueMultiAction(BACTION_MOVE, sBattle->target);
        else
            return;
        break;
    case SCREEN_REPLACE:
    case SCREEN_SWITCH:
    case SCREEN_PIVOT:
        if (JOY_REPEAT(DPAD_UP) || JOY_REPEAT(DPAD_DOWN))
            sBattle->cursor = ChoiceAfter(sBattle->reserveMask, sBattle->cursor, sBattle->count, JOY_REPEAT(DPAD_UP));
        else if (JOY_NEW(A_BUTTON))
            QueueMultiAction(sBattle->screen == SCREEN_SWITCH ? BACTION_SWITCH :
                             sBattle->screen == SCREEN_PIVOT ? BACTION_PIVOT : BACTION_REPLACE, sBattle->cursor);
        else if (JOY_NEW(B_BUTTON))
        {
            if (sBattle->screen == SCREEN_SWITCH)
                sBattle->screen = SCREEN_COMMAND;
            else
                OpenQuitPrompt();
        }
        else
            return;
        break;
    case SCREEN_QUIT:
        if (InputQuitPrompt())
            QueueMultiAction(BACTION_FORFEIT, 0);
        return;
    case SCREEN_ENDED:
        if (!JOY_NEW(A_BUTTON))
            return;
        GcExtension_RequestExit();
        break;
    default:
        return;
    }
    PlaySE(SE_SELECT);
    GcExtension_Redraw();
}

static void Draw(u8 body, u8 help)
{
    if (IsLegacySingle())
        DrawSingle(body, help);
    else
        DrawMulti(body, help);
}

static void Input(void)
{
    if (IsLegacySingle())
        InputSingle();
    else
        InputMulti();
}

// A battle that has begun and has no result yet.
static bool8 ConfirmLeave(void)
{
    return sBattle != NULL && sBattle->haveState && !sBattle->resultAccepted;
}

static const struct GcModeHandler sFrontierGcBattleMode =
{
    .modeId = GC_MODE_BATTLE,
    .modeVersion = BATTLE_MODE_VERSION,
    .appId = APP_GC_BATTLE,
    .appVersion = BATTLE_APP_VERSION,
    .init = Init,
    .getRequest = GetRequest,
    .handleApp = HandleApp,
    .draw = Draw,
    .input = Input,
    .onResult = OnResult,
    .finish = Finish,
    .free = FreeBattle,
    .resolveAsset = FrontierGcBattle_ResolveAsset,
    .confirmLeave = ConfirmLeave,
};

// Script special (waitstate): VAR_0x8004 = result policy (0 show, 1 apply
// HP/PP), VAR_0x8005 = trainer id. VAR_0x8006 is the format (0 for
// Single). Bits 8 through 12 select the lifecycle fixtures, bit 13 selects V7,
// bit 14 the V8 move effect fixtures and bit 15 the volatile fixtures as V12
// with abilities (with bit 11: as V11; bit 10: V10; bit 9: V9; with bit 8:
// level-5 foes for endurance, debug menu only).
static EWRAM_DATA struct GcModeHandler sFrontierGcRosterMode = {0};

void FrontierGcBattle_Start(void)
{
    u8 format = gSpecialVar_0x8006 & 0xff;
    sPendingPolicy = gSpecialVar_0x8004 == RESULT_POLICY_APPLY_HP_PP ? RESULT_POLICY_APPLY_HP_PP : RESULT_POLICY_DISPLAY_ONLY;
    sPendingTrainer = gSpecialVar_0x8005;
    sPendingFormat = format >= BATTLE_FORMAT_DOUBLE && format <= BATTLE_FORMAT_ROTATION ? format : BATTLE_FORMAT_SINGLE;
    sPendingRoster = 0;
    sPendingEndurance = FALSE;
    sPendingLab = 0;
    sPendingRental = FALSE;
    if (gSpecialVar_0x8006 & 0x8000)
    {
        // V12 (multi-hook abilities); bits 11, 10, 9 keep V11, V10, V9 for regression runs.
        sPendingRoster = (gSpecialVar_0x8006 & 0x200) ? BATTLE_APP_VERSION_VOLATILES
                       : (gSpecialVar_0x8006 & 0x400) ? BATTLE_APP_VERSION_TIMING
                       : (gSpecialVar_0x8006 & 0x800) ? BATTLE_APP_VERSION_ABILITIES
                       : BATTLE_APP_VERSION_ABILITY_HOOKS;
        sPendingEndurance = (gSpecialVar_0x8006 & 0x100) != 0;
    }
    else if (gSpecialVar_0x8006 & 0x4000)
        sPendingRoster = BATTLE_APP_VERSION_EFFECTS;
    else if (gSpecialVar_0x8006 & 0x2000)
        sPendingRoster = BATTLE_APP_VERSION_CONDITIONS;
    else if (format == BATTLE_FORMAT_DOUBLE)
    {
        if (gSpecialVar_0x8006 & 0x1000)
            sPendingRoster = BATTLE_APP_VERSION_PIVOT;
        else if (gSpecialVar_0x8006 & 0x800)
            sPendingRoster = BATTLE_APP_VERSION_DRAG;
        else if (gSpecialVar_0x8006 & 0x400)
            sPendingRoster = BATTLE_APP_VERSION_STRUGGLE;
        else if (gSpecialVar_0x8006 & 0x200)
            sPendingRoster = BATTLE_APP_VERSION_SWITCH;
        else if (gSpecialVar_0x8006 & 0x100)
            sPendingRoster = BATTLE_APP_VERSION_ROSTER;
    }
    if (sPendingRoster)
    {
        sFrontierGcRosterMode = sFrontierGcBattleMode;
        sFrontierGcRosterMode.appVersion = sPendingRoster;
        GcStartMode(&sFrontierGcRosterMode);
    }
    else
    {
        GcStartMode(&sFrontierGcBattleMode);
    }
}

// M4-B1n: the rental battle of frontier_gc_rental.c, which has made the teams.
// Single, or Double since M4-B1p, three a side, request V26 (exporter generation 4) and every
// strict rule: it names the version itself, so a later one does not change it.
void FrontierGcBattle_StartRental(void)
{
    sPendingPolicy = RESULT_POLICY_DISPLAY_ONLY;
    sPendingTrainer = TRAINER_CALVIN_1;
    sPendingFormat = FrontierGcRental_IsDouble() ? BATTLE_FORMAT_DOUBLE : BATTLE_FORMAT_SINGLE;
    sPendingRoster = BATTLE_APP_VERSION_RECOVERY;
    sPendingEndurance = FALSE;
    sPendingLab = 0;
    sPendingRental = TRUE;
    sFrontierGcRosterMode = sFrontierGcBattleMode;
    sFrontierGcRosterMode.appVersion = sPendingRoster;
    GcStartMode(&sFrontierGcRosterMode);
}

// V17 strict items for the next battle started (formal use: results must be
// exact): an item the GC cannot run refuses the battle instead of turning
// every item off. Cleared once a battle starts.
void FrontierGcBattle_SetStrictItems(bool8 strict)
{
    sPendingStrictItems = strict;
}

// Script special (waitstate): VAR_0x8004 = ability lab fixture (debug menu).
void FrontierGcBattle_StartLab(void)
{
    const u16 fixture = gSpecialVar_0x8004;
    if (fixture == 0 || fixture > LAB_FIXTURE_COUNT)
    {
        ScriptContext_Enable();
        return;
    }
    sPendingPolicy = RESULT_POLICY_DISPLAY_ONLY;
    sPendingTrainer = TRAINER_CALVIN_1;
    sPendingFormat = sLabFixtures[fixture].format;
    sPendingRoster = sLabFixtures[fixture].version ? sLabFixtures[fixture].version : BATTLE_APP_VERSION_ABILITY_HOOKS;
    sPendingEndurance = FALSE;
    sPendingLab = fixture;
    sPendingRental = FALSE;
    sFrontierGcRosterMode = sFrontierGcBattleMode;
    sFrontierGcRosterMode.appVersion = sPendingRoster;
    GcStartMode(&sFrontierGcRosterMode);
}

#if TESTING
// ------------------------------------------------------------- test hooks
// test/battle/gc_gimmick_item_reference.c: the exporter's judgement through
// the same code a battle runs (ResolveMove, ResolveItem, BuildRequest), with
// the Pokemon a test gives instead of the debug fixtures.

u8 FrontierGcBattle_TestMoveSupport(u8 roster, u8 format, u16 move)
{
    struct FrontierGcBattle *saved = sBattle;
    BattleMove out;
    sBattle = AllocZeroed(sizeof(*sBattle));
    sBattle->roster = roster;
    sBattle->format = format;
    ResolveMove(move, &out);
    Free(sBattle);
    sBattle = saved;
    return out.unsupported;
}

// One Pokemon of a Lab as BuildLabEntries makes it, for the reference battles
// (gc_e8_lab_reference.c); FALSE past the Lab's last one. Not for Frontier sets.
bool8 FrontierGcBattle_TestLabMon(u16 lab, u32 side, u32 index, struct FrontierGcLabMon *out)
{
    const struct LabFixture *fixture = &sLabFixtures[lab];
    const struct LabReserve *reserve = index < ARRAY_COUNT(fixture->mons[side]) ? NULL : LabReserveOf(lab, side, index);
    const struct LabE1 *e1 = LabE1Of(lab);
    const struct LabMon *mon;
    const struct LabE1Mon *stats;
    u32 m;
    if (index >= fixture->count || e1 == NULL)
        return FALSE;
    mon = reserve ? &reserve->mon : &fixture->mons[side][index];
    stats = reserve ? &reserve->stats : &e1->mons[side][index];
    memset(out, 0, sizeof(*out));
    out->species = mon->species;
    out->ability = GetSpeciesAbility(mon->species, mon->abilityNum);
    out->item = mon->item;
    out->maxHp = stats->maxHp;
    out->hp = stats->maxHp * mon->hpPercent / 100;
    out->attack = stats->atk;
    out->defense = stats->def;
    out->spAttack = stats->spa;
    out->spDefense = stats->spd;
    out->speed = stats->spe;
    out->status = mon->status;
    for (m = 0; m < MAX_MON_MOVES; m++)
    {
        out->moves[m] = mon->moves[m];
        out->pp[m] = mon->moves[m] == MOVE_NONE || LabStartsWithoutPP(lab, side, index, m) ? 0 : GetMovePP(mon->moves[m]);
    }
    return TRUE;
}

u8 FrontierGcBattle_TestGimmickItem(u16 item, u16 species)
{
    return GimmickItemCandidate(item, species);
}

static bool8 BuildTestEntries(BattleRequest *request, const u8 **reason)
{
    u32 side, i;
    GcExtension_SetExtraMons(sBattle->opponent, 2 * sBattle->count);
    for (side = 0; side < 2; side++)
    {
        for (i = 0; i < sBattle->count; i++)
        {
            const u32 index = side * sBattle->count + i;
            sBattle->opponent[index] = sBattle->testMons[index];
            if (FillEntry(GC_EXTRA_SLOT_BASE + index, side ? &request->opponent[i] : &request->player[i]) == 0)
            {
                *reason = side ? sText_NoOpponentMoves : sText_NoMoves;
                return FALSE;
            }
        }
    }
    return TRUE;
}

void FrontierGcBattle_TestExport(const struct FrontierGcExportTest *test, struct FrontierGcExportResult *result)
{
    const u8 *reason = NULL;
    memset(result, 0, sizeof(*result));
    sPendingPolicy = RESULT_POLICY_DISPLAY_ONLY;
    sPendingTrainer = TRAINER_CALVIN_1;
    sPendingFormat = test->format;
    sPendingRoster = test->roster;
    sPendingEndurance = FALSE;
    sPendingLab = 0;
    sPendingStrictItems = test->strictItems;
    sBattle = AllocZeroed(sizeof(*sBattle));
    sBattle->format = test->format;
    sBattle->fieldCount = test->format == BATTLE_FORMAT_SINGLE ? 1 : test->format == BATTLE_FORMAT_DOUBLE ? 2 : 3;
    sBattle->roster = test->roster;
    sBattle->strictItems = test->strictItems;
    sPendingStrictItems = FALSE;
    sBattle->count = test->count;
    sBattle->policy = RESULT_POLICY_DISPLAY_ONLY;
    sBattle->trainerId = TRAINER_CALVIN_1;
    sBattle->testMons = test->mons;
    sBattle->testStrictAll = test->strictAll;
    sBattle->testAllowGimmicks = test->allowGimmicks;
    sBattle->testAllowCriticalHits = test->allowCriticalHits;
    result->built = BuildRequest(&reason);
    result->beastBoostGate = sBattle->testBeastBoost;
    result->beastBoostGateBy = sBattle->testBeastBoostBy;
    result->e7State = sBattle->e7State;
    result->e7GateBy = sBattle->e7GateBy;
    result->refusal = reason;
    result->itemState = sBattle->itemState;
    result->itemReason = sBattle->itemReason;
    result->gimmickState = sBattle->gimmickState;
    if (result->built)
    {
        result->request = AllocZeroed(sizeof(*result->request));
        if (!battle_request_decode(sBattle->request, sBattle->requestLength, result->request))
            TRY_FREE_AND_SET_NULL(result->request);
    }
    GcExtension_SetExtraMons(NULL, 0);
    TRY_FREE_AND_SET_NULL(sBattle);
}

// A Lab fixture (lab 1..) or a debug fixture (lab 0: roster, format,
// endurance and trainer as FrontierGcBattle_Start sets them), built as Init
// builds it for the GC.
// M4-B1f base audit: a test export of a fixture starts from a fixed
// environment. Init takes it from the overworld (BattleSetup_GetEnvironmentId:
// the map type and the tile under the player), which the tests before it in
// the same run leave behind, so a fixture's request (byte 20) and its CRC
// depended on the test order: BUILDING in the full make check, PLAIN alone.
// The GC core never reads the environment. PLAIN is what a test run alone and
// the Dolphin Labs give. Set here, after Init, so that no line of the release
// build moves (AllocZeroed tags hold their file and line).
#define TEST_ENVIRONMENT BATTLE_ENVIRONMENT_PLAIN
#define REQUEST_ENVIRONMENT_BYTE 20  // battle_request_encode: wire_put32(p + 20, environment), low byte
static EWRAM_DATA bool8 sTestMapEnvironment = FALSE;  // TRUE: the map's, as before (gc_test_environment.c)

static void FixTestEnvironment(void)
{
    if (sTestMapEnvironment || sBattle->requestLength <= REQUEST_ENVIRONMENT_BYTE)
        return;
    sBattle->environment = TEST_ENVIRONMENT;
    sBattle->request[REQUEST_ENVIRONMENT_BYTE] = TEST_ENVIRONMENT;
}

void FrontierGcBattle_TestSetMapEnvironment(bool8 fromMap)
{
    sTestMapEnvironment = fromMap;
}

void FrontierGcBattle_TestExportFixture(u16 lab, u8 roster, u8 format, bool8 endurance, u16 trainer,
                                        struct FrontierGcExportResult *result)
{
    const u8 *reason = NULL;
    memset(result, 0, sizeof(*result));
    sPendingPolicy = RESULT_POLICY_DISPLAY_ONLY;
    sPendingTrainer = lab ? TRAINER_CALVIN_1 : trainer;
    sPendingFormat = lab ? sLabFixtures[lab].format : format;
    sPendingRoster = lab ? (sLabFixtures[lab].version ? sLabFixtures[lab].version : BATTLE_APP_VERSION_ABILITY_HOOKS) : roster;
    sPendingEndurance = endurance;
    sPendingLab = lab;
    result->built = Init(&reason);
    result->refusal = reason;
    if (result->built)
    {
        FixTestEnvironment();
        result->itemState = sBattle->itemState;
        result->itemReason = sBattle->itemReason;
        result->gimmickState = sBattle->gimmickState;
        result->beastBoostGate = sBattle->testBeastBoost;
        result->beastBoostGateBy = sBattle->testBeastBoostBy;
        result->e7State = sBattle->e7State;
        result->e7GateBy = sBattle->e7GateBy;
        result->request = AllocZeroed(sizeof(*result->request));
        if (!battle_request_decode(sBattle->request, sBattle->requestLength, result->request))
            TRY_FREE_AND_SET_NULL(result->request);
        FreeBattle();
    }
}

u16 FrontierGcBattle_TestLabCount(void)
{
    return LAB_FIXTURE_COUNT;
}

// test/battle/gc_ability_hooks_export.c: the ability block a request of `roster` gives `ability`.
void FrontierGcBattle_TestResolveAbility(u8 roster, u16 ability, BattleAbility *out)
{
    struct FrontierGcBattle *saved = sBattle;
    sBattle = AllocZeroed(sizeof(*sBattle));
    sBattle->roster = roster;
    *out = ResolveAbility(ability);
    Free(sBattle);
    sBattle = saved;
}

void FrontierGcBattle_TestSetLegacyExport(bool8 legacy)
{
    sTestLegacyExport = legacy;
}

void FrontierGcBattle_TestSetExportGeneration(u8 generation)
{
    sTestExportGeneration = generation;
}

void FrontierGcBattle_TestSetE8FirstHalf(bool8 firstHalf)
{
    sTestE8FirstHalf = firstHalf;
}

// test/battle/gc_e1_export.c: the move block FillEntry gives `move` for `mon`.
void FrontierGcBattle_TestResolveMonMove(u8 roster, u8 format, struct Pokemon *mon, u16 move, BattleMove *out)
{
    struct FrontierGcBattle *saved = sBattle;
    sBattle = AllocZeroed(sizeof(*sBattle));
    sBattle->roster = roster;
    sBattle->format = format;
    sBattle->fieldCount = format == BATTLE_FORMAT_SINGLE ? 1 : format == BATTLE_FORMAT_DOUBLE ? 2 : 3;
    sMoveMon = mon;
    ResolveMove(move, out);
    sMoveMon = NULL;
    Free(sBattle);
    sBattle = saved;
}

// M4-B1m (gba-gc-extension docs/b1m-v26-migration-design.md): the battle that
// the script special above it has just asked for (FrontierGcBattle_Start ran:
// VAR_0x8004 to 0x8006 are read there, not here), built as the mode builds it
// (Init), and the Pokemon it was built from. `mons`: the player's `count`,
// then the opponent's. Nothing is changed that Init does not change.
void FrontierGcBattle_TestExportPending(struct FrontierGcExportResult *result, struct FrontierGcPendingTest *pending,
                                        struct Pokemon *mons)
{
    const u8 *reason = NULL;
    u32 i;
    memset(result, 0, sizeof(*result));
    memset(pending, 0, sizeof(*pending));
    pending->appVersion = sPendingRoster ? sFrontierGcRosterMode.appVersion : sFrontierGcBattleMode.appVersion;
    pending->askedPolicy = sPendingPolicy;
    pending->strictItems = sPendingStrictItems;
    result->built = Init(&reason);
    result->refusal = reason;
    if (!result->built)
        return;
    FixTestEnvironment();
    pending->generation = ExportGeneration();
    pending->policy = sBattle->policy;
    pending->count = sBattle->count;
    pending->leadSlot = IsLegacySingle() ? sBattle->leadSlot : GC_EXTRA_SLOT_BASE;
    for (i = 0; i < 2 * (u32)sBattle->count; i++)
        mons[i] = *GcExtension_GetExportMon(!IsLegacySingle() ? GC_EXTRA_SLOT_BASE + i
                                            : i == 0 ? sBattle->leadSlot : GC_EXTRA_SLOT_BASE);
    result->itemState = sBattle->itemState;
    result->itemReason = sBattle->itemReason;
    result->gimmickState = sBattle->gimmickState;
    result->e7State = sBattle->e7State;
    result->e7GateBy = sBattle->e7GateBy;
    result->request = AllocZeroed(sizeof(*result->request));
    if (!battle_request_decode(sBattle->request, sBattle->requestLength, result->request))
        TRY_FREE_AND_SET_NULL(result->request);
    GcExtension_SetExtraMons(NULL, 0);
    FreeBattle();
}

// M4-B1n: the handler of the battle just asked for, to run init, onResult and
// finish as the mode runner does.
const struct GcModeHandler *FrontierGcBattle_TestMode(void)
{
    return sPendingRoster ? &sFrontierGcRosterMode : &sFrontierGcBattleMode;
}

bool8 FrontierGcBattle_TestQuitPromptOpen(void)
{
    return sBattle->screen == SCREEN_QUIT;
}

u32 FrontierGcBattle_TestBattleId(void)
{
    return sBattle->battleId;
}

// The rental battle asked for with `mons` (three a side) in place of its own:
// the refusals of the ordinary build, through the same Init.
bool8 FrontierGcBattle_TestRentalRefusal(struct Pokemon *mons, const u8 **reason)
{
    bool8 built;
    sTestRentalMons = mons;
    *reason = NULL;
    built = Init(reason);
    sTestRentalMons = NULL;
    if (built)
        FreeBattle();
    return built;
}
#endif
