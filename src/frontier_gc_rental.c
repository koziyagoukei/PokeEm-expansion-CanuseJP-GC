// Frontier content (M4-B1n and M4-B1p, gba-gc-extension docs/b1n-rental-battle.md
// and b1p-rental-double.md): the Cube Tester's rental battles, Single and
// Double: the teams, the choice screen and the outcome handed back to the
// reception.
//
// Every Pokemon is made when it is needed from a fixed Battle Frontier set with
// a fixed seed (CreateRental), so the one on the choice screen and the one sent
// to the GameCube are the same. Nothing here writes to the party, the boxes or
// a save block; the choice and the outcome live in EWRAM only.
#include "global.h"
#include "battle_frontier.h"
#include "bg.h"
#include "event_data.h"
#include "field_player_avatar.h"
#include "gpu_regs.h"
#include "item.h"
#include "main.h"
#include "malloc.h"
#include "menu.h"
#include "move.h"
#include "overworld.h"
#include "palette.h"
#include "pokemon.h"
#include "pokemon_icon.h"
#include "random.h"
#include "scanline_effect.h"
#include "script.h"
#include "sound.h"
#include "sprite.h"
#include "string_util.h"
#include "task.h"
#include "text.h"
#include "window.h"
#include "constants/battle_frontier_mons.h"
#include "constants/rgb.h"
#include "constants/songs.h"
#include "frontier_gc_battle.h"
#include "frontier_gc_rental.h"

// All of these sets are strict at request V26, exporter generation 4, and so is
// every battle they make: 120 ordered choices against each of the three teams
// (test/battle/gc_rental_battle.c). Do not change one without that test.
//
// The Double teams (test/battle/gc_rental_double.c) have none of the three
// moves that can be aimed at the partner in the game and not here: Pain Split,
// Strength Sap and Leech Seed. That is why they are not the Single teams.
static const u16 sRentals[][GC_RENTAL_CHOICES] =
{
    [GC_RENTAL_SINGLE] =
    {
        FRONTIER_MON_TALONFLAME_3,  // Taunt, Roost; Rocky Helmet
        FRONTIER_MON_SWAMPERT_3,    // Assault Vest
        FRONTIER_MON_HYDREIGON_3,   // Choice Scarf
        FRONTIER_MON_APPLETUN_1,    // Leech Seed; Leftovers
        FRONTIER_MON_LUCARIO_3,     // Life Orb
        FRONTIER_MON_REGICE_3,      // Rest; Chesto Berry
    },
    [GC_RENTAL_DOUBLE] =
    {
        FRONTIER_MON_ZAPDOS_1,      // Discharge, Heat Wave, Roost; Life Orb
        FRONTIER_MON_SWAMPERT_3,    // Earthquake, Flip Turn; Assault Vest
        FRONTIER_MON_HYDREIGON_3,   // Levitate; Choice Scarf
        FRONTIER_MON_CRESSELIA_3,   // Thunder Wave, Moonlight, Levitate; Rocky Helmet
        FRONTIER_MON_JIRACHI_2,     // Wish, Protect; Leftovers
        FRONTIER_MON_ESPATHRA_3,    // Dazzling Gleam, Speed Boost; Focus Sash
    },
};

static const u16 sFoes[][GC_RENTAL_FOES][GC_RENTAL_TEAM] =
{
    [GC_RENTAL_SINGLE] =
    {
        {FRONTIER_MON_MISMAGIUS_2, FRONTIER_MON_TAUROS_PALDEA_COMBAT_1, FRONTIER_MON_ARCANINE_3},  // Taunt, Pain Split; Choice Scarf
        {FRONTIER_MON_ROTOM_WASH_1, FRONTIER_MON_GRANBULL_1, FRONTIER_MON_FLAMIGO_3},              // Pain Split; Assault Vest
        {FRONTIER_MON_ARBOK_2, FRONTIER_MON_THROH_3, FRONTIER_MON_SWELLOW_2},                      // Disable; Rest, Sleep Talk; Choice Specs
    },
    [GC_RENTAL_DOUBLE] =
    {
        {FRONTIER_MON_GRANBULL_1, FRONTIER_MON_TALONFLAME_3, FRONTIER_MON_VIKAVOLT_3},   // Earthquake beside a Flying type; Taunt, Roost
        {FRONTIER_MON_HELIOLISK_1, FRONTIER_MON_LANTURN_1, FRONTIER_MON_SANDACONDA_1},   // Surf beside Water Absorb; Rest
        {FRONTIER_MON_ARBOK_2, FRONTIER_MON_STUNFISK_3, FRONTIER_MON_FLAMIGO_3},         // Disable; Discharge, Rest, Sleep Talk
    },
};

