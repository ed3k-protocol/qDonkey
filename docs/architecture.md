# qDonkey: architecture

Phone remote for an eMuleQt core, ed3k first. Qt Quick, Android + iOS (desktop build for development).

Two modes:
- **Remote mode** (built): the phone talks to the user's own core over eMuleQt's IPC.
- **Chat-only mode** (built): the phone uses ed3k rooms through a public room gateway node (bit 22 `GATEWAY`), no own core. See [gateway-extension.md](gateway-extension.md).

## Repo layout

Nested repo at `eMuleQt/libs/qDonkey` (origin `ed3k-protocol/qDonkey`). Like packmule, `libs/` is ignored by the main repo.

```
CMakeLists.txt      builds eMuleQt/src/ipc (QDONKEY_EMULEQT_DIR, default ../..) + the app
src/app/            AppSettings (Settings), FinishWatch (finish told once), FinishCheck (closed-app look), ChatNotices, PictureProvider
src/core/           CoreClient (IPC link), CoreProfiles, PairLink, Format (Fmt), Log, QmlInstance
src/models/         RowModel: one list model for all lists (CBOR rows, keyed, in-place updates)
src/controllers/    PollingController base + Status, Transfers, Search, Friends, Rooms, RoomMedia, Shared, Archive
src/stream/         StreamProxy (loopback HTTP), FileOpener (player / viewer / hand-off), Picture (decoding)
src/scan/           QrScanner (camera frames → ZXing-C++)
src/platform/       power saver, notifications, check scheduling, secrets, open-in, screen on (Display), picture decoder (JNI + Java, iOS .mm)
src/tunnel/         LeafNode, TunnelLink (ed3k tunnel)
src/chat/           ChatController (chat-only mode: rooms at a room gateway), RoomFinder + LeafRoomFinder (room search)
qml/                pages + components
styles/             Cupertino (iOS), MaterialYou (Android): see "Look of each phone"
resources/icons/    Material Symbols (SVG), for what is not an SF Symbol
platform/           ios/Info.plist.in, macos/Info.plist.in, android/ (manifest, src/ Java: CheckJob, CheckService, SecretBox)
tests/              tst_PairLink, tst_Friends, tst_Scanner, tst_FinishWatch, tst_Pictures, tst_ChatOnly (in-process gateway), tst_Live (needs a running core)
```

The controllers are QML singletons (`Core`, `Status`, `Transfers`, `Search`, `Friends`, `Rooms`, `RoomMedia`, `Shared`, `Archive`, `Streams`, `Opener`, `Profiles`, `Settings`, `Chat`) in module `qDonkey`. They are created in `main.cpp` and handed to QML through `QmlInstance<T>::create`.

## Build

```sh
cmake -S . -B build -DCMAKE_PREFIX_PATH=$HOME/Qt/6.10.2/macos   # desktop
cmake --build build
QDONKEY_TEST_CORE=127.0.0.1:4799:<token> QDONKEY_TEST_SHARED=<shared dir> build/tst_Live
```

- Android: `qt-cmake` from `Qt/6.10.2/android_arm64_v8a`, with `ANDROID_SDK_ROOT`, `ANDROID_NDK_ROOT` and `android_openssl` for OpenSSL.
- iOS: `qt-cmake -G Xcode` from `Qt/6.10.2/ios`. No OpenSSL: `emuleipc` pins with `QCryptographicHash` and links Qt only.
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
  - In the background the link is held quiet for a minute, then dropped: [app-management.md](app-management.md) "Held link".
- **Subscribe (200):** `PushGroupTransfers | PushGroupShared`. No Kad, torrent or Usenet row pushes.

### Pairing link

Created by eMuleQt under Options › General › Core › **Pair Phone...**, shown as a QR code plus a link. It holds no address: the core is found in Kad by its key ([ed3k-tunnel.md](ed3k-tunnel.md), *Pairing*):

```
qdonkey://pair?n=<node id>&ps=<pair secret>&f=<open friend link>&s=<Kad seeds>&l=<LAN shortcut>&t=<token>[&i=<room identity codes, commas>]
qdonkey://pair?h=<host>&p=<port>&fp=<sha256 hex, lower, no colons>&t=<token>     (with an address: older desktops)
```

