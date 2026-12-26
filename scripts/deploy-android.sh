#!/usr/bin/env bash
# Build qDonkey and install + start it on an Android phone (USB) or on an emulator.
# Usage: scripts/deploy-android.sh [--device <serial>] [--sim] [--no-build] [--log] [--fresh]
#   --device    phone or emulator by adb serial (default: the one phone attached)
#   --sim       emulator, AVD $QDONKEY_AVD (default qDonkey_API_37), paired with the local core
#               (started if none listens)
#   --no-build  install the last build
#   --log       follow the app's log after start (Ctrl-C ends it)
#   --fresh     clear the app's data: profiles, pins and settings are lost
# Phone: arm64, USB debugging on, this Mac allowed.
# Signing: $QDONKEY_KEYSTORE / $QDONKEY_KEYSTORE_PASS, default the Android debug key.
set -euo pipefail
. "$(dirname "$0")/lib/deploy-common.sh"
parse_args "$@"

NINJA=${NINJA:-$HOME/Qt/Tools/Ninja/ninja}
SDK=${ANDROID_SDK_ROOT:-$HOME/Library/Android/sdk}
NDK=${ANDROID_NDK_ROOT:-$SDK/ndk/30.0.16248370}
export JAVA_HOME=${JAVA_HOME:-/Library/Java/JavaVirtualMachines/jdk-22.jdk/Contents/Home}
ADB="$SDK/platform-tools/adb"
BT="$SDK/build-tools/36.1.0"
AVD=${QDONKEY_AVD:-qDonkey_API_37}
KEYSTORE=${QDONKEY_KEYSTORE:-$HOME/.android/debug.keystore}
export QDONKEY_KEYSTORE_PASS=${QDONKEY_KEYSTORE_PASS:-android}
BUILD_DIR="$QD/build-android"
PKG=org.emuleqt.qdonkey
APK_UNSIGNED="$BUILD_DIR/android-build/build/outputs/apk/release/android-build-release-unsigned.apk"
APK="$BUILD_DIR/qdonkey.apk"

build_apk() {
    if $BUILD; then
        [ -x "$QT_DIR/android_arm64_v8a/bin/qt-cmake" ] || die "no Qt $QT_VER android_arm64_v8a kit (MaintenanceTool)"
        fresh_build_dir "$BUILD_DIR"
        if [ ! -f "$BUILD_DIR/build.ninja" ]; then
            "$QT_DIR/android_arm64_v8a/bin/qt-cmake" -S "$QD" -B "$BUILD_DIR" -G Ninja \
                -DCMAKE_MAKE_PROGRAM="$NINJA" -DCMAKE_BUILD_TYPE=Release \
                -DANDROID_SDK_ROOT="$SDK" -DANDROID_NDK_ROOT="$NDK" \
                -DQT_HOST_PATH="$QT_DIR/macos"
        fi
        cmake --build "$BUILD_DIR"
    fi
    [ -f "$APK_UNSIGNED" ] || die "no APK at $APK_UNSIGNED (run without --no-build)"
    # sign each time: the key may have changed
    "$BT/zipalign" -f -p 4 "$APK_UNSIGNED" "$APK.aligned"
    "$BT/apksigner" sign --ks "$KEYSTORE" --ks-pass env:QDONKEY_KEYSTORE_PASS \
        --out "$APK" "$APK.aligned"
    rm -f "$APK.aligned"
}

pick_phone() {
    [ -z "$DEVICE" ] || return 0
    local found
    found=$("$ADB" devices | awk '$1 !~ /^emulator-/ && $2 == "device" { print $1 }')
    [ -n "$found" ] || die "no Android phone attached (USB debugging on, this Mac allowed? see: adb devices)"
    [ "$(wc -l <<<"$found")" -eq 1 ] || die "several phones attached, pick one with --device:
$found"
    DEVICE=$found
}

pick_emulator() {
    [ -z "$DEVICE" ] || return 0
    DEVICE=$("$ADB" devices | awk '$1 ~ /^emulator-/ && $2 == "device" && !n++ { print $1 }')
    [ -z "$DEVICE" ] || return 0
    # Mac keyboard into the emulator: off by default in new AVDs, read at boot
    local ini="$HOME/.android/avd/$AVD.avd/config.ini"
    if [ -f "$ini" ] && ! grep -q '^hw.keyboard *= *yes' "$ini"; then
        sed -i '' -e '/^hw.keyboard *=/d' "$ini"
        echo "hw.keyboard=yes" >> "$ini"
    fi
    echo "Starting emulator $AVD"
    nohup "$SDK/emulator/emulator" -avd "$AVD" -no-snapshot-save >/dev/null 2>&1 &
    for _ in $(seq 1 120); do
        DEVICE=$("$ADB" devices | awk '$1 ~ /^emulator-/ && !n++ { print $1 }')
        [ -n "$DEVICE" ] && break
        sleep 1
    done
    [ -n "$DEVICE" ] || die "emulator did not show up"
}

if $SIM_RUN; then start_core; else pick_phone; fi
build_apk
if $SIM_RUN; then pick_emulator; fi

A=("$ADB" -s "$DEVICE")
"${A[@]}" wait-for-device
until [ "$("${A[@]}" shell getprop sys.boot_completed 2>/dev/null | tr -d '\r')" = 1 ]; do sleep 1; done

"${A[@]}" install -r "$APK"
if $FRESH; then "${A[@]}" shell pm clear "$PKG" >/dev/null; fi
"${A[@]}" shell am force-stop "$PKG"
if $SIM_RUN; then
    "${A[@]}" shell pm grant "$PKG" android.permission.POST_NOTIFICATIONS 2>/dev/null || true
    # the VIEW intent starts the app with the pair link; 10.0.2.2 = the Mac's loopback
    LINK="qdonkey://pair?h=10.0.2.2&p=$IPC_PORT&t=$TOKEN"
    "${A[@]}" shell am start -W -a android.intent.action.VIEW -d "'$LINK'" "$PKG" >/dev/null
    echo "qDonkey started on $DEVICE, paired with 127.0.0.1:$IPC_PORT"
else
    "${A[@]}" shell am start -W -n "$PKG/org.qtproject.qt.android.bindings.QtActivity" >/dev/null
    echo "qDonkey started on $DEVICE"
fi

if $LOG; then
    sleep 1
    "${A[@]}" logcat --pid="$("${A[@]}" shell pidof "$PKG" | tr -d '\r')"
elif $SIM_RUN; then
    hold_core
fi
