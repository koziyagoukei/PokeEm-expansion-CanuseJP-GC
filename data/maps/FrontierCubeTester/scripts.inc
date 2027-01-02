@ Cube Tester: public test room for GBA-GC Extension (Dolphin + Integrated GBA).
@ Every entry is read-only or display-only; nothing here changes the save.
FrontierCubeTester_MapScripts::
	.byte 0

FrontierCubeTester_EventScript_Terminal::
	lock
	faceplayer
	msgbox FrontierCubeTester_Text_Welcome, MSGBOX_DEFAULT
FrontierCubeTester_EventScript_Menu::
	message FrontierCubeTester_Text_Choose
	waitmessage
	dynmultipush FrontierCubeTester_Text_LinkCheck, 0
	dynmultipush FrontierCubeTester_Text_PartyViewer, 1
	dynmultipush FrontierCubeTester_Text_Single, 2
	dynmultipush FrontierCubeTester_Text_Double, 3
	dynmultipush FrontierCubeTester_Text_Triple, 4
	dynmultipush FrontierCubeTester_Text_Rotation, 5
	dynmultipush FrontierCubeTester_Text_Rental, 9
	dynmultipush FrontierCubeTester_Text_Animation, 6
	dynmultipush FrontierCubeTester_Text_ReturnHub, 7
	dynmultipush FrontierCubeTester_Text_Quit, 8
	dynmultistack 0, 0, FALSE, 6, 0, 0, DYN_MULTICHOICE_CB_NONE
	closemessage
	switch VAR_RESULT
	case 0, FrontierCubeTester_EventScript_LinkCheck
	case 1, FrontierCubeTester_EventScript_PartyViewer
	case 2, FrontierCubeTester_EventScript_Single
	case 3, FrontierCubeTester_EventScript_Double
	case 4, FrontierCubeTester_EventScript_Triple
	case 5, FrontierCubeTester_EventScript_Rotation
	case 6, FrontierCubeTester_EventScript_Animation
	case 7, FrontierCubeTester_EventScript_ReturnHub
	case 9, FrontierCubeTester_EventScript_Rental
	goto FrontierCubeTester_EventScript_Quit

FrontierCubeTester_EventScript_LinkCheck::
	msgbox FrontierCubeTester_Text_BeforeLink, MSGBOX_DEFAULT
	closemessage
	special GcLinkCheck_Start
	waitstate
	goto FrontierCubeTester_EventScript_Again

FrontierCubeTester_EventScript_PartyViewer::
	msgbox FrontierCubeTester_Text_BeforeLink, MSGBOX_DEFAULT
	closemessage
	special GcCompanion_Start
	waitstate
	goto FrontierCubeTester_EventScript_Again

@ The battles use the GC Battle volatile fixtures (request V10): both
@ parties are temporary test Pokemon and the result is display-only.
FrontierCubeTester_EventScript_Single::
	setvar VAR_0x8006, 0x8001
	goto FrontierCubeTester_EventScript_Battle

FrontierCubeTester_EventScript_Double::
	setvar VAR_0x8006, 0x8002
	goto FrontierCubeTester_EventScript_Battle

FrontierCubeTester_EventScript_Triple::
	setvar VAR_0x8006, 0x8003
	goto FrontierCubeTester_EventScript_Battle

FrontierCubeTester_EventScript_Rotation::
	setvar VAR_0x8006, 0x8004
	goto FrontierCubeTester_EventScript_Battle

FrontierCubeTester_EventScript_Battle::
	msgbox FrontierCubeTester_Text_BeforeBattle, MSGBOX_YESNO
	goto_if_eq VAR_RESULT, NO, FrontierCubeTester_EventScript_Menu
	closemessage
	setvar VAR_0x8004, 0
	setvar VAR_0x8005, TRAINER_CALVIN_1
	special FrontierGcBattle_Start
	waitstate
	goto FrontierCubeTester_EventScript_Again

@ Rental battle (src/frontier_gc_rental.c, include/frontier_gc_rental.h):
@ three of six fixed Pokemon, made in the mode's own memory. The outcome is
@ taken once and only told; nothing is written to the save.
@ VAR_0x8004: GC_RENTAL_SINGLE (0) or GC_RENTAL_DOUBLE (1).
FrontierCubeTester_EventScript_Rental::
	message FrontierCubeTester_Text_RentalFormat
	waitmessage
	dynmultipush FrontierCubeTester_Text_Single, 0
	dynmultipush FrontierCubeTester_Text_Double, 1
	dynmultipush FrontierCubeTester_Text_Quit, 2
	dynmultistack 0, 0, FALSE, 3, 0, 0, DYN_MULTICHOICE_CB_NONE
	closemessage
	switch VAR_RESULT
	case 0, FrontierCubeTester_EventScript_RentalSingle
	case 1, FrontierCubeTester_EventScript_RentalDouble
	goto FrontierCubeTester_EventScript_Menu

