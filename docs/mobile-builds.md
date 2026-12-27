# Building qDonkey for Android and iOS

Checked 2026-12-26 on macOS 27.3 (Apple silicon), Qt 6.12.1, Xcode 27.2, Rust 1.98.
packmule (the ed3k tunnel) is linked on every platform; its CMake picks the Rust target from the
Android ABI or the iOS SDK (`libs/packmule/crates/packmule-ffi/CMakeLists.txt`). Without CMake:
`libs/packmule/scripts/build-mobile.sh [android|ios]`.

## Toolchain

| Piece | Version | Where / how |
|---|---|---|
| Qt kits | 6.12.1 `android_arm64_v8a`, `android_x86_64`, `ios_device`, `ios_simulator_arm64`, `macos` | `~/Qt/6.12.1` (MaintenanceTool, `scripts/upgrade-qt.local.py`) |
| Android NDK | r30 `30.0.16248370`: the one Qt 6.12.1 was built with (`ndk_version` in `modules/Core.json`) | `sdkmanager "ndk;30.0.16248370"` |
| Android SDK | platform 36 (compile + target), build-tools 36.1.0, cmdline-tools latest, emulator, platform-tools | `sdkmanager` |
| OpenSSL for Android | KDAB `android_openssl` (OpenSSL 3), cloned into `$ANDROID_SDK_ROOT/android_openssl` | `git clone https://github.com/KDAB/android_openssl` |
| JDK | 22 (Gradle 8.14.3 of the Qt template runs on it) | `/Library/Java/JavaVirtualMachines/jdk-22.jdk` |
| Rust targets | `aarch64-linux-android`, `x86_64-linux-android`, `aarch64-apple-ios`, `aarch64-apple-ios-sim`, `x86_64-apple-ios` | `rustup target add ...` |
| Ninja | Qt's | `~/Qt/Tools/Ninja/ninja` |

## Deploy scripts

