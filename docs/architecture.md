# qDonkey: architecture

Phone remote for an eMuleQt core, ed3k first. Qt Quick, Android + iOS (desktop build for development).

Two modes:
- **Remote mode** (built): the phone talks to the user's own core over eMuleQt's IPC.
- **Chat-only mode** (designed, not built): the phone uses ed3k rooms through a public gateway node, no own core. See [gateway-extension.md](gateway-extension.md) and [packmule-prompt.md](packmule-prompt.md).

## Repo layout

Nested repo at `eMuleQt/libs/qDonkey` (origin `ed3k-protocol/qDonkey`). Like packmule, `libs/` is ignored by the main repo.

```
CMakeLists.txt      builds eMuleQt/src/ipc (QDONKEY_EMULEQT_DIR, default ../..) + the app
src/core/           CoreClient (IPC link), CoreProfiles, PairLink, Format (Fmt), Log, QmlInstance
src/models/         RowModel: one list model for all lists (CBOR rows, keyed, in-place updates)
src/controllers/    PollingController base + Status, Transfers, Search, Rooms, Shared
src/stream/         StreamProxy (loopback HTTP), FileOpener (player / viewer / hand-off)
qml/                pages + components
platform/           ios/Info.plist.in, android/AndroidManifest.xml
tests/              tst_PairLink, tst_Live (needs a running core)
```

The controllers are QML singletons (`Core`, `Status`, `Transfers`, `Search`, `Rooms`, `Shared`, `Streams`, `Opener`, `Profiles`) in module `qDonkey`. They are created in `main.cpp` and handed to QML through `QmlInstance<T>::create`.

## Build

```sh
cmake -S . -B build -DCMAKE_PREFIX_PATH=$HOME/Qt/6.10.2/macos   # desktop
cmake --build build
QDONKEY_TEST_CORE=127.0.0.1:4799:<token> QDONKEY_TEST_SHARED=<shared dir> build/tst_Live
```

- Android: `qt-cmake` from `Qt/6.10.2/android_arm64_v8a`, with `ANDROID_SDK_ROOT`, `ANDROID_NDK_ROOT` and `android_openssl` for OpenSSL.
- iOS: `qt-cmake -G Xcode` from `Qt/6.10.2/ios`. OpenSSL for iOS is needed by `emuleipc` (`certFingerprint` only).
  - ToDo: replace that one OpenSSL use with `QCryptographicHash` so mobile builds drop OpenSSL.
- Both kits must be installed with MaintenanceTool. They were missing when this was written.

## Link to the core

- **Transport:** eMuleQt IPC on port 4712 (`src/ipc`). Frames are a 4-byte big-endian length plus a CBOR array `[type, seq, fields...]`.
- **TLS:**
  - The core requires TLS for remote peers. The app always uses TLS unless the core is on loopback and no token is sent.
  - The certificate is self-signed and pinned by its SHA-256. The pin comes from the pair link, or is trusted on first use.
  - On a mismatch the app sends nothing, the token included, and asks the user.
- **Handshake (100):** `[ "1.1", token, "qdonkey", pid, [] ]`.
- **Keepalive and reconnect:**
  - Ping every 15 s; 45 s of silence counts as a dropped link.
  - Reconnect backoff runs 1 s to 30 s.
  - On suspend the app drops the link (iOS and Android kill sockets) and reconnects on resume.
- **Subscribe (200):** `PushGroupTransfers | PushGroupShared`. No Kad, torrent or Usenet row pushes.

### Pairing link

Created by eMuleQt under Options › General › Core › Create Connect Script › **Pair Phone...**, shown as a QR code plus a link:

```
qdonkey://pair?h=<host>&p=<port>&fp=<sha256 hex, lower, no colons>&t=<token>
```