- Each value is percent-encoded on its own.
- All of it comes from the core (`GetIpcIdentity` 1232 with `pair`), the token from the GUI.
- The app opens these links from the camera (QR scanner, [app-management.md](app-management.md)), a picked screenshot of the code, a paste, the command line (desktop), or as an OS URL handler (`qdonkey:` scheme on iOS and Android).

## IPC used

| Feature | Requests | Pushes |
|---|---|---|
| Stats, rates | GetStats 180 (rates in KiB/s) | — |
| Prefs | GetPreferences 190, SetPreferences 191 (`maxUpload`, `maxDownload`, `downloadSeeking`, `altSpeed`, `altSpeedUp`, `altSpeedDown`) | — |
| Port test | TestPorts 224 | — |
| eD2K downloads | GetDownloads 110 slim (polled while shown), PauseDownload 112, ResumeDownload 113, CancelDownload 114, SetDownloadPriority 115, ClearCompleted 116, SetDownloadCategory 248 | PushNotifierEvent 413 (finished, disk full) |
| Categories | GetCategories 268 | PushCategoriesChanged 540 |
| eD2K | GetConnection 140, ConnectToServer 141, DisconnectFromServer 142 | PushServerState 420 |
| Kad | GetKadStatus 211, BootstrapKad 212, DisconnectKad 213 | PushKadUpdate 480 |
| ed3k node | GetEd3kStatus 1000, SetEd3kConnected 1205 | PushEd3kStatus 1050 |
| ed3k downloads | GetEd3kDownloads 1140, AddEd3kDownload 1141, AddEd3kDownloadLink 1142, Ed3kDownloadControl 1143 | PushEd3kDownloads 1180 |
| Uploads | GetUploads 120 (polled while shown; ed3k rows carry no rate, so the app computes it from byte deltas) | — |
| Search | StartSearch 150 (type 12 all networks, 9 ed3k, 10 live), GetSearchResults 151 (deltas by stamp, `more`: ask again), StopSearch 152, RemoveSearch 153; downloads by network: AddEd3kDownload 1141 (with the MD4), DownloadSearchFile 155, DownloadMetaResult 751, AddMagnet 802, FetchMetaFile 750 + AddTorrentFile 801 | PushSearchResult 430, PushSearchState 432 |
| Rooms | GetEd3kRooms 1120, GetEd3kRoomPosts 1121, CreateEd3kRoom 1122, JoinEd3kRoom 1123, LeaveEd3kRoom 1124, PostEd3kRoom 1125, SetEd3kRoomNick 1126, MuteEd3kRoomMember 1044 | 1160–1164 |
| Friends and one-to-one chat | GetEd3kFriends 1001, AddEd3kFriend 1002, RemoveEd3kFriend 1003, AnswerEd3kFriendRequest 1004, GetEd3kMyFriendLink 1005, SendEd3kChat 1006, EndEd3kChat 1007, GetEd3kChatLog 1009 | 1051, 1053–1056, 1058 |
| Room media | SetEd3kRoomLimits 1250, PostEd3kRoomMedia 1251, GetEd3kRoomMedia 1252, FetchEd3kRoomMedia 1253; download lists to the core: AddNzb 724, AddTorrentFile 801, OpenHosterContainer 1109 | PushEd3kRoomMedia 1166 |
| Shared files | GetSharedFiles 160 with a query (filter, type, offset: the core sorts and sends 100 slim rows at a time, more on scrolling) | PushSharedFileUpdate 460, PushSharedFileRemoved 461 |
| Archive contents | GetArchiveListing 1236 (scan on: the core reads it) | - (asked every 3 s while its table of contents is fetched) |
| **Streaming (new)** | StatStream 1230, ReadStream 1231 | — |
| **Pairing (new)** | GetIpcIdentity 1232 | — |
| Core | Shutdown 215 `[true]` = restart | PushCoreLoading 440 |
| Web UI button | GetWebAccess 1273 | — |

The new requests live in eMuleQt `src/daemon/IpcStreamBridge.cpp` and are tested by `tests/tst_IpcStream.cpp`.