#define RENTAL_OT_ID 0x47435254  // "GCRT"
#define RENTAL_SEED(set) (0x52454E00u + (set))

static EWRAM_DATA struct
{
    u8 picks[GC_RENTAL_TEAM];
    u8 count;
    u8 foe;
    u8 outcome;
    u8 format;  // GC_RENTAL_SINGLE, GC_RENTAL_DOUBLE
} sRental = {0};

static void CreateRental(u16 set, struct Pokemon *mon)
{
    const rng_value_t saved = gRngValue;
    SeedRng(RENTAL_SEED(set));
    CreateFacilityMon(&gBattleFrontierMons[set], GC_RENTAL_LEVEL, MAX_PER_STAT_IVS, RENTAL_OT_ID, 0, mon);
    gRngValue = saved;
    // Some sets have a nickname; the choice screen and the battle name the species.
    SetMonData(mon, MON_DATA_NICKNAME, GetSpeciesName(GetMonData(mon, MON_DATA_SPECIES)));
}

void FrontierGcRental_CreateBattleMon(u32 side, u32 index, struct Pokemon *mon)
{
    CreateRental(side ? sFoes[sRental.format][sRental.foe][index] : sRentals[sRental.format][sRental.picks[index]], mon);
}

bool32 FrontierGcRental_IsDouble(void)
{
    return sRental.format == GC_RENTAL_DOUBLE;
}

// ---------------------------------------------------------------- choice

static bool32 IsPicked(u32 choice, u32 *order)
{
    for (u32 i = 0; i < sRental.count; i++)
    {
        if (sRental.picks[i] == choice)
        {
            *order = i;
            return TRUE;
        }
    }
    return FALSE;
}

enum { KEY_STAY, KEY_FAIL, KEY_CONFIRMED, KEY_LEFT };

// The rules of the choice: three different ones, in order; B takes the last one
// back, also from the confirmation (all three chosen), and leaves with none.
static u32 HandleChoiceKey(u16 keys, u8 *cursor)
{
    u32 order;
    if (keys & B_BUTTON)
    {
        if (sRental.count == 0)
            return KEY_LEFT;
        *cursor = sRental.picks[--sRental.count];
        return KEY_STAY;
    }
    if (sRental.count == GC_RENTAL_TEAM)
        return keys & A_BUTTON ? KEY_CONFIRMED : KEY_STAY;
    if (keys & A_BUTTON)
    {
        if (IsPicked(*cursor, &order))
            return KEY_FAIL;
        sRental.picks[sRental.count++] = *cursor;
    }
    else if (keys & DPAD_UP)
    {
        *cursor = (*cursor + GC_RENTAL_CHOICES - 1) % GC_RENTAL_CHOICES;
    }
    else if (keys & DPAD_DOWN)
    {
        *cursor = (*cursor + 1) % GC_RENTAL_CHOICES;
    }
    return KEY_STAY;
}

static void OpenChoice(u32 format)
{
    memset(&sRental, 0, sizeof(sRental));  // nothing of the battle before
    sRental.format = format;
}

// ---------------------------------------------------------------- screen

enum { WIN_TITLE, WIN_LIST, WIN_INFO, WIN_HELP };

struct RentalScreen
{
    struct Pokemon mons[GC_RENTAL_CHOICES];
    u8 cursor;
    u8 iconSpriteId;
    u8 shown;        // the choice the icon shows
    bool8 stats;     // the second page: the stats
    bool8 closing;
};

static EWRAM_DATA struct RentalScreen *sScreen = NULL;

static const struct BgTemplate sBgTemplates[] =
{
    {.bg = 0, .charBaseIndex = 0, .mapBaseIndex = 31, .screenSize = 0, .paletteMode = 0, .priority = 1, .baseTile = 0},
};

