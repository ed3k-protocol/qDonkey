#!/bin/sh
# Deletes qDonkey build output: build*/ (desktop, android, ios, ios-sim) and cmake-build-*/.
# Sources stay.
#
#   scripts/clean.sh [-n]
#     -n   dry run: only list what would go
set -eu

dry=0
usage() { sed -n '2,6s/^# \{0,1\}//p' "$0"; }
while getopts nh opt; do
    case "$opt" in
        n) dry=1 ;;
        h) usage; exit 0 ;;
        *) usage >&2; exit 2 ;;
    esac
done
shift $((OPTIND - 1))

repo="$(cd "$(dirname "$0")/.." && pwd -P)"
total=0
failed=0

for b in "$repo"/build* "$repo"/cmake-build-*; do
    [ -d "$b" ] && [ ! -L "$b" ] || continue
    kb="$(du -sk "$b" 2>/dev/null | cut -f1 || true)"
    kb="${kb:-0}"
    if [ "$dry" = 1 ]; then
        echo "would rm $((kb / 1024)) MB  $b"
    else
        echo "rm       $((kb / 1024)) MB  $b"
        rm -rf "$b" || { echo "FAILED   $b" >&2; failed=$((failed + 1)); continue; }
    fi
    total=$((total + kb))
done

if [ "$dry" = 1 ]; then verb="would free"; else verb="freed"; fi
echo "$verb $((total / 1024)) MB, $failed failed"
[ "$failed" = 0 ]