`scripts/deploy-ios.sh` and `scripts/deploy-android.sh` build, sign, install and start the app on
the phone attached by USB. Same options in both: `--device <id>`, `--no-build`, `--log`,
`--fresh` (wipes the app's data), `--sim` (simulator / emulator, paired with the local core).
Shared code: `scripts/lib/deploy-common.sh`.

- iPhone: Developer Mode on, unlocked, Apple account in Xcode. Team from the Apple Development
  certificate, or `QDONKEY_TEAM_ID`. A free team's profile ends after 7 days: deploy again.
- Android: USB debugging on. Debug key, or `QDONKEY_KEYSTORE` + `QDONKEY_KEYSTORE_PASS`.
- A phone is not paired by the script: scan the code of Pair Phone in the desktop GUI.

`scripts/clean.sh [-n] [android|ios|desktop]` deletes the build folders (`-n`: only lists them); eMuleQt's
`scripts/clean.sh` calls it.

Emulators:
- Android: AVD `qDonkey_API_37` (Pixel 9, `system-images;android-37.0;google_apis;arm64-v8a`).
- iOS: the Xcode simulators (iPhone 18 Pro, iOS 27.2): `scripts/deploy-ios.sh --sim`.

## Android

One step for the emulator: `scripts/deploy-android.sh --sim [--no-build] [--log] [--fresh]`.
It builds, signs, boots the AVD, starts the local core if none listens, and pairs the app with
`qdonkey://pair?h=10.0.2.2&p=<ipc.port>&t=<first ipc token>`. By hand:

```sh
export JAVA_HOME=/Library/Java/JavaVirtualMachines/jdk-22.jdk/Contents/Home
SDK=~/Library/Android/sdk
~/Qt/6.12.1/android_arm64_v8a/bin/qt-cmake -S . -B build-android -G Ninja \
  -DCMAKE_MAKE_PROGRAM=$HOME/Qt/Tools/Ninja/ninja -DCMAKE_BUILD_TYPE=Release \
  -DANDROID_SDK_ROOT=$SDK -DANDROID_NDK_ROOT=$SDK/ndk/30.0.16248370 \
  -DQT_HOST_PATH=$HOME/Qt/6.12.1/macos
cmake --build build-android
# release APK is unsigned: sign with the debug key for the emulator
BT=$SDK/build-tools/36.1.0; APK=build-android/android-build/build/outputs/apk/release/android-build-release-unsigned.apk
$BT/zipalign -f -p 4 $APK /tmp/q.apk && $BT/apksigner sign --ks ~/.android/debug.keystore \
  --ks-pass pass:android --key-pass pass:android --out qdonkey.apk /tmp/q.apk
$SDK/emulator/emulator -avd qDonkey_API_37 &
$SDK/platform-tools/adb install -r qdonkey.apk
$SDK/platform-tools/adb shell am start -n org.emuleqt.qdonkey/org.qtproject.qt.android.bindings.QtActivity
```

The emulator reaches the Mac as `10.0.2.2` (a core listening on `0.0.0.0` or that address).

Traps:
- **gnu++ mode:** there `unix` is a macro for 1 and breaks parameter names in `ed3k.h` (Android only):
  `CMAKE_CXX_EXTENSIONS OFF` is set.
- **Compile SDK:** Qt takes the highest-sorting platform folder, here
  `android-UpsideDownCakePrivacySandbox`, and `androidx.core` 1.16 refuses it:
  `QT_ANDROID_COMPILE_SDK_VERSION 36` is set.
- **OpenSSL:** nothing links it (emuleipc pins certificates with `QCryptographicHash`). Android
  only: `add_android_openssl_libraries` packs `libssl_3.so` / `libcrypto_3.so` for Qt's TLS
  backend there. iOS and desktop use the system TLS backends.
- **Closed-app check:** `CheckService` needs `QAndroidService` (Qt6::CorePrivate) in the `-check`
  process; see [app-management.md](app-management.md).
- **Xcode generator:** after adding sources or frameworks run `cmake build-ios` before
  `xcodebuild`; xcodebuild alone links the old file list.

## iOS

```sh
# device (sign in Xcode, or CODE_SIGNING_ALLOWED=NO to check the build)
~/Qt/6.12.1/ios_device/bin/qt-cmake -S . -B build-ios -G Xcode -DQT_HOST_PATH=$HOME/Qt/6.12.1/macos \
  -DCMAKE_OSX_DEPLOYMENT_TARGET=18.0
xcodebuild -project build-ios/qDonkey.xcodeproj -scheme qdonkey -sdk iphoneos -configuration Release build
```

- On iOS emuleipc's `OpenSSL::Crypto` is an empty stand-in (Qt uses its own TLS backend there).
- `qt_add_ios_ffmpeg_libraries(qdonkey)` embeds the FFmpeg frameworks of the kit for the player.
- packmule: the device library is `aarch64-apple-ios`; the simulator library is fat
  (`aarch64-apple-ios-sim` + `x86_64-apple-ios`). With the Xcode generator the link path follows
  `$(EFFECTIVE_PLATFORM_NAME)`.

Simulator (`scripts/deploy-ios.sh --sim` does all of this, pairs with
`qdonkey://pair?h=127.0.0.1&...`: the simulator shares the Mac's loopback):

```sh
~/Qt/6.12.1/ios_simulator_arm64/bin/qt-cmake -S . -B build-ios-sim -G Xcode \
  -DQT_HOST_PATH=$HOME/Qt/6.12.1/macos -DCMAKE_OSX_SYSROOT=iphonesimulator \
  -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=18.0
xcodebuild -project build-ios-sim/qDonkey.xcodeproj -scheme qdonkey -configuration Release \
  -sdk iphonesimulator -arch arm64 CODE_SIGNING_ALLOWED=NO build
xcrun simctl install booted build-ios-sim/Release-iphonesimulator/qDonkey.app
```

**Trap: one kit per SDK since Qt 6.12.** `ios_device`, `ios_simulator_arm64` and
`ios_simulator_x86_64` replace the single `ios` kit. Qt 6.10 had x86_64-only simulator slices,
and the iOS 27 simulator runs arm64 only, so no simulator run was possible there. The 6.12 kits are
built for iOS 18: a lower deployment target gives "built for newer iOS version" link warnings.

## CI

`.github/workflows/mobile.yml` in this repository: started by hand (Actions > Mobile builds) or by a `v*`
tag, not by every push. It checks out
eMuleQt, qDonkey and packmule (`scripts/packmule.ref` of eMuleQt) in the folders of a local checkout.

| Job | Runner | Artifact |
|---|---|---|
| android | ubuntu-24.04 | `qDonkey-v<version>-android-arm64.apk`, signed |
| ios | macos-26 | `qDonkey-v<version>-ios-unsigned.ipa`: sign it with your own Apple account to install |

- Release: `scripts/publish-release.sh [version] [--dry-run]` sets the version, pins packmule in
  `scripts/packmule.ref`, commits, tags `v<version>` and pushes; the tag starts both builds, then the
  `release` job puts both files + `SHA256SUMS.txt` on a GitHub Release. A tag build uses that pin, a build
  by hand the one of eMuleQt (and makes no release).
- Secret `PACKMULE_TOKEN` (needed): fine-grained token, only the private packmule repository, `Contents: read`.
- Secrets `ANDROID_KEYSTORE` (base64) and `ANDROID_KEYSTORE_PASS` (optional): without them each run has
  its own key, and Android refuses such an APK as an update of an installed one.
- aqtinstall 3.3.0 does not know the split iOS kits of Qt 6.12: a pinned commit of its master is used.
- Exit code 143 without a compiler error = the runner ran out of memory (v0.1.0, Android): `ed3k::Event` in a Qt
  signal took 6 GiB per file. Signals carry `PolledEvent` (`LeafNode.h`), and `ED3K_HPP_EXTERN_EVENTS` keeps the
  event code of `ed3k.hpp` in one file.
- eMuleQt has to be pushed first: the job builds against its `main` (or the ref given).

## Scanner, notifications

- ZXing-C++ v3.1.1 comes through CMake `FetchContent` (network at configure). Offline:
  `-DQDONKEY_WITH_SCANNER=OFF` (the scan page then says it cannot read codes), or
  `-DFETCHCONTENT_SOURCE_DIR_ZXING=<checkout>`.
- Android asks for `CAMERA` when the scanner opens and for `POST_NOTIFICATIONS` (API 33+) on the
  first login; iOS asks for the camera and notifications the same way (Info.plist texts).
- iOS links `UserNotifications`, `Security` (Keychain), `UIKit` (share sheet) and
  `BackgroundTasks` (closed-app check) (`src/platform/Platform_ios.mm`, OBJCXX).

## Tests

`tst_PairLink` and `tst_Live` are desktop only. On a device, connect to a core and check
Transfers, a room and the tunnel by hand: turn Wi-Fi off and on, so the race and the tunnel are
both exercised.

## App icon

The eMule Qt donkey on white, drawn by eMuleQt's `scripts/generate_donkey_icons.py --qdonkey`:
iOS `platform/ios/Assets.xcassets` (one 1024 px image, no alpha), Android an adaptive icon in
`platform/android/res/mipmap-*`.