static const struct WindowTemplate sWindowTemplates[] =
{
    [WIN_TITLE] = {.bg = 0, .tilemapLeft = 1,  .tilemapTop = 0,  .width = 28, .height = 2,  .paletteNum = 15, .baseBlock = 1},
    [WIN_LIST]  = {.bg = 0, .tilemapLeft = 1,  .tilemapTop = 3,  .width = 12, .height = 14, .paletteNum = 15, .baseBlock = 57},
    [WIN_INFO]  = {.bg = 0, .tilemapLeft = 13, .tilemapTop = 3,  .width = 16, .height = 14, .paletteNum = 15, .baseBlock = 225},
    [WIN_HELP]  = {.bg = 0, .tilemapLeft = 1,  .tilemapTop = 18, .width = 28, .height = 2,  .paletteNum = 15, .baseBlock = 449},
    DUMMY_WIN_TEMPLATE,
};

static const u16 sTextPalette[16] = {RGB(2, 3, 7), RGB(31, 31, 31), RGB(9, 10, 13), RGB(31, 26, 8), RGB(31, 12, 10), RGB(16, 17, 20)};
enum { COLOR_NORMAL, COLOR_HIGHLIGHT, COLOR_LABEL };
static const u8 sColors[][3] =
{
    [COLOR_NORMAL] = {0, 1, 2},
    [COLOR_HIGHLIGHT] = {0, 3, 2},
    [COLOR_LABEL] = {0, 5, 2},
};

static const u8 sText_Title[] = _("{JPN}レンタルから 3びき えらんでください");
static const u8 sText_TitleConfirm[] = _("{JPN}この じゅんばんで たたかいますか？");
static const u8 sText_HelpChoose[] = _("{ENG}A{JPN}えらぶ {ENG}B{JPN}とりけす {ENG}SELECT{JPN}のうりょく");
static const u8 sText_HelpStats[] = _("{ENG}A{JPN}えらぶ {ENG}B{JPN}とりけす {ENG}SELECT{JPN}わざ");
static const u8 sText_HelpConfirm[] = _("{ENG}A{JPN}はじめる {ENG}B{JPN}えらびなおす");
static const u8 sText_Cursor[] = _("{ENG}>");
static const u8 sText_Lead[] = _("{JPN}せんぱつ");
static const u8 sText_Reserve[] = _("{JPN}ひかえ");
static const u8 sText_Item[] = _("{JPN}どうぐ");
static const u8 sText_Ability[] = _("{JPN}とくせい");
static const u8 sText_Nature[] = _("{JPN}せいかく");
static const u8 sText_Eng[] = _("{ENG}");
static const u8 sText_Jpn[] = _("{JPN}");
static const u8 sText_Level[] = _("{ENG}Lv.");
static const u8 *const sText_Stats[] =
{
    COMPOUND_STRING("{ENG}HP"), COMPOUND_STRING("{JPN}こうげき"), COMPOUND_STRING("{JPN}ぼうぎょ"),
    COMPOUND_STRING("{JPN}とくこう"), COMPOUND_STRING("{JPN}とくぼう"), COMPOUND_STRING("{JPN}すばやさ"),
};
static const u16 sStatData[] =
{
    MON_DATA_MAX_HP, MON_DATA_ATK, MON_DATA_DEF, MON_DATA_SPATK, MON_DATA_SPDEF, MON_DATA_SPEED,
};

static void Print(u8 window, const u8 *str, u8 x, u8 row, u8 color)
{
    AddTextPrinterParameterized3(window, FONT_NORMAL, x, row * 16, sColors[color], TEXT_SKIP_DRAW, str);
}

// The name of a move, item ...: game text, printed in Japanese as elsewhere.
static void PrintName(u8 window, const u8 *name, u8 x, u8 row, u8 color)
{
    u8 text[48];
    StringCopy(text, sText_Jpn);
    StringAppend(text, name);
    Print(window, text, x, row, color);
}