- Each value is percent-encoded on its own.
- `fp` comes from the core (`GetIpcIdentity` 1232).
- `t` is optional: "Include core token" can be unchecked.
- The app opens these links from a paste, from the command line (desktop), or as an OS URL handler (`qdonkey:` scheme on iOS and Android).
- ToDo: a camera QR scanner (ZXing-C++).

## IPC used

| Feature | Requests | Pushes |
|---|---|---|
| Stats, rates | GetStats 180 (rates in KiB/s) | — |
| Prefs | GetPreferences 190, SetPreferences 191 (`maxUpload`, `maxDownload`, `downloadSeeking`) | — |
| eD2K | GetConnection 140, ConnectToServer 141, DisconnectFromServer 142 | PushServerState 420 |
| Kad | GetKadStatus 211, BootstrapKad 212, DisconnectKad 213 | PushKadUpdate 480 |
| ed3k node | GetEd3kStatus 1000, SetEd3kConnected 1205 | PushEd3kStatus 1050 |
| ed3k downloads | GetEd3kDownloads 1140, AddEd3kDownload 1141, AddEd3kDownloadLink 1142, Ed3kDownloadControl 1143 | PushEd3kDownloads 1180 |
| Uploads | GetUploads 120 (polled while shown; ed3k rows carry no rate, so the app computes it from byte deltas) | — |
| ed3k search | StartSearch 150 (type 9 files, 10 live), GetSearchResults 151 (deltas by stamp), StopSearch 152, RemoveSearch 153 | PushSearchResult 430, PushSearchState 432 |
| Rooms | GetEd3kRooms 1120, GetEd3kRoomPosts 1121, CreateEd3kRoom 1122, JoinEd3kRoom 1123, LeaveEd3kRoom 1124, PostEd3kRoom 1125, SetEd3kRoomNick 1126, MuteEd3kRoomMember 1044 | 1160–1164 |
| Shared files | GetSharedFiles 160 (pages of 500) | PushSharedFileUpdate 460, PushSharedFileRemoved 461 |
| **Streaming (new)** | StatStream 1230, ReadStream 1231 | — |
| **Pairing (new)** | GetIpcIdentity 1232 | — |
| Core | Shutdown 215 `[true]` = restart | PushCoreLoading 440 |

The new requests live in eMuleQt `src/daemon/IpcStreamBridge.cpp` and are tested by `tests/tst_IpcStream.cpp`.

## Streaming

- **Stateless reads:**
  - `StatStream [id]` returns `{name, size, complete, seekable}`.
  - `ReadStream [id, offset, maxLen ≤ 1 MiB]` returns `{data, size, availableEnd, complete}`.
  - `id` is 32 hex (an eD2K download or any shared file, ed3k-only shared files included) or 64 hex (an ed3k download root).
- **Downloads in progress:**
  - With `downloadSeeking` on, the core fetches the wanted part first (`playFrom`). It waits up to ~15 s for those bytes, then answers `waiting: true`.
  - With it off, the part file is served as it is on disk, so missing parts come out as zeros.
  - The Core page has the switch.
- **StreamProxy:**
  - A `QTcpServer` on `127.0.0.1:0` serves `http://127.0.0.1:<port>/<secret>/<id>/<name>`.
  - It supports GET and HEAD and answers Range with 206, `Content-Range` and `Accept-Ranges`.
  - It keeps 2 reads of 512 KiB in flight and stops asking for more once 4 MiB sit unsent in the socket.
  - The random secret keeps other apps on the phone from reading the core's files.
- **Opening a file:**
  - Video and audio: `MediaPlayer` (FFmpeg backend on Android, AVFoundation on iOS).
  - Images: `Image`, with pinch zoom.
  - Text (`text/*`, .nfo, .srt, .log, ...): the first 2 MiB, UTF-8 or else Latin-1.
  - Anything else: copied to the cache, then `QDesktopServices::openUrl` (Android FileProvider `qtprovider`).
  - ToDo: an iOS document interaction "Open in" sheet.
- **Why not the web server's preview route (:4711)?** It binds to loopback unless the web UI, REST or MCP is on. Using it would mean a second port and a second credential.

