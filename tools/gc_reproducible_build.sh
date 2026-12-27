#!/bin/bash
# Verification and distribution ROMs (gba-gc-extension docs/b1i-e8-first-half.md 9).
#
# The ROM holds one build date (src/gc_companion_pokemon.c, sBuildStamp). This
# script fixes it to the date of the commit, in UTC, builds that commit several
# times in separate, empty directories, and requires every whole ROM to have the
# same SHA-256. Only then does it write the ROM and its manifest to OUT.
#
#   tools/gc_reproducible_build.sh --out DIR --baserom baserom.gba
#       --reference build/reference [--commit REV] [--builds N] [--jobs N] [-- MAKE_ARGS..]
#   tools/gc_reproducible_build.sh --source TAR|DIR --epoch SECONDS --name TEXT ..
#       without git (a source archive): the date is the commit's
#       `git log -1 --format=%ct`; it is written in the archive's notes, or
#       given as SOURCE_DATE_EPOCH. TEXT (the commit id) goes to the manifest.
#
# baserom.gba and build/reference (`python3 tools/pokedex_kanji.py fetch`) are
# inputs that git does not hold: each build gets a copy, and the manifest their
# SHA-256 (for the folder: of the sorted list of its files' SHA-256).
#
# What is built is the commit (git archive), never the working tree, so
# uncommitted changes cannot get into the result. With uncommitted changes to
# tracked files the script stops (they are probably meant to be built);
# --ignore-dirty builds the commit all the same and says so in the manifest.
# A changed tree is built with plain `make`: its ROM carries the clock's date and
# is not a reproducible artifact. Do not give such a build a commit's date: the
# GC keeps its asset cache by the build id, which contains the stamp.
set -euo pipefail
usage() { sed -n '2,26p' "$0" | sed 's/^# \{0,1\}//'; exit 2; }

out= source= name= baserom= reference= commit=HEAD builds=2 jobs=$(nproc) ignore_dirty=0 epoch=${SOURCE_DATE_EPOCH:-}
while [ $# -gt 0 ]; do
    case $1 in
    --out) out=$2; shift 2 ;;
    --source) source=$2; shift 2 ;;
    --epoch) epoch=$2; shift 2 ;;
    --name) name=$2; shift 2 ;;
    --baserom) baserom=$2; shift 2 ;;
    --reference) reference=$2; shift 2 ;;
    --commit) commit=$2; shift 2 ;;
    --builds) builds=$2; shift 2 ;;
    --jobs) jobs=$2; shift 2 ;;
    --ignore-dirty) ignore_dirty=1; shift ;;
    --) shift; break ;;
    *) usage ;;
    esac
done
[ -n "$out" ] || usage
[ "$builds" -ge 2 ] || { echo "error: at least 2 builds are compared" >&2; exit 2; }
[ -z "$baserom" ] || [ -f "$baserom" ] || { echo "error: no such file: $baserom" >&2; exit 2; }
[ -z "$reference" ] || [ -d "$reference" ] || { echo "error: no such folder: $reference" >&2; exit 2; }
[ -z "$baserom" ] || baserom=$(realpath "$baserom")
[ -z "$reference" ] || reference=$(realpath "$reference")

mkdir -p "$out"
out=$(cd "$out" && pwd)
work=$(mktemp -d "${TMPDIR:-/tmp}/gc-repro.XXXXXX")
trap 'rm -rf "$work"' EXIT
tree=clean
if [ -n "$source" ]; then
    [ -n "$epoch" ] || { echo "error: --source needs --epoch (or SOURCE_DATE_EPOCH): the commit's date, UTC seconds" >&2; exit 2; }
    tree=archive
    if [ -d "$source" ]; then tar -C "$source" --exclude=./build --exclude=./.git -cf "$work/source.tar" .
    else cp "$source" "$work/source.tar"; fi
    name=${name:-unknown}