static void PrintNumber(u8 window, u32 value, u8 x, u8 row, u8 color)
{
    u8 text[16], digits[8];
    ConvertIntToDecimalStringN(digits, value, STR_CONV_MODE_LEFT_ALIGN, 3);
    StringCopy(text, sText_Eng);
    StringAppend(text, digits);
    Print(window, text, x, row, color);
}

static void DrawInfo(void)
{
    struct Pokemon *mon = &sScreen->mons[sScreen->cursor];
    u32 i;
    if (sScreen->stats)
    {
        Print(WIN_INFO, sText_Level, 0, 0, COLOR_LABEL);
        PrintNumber(WIN_INFO, GetMonData(mon, MON_DATA_LEVEL), 40, 0, COLOR_NORMAL);
        for (i = 0; i < ARRAY_COUNT(sStatData); i++)
        {
            Print(WIN_INFO, sText_Stats[i], 0, 1 + i, COLOR_LABEL);
            PrintNumber(WIN_INFO, GetMonData(mon, sStatData[i]), 40, 1 + i, COLOR_NORMAL);
        }
        return;
    }
    Print(WIN_INFO, sText_Nature, 0, 0, COLOR_LABEL);
    PrintName(WIN_INFO, gNaturesInfo[GetNature(mon)].name, 40, 0, COLOR_NORMAL);
    Print(WIN_INFO, sText_Ability, 0, 1, COLOR_LABEL);
    PrintName(WIN_INFO, gAbilitiesInfo[GetMonAbility(mon)].name, 40, 1, COLOR_NORMAL);
    Print(WIN_INFO, sText_Item, 0, 2, COLOR_LABEL);
    PrintName(WIN_INFO, GetItemName(GetMonData(mon, MON_DATA_HELD_ITEM)), 40, 2, COLOR_NORMAL);
    for (i = 0; i < MAX_MON_MOVES; i++)
        PrintName(WIN_INFO, GetMoveName(GetMonData(mon, MON_DATA_MOVE1 + i)), 8, 3 + i, COLOR_NORMAL);
}

static void ShowIcon(void)
{
    struct Pokemon *mon = &sScreen->mons[sScreen->cursor];
    if (sScreen->shown == sScreen->cursor)
        return;
    if (sScreen->iconSpriteId != MAX_SPRITES)
        FreeAndDestroyMonIconSprite(&gSprites[sScreen->iconSpriteId]);
    sScreen->iconSpriteId = CreateMonIcon(GetMonData(mon, MON_DATA_SPECIES), SpriteCB_MonIcon, 222, 22, 0,
                                          GetMonData(mon, MON_DATA_PERSONALITY));
    sScreen->shown = sScreen->cursor;
}

static void Redraw(void)
{
    const bool32 confirm = sRental.count == GC_RENTAL_TEAM;
    u32 i, order;
    for (i = WIN_TITLE; i <= WIN_HELP; i++)
        FillWindowPixelBuffer(i, PIXEL_FILL(0));
    Print(WIN_TITLE, confirm ? sText_TitleConfirm : sText_Title, 0, 0, COLOR_NORMAL);
    Print(WIN_HELP, confirm ? sText_HelpConfirm : sScreen->stats ? sText_HelpStats : sText_HelpChoose, 0, 0, COLOR_LABEL);
    if (confirm)
    {
        for (i = 0; i < GC_RENTAL_TEAM; i++)
        {
            PrintNumber(WIN_LIST, i + 1, 12, 1 + i, COLOR_HIGHLIGHT);
            PrintName(WIN_LIST, GetSpeciesName(GetMonData(&sScreen->mons[sRental.picks[i]], MON_DATA_SPECIES)),
                      24, 1 + i, COLOR_NORMAL);
        }
        Print(WIN_INFO, sText_Lead, 0, 1, COLOR_LABEL);
        if (FrontierGcRental_IsDouble())
        {
            Print(WIN_INFO, sText_Lead, 0, 2, COLOR_LABEL);
            Print(WIN_INFO, sText_Reserve, 0, 3, COLOR_LABEL);
        }
    }
    else
    {
        for (i = 0; i < GC_RENTAL_CHOICES; i++)
        {
            const bool32 picked = IsPicked(i, &order);
            if (i == sScreen->cursor)
                Print(WIN_LIST, sText_Cursor, 0, i, COLOR_HIGHLIGHT);
            if (picked)
                PrintNumber(WIN_LIST, order + 1, 12, i, COLOR_HIGHLIGHT);
            PrintName(WIN_LIST, GetSpeciesName(GetMonData(&sScreen->mons[i], MON_DATA_SPECIES)), 24, i,
                      picked ? COLOR_LABEL : i == sScreen->cursor ? COLOR_HIGHLIGHT : COLOR_NORMAL);
        }
        DrawInfo();
    }
    ShowIcon();
    gSprites[sScreen->iconSpriteId].invisible = confirm;
    for (i = WIN_TITLE; i <= WIN_HELP; i++)
    {
        PutWindowTilemap(i);
        CopyWindowToVram(i, COPYWIN_FULL);
    }
}

