# qDonkey

[![Mobile builds](https://github.com/ed3k-protocol/qDonkey/actions/workflows/mobile.yml/badge.svg)](https://github.com/ed3k-protocol/qDonkey/actions/workflows/mobile.yml) [![License](https://img.shields.io/badge/license-AGPL--3.0--or--later-blue)](LICENSE) ![Platforms](https://img.shields.io/badge/platform-iOS%20%7C%20Android-blue)

**qDonkey** is the phone app for [eMule Qt](https://github.com/ModderMule/emule-qt): control your own core from anywhere, stream its files, and chat in **ed3k** rooms, with or without a core. Built with **Qt 6** and **C++23** for iOS and Android.

<p align="center">
  <img src="docs/screens/ios.png" alt="qDonkey on iOS: transfers, search and chat" width="800">
</p>
<p align="center">
  <img src="docs/screens/android.png" alt="qDonkey on Android: transfers, search and chat" width="800">
</p>

## Features

- **Pair by QR code**: scan the code of *Options › General › Core › Pair Phone...* in eMule Qt; several cores can be saved
- **No port forwarding**: away from home the app finds your core by its key and reaches it through the ed3k network
- **Transfers**: downloads and uploads of all networks (ed3k, eD2K, BitTorrent, Usenet, file hosters) in one list; pause, resume, priority, categories
- **Add downloads**: magnet, eD2K and ed3k links and `.torrent`, `.dlc` or `.nzb` files, with the + button or opened from the browser and other apps
- **Search**: all networks at once, equal results merged, with type filter and sorting
- **Streaming**: play videos and music from your core, also while they download; pictures, text files and archive contents open in the app
- **Chat**: public and private ed3k rooms with pictures and files, room search, invites, and messages to friends
- **Chat Only**: join rooms without an own core
- **Core control**: networks, speed limits, turtle mode, port test, web UI
- **Notifications**: finished downloads and new messages
- **Native look**: iOS and Android styles, light and dark, 13 languages

## Install

Builds are on the [Releases](https://github.com/ed3k-protocol/qDonkey/releases) page:

- **Android** 9+ (arm64): open the `.apk` on the phone
- **iOS** 18+: the `.ipa` is unsigned, sign it with your own Apple account (Xcode or a sideloading tool)

## Building

qDonkey uses sources of eMule Qt and is built inside its tree:

```bash
git clone https://github.com/ModderMule/emule-qt.git
git clone https://github.com/ed3k-protocol/qDonkey.git emule-qt/libs/qDonkey
cd emule-qt/libs/qDonkey
```

**Requirements:** Qt 6.12 with Qt Multimedia and Qt Shader Tools, CMake 3.21+, Ninja, a C++23 compiler.

The ed3k node in the app (remote access through ed3k, Chat Only) is the Rust library packmule in `libs/packmule`, which is not public yet. Without it these two are left out; the rest works over a direct link to the core.

### iOS (on macOS, Xcode 26+)

```bash
scripts/deploy-ios.sh          # build, install and start on the iPhone attached by USB
scripts/deploy-ios.sh --sim    # in the simulator
```

### Android (on macOS)

Needs the Android SDK 36, NDK r30, a JDK and [android_openssl](https://github.com/KDAB/android_openssl) in the SDK folder.

```bash
scripts/deploy-android.sh          # build, install and start on the phone attached by USB
scripts/deploy-android.sh --sim    # in the emulator
```

On Linux, follow the steps of the [CI workflow](.github/workflows/mobile.yml).

### Desktop: macOS, Linux, Windows (for development)

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=<Qt>/6.12.1/<kit>
cmake --build build
```

`<kit>` is `macos`, `gcc_64` or `msvc2022_64` (on Windows in a Visual Studio developer prompt). Only macOS is tested regularly.

Tool versions, signing and traps: [docs/mobile-builds.md](docs/mobile-builds.md). How it works: [docs/architecture.md](docs/architecture.md).

## License

AGPL-3.0-or-later, see [LICENSE](LICENSE).

---

[emule-qt.org](https://emule-qt.org/) · [ed3k spec](https://github.com/ed3k-protocol/ed3k-spec)