else
    cd "$(git rev-parse --show-toplevel)"
    name=$(git rev-parse "$commit^{commit}")
    commit_date=$(git log -1 --format=%ct "$name")
    [ -z "$epoch" ] || [ "$epoch" = "$commit_date" ] ||
        { echo "error: SOURCE_DATE_EPOCH=$epoch is not the date of $name ($commit_date)" >&2; exit 2; }
    epoch=$commit_date
    if ! git diff --quiet HEAD --; then
        [ $ignore_dirty = 1 ] || { echo "error: uncommitted changes: commit them, or build them with plain make (not a reproducible artifact)" >&2; exit 1; }
        tree="uncommitted changes present, not built"
    fi
    git archive --format=tar -o "$work/source.tar" "$name"
fi
case $epoch in *[!0-9]*|'') echo "error: bad date: $epoch" >&2; exit 2 ;; esac

export SOURCE_DATE_EPOCH=$epoch
unset MAKEFLAGS MAKELEVEL
hashes=()
for ((i = 1; i <= builds; ++i)); do
    dir=$work/build$i
    mkdir "$dir"
    tar -C "$dir" -xf "$work/source.tar"
    [ -z "$baserom" ] || cp "$baserom" "$dir/baserom.gba"
    [ -z "$reference" ] || { mkdir -p "$dir/build"; cp -r "$reference" "$dir/build/reference"; }
    touch "$dir/.histignore"  # an unpacked archive has no history to check (check_history.sh)
    echo "build $i of $builds"
    make -C "$dir" -j"$jobs" "$@" > "$out/build$i.log" 2>&1 ||
        { tail -n 20 "$out/build$i.log" >&2; echo "error: build $i failed ($out/build$i.log)" >&2; exit 1; }
    roms=("$dir"/pokeemerald*.gba)
    [ ${#roms[@]} = 1 ] && [ -f "${roms[0]}" ] || { echo "error: build $i made ${#roms[@]} ROMs" >&2; exit 1; }
    hashes+=("$(sha256sum "${roms[0]}" | cut -d' ' -f1)")
    echo "  ${hashes[i-1]}"
    if [ "$i" -gt 1 ] && [ "${hashes[i-1]}" != "${hashes[0]}" ]; then
        cp "${roms[0]}" "$out/different-build$i.gba"
        cp "$work/rom.gba" "$out/different-build1.gba"
        echo "error: builds 1 and $i differ: $(cmp -l "$work/rom.gba" "${roms[0]}" | wc -l) bytes ($out/different-*.gba)" >&2
        exit 1
    fi
    [ "$i" -gt 1 ] || { cp "${roms[0]}" "$work/rom.gba"; cp "${roms[0]%.gba}.elf" "${roms[0]%.gba}.map" "$work/"; rom_name=$(basename "${roms[0]}"); }
    rm -rf "$dir"
done

cp "$work/rom.gba" "$out/$rom_name"
cp "$work"/pokeemerald*.elf "$work"/pokeemerald*.map "$out/"
{
    echo "rom=$rom_name"
    echo "sha256=${hashes[0]}"
    echo "builds=$builds"
    echo "commit=$name"
    echo "tree=$tree"
    echo "source_date_epoch=$epoch"
    echo "date_utc=$(date -u -d "@$epoch" '+%Y-%m-%d %H:%M:%S')"
    echo "make_args=$*"
    echo "compiler=$(PATH="${DEVKITARM:+$DEVKITARM/bin:}$PATH" arm-none-eabi-gcc --version | head -n 1)"
    [ -z "$baserom" ] || echo "baserom_sha256=$(sha256sum "$baserom" | cut -d' ' -f1)"
    [ -z "$reference" ] || echo "reference_sha256=$(cd "$reference" && find . -type f -print0 | LC_ALL=C sort -z | xargs -0 sha256sum | sha256sum | cut -d' ' -f1)"
} > "$out/$rom_name.manifest"
cat "$out/$rom_name.manifest"