## Minimum core version

`CoreClient::kMinCoreVersion`: a core that names an older eMule Qt version at login (or none) is refused
with a message naming both versions (`State::CoreTooOld`), nothing is retried until the app returns to the
front or the user connects again. **Bump it** to the eMule Qt release that a new feature needs.

## Web UI button

Core page, own core only (`WebUiController`). Opens the web interface in the phone's browser: a web view
would add its library to the app.

- `GetWebAccess` answers port, http/https, the core's addresses and a **one-time sign-in** (2 min).
  The password itself cannot be sent: the core keeps only its hash.
- Reachability: `GET /ui/hello` to all addresses at once, 5 s with the IPC answer. The core proves
  itself with an HMAC under the sign-in's secret, because a home address may be somebody else's
  computer in the network the phone is in now. The first that proves itself opens.
- None: the dialog names the TCP port to open, or says that the web interface is off, or listens on
  its own computer only.
- Test: `tst_WebUi`; core side `tst_WebServer webUi_ticketSignsInOnce`.

## Streaming

- **Stateless reads:**
  - `StatStream [id]` returns `{name, size, complete, seekable}`.
  - `ReadStream [id, offset, maxLen ≤ 1 MiB, player?]` returns `{data, size, availableEnd, complete}`.
  - `id` is 32 hex (an eD2K download or any shared file, ed3k-only shared files included) or 64 hex (an ed3k download root).