FrontierCubeTester_EventScript_RentalSingle::
	msgbox FrontierCubeTester_Text_RentalRules, MSGBOX_YESNO
	goto_if_eq VAR_RESULT, NO, FrontierCubeTester_EventScript_Menu
	setvar VAR_0x8004, 0
	goto FrontierCubeTester_EventScript_RentalChoose

FrontierCubeTester_EventScript_RentalDouble::
	msgbox FrontierCubeTester_Text_RentalDoubleRules, MSGBOX_YESNO
	goto_if_eq VAR_RESULT, NO, FrontierCubeTester_EventScript_Menu
	setvar VAR_0x8004, 1
	goto FrontierCubeTester_EventScript_RentalChoose

FrontierCubeTester_EventScript_RentalChoose::
	closemessage
	special FrontierGcRental_Choose
	waitstate
	goto_if_eq VAR_RESULT, FALSE, FrontierCubeTester_EventScript_Menu
	msgbox FrontierCubeTester_Text_RentalBeforeLink, MSGBOX_DEFAULT
	closemessage
	special FrontierGcRental_Start
	waitstate
	specialvar VAR_RESULT, FrontierGcRental_TakeOutcome
	switch VAR_RESULT
	case 1, FrontierCubeTester_EventScript_RentalWin
	case 2, FrontierCubeTester_EventScript_RentalLose
	case 3, FrontierCubeTester_EventScript_RentalDraw
	case 4, FrontierCubeTester_EventScript_RentalCancelled
	case 5, FrontierCubeTester_EventScript_RentalNoResult
	msgbox FrontierCubeTester_Text_RentalNotStarted, MSGBOX_DEFAULT
	goto FrontierCubeTester_EventScript_Again

FrontierCubeTester_EventScript_RentalWin::
	msgbox FrontierCubeTester_Text_RentalWin, MSGBOX_DEFAULT
	goto FrontierCubeTester_EventScript_Again

FrontierCubeTester_EventScript_RentalLose::
	msgbox FrontierCubeTester_Text_RentalLose, MSGBOX_DEFAULT
	goto FrontierCubeTester_EventScript_Again

FrontierCubeTester_EventScript_RentalDraw::
	msgbox FrontierCubeTester_Text_RentalDraw, MSGBOX_DEFAULT
	goto FrontierCubeTester_EventScript_Again

FrontierCubeTester_EventScript_RentalCancelled::
	msgbox FrontierCubeTester_Text_RentalCancelled, MSGBOX_DEFAULT
	goto FrontierCubeTester_EventScript_Again

FrontierCubeTester_EventScript_RentalNoResult::
	msgbox FrontierCubeTester_Text_RentalNoResult, MSGBOX_DEFAULT
	goto FrontierCubeTester_EventScript_Again

FrontierCubeTester_EventScript_Animation::
	msgbox FrontierCubeTester_Text_AnimationNotReady, MSGBOX_DEFAULT
	goto FrontierCubeTester_EventScript_Menu

FrontierCubeTester_EventScript_ReturnHub::
	msgbox FrontierCubeTester_Text_ComeAgain, MSGBOX_DEFAULT
	closemessage
	release
	warp MAP_ULTRA_FRONTIE_HUB, 23, 2
	waitstate
	end

FrontierCubeTester_EventScript_Again::
	msgbox FrontierCubeTester_Text_Again, MSGBOX_YESNO
	goto_if_eq VAR_RESULT, YES, FrontierCubeTester_EventScript_Menu
FrontierCubeTester_EventScript_Quit::
	msgbox FrontierCubeTester_Text_ComeAgain, MSGBOX_DEFAULT
	release
	end

FrontierCubeTester_EventScript_Guide::
	lock
	faceplayer
	msgbox FrontierCubeTester_Text_Guide, MSGBOX_DEFAULT
	release
	end

FrontierCubeTester_Text_Welcome:
	.string "{JPN}キューブテスターへ ようこそ！\n"
	.string "ゲームキューブと つないで\l"
	.string "テストバトルが できます。$"

FrontierCubeTester_Text_Choose:
	.string "{JPN}どれを ためしますか？$"

FrontierCubeTester_Text_LinkCheck:
	.string "{JPN}せつぞく かくにん$"