static void VBlankCB_Rental(void)
{
    LoadOam();
    ProcessSpriteCopyRequests();
    TransferPlttBuffer();
}

static void CB2_Rental(void)
{
    RunTasks();
    AnimateSprites();
    BuildOamBuffer();
    UpdatePaletteFade();
    if (gPaletteFade.active)
        return;
    if (sScreen->closing)
    {
        FreeAndDestroyMonIconSprite(&gSprites[sScreen->iconSpriteId]);
        FreeMonIconPalettes();
        FreeAllWindowBuffers();
        TRY_FREE_AND_SET_NULL(sScreen);
        SetMainCallback2(CB2_ReturnToFieldContinueScript);
        return;
    }
    if (JOY_NEW(SELECT_BUTTON) && sRental.count < GC_RENTAL_TEAM)
    {
        PlaySE(SE_SELECT);
        sScreen->stats ^= TRUE;
        Redraw();
    }
    else if (JOY_NEW(A_BUTTON | B_BUTTON) || JOY_REPEAT(DPAD_UP | DPAD_DOWN))
    {
        const u16 keys = JOY_NEW(A_BUTTON | B_BUTTON) ? JOY_NEW(A_BUTTON | B_BUTTON) : JOY_REPEAT(DPAD_UP | DPAD_DOWN);
        const u32 what = HandleChoiceKey(keys, &sScreen->cursor);
        PlaySE(what == KEY_FAIL ? SE_FAILURE : SE_SELECT);
        if (what == KEY_CONFIRMED || what == KEY_LEFT)
        {
            gSpecialVar_Result = what == KEY_CONFIRMED;
            sScreen->closing = TRUE;
            BeginNormalPaletteFade(PALETTES_ALL, 0, 0, 16, RGB_BLACK);
            return;
        }
        Redraw();
    }
}

static void CB2_InitRental(void)
{
    u32 i;
    switch (gMain.state)
    {
    case 0:
        SetVBlankCallback(NULL);
        DmaClearLarge16(3, (void *)VRAM, VRAM_SIZE, 0x1000);
        DmaClear32(3, OAM, OAM_SIZE);
        DmaClear16(3, PLTT, PLTT_SIZE);
        SetGpuReg(REG_OFFSET_DISPCNT, 0);
        SetGpuReg(REG_OFFSET_BG0HOFS, 0);
        SetGpuReg(REG_OFFSET_BG0VOFS, 0);
        SetGpuReg(REG_OFFSET_WININ, 0);
        SetGpuReg(REG_OFFSET_WINOUT, 0);
        SetGpuReg(REG_OFFSET_BLDCNT, 0);
        SetGpuReg(REG_OFFSET_BLDALPHA, 0);
        SetGpuReg(REG_OFFSET_BLDY, 0);
        gMain.state++;
        break;
    case 1:
        ScanlineEffect_Stop();
        ResetTasks();
        ResetSpriteData();
        ResetPaletteFade();
        FreeAllSpritePalettes();
        ResetBgsAndClearDma3BusyFlags(0);
        InitBgsFromTemplates(0, sBgTemplates, ARRAY_COUNT(sBgTemplates));
        InitWindows(sWindowTemplates);
        DeactivateAllTextPrinters();
        LoadPalette(sTextPalette, BG_PLTT_ID(0), sizeof(sTextPalette));
        LoadPalette(sTextPalette, BG_PLTT_ID(15), sizeof(sTextPalette));
        LoadMonIconPalettes();
        gMain.state++;
        break;
    case 2:
        sScreen = AllocZeroedUnchecked(sizeof(*sScreen));
        if (sScreen == NULL)
        {
            FreeAllWindowBuffers();
            gSpecialVar_Result = FALSE;
            SetMainCallback2(CB2_ReturnToFieldContinueScript);
            return;
        }
        sScreen->iconSpriteId = MAX_SPRITES;
        sScreen->shown = GC_RENTAL_CHOICES;
        for (i = 0; i < GC_RENTAL_CHOICES; i++)
            CreateRental(sRentals[sRental.format][i], &sScreen->mons[i]);
        Redraw();
        gMain.state++;
        break;
    case 3:
        SetGpuReg(REG_OFFSET_DISPCNT, DISPCNT_MODE_0 | DISPCNT_OBJ_1D_MAP | DISPCNT_OBJ_ON);
        ShowBg(0);
        BeginNormalPaletteFade(PALETTES_ALL, 0, 16, 0, RGB_BLACK);
        SetVBlankCallback(VBlankCB_Rental);
        SetMainCallback2(CB2_Rental);
        break;
    }
}

