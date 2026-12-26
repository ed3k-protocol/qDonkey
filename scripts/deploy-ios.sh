#!/usr/bin/env bash
# Build qDonkey and install + start it on an iPhone (USB) or on a simulator.
# Usage: scripts/deploy-ios.sh [--device <udid>] [--sim] [--no-build] [--log] [--fresh]
#   --device    phone by UDID (default: the one iPhone on USB); with --sim a simulator UDID
#   --sim       iOS simulator, paired with the local core (started if none listens)
#   --no-build  install the last build
#   --log       follow the app's output after start (Ctrl-C ends it)
#   --fresh     uninstall first: profiles, pins and settings are lost
# Phone: Developer Mode on, unlocked, Apple account in Xcode > Settings > Accounts.
# Signing team: $QDONKEY_TEAM_ID, default the team of the first Apple Development certificate.
# A free (Personal Team) profile runs out after 7 days: deploy again.
set -euo pipefail
. "$(dirname "$0")/lib/deploy-common.sh"
parse_args "$@"

BUNDLE_ID=org.emule-qt.qdonkey

# cmake again each run: Xcode links the file list of the last configure
configure() { # kit, build dir, extra cmake args
    local kit=$1 dir=$2; shift 2
    [ -x "$QT_DIR/$kit/bin/qt-cmake" ] || die "no Qt $QT_VER $kit kit (MaintenanceTool)"
    fresh_build_dir "$dir"
    "$QT_DIR/$kit/bin/qt-cmake" -S "$QD" -B "$dir" -G Xcode -DQT_HOST_PATH="$QT_DIR/macos" \
        -DCMAKE_OSX_DEPLOYMENT_TARGET=18.0 "$@" >/dev/null
}

deploy_phone() {
    local dir="$QD/build-ios"
    local app="$dir/Release-iphoneos/qDonkey.app"

    if [ -z "$DEVICE" ]; then
        local json found
        json=$(mktemp)
        xcrun devicectl list devices --json-output "$json" >/dev/null
        found=$(python3 -I - "$json" <<'PY'
import json, sys
for d in json.load(open(sys.argv[1]))["result"]["devices"]:
    hw, con = d.get("hardwareProperties", {}), d.get("connectionProperties", {})
    if (hw.get("platform") == "iOS" and hw.get("reality") == "physical"
            and con.get("transportType") == "wired"):
        print(hw["udid"])
PY
)
        rm -f "$json"
        [ -n "$found" ] || die "no iPhone on USB (unlock it, trust this Mac; see: xcrun devicectl list devices)"
        [ "$(wc -l <<<"$found")" -eq 1 ] || die "several iPhones on USB, pick one with --device:
$found"
        DEVICE=$found
    fi

    if $BUILD; then
        local team=${QDONKEY_TEAM_ID:-}
        if [ -z "$team" ]; then
            team=$(security find-certificate -c "Apple Development" -p 2>/dev/null \
                | openssl x509 -noout -subject -nameopt multiline 2>/dev/null \
                | awk -F' = ' '/organizationalUnitName/ { print $2; exit }' || true)
        fi
        [ -n "$team" ] || die "no Apple Development certificate: add your account in Xcode, or set QDONKEY_TEAM_ID"
        echo "Building for $DEVICE (team $team)"
        configure ios_device "$dir"
        xcodebuild -project "$dir/qDonkey.xcodeproj" -scheme qdonkey -configuration Release \
            -destination "id=$DEVICE" -allowProvisioningUpdates -allowProvisioningDeviceRegistration \
            DEVELOPMENT_TEAM="$team" CODE_SIGN_STYLE=Automatic -quiet build
    fi
    [ -d "$app" ] || die "no app at $app (run without --no-build)"

    if $FRESH; then
        xcrun devicectl device uninstall app --device "$DEVICE" "$BUNDLE_ID" || true
    fi
    xcrun devicectl device install app --device "$DEVICE" "$app"
    echo "qDonkey installed on $DEVICE"
    local args=(--device "$DEVICE" --terminate-existing)
    if $LOG; then args+=(--console); fi
    xcrun devicectl device process launch "${args[@]}" "$BUNDLE_ID" \
        || die "installed, but not started: unlock the phone; first time also trust the developer in Settings > General > VPN & Device Management"
}

deploy_sim() {
    local dir="$QD/build-ios-sim"
    local app="$dir/Release-iphonesimulator/qDonkey.app"
    start_core
    if $BUILD; then
        configure ios_simulator_arm64 "$dir" -DCMAKE_OSX_SYSROOT=iphonesimulator -DCMAKE_OSX_ARCHITECTURES=arm64
        xcodebuild -project "$dir/qDonkey.xcodeproj" -scheme qdonkey -configuration Release \
            -sdk iphonesimulator -arch arm64 CODE_SIGNING_ALLOWED=NO -quiet build
    fi
    [ -d "$app" ] || die "no app at $app (run without --no-build)"

    # --device / $QDONKEY_SIM, else a booted iPhone, else the first available one
    local sim=${DEVICE:-${QDONKEY_SIM:-}}
    [ -n "$sim" ] || sim=$(xcrun simctl list devices booted | awk -F'[()]' '/iPhone/ && !n++ { print $2 }')
    [ -n "$sim" ] || sim=$(xcrun simctl list devices available | awk -F'[()]' '/iPhone/ && !n++ { print $2 }')
    [ -n "$sim" ] || die "no iPhone simulator (Xcode > Settings > Components)"
    xcrun simctl boot "$sim" 2>/dev/null || true
    # the window: Xcode 27 shows simulators in DeviceHub (replaces Simulator.app)
    open -a DeviceHub 2>/dev/null || open -a Simulator 2>/dev/null \
        || echo "no DeviceHub/Simulator app found: running headless"
    xcrun simctl bootstatus "$sim" -b >/dev/null

    if $FRESH; then xcrun simctl uninstall "$sim" "$BUNDLE_ID" 2>/dev/null || true; fi
    xcrun simctl terminate "$sim" "$BUNDLE_ID" 2>/dev/null || true
    xcrun simctl install "$sim" "$app"
    # pair link as launch argument: openurl asks first. The simulator shares the Mac's loopback.
    xcrun simctl launch "$sim" "$BUNDLE_ID" "qdonkey://pair?h=127.0.0.1&p=$IPC_PORT&t=$TOKEN" >/dev/null
    echo "qDonkey started on $sim, paired with 127.0.0.1:$IPC_PORT"
    if $LOG; then
        xcrun simctl spawn "$sim" log stream --level debug --predicate 'process == "qDonkey"'
    else
        hold_core
    fi
}

if $SIM_RUN; then deploy_sim; else deploy_phone; fi