FrontierCubeTester_Text_PartyViewer:
	.string "{JPN}パーティビューア$"

FrontierCubeTester_Text_Single:
	.string "{JPN}シングルバトル$"

FrontierCubeTester_Text_Double:
	.string "{JPN}ダブルバトル$"

FrontierCubeTester_Text_Triple:
	.string "{JPN}トリプルバトル$"

FrontierCubeTester_Text_Rotation:
	.string "{JPN}ローテーションバトル$"

FrontierCubeTester_Text_Rental:
	.string "{JPN}レンタルバトル$"

FrontierCubeTester_Text_RentalRules:
	.string "{JPN}レンタルの 6ぴきから 3びき えらんで\n"
	.string "シングルバトルを します。\p"
	.string "つかえるのは レンタルだけです。\n"
	.string "きろくと ごほうびは ありません。\p"
	.string "きゅうしょと メガシンカなどの\n"
	.string "とくしゅな ちからも ありません。\p"
	.string "ポケモンを えらびますか？$"

FrontierCubeTester_Text_RentalFormat:
	.string "{JPN}どちらの しょうぶに しますか？$"

FrontierCubeTester_Text_RentalDoubleRules:
	.string "{JPN}レンタルの 6ぴきから 3びき えらんで\n"
	.string "ダブルバトルを します。\p"
	.string "さいしょの 2ひきが せんぱつで\n"
	.string "3びきめは ひかえです。\p"
	.string "つかえるのは レンタルだけです。\n"
	.string "きろくと ごほうびは ありません。\p"
	.string "きゅうしょと メガシンカなどの\n"
	.string "とくしゅな ちからも ありません。\p"
	.string "ポケモンを えらびますか？$"

FrontierCubeTester_Text_RentalBeforeLink:
	.string "{JPN}ゲームキューブと つないで はじめます。\p"
	.string "けっかが でるまえに せつぞくが きれると\n"
	.string "つなぎなおしたとき おなじ 6ぴきで\l"
	.string "さいしょの ターンから やりなおします。$"

FrontierCubeTester_Text_RentalWin:
	.string "{JPN}おめでとうございます！\n"
	.string "あなたの かちです。$"

FrontierCubeTester_Text_RentalLose:
	.string "{JPN}ざんねん！\n"
	.string "あなたの まけです。$"

FrontierCubeTester_Text_RentalDraw:
	.string "{JPN}ひきわけです。$"

FrontierCubeTester_Text_RentalCancelled:
	.string "{JPN}しょうぶを とちゅうで やめました。\n"
	.string "かちまけは ついていません。$"

FrontierCubeTester_Text_RentalNoResult:
	.string "{JPN}しょうぶの けっかを うけとれませんでした。\n"
	.string "かちまけは ついていません。$"

FrontierCubeTester_Text_RentalNotStarted:
	.string "{JPN}しょうぶは はじまりませんでした。$"

FrontierCubeTester_Text_Animation:
	.string "{JPN}わざアニメ (じゅんびちゅう)$"

FrontierCubeTester_Text_ReturnHub:
	.string "{JPN}ハブへ もどる$"

FrontierCubeTester_Text_Quit:
	.string "{JPN}やめる$"

FrontierCubeTester_Text_BeforeLink:
	.string "{JPN}ゲームキューブで {ENG}companion.dol{JPN}を\n"
	.string "きどうしてから はじめてください。\p"
	.string "つながらない ときは\n"
	.string "{ENG}B{JPN}ボタンで いつでも もどれます。$"

FrontierCubeTester_Text_BeforeBattle:
	.string "{JPN}テスト用の ポケモンで たたかいます。\n"
	.string "けっかは ひょうじだけで\l"
	.string "レポートには のこりません。\p"
	.string "ゲームキューブと つないで\n"
	.string "はじめますか？$"

FrontierCubeTester_Text_AnimationNotReady:
	.string "{JPN}わざアニメの テストは\n"
	.string "まだ じゅんびちゅうです。$"

FrontierCubeTester_Text_Again:
	.string "{JPN}ほかにも ためしますか？$"

FrontierCubeTester_Text_ComeAgain:
	.string "{JPN}またどうぞ。$"

FrontierCubeTester_Text_Guide:
	.string "{JPN}ここは パブリックアルファの\n"
	.string "テストルームだ。\p"
	.string "わざや とくせい もちものは\n"
	.string "まだ ぜんぶは うごかない。\p"
	.string "おかしな ところが あったら\n"
	.string "{ENG}GitHub Issues{JPN}で おしえてくれ！$"