static void Task_WaitFadeOut(u8 taskId)
{
    if (!gPaletteFade.active)
    {
        CleanupOverworldWindowsAndTilemaps();
        DestroyTask(taskId);
        gMain.state = 0;
        SetMainCallback2(CB2_InitRental);
    }
}

// ---------------------------------------------------------------- specials

void FrontierGcRental_Choose(void)
{
    OpenChoice(gSpecialVar_0x8004 == GC_RENTAL_DOUBLE ? GC_RENTAL_DOUBLE : GC_RENTAL_SINGLE);
    gSpecialVar_Result = FALSE;
    LockPlayerFieldControls();
    BeginNormalPaletteFade(PALETTES_ALL, 0, 0, 16, RGB_BLACK);
    CreateTask(Task_WaitFadeOut, 10);
}

void FrontierGcRental_Start(void)
{
    if (sRental.count != GC_RENTAL_TEAM)
    {
        sRental.outcome = GC_RENTAL_NOT_STARTED;
        ScriptContext_Enable();
        return;
    }
    sRental.foe = RandomUniform(RNG_NONE, 0, GC_RENTAL_FOES - 1);
    // What stays if the mode never gets as far as its finish().
    sRental.outcome = GC_RENTAL_NOT_STARTED;
    FrontierGcBattle_StartRental();
}

void FrontierGcRental_SetOutcome(u8 outcome)
{
    sRental.outcome = outcome;
}

u16 FrontierGcRental_TakeOutcome(void)
{
    const u16 outcome = sRental.outcome;
    memset(&sRental, 0, sizeof(sRental));  // told once; the choice goes with it
    return outcome;
}

#if TESTING
u16 FrontierGcRental_TestSet(bool32 foe, u32 team, u32 index)
{
    return foe ? sFoes[sRental.format][team][index] : sRentals[sRental.format][index];
}

void FrontierGcRental_TestCreateChoice(u32 choice, struct Pokemon *mon)
{
    CreateRental(sRentals[sRental.format][choice], mon);
}

void FrontierGcRental_TestSetFormat(u32 format)
{
    OpenChoice(format);
}

void FrontierGcRental_TestSetTeam(const u8 *picks, u32 foe)
{
    OpenChoice(sRental.format);
    memcpy(sRental.picks, picks, sizeof(sRental.picks));
    sRental.count = GC_RENTAL_TEAM;
    sRental.foe = foe;
}

u32 FrontierGcRental_TestPickCount(void)
{
    return sRental.count;
}

u32 FrontierGcRental_TestFoe(void)
{
    return sRental.foe;
}

static EWRAM_DATA u8 sTestCursor = 0;

void FrontierGcRental_TestOpenChoice(void)
{
    OpenChoice(sRental.format);
    sTestCursor = 0;
}

u32 FrontierGcRental_TestChoiceKey(u16 key)
{
    return HandleChoiceKey(key, &sTestCursor);
}

const u8 *FrontierGcRental_TestPicks(void)
{
    return sRental.picks;
}
#endif