- **Downloads in progress:**
  - With `downloadSeeking` on, the core fetches the wanted part first (`playFrom`). It waits up to ~15 s for those bytes, then answers `waiting: true`.
  - With it off, the part file is served as it is on disk, so missing parts come out as zeros.
  - The Core page has the switch.
  - `player` (number of the proxy's connection, rising) marks a media player's read:
    - the newest connection's bytes are fetched first, one left behind by a seek no longer steers;
    - while no source sends (3 s) missing parts are passed as in the desktop preview (core pref `previewSkipsGaps`):
      the picture stands still for the length of the part, then goes on. Jumping over the gap is possible, but the place
      would be approximate and not where the user wanted the download to continue. Copies, text and pictures never get such filler.
  - A source sends, or the pref is off: the read waits. FFmpeg takes a seek only between two reads, so `PlayerPage.seek`
    first calls `Streams.dropWaiting()`; when that closed a connection held up for 1 s, the player is opened again at the new place.
- **StreamProxy:**
  - A `QTcpServer` on `127.0.0.1:0` serves `http://127.0.0.1:<port>/<secret>/<id>/<name>`.
  - It supports GET and HEAD and answers Range with 206, `Content-Range` and `Accept-Ranges`.
  - It keeps 2 reads of 512 KiB in flight and stops asking for more once 4 MiB sit unsent in the socket.
  - The random secret keeps other apps on the phone from reading the core's files.
- **Opening a file:**
  - Video and audio: `MediaPlayer` (FFmpeg backend on Android and iOS).
    iOS takes the proxy's listening socket while the app is suspended: it listens again, on the
    same port, when the app is back.
    A video left alone 3.5 s takes the whole screen, a tap brings the controls back. A spinner shows while the
    clock stands still. The screen stays on while it plays.
  - Images: read as a whole over IPC (at most 200 MB), decoded by their bytes, not their name (`decodePicture`):
    ImageIO on iOS and macOS, ImageDecoder on Android, then Qt (SVG, ICO...). At most 4096 px a side; pinch zoom.
    HEIC, WebP, TIFF, AVIF, JPEG 2000 and PSD as the system knows them.
  - Text (`text/*`, .nfo, .srt, .log, ...): the first 2 MiB, UTF-8 or else Latin-1.
  - Anything else: copied to the cache, then `platform::openFile`: Android `QDesktopServices::openUrl` (FileProvider `qtprovider`), iOS the share sheet (Open in, Save to Files).
  - Long press on a shared file or an upload (`FileMenu.qml`): play / view, contents, link; a whole file also to the share
    sheet (`platform::shareFile`: iOS activity sheet, Android `Share.java` chooser) and, Android, to its default app.
    Copies stay a day in the cache; none is started without room for it.
  - Finished torrent, Usenet and hoster jobs ("Show all downloads"): the row says `readable`, its `root` streams, and
    `StatStream` names the file (the job's largest).
- **Why not the web server's preview route (:4711)?** It binds to loopback unless the web UI, REST or MCP is on. Using it would mean a second port and a second credential.

## Reaching the core from outside

| Option | State | Notes |
|---|---|---|
| Same Wi-Fi / LAN | works | set `ipc.listenAddress` (Create Connect Script › Listen on This Address) |
| VPN: Tailscale, WireGuard, ZeroTier | works | installed separately on both devices (see below), core listens on the tailnet IP |
| Port forward / UPnP | manual or opt-in | TLS + token protect it; core pref `ipcUPnP` (app: Core › Open the app port on the router) maps the IPC port when port mapping is on and IPC listens beyond loopback ([app-management.md](app-management.md)) |
| **ed3k tunnel** | built | the phone links packmule and dials the core's node ID through relays, hole punching and QUIC NAT-T; ALPN `emuleqt-ipc/1` carries the same IPC bytes. Zero config, same QR pairing (`n=` node ID, `ps=` pair secret), shares code with chat-only mode. Design: [ed3k-tunnel.md](ed3k-tunnel.md); packmule step 2 in [packmule-prompt.md](packmule-prompt.md) |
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
- per download: open/play, pause/resume, priority, category, cancel
- turtle mode (core prefs `altSpeed*`), free space, ed3k credit balance, port test
- one download list, on request with the other networks; category and type filters
- lists tell "loading" from "empty": `RowModel::loaded` is set once the core answered every part of a list, and cleared when the link drops (`ListLoading.qml`, then `EmptyState.qml`). A core whose replies say `starting` (node waits for the core to load, or the temp dirs are still read) keeps them loading; `PushEd3kStatus` asks rooms and friends again
- search of all networks; "Merge networks": one file on several networks is one row, by the desktop's rule (`core/utils/SearchMerge`). Never chosen while the core hides: ed3k only
- finish notifications, battery saving, QR scanner, room media: [app-management.md](app-management.md)

## Look of each phone

One set of pages, two looks, fixed per OS at compile time (`Q_OS_IOS` / `Q_OS_ANDROID`: `src/platform/PhoneStyle.h`
picks the style, `main.cpp` imports its plugin). A phone build holds only its own style; a desktop build holds both:
`QDONKEY_LOOK=ios|android` (default android).

- `styles/Cupertino` (iOS 26, on Qt's iOS style): capsule buttons, round glass tool buttons, segmented tabs, inset
  cards, sheets with a grabber, alerts. Colours in `Ios.qml`.
- `styles/MaterialYou` (Material 3, on Qt's Material style): tonal / filled buttons, app bar on the page's surface,
  primary tabs, M3 switches and dialogs. Colour roles in `You.qml`.
- `qml/Theme.qml`: what the pages themselves need (colours, `Theme.ios`, `Theme.icon(name)`). No fixed colours in pages.
- Bottom bar: `FloatingBar.qml` (iOS: a floating blurred capsule, search as a round button next to it),
  `NavigationBar.qml` (Android). Labels shrink before they are cut off; unread messages are a badge. Both bars and the
  status strip hide on a page opened on top of a tab. Lists under the floating bar keep `Theme.barSpace` free.
- Saved cores (`CoreRow.qml` on the connect page): tap connects; hold, or swipe left or right, for Rename / Forget.
- Importing a room identity (`ed3k:member`) also takes its nick, for the room and as the chosen nick (first one of several);
  one already held is offered again when a nick differs. Chat Only alone needs it: a core posts under its own member keys.
- Unread posts of rooms (`core/RoomReads`): what was read is kept on the phone by room and post id, the same at every core
  and at a chat-only gateway. On login each room's posts since the mark are asked for (`GetEd3kRoomPosts` `since`) and
  counted; a room new to the phone starts read. Only a room on screen is read (`reading`).
- Posts of rooms (`core/RoomHistory`): kept on the phone by room and post id, one history for every core and the chat-only
  gateway, over app restarts. A chat shows them at once and loads what is new below them. Nothing is dropped because a core
  lacks it; a ban, leaving the room, or the room's own history window (room.md §4.3, 24 h to 30 days) drops posts. Files
  `rooms/<room>.dat` and each core's room list, sealed with a key from the secret store; builds without packmule keep them in
  memory only. A room on screen stays open when the app changes from the gateway to a core that lists it (`carriedRoom`).
  The name shows in the status strip too; empty = the default name.
- Icons: `image://icons/<name>` (`IconProvider`): SF Symbols on iOS, else Material Symbols from `resources/icons`
  (Apache 2.0). New icon: a line in `kIcons` + the SVG.

Traps: a QML property named `onSomething` is taken for a signal handler and stays black, hence `surfaceText`, not
`onSurface`. Qt's `IconLabel` takes an icon at its image's size, ours are drawn at 3x: tool buttons use `SymbolLabel`.
Text in a dialog gets its width from the page, not from the dialog (binding loop).
Both windows are edge to edge: what must stay clear of the system's bars uses `SafeArea`. Android's keyboard lies over such
a window, so `Main.qml` pads it by the keyboard's height; iOS moves the window itself.
Reopened with the keyboard up, iOS could leave a chat shifted off the screen: `ChatKeyboard.qml` (tap or scroll on the
messages) closes the keyboard and `platform::hideKeyboard()` takes back a shift that stayed.
Find in a chat: `FindBar.qml` (the ⋮ menu, or Ctrl/Cmd+F with a keyboard) over `RowModel::keysWithText`, in the three chat
pages. Starts at the newest match, Return goes to older ones. `FoundText.qml` draws marked text as rich text of its own
(`Fmt.marked` escapes it); never switch a plain label's `textFormat`, that reads a peer's text as markup for a moment.

## Qt Quick in 2026

Qt Quick fits this app.

**Pros:**
- One C++ codebase with eMuleQt: `emuleipc`, CBOR, Log, `.ts` translations.
- packmule links as a staticlib.
- QtMultimedia plays ranged HTTP on both platforms.
- Material and iOS control styles.

**Cons:**
- APK/IPA around 30–40 MB.
- Native glue is needed for share sheets, push and document hand-off (QR scanning: ZXing-C++ on
  QtMultimedia frames; notifications and the power saver: `src/platform`).
- **Licence:** qDonkey is AGPL-3.0-or-later, like packmule. A (A)GPL app on Apple's App Store has a known conflict (the VLC case). Qt under LGPL on iOS links statically, which requires offering relinking. This needs a decision (commercial Qt, or dual-licensed app code) before an App Store release; Android and F-Droid are fine.

**Alternatives:**
- **Flutter + flutter_rust_bridge:** best if chat-only becomes the main product, since it binds packmule directly. The CBOR IPC client would be rewritten in Dart.
- **Kotlin Multiplatform + Compose:** the most native feel, but two languages and no C++ reuse.

## Testing

- **eMuleQt:** `tests/tst_IpcStream` (stat, ranged reads, past end, unknown id, missing parts, identity).
- `tests/tst_StreamProxy`: a connection held up at a missing part is closed for a seek.
- **qDonkey:**
  - `tst_PairLink` (parsing, encodings).
  - `tst_Scanner`: QR codes as eMuleQt draws them.
  - `tst_Live` against a running core: connect, shared paging + filter, proxy 206 Range + whole file byte-exact, text load, room post round trip via push, ed3k downloads, stats + prefs, turtle round trip, categories + eD2K list, port test refusal, room picture round trip.
- **Scratch core for testing:** a copy of `preferences.yml` with `ipc.port` 4799, other network ports, its own incoming/temp/shared dirs, and webserver, BT, Usenet and Kad off. Start it with `emulecored --config <dir>` and kill it afterwards.
- **Not yet tested:**
  - streaming an unfinished ed3k download with seeking on (it needs a real download)
  - ed3k search results (they need a connected ed3k network)
  - iOS on a device (the Qt 6.10.2 kit cannot run on the iOS 27 simulator: [mobile-builds.md](mobile-builds.md)); Android runs on the emulator
  - the camera scanner on a real camera (the decoder is tested with drawn codes)
