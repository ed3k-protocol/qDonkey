#!/usr/bin/env bash
# Release qDonkey: version bump, release commit, tag v<version>, push. The tag starts the
# Android + iOS build on GitHub (.github/workflows/mobile.yml), which makes the GitHub Release.
# Usage: scripts/publish-release.sh [version] [--dry-run]
#   version    MAJOR.MINOR.PATCH; asked for when missing (Enter takes the suggestion)
#   --dry-run  run all checks and show the plan, change nothing
# CI builds against eMuleQt's main and the packmule commit pinned in scripts/packmule.ref (written
# here), so both have to be pushed first.
set -euo pipefail
. "$(dirname "$0")/lib/deploy-common.sh"

DRY_RUN=false
NEW=""
for arg in "$@"; do
    case "$arg" in
        --dry-run) DRY_RUN=true ;;
        -h|--help) usage; exit 0 ;;
        -*) echo "unknown argument: $arg" >&2; usage >&2; exit 2 ;;
        *) [ -z "$NEW" ] || die "only one version"; NEW=$arg ;;
    esac
done

REMOTE=origin
BRANCH=main
PM="$EMULEQT/libs/packmule"
PIN=scripts/packmule.ref
cd "$QD"

# --- guards: CI only sees what is pushed ---
check_repo() { # name, dir
    [ "$(git -C "$2" rev-parse --show-toplevel 2>/dev/null)" = "$(cd "$2" 2>/dev/null && pwd -P)" ] \
        || die "error: no $1 repository at $2"
    git -C "$2" fetch --quiet "$REMOTE" "$BRANCH" || die "error: could not fetch $1"
}
check_clean() { # name, dir
    [ -z "$(git -C "$2" status --porcelain)" ] || {
        git -C "$2" status --short >&2
        die "error: $1 has uncommitted changes; commit them first"
    }
}
check_pushed() { # name, dir
    git -C "$2" merge-base --is-ancestor HEAD "$REMOTE/$BRANCH" \
        || die "error: $1 has commits that are not on $REMOTE/$BRANCH; push them first"
}

check_repo qDonkey "$QD"
[ "$(git symbolic-ref --short -q HEAD)" = "$BRANCH" ] || die "error: qDonkey is not on $BRANCH"
check_clean qDonkey "$QD"
git merge-base --is-ancestor "$REMOTE/$BRANCH" HEAD || die "error: qDonkey is behind $REMOTE/$BRANCH; pull first"
check_repo packmule "$PM"
check_clean packmule "$PM"
check_pushed packmule "$PM"
check_repo eMuleQt "$EMULEQT"
check_pushed eMuleQt "$EMULEQT"
[ -z "$(git -C "$EMULEQT" status --porcelain)" ] \
    || echo "warning: eMuleQt has uncommitted changes; the CI build will not have them" >&2

# --- version ---
tag_exists() { # on the remote too: a tag of another checkout
    git rev-parse -q --verify "refs/tags/v$1" >/dev/null || grep -q "refs/tags/v$1\$" <<<"$REMOTE_TAGS"
}
REMOTE_TAGS=$(git ls-remote --tags "$REMOTE") || die "error: could not read the tags of $REMOTE"
CURRENT=$(sed -n 's/^project(qDonkey VERSION \([0-9]*\.[0-9]*\.[0-9]*\) .*/\1/p' CMakeLists.txt)
[ -n "$CURRENT" ] || die "error: no version in CMakeLists.txt"

# the current version until it is tagged, then patch+1
SUGGEST=$CURRENT
if tag_exists "$CURRENT"; then SUGGEST="${CURRENT%.*}.$((${CURRENT##*.} + 1))"; fi
if [ -z "$NEW" ]; then
    echo "Current version: $CURRENT"
    read -r -p "New version [$SUGGEST]: " NEW
    NEW=${NEW:-$SUGGEST}
fi
NEW=${NEW#v}
[[ "$NEW" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || die "error: '$NEW' is not MAJOR.MINOR.PATCH"
if tag_exists "$NEW"; then die "error: tag v$NEW exists already"; fi
TAG=v$NEW

# --- plan ---
PM_COMMIT=$(git -C "$PM" rev-parse HEAD)
SLUG=$(git remote get-url "$REMOTE" | sed 's#.*@##; s#^https*://##; s#^github\.com[:/]##; s#\.git$##')   # no token
echo
echo "About to:"
echo "  version  : $CURRENT -> $NEW"
echo "  packmule : ${PM_COMMIT:0:12} ($PIN)"
echo "  eMuleQt  : $(git -C "$EMULEQT" rev-parse --short=12 "$REMOTE/$BRANCH") ($BRANCH on GitHub)"
echo "  push     : $BRANCH and $TAG to $SLUG"
echo
if $DRY_RUN; then echo "Dry run: nothing changed"; exit 0; fi
read -r -p "Proceed? [y/N]: " CONFIRM
[[ "$CONFIRM" =~ ^[Yy]$ ]] || die "aborted, nothing changed"

# --- commit, tag, push ---
sed -i.bak "s/^project(qDonkey VERSION $CURRENT /project(qDonkey VERSION $NEW /" CMakeLists.txt
rm -f CMakeLists.txt.bak
echo "$PM_COMMIT" > "$PIN"
git add CMakeLists.txt "$PIN"
git diff --cached --quiet || git commit --quiet -m "release: $TAG"
git tag -a "$TAG" -m "Release $TAG"
# both or none
git push --atomic "$REMOTE" "$BRANCH" "$TAG" \
    || die "error: push failed; $TAG exists only here. Retry: git push --atomic $REMOTE $BRANCH $TAG"

echo
echo "Pushed $TAG. The builds are running:"
echo "  https://github.com/$SLUG/actions/workflows/mobile.yml"
echo "When both are done, APK + unsigned IPA are at:"
echo "  https://github.com/$SLUG/releases/tag/$TAG"