## Reaching the core from outside

| Option | State | Notes |
|---|---|---|
| Same Wi-Fi / LAN | works | set `ipc.listenAddress` (Create Connect Script › Listen on This Address) |
| VPN: Tailscale, WireGuard, ZeroTier | works | installed separately on both devices (see below), core listens on the tailnet IP |
| Port forward / UPnP | manual | TLS + token protect it; ToDo: opt-in UPnP mapping of the IPC port in eMuleQt |
| **ed3k tunnel** | planned | the phone links packmule and dials the core's node ID through relays, hole punching and QUIC NAT-T; ALPN `emuleqt-ipc/1` carries the same IPC bytes. Zero config, same QR pairing (`n=` node ID, `ps=` pair secret), shares code with chat-only mode. Design: [ed3k-tunnel.md](ed3k-tunnel.md); packmule step 2 in [packmule-prompt.md](packmule-prompt.md) |
| Cloudflare Tunnel / ngrok | doc only | third party sees metadata |

**Why not bundle Tailscale?**
- A system VPN on a phone needs NetworkExtension (iOS) or VpnService (Android), with their own entitlements.
- Only one VPN can be active at a time, so it would fight a user's VPN.
- Embedding `libtailscale`/tsnet as a userspace node does work without a system VPN. But it ties the app to a Tailscale or Headscale account, and the core side would need a node too.
- The ed3k tunnel gives the same result with infrastructure eMuleQt already has.

## Core management

**Built:**
- connect / disconnect of ed3k, eD2K and Kad, plus Connect All / Disconnect All
- upload and download limits (sliders, plus "unlimited")
- the download seeking switch
- session totals and core version
- restart core (with a confirm)
- app log
- add ed3k link
- pause all, resume all, clear completed
- per download: open/play, pause/resume, priority, cancel

**Suggested next (ToDo):**
- a turtle / alternative-speed toggle (scheduler preset)
- free disk space on the incoming drive
- notifications for finished downloads
- ed3k credit balance
- port test (224)
- categories
- eD2K downloads as a second list

## Qt Quick in 2026

Qt Quick fits this app.

**Pros:**
- One C++ codebase with eMuleQt: `emuleipc`, CBOR, Log, `.ts` translations.
- packmule links as a staticlib.
- QtMultimedia plays ranged HTTP on both platforms.
- Material and iOS control styles.

**Cons:**
- APK/IPA around 30–40 MB.
- Native glue is needed for QR scanning, share sheets, push and document hand-off.
- **Licence:** a GPL app on Apple's App Store has a known conflict (the VLC case). Qt under LGPL on iOS links statically, which requires offering relinking. This needs a decision (commercial Qt, or dual-licensed app code) before an App Store release; Android and F-Droid are fine.

**Alternatives:**
- **Flutter + flutter_rust_bridge:** best if chat-only becomes the main product, since it binds packmule directly. The CBOR IPC client would be rewritten in Dart.
- **Kotlin Multiplatform + Compose:** the most native feel, but two languages and no C++ reuse.

## Testing

- **eMuleQt:** `tests/tst_IpcStream` (stat, ranged reads, past end, unknown id, identity).
- **qDonkey:**
  - `tst_PairLink` (parsing, encodings).
  - `tst_Live` against a running core: connect, shared paging + filter, proxy 206 Range + whole file byte-exact, text load, room post round trip via push, ed3k downloads, stats + prefs.
- **Scratch core for testing:** a copy of `preferences.yml` with `ipc.port` 4799, other network ports, its own incoming/temp/shared dirs, and webserver, BT, Usenet and Kad off. Start it with `emulecored --config <dir>` and kill it afterwards.
- **Not yet tested:**
  - streaming an unfinished ed3k download with seeking on (it needs a real download)
  - ed3k search results (they need a connected ed3k network)
  - Android and iOS builds (kits missing)
