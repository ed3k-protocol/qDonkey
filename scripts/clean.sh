#!/bin/sh
# Deletes what building qDonkey leaves behind; eMuleQt's scripts/clean.sh calls it too.
#
#   scripts/clean.sh [-n] [android|ios|desktop]...
#     -n        dry run: only list what would go
#     android   build-android*/
#     ios       build-ios*/ (device, simulator)
#     desktop   every other build*/, cmake-build-*/
#   Without a platform: all of them, and what belongs to none: CMake files of a build run in the
#   source folder, clangd's index (.cache/clangd), lang/missing.json (translation export), __pycache__.
#
# Sources, signing keys and the shared caches (~/.gradle, ~/.cargo, Qt, Android SDK) stay.
set -eu

usage() { sed -n '2,/^set -eu/{/^#/s/^# \{0,1\}//p;}' "$0"; }

dry=0
while getopts nh opt; do
    case "$opt" in
        n) dry=1 ;;
        h) usage; exit 0 ;;
        *) usage >&2; exit 2 ;;
    esac
done
shift $((OPTIND - 1))

android=0 ios=0 desktop=0 rest=0
[ $# -gt 0 ] || { android=1 ios=1 desktop=1 rest=1; }
for what in "$@"; do
    case "$what" in
        android) android=1 ;;
        ios) ios=1 ;;
        desktop) desktop=1 ;;
        *) echo "unknown platform: $what" >&2; usage >&2; exit 2 ;;
    esac
done

repo="$(cd "$(dirname "$0")/.." && pwd -P)"
total=0
failed=0

# a link is left alone: what it points to is not ours
remove() {
    [ -e "$1" ] && [ ! -L "$1" ] || return 0
    kb="$(du -sk "$1" 2>/dev/null | cut -f1 || true)"
    kb="${kb:-0}"
    if [ "$dry" = 1 ]; then
        echo "would rm $((kb / 1024)) MB  $1"
    else
        echo "rm       $((kb / 1024)) MB  $1"
        rm -rf "$1" || { echo "FAILED   $1" >&2; failed=$((failed + 1)); return 0; }
    fi
    total=$((total + kb))
}

for b in "$repo"/build* "$repo"/cmake-build-*; do
    [ -d "$b" ] || continue
    case "${b##*/}" in
        build-android*) on=$android ;;
        build-ios*) on=$ios ;;
        *) on=$desktop ;;
    esac
    [ "$on" = 0 ] || remove "$b"
done

if [ "$rest" = 1 ]; then
    for f in CMakeCache.txt CMakeFiles cmake_install.cmake build.ninja .ninja_deps .ninja_log Testing \
             .qt .rcc .lupdate _deps .cache/clangd lang/missing.json; do
        remove "$repo/$f"
    done
    for d in "$repo"/scripts "$repo"/scripts/lib "$repo"/tests; do
        remove "$d/__pycache__"
    done
    rmdir "$repo/.cache" 2>/dev/null || true
fi

if [ "$dry" = 1 ]; then verb="would free"; else verb="freed"; fi
echo "$verb $((total / 1024)) MB, $failed failed"
[ "$failed" = 0 ]
