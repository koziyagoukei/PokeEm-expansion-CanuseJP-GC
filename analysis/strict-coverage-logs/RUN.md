# 計測ログの実行記録（V23、2,040セット）

分析のみ。戦闘処理、Exporter、プロトコルは変更していない。Dolphin と `make check` 全体は実行していない。

## ビルド

- コミット: `737f2cc8d4c17ebaa58ed47a9951fe930a9ecfad`（`89e1f8ad77` に `test/battle/gc_strict_blockers_dump.c` を足したもの）
- 実行日: 2026-12-17（JST）。新しい worktree で全ファイルをビルドした
- 環境: Windows 11 の WSL Ubuntu（カーネル 4.4.0-26100-Microsoft）
- arm-none-eabi-gcc 14.2.1 20241119（15:14.2.rel1-1）
- GNU ld 2.45.50.20251209（arm-none-eabi）
- ホスト gcc 15.2.0、GNU Make 4.4.1、Python 3.14.4
- コミットしていない入力: `baserom.gba`、FireRed 日本語版 ROM 2本、`build/reference/`、`.histignore`（既存の作業コピーから複製）
- ROM: `make -j8`、終了コード 0、370 秒、SHA-256 `40e93d0a06199a52b00b90fab0fbed44b1d63d5a8506098230b33f736aa9b8f4`
- B1c-3c の ROM（`6dcb5046...`）との差は、埋め込まれたビルド日時の 5 バイトだけ

## 試験

上から順に 1 本ずつ実行した。ログは標準出力の全体で、ビルドの出力も含む。所要時間はビルドを含み、1 本目は試験 ELF の初回ビルドを含む。

| ログ | コマンド | 終了コード | 所要時間 | PASS | FAIL |
|---|---|---|---|---|---|
| `strict_blockers.log` | `make -j8 check TESTS="GC strict blockers dump"` | 0 | 211 秒 | 2 | 0 |
| `cover23.log` | `make -j8 check TESTS="GC hit stat V23 export coverage"` | 0 | 31 秒 | 1 | 0 |
| `cover22.log` | `make -j8 check TESTS="GC Weakness Policy export coverage"` | 0 | 27 秒 | 1 | 0 |

PASS は TEST 単位の件数（PARAMETRIZE の 17 分割は 1 件と数える）。

標準エラー出力はログに含めていない。`cover23` と `cover22` は空、`strict_blockers` はコンパイラとアセンブラの警告だけだった。

各ログの末尾にある `secret_power.c:7: ASSUME failed` は別の試験ファイルの前提条件の表示で、B1c-3c のときのログにも出ている。

## ELF の SHA-256

試験名を ELF に書き込むため、実行ごとに値が変わる。実際に走らせたのは headless の方。

| ログ | `pokeemerald-test.elf` | `pokeemerald-test-headless.elf` |
|---|---|---|
| `strict_blockers.log` | `59c5d0f78462470be898998cae2bde50d4af501b30cfce40b990d422e2399bc7` | `e6ebf34eb551018f7b2408ca6cf9ceb077b20395d20c0c17ae0d1c45eae2b238` |
| `cover23.log` | `09812d50f1e9e92a0c789c6e9b9ebb81eb690f2d70b227018a51e623547f205c` | `55480b50ce55075c4bae892cb2ec3a260c70cbca2b0810dbf62225aadc3e0d09` |
| `cover22.log` | `c6d8f5bc797a1a2b1c269b010addee88881737a08a4981e8d25aad44d8ec6712` | `30e307ae224dcced72b5b52ecb67251a779042799d6a9ef7833f8f21f406bc74` |

## 合計（17 チャンクの和）

| 集計 | sets | built | items | strictItems | strictAll |
|---|---|---|---|---|---|
| COVER22（V22） | 2,040 | 1,996 | 1,188 | 1,188 | 133 |
| COVER23 の v22 側 | 2,040 | 1,996 | 1,188 | 1,188 | 133 |
| COVER23 の v23 側 | 2,040 | 1,996 | 1,195 | 1,195 | 133 |
| SBDB_CHUNK（V23） | 2,040 | 1,996 | 1,195 | 1,195 | 133 |

- `SBDB_CHUNK` は 17 行で、チャンク番号 0〜16 がそろっている。`tackleBuilt` の合計は 2,040
- `SBDB set=` は 2,040 行で、セット番号 0〜2039 に重複も欠けもない。各行の値の合計はチャンク行の合計と一致する
- `SBDB_CHUNK` と `COVER23` の v23 側は、17 チャンクすべてで一致する
- `SBDB_MOVE` 536 行、`SBDB_ABILITY` 250 行で、`SBDB_TABLES` の件数と一致する
