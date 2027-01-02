# App management: core extras, notifications, battery, QR scanner, room media

Built 2026-11-19, chat notifications 2026-12-26, extended 2026-11-20 (turtle limits in force, closed-app notifications, slim eD2K
rows, IPC UPnP, room notices, secret store). What the Core and Transfers pages offer beyond the
tray, and how the app keeps its own cost on the phone low.

## Core page

| Item | How |
|---|---|
| **Turtle mode** | core prefs `altSpeed`, `altSpeedUp`, `altSpeedDown` (KiB/s, 0 = unlimited; defaults 10 / 50). While on, `Preferences::maxUpload()` / `maxDownload()` return the turtle pair over the scheduler and the stored limits; the stored pair is not touched, so off restores it. The UL:DL ratio rule holds the turtle pair too. Saved in `bandwidth:`. Any GUI sees it through Get/SetPreferences; the app re-reads prefs every 15th status poll. While on, the page's sliders show and set the turtle pair (title "Speed Limits (Turtle Mode)"), the line below names the normal pair waiting. |
| Limits in force | GetPreferences `inForceUpload` / `inForceDownload` (read-only): `maxUpload()` / `maxDownload()`, so turtle, schedule and ratio rule applied. The page shows "In force now" when they differ from the pair on the sliders. |
| **IPC port mapping** | core pref `ipcUPnP` (YAML `ipc: upnp`, default off, read-only for REST): `CoreSession::buildPortMapRequests` maps the IPC port (purpose `Ipc`) when port mapping is on and `ipc.listenAddress` is not loopback. GetPreferences also gives `ipcListenAddress` read-only, so the switch under Core says why nothing is opened. TLS and the token guard the port. |
| Free space | GetStats `saveFolderSpace.incoming` (`free`, `path`), shown under Session; red under 2 GiB |
| ed3k credits | GetEd3kStatus `credit` (`configured`, `balance` µ, `overdrawn`): "12.345678 credits" as on the desktop |
| Port test | TestPorts 224 `[network]` (1 BitTorrent, 2 ed3k, 3 eD2K), up to ~20 s; result per address and port, or why it could not run (network off: 4001/4002/4008) |
| App group | Battery saving (Off / On / Like the phone), finish notifications, room pictures by themselves |

The desktop GUI has no turtle switch yet: its limit fields show the stored pair while the turtle
is on. ToDo: a turtle toggle in the desktop tray menu and speed limit widget.

## Transfers page

- Two lists: **Downloads**, one list by name as the desktop's Transfers: ed3k (GetEd3kDownloads
  1140, push 1180) and eD2K (GetDownloads 110, polled); **Uploads** (GetUploads 120). A row's
  `id` tells its network: 64 hex ed3k root, 32 hex eD2K hash, `<network>|<job>` another one.
- **Show all downloads** (kept in the app, default off; shown while BitTorrent, Usenet or hosters
  are on and not in single transfer mode, as on the desktop): GetEd3kDownloads `[0, true]` adds
  torrent, Usenet and hoster jobs. Pause, resume, cancel through Ed3kDownloadControl 1143, no
  streaming. The push carries ed3k rows only: the jobs last seen stay until the next poll. Clear
  Completed Downloads (menu, and under the list while there is something to clear) takes finished eD2K, ed3k and
  Usenet rows off; files stay. Torrents and hoster rows stay, as on the desktop.
- **+ (Add Download):** a pasted or scanned link, or several: `ed3k:file` (1142), `ed2k://` (155), magnet
  (802; one with an eD2K hash goes to eD2K), or a `.torrent`, `.dlc` or `.nzb` file. `DownloadAdder` picks the
  request, also for files in room posts. A DLC goes as OpenHosterContainer with `add`: the core adds the
  links and answers then; a core that does not know `add` is told apart by its answer. Adding a job of another network turns
  "Show all downloads" on. Room, friend and member links open as if they came from another app.
- **From other apps:** `ed3k:`, `ed2k:` and `magnet:` links, and `.torrent`, `.dlc`, `.nzb` files, end in
  `CoreClient::openUrl` → `externalLink` / `externalFile` → the same `addLink` / `addFile`. Without a core (the link just
  started the app) they wait in memory for the next session; a wrong link or file is told at once.
  - `QUrl` refuses `ed2k://|file|...`, encoded or not, and Qt then drops the link. It travels wrapped as
    `qdonkey://add?link=<encoded>`: by `LinkActivity.java` on Android, by `QDonkeyLinks` on iOS (in front of Qt's scene
    delegate, `Platform_ios.mm`).
  - Android: `LinkActivity` also takes magnets and files and passes them to the one Qt activity. Files are matched by type;
    `.dlc` has none, so qDonkey is offered for every `application/octet-stream` file and says so when it is no download list.
  - iOS: the types are in `Info.plist.in`; the file arrives as a copy in `Documents/Inbox`, deleted once read.
- **Files:** `FileTypes::viewer` picks player, picture view, text view (UTF-8, UTF-16 by its mark, else
  Latin-1; first 2 MiB) or `UnsupportedPage`: "Open in Another App" copies the file to the cache and
  hands it over (iOS share sheet, Android openUrl). A file the player or picture view fails on gets
  the same button.
- **Upload details:** a tap on an upload opens a short Client Details (`UploadDetailsController`): the
  row's own fields at once, then GetClientDetails 252 every 2 s (eD2K, ed3k; BitTorrent peers have none).
- **Network icons** (Search, Transfers): `NetworkIcons.qml`, the desktop's icons from `resources/nets`:
  blue globe eD2K and its Kad (shown once), red globe ed3k.
  Transfers show every network that has the file (2026-12-26): the core's `aliases` of an ed3k root,
  `ed3kJoined` + `ed3kNets` of eD2K files, torrents and other jobs. Same on the desktop.
- **Room loading:** a room without its info (row `loading`, `RoomFinder::fillRoom`) shows the name from
  the link or the built-in list, a spinner and "Loading room data...".
- **Reopened room:** the posts of the last look show at once (`RoomsController::keepPosts`, newest 200 a
  room, memory only: posts of private rooms are not written to the phone), a loading line below them until
  the core answered. The same after a reconnect.
  `loadPosts`: first those since the newest shown one (or 6 h), then all, once per login however many ask;
  sorted by `postOrder` (arrival; one that came late by `sent`, which lies up to 5 min behind). `CoreClient::probe` waits on while data comes in: the
  ping's answer queues behind a long list.
- **Sending:** a room post stays in `RoomOutbox` (memory only) until the core took it. After a dropped link it goes
  out again, unless the room shows it already. "Sending message..." below the chat after 0.3 s (`SendingLine.qml`,
  friends too); a refused one puts its text back. No answer in 4 s: the link is checked.
  Chat-only: packmule keeps the signed post until the gateway answered (`GwPosted`, `GwRefused`), also in
  `chat-rooms.dat`, and sends the same item again at each connect (`gwUnsent` drives the line). It can be written while
  the gateway is away. Refused: out of the room again, its text back. No answer in 4 s: a new socket when nothing came in, else
  the exchange anew. The kept posts of a room show at its hold, before the gateway answers.
- **Nick per room:** long press on a room not joined yet (Rooms to join, room search) > Join with Name...; on a joined
  room > Change Nick..., also in the room's own menu (`NickDialog.qml`). Desktop: right click in "Find rooms (ed3k)" and
  "Rooms (ed3k)" > Join with name...; Change nick... there, on the room's tab and on the own name in the member list.
- **Smileys:** eMuleQt `src/core/utils/SmileyCodes` holds the codes and where they count, for both apps. The desktop
  draws its icons, the phone the nearest emoji (`Fmt.smiled`). The text is sent and kept as typed.
- **Same view after a restart:** the system ends the app in the background; tab and open chat are saved
  (`AppSettings::saveView`, `view/*`) and shown again; the chat once the same core is connected.
- **Search order** (2026-12-26): by sources, most first; size, name, order found, either way
  (`SearchController::sortRows`), kept. A merged row counts the sources of all its networks. `RowModel::setRows`
  moves the fewest rows, so a list that reorders while results come stays cheap; at the top it stays at the top.
- **Type filter** (Transfers, Search, Shared): `FileTypes`, the desktop search's types by the
  core's own table (`core/utils/FileTypeNames`), video and audio first.
- eD2K rows are mapped to the ed3k row shape (`PartFileStatus` → 0 downloading, 1 paused,
  2 verifying, 3 complete, 4 failed). Actions: PauseDownload 112, ResumeDownload 113,
  CancelDownload 114 (a complete row: ClearCompleted 116, the file stays shared),
  SetDownloadPriority 115, SetDownloadCategory 248. Play / open streams by the 32-hex hash
  (StatStream handles both kinds).
- **Categories:** GetCategories 268, reloaded on PushCategoriesChanged 540. A filter box shows up
  when there is more than category 0; a row's sheet moves it to another category (ed3k: action 4).
  A link added while a category is filtered goes into it. Pause All / Resume All / Clear
  Completed act on the list on screen, within the filter.
- **Slim eD2K rows:** GetDownloads `[slim: true]` gives only the fields a list shows (hash, name,
  sizes, rate, sources, status, priority, category, error...), no part maps, gaps or sources. The
  app asks slim always, whenever the page is active, and
  the background and closed-app checks read it too.

## Finish notifications

- **FinishWatch** (`src/app/FinishWatch`): per core (`host:port`) and list (`ed3k`, `ed2k`) the
  downloads not finished at the last look, in QSettings `finish/<core>/<list>`. A row complete
  now that was open then is news, once: the app and the closed-app check share the store, so
  whoever looks first tells it. The first look of a core tells nothing; a loading core (or an
  ed3k node still starting) is no look.
- **ed3k:** the list (pushes or polls). Off the Transfers page both lists are fetched every 60 s
  (pushes may be off, see battery saving).
- **eD2K:** PushNotifierEvent 413 `DownloadFinished` (ungrouped: always sent); the slim list then
  updates the watch silently. `OutOfDiskSpace` is told the same way. In the closed-app check the
  eD2K list tells too (no pushes there).
- Notification ids are the name's hash, so one finish told by two processes replaces itself.
- In front: a toast. Not in front: a system notification (`src/platform`): Android
  `NotificationManager` through JNI (channel "Downloads", POST_NOTIFICATIONS asked on the first
  login, API 33+), iOS `UNUserNotificationCenter`; desktop logs only.
- **In the background** the link is held (below); eD2K finishes are still told by push. Android
  without battery saving holds it 10 min and looks at both lists every 60 s after the first
  minute, for ed3k finishes. Later the closed-app check or the next login tells.
- **While the app is closed** (`src/app/FinishCheck`, setting "Also while the app is closed",
  default on; off with notifications off or battery saving On, skipped at run time while the
  phone saves power):
  - **Android:** `CheckJob` (JobScheduler, periodic 30 min, any network, persisted over reboots;
    skipped while the app is visible) binds `CheckService`, a Qt service. Both run in process
    `:check`; Qt starts `main()` there with `-check` → `FinishCheck::runCheckProcess`: a
    `QAndroidService` (Qt's service `onCreate` waits for one; a plain QCoreApplication hangs
    it), the last core over the direct link or the ed3k tunnel, both lists once, notifications,
    `CheckJob.done()` → unbind → Qt ends the process. Test: `adb shell cmd jobscheduler run -f
    org.emuleqt.qdonkey 4712` (a `force-stop` also cancels the job; start the app once).
  - **iOS:** background app refresh `org.emule-qt.qdonkey.check` (Info.plist
    `BGTaskSchedulerPermittedIdentifiers`, `UIBackgroundModes fetch`), registered before launch
    ends (`Platform_ios.mm`), asked again when the app goes to the background. iOS starts the app
    in the background; `FinishCheck::run` holds the link up for about 25 s
    (`CoreClient::holdForCheck`) and the app's usual notifications fire. iOS picks the time
    (often hours).
  - Desktop: `qDonkey -check` runs one look by hand.
- The same check tells friends' new messages (below). It runs while either switch is on.
- ToDo: push while closed without polling (needs the gateway or OS push, see
  [gateway-extension.md](gateway-extension.md);
  plan: [push-notifications-plan.md](push-notifications-plan.md)).

## Chat notifications

`src/app/ChatNotices`, while the app is not in front (`AppFront`): friends' messages and requests, posts of the
core's rooms, posts in chat-only mode. In front the pages and toasts tell.

- Settings `app/notifyMessages`, `app/notifyText` (both default on). Without the text: "New message", no name.
- Not told: own messages (rooms: by any own member key the phone has seen, `OwnKeys`: every core's and chat-only mode's), edits, muted members, room history (older posts that arrive on a join).
- A chat's link is its notification id: `qdonkey://chat/<friend|room|gwroom|requests>/<id>`. iOS groups by it
  (`threadIdentifier`), Android shows the last message per chat (channel "Messages", high importance). A tap opens
  the chat, after the login if needed (`Core.chatRequested`). Read = its notifications go.
- An open chat counts as read only while the app is in front.
- Closed-app check: `FriendsController::checkOnce` reads the core's chat log; what was told is kept in
  `friends/<core>/told`, so nothing is told twice. Rooms are not checked.
- Real push: [push-notifications-plan.md](push-notifications-plan.md).

## Finding rooms

`RoomFinder` (Rooms page and chat-only mode, "Search"): built-in rooms, then listed rooms from Kad (room.md §5.1).

- **Built-in rooms** come from one list, eMuleQt `src/core/utils/OfficialRooms.h`: core and app compile it in.
  They show without any search, also under an empty room list.
- **Remote mode** (`CoreRoomFinder`): the core searches; "Ask Friends for Their Rooms" too.
- **Chat-only mode** (`LeafRoomFinder`): the phone's own node searches Kad for `.ed3kroom` files and reads them.
  It enters Kad through the gateways and the shipped `nodes.ed3knod`. No friends there.

## Held link: a short look elsewhere

App in the background or phone locked (`CoreClient::hold`): the link stays up but quiet, so
coming back needs no new login. Subscribe mask 0 (no row pushes), no pings, no page polls.

- **How long** (`AppSettings::backgroundGraceMs`): 60 s, then it is dropped with the leaf.
  Android without battery saving: 10 min.
- **iOS:** the app gets about 30 s of run time (`platform::keepRunning`, a UIKit background task),
  then the system freezes it with the socket open. A direct link often outlives that, not always:
  iOS may take the sockets of a locked phone. A tunnel has about 30 s more (QUIC idle timeout).
- **Back in front:** one Ping. An answer within 2 s: subscription, pings and polls go on
  (`resumed`), nothing is loaded but the page shown. None, or away more than 5 min: a new login at
  once, no backoff.
- Meanwhile the pages stay up with "Reconnecting..." in the title (`Core.resuming`, up to 15 s)
  instead of the connect page.
- The closed-app check on iOS replaces a held link: it may be dead without the app knowing.

## Battery saving

`AppSettings` (QML `Settings`), QSettings `app/*`. Mode Off / On / Auto ("Like the phone":
Android `PowerManager.isPowerSaveMode`, iOS Low Power Mode, checked every 60 s and on resume).
While saving:

- page polls 3× slower (`AppSettings::pollMs`)
- no row pushes: Subscribe mask 0 (status, room and notifier pushes still come)
- keepalive ping 40 s instead of 15 s, link declared dead after 120 s instead of 45 s
- the ed3k leaf node stops when the link is direct (it only carries the tunnel; the next tunnel
  starts it again)
- room pictures are not copied to the phone by themselves (a tap does it)
- Android: the link is held for 60 s in the background, not 10 min

The leaf runs packmule's mobile power profile (`Config::mobile`: relays at index nodes, PING every
60 s instead of 20 s) and is **suspended** instead of stopped (app in the background, or idle on a
direct link while saving): connections and the socket close, keys, Kad table and friends stay;
the next tunnel resumes it on a new socket (`LeafNode::suspend`, `Engine::suspend/resume`).

## QR scanner

- `src/scan/QrScanner` (QML `QrScanner`): frames from a `VideoOutput`'s `videoSink`, at most 4
  per second, decoded on a pool thread with **ZXing-C++ v3.1.1** (readers only, QR only,
  fetched by CMake `FetchContent`; option `QDONKEY_WITH_SCANNER`, off = the page says it cannot
  scan). Camera permission through `QCameraPermission`.
- `qml/ScanPopup.qml`: full-screen camera with an aiming frame; "Pick Picture..." decodes a
  screenshot of the code instead (no camera, permission refused).
- Used for the pair link (Connect page: a scanned link pairs at once; it asks first when it names another certificate or node ID than the saved core) and ed3k links (Add Link).
- The scanned text is never logged (a pair link carries the token), only its length.
- Permissions: Android `CAMERA` (feature not required), iOS `NSCameraUsageDescription`, macOS
  desktop bundle `platform/macos/Info.plist.in` (same key, or macOS refuses the camera).
- `tst_Scanner`: codes drawn with eMuleQt's own qrcodegen (Pair Phone dialog), plain and
  rotated in a larger picture, and a blank picture.

## Room notices

PushEd3kRoomNotice `[room, kind, value, flag, who]` for the open room is worded as the desktop's
`IrcPanel::onEd3kRoomNotice` (joined / re-joined as, banned, key generation taken, key missing,
moderator key does not open, refused: closed room or banned, bad item) and shown as a toast. A
closed room tells to send the member key: room menu › Copy My Member Key.

Edit and delete of own posts (room.md §2.8, 2026-12-01), in both kinds of rooms: long press › Edit.../Delete
Message... (`PostMenu.qml`) while the room's `editSecs` / `retractSecs` last. Core rooms: PostEd3kRoom fields 4/5, the
core folds. Chat-only: `Engine::gwChange`, `gwEditLimits`; ChatController folds (`shownPosts`).
A room's moderator also gets Delete Message... on members' posts of any age, not on another moderator's (2026-12-14);
it counts while the room info lists that moderator.

## Friends and one-to-one chat

ed3k friends (friend.md) and chat (chat.md) of the core, 2026-12-01: Chat tab › Friends (`FriendsView.qml`,
`FriendChatPage.qml`, `FriendsController`). Add by `ed3k:friend` link (paste, QR code, another app), My Link, answer
requests, remove; strangers who wrote are listed too. Edit and delete as in rooms (15 min / 1 h), once delivered.

- The core keeps a log (GetEd3kChatLog 1009, push PushEd3kChatLog 1058): a phone has no link in the background, and
  the peer sees its message delivered to the core. Memory only: gone when the core restarts. Messages sent from the
  desktop show on the phone; the desktop does not read the log, so it shows none sent from the phone.
- What was read is the phone's (`friends/<core>/read` in its settings).
- A failed message says why; a tap puts its text back into the input.
- Remote mode only: in chat-only mode the phone is no friend of anybody, private chats there are rooms.
- `tst_Friends` (pushes), `tst_Live::friendChat`.

## Secrets

Core tokens, pair secrets and the leaf's key seed go through `platform::secret` / `setSecret`:
iOS Keychain (generic password, this device only, after first unlock: the background check
needs them), Android an AES-GCM key in the AndroidKeyStore (`SecretBox.java`) sealing them into
QSettings `secrets/<name>` (`ks1:`), desktop plain QSettings (development). Plain values of
older versions move over on the first load; if the store refuses one, it stays plain.

## Opening a file elsewhere

iOS: the share sheet (`UIActivityViewController`: Open in, Save to Files), `platform::openFile`.
Android: `QDesktopServices::openUrl` through the manifest's FileProvider.

## Room media

Core side: room.md 0.2 §2.6, `Ed3kRoomMedia`, IPC 1250-1253, push 1166 (see eMuleQt memory /
`src/ed3k/Ed3kRoomMedia`). The core fetches a post's file from room neighbours and caches it;
its prefs `chatRoomMedia` / `chatRoomVideos` decide what it fetches by itself.

App (`RoomMediaController`, QML `RoomMedia`; `qml/components/RoomMediaView.qml`):

- Post rows carry `media {root, size, type, name, width, height, state}`; PushEd3kRoomMedia
  `[room, root, state]` updates the post in place.
- Ready → copied in 4 MiB parts (GetEd3kRoomMedia 1252) into `<cache>/roommedia/<root>.<ext>`
  (cap 200 MiB, oldest out). Pictures show in the bubble at their size; videos play muted and
  looping, a tap opens them with sound. With "room pictures by themselves" off or while saving,
  a tap loads them.
- Not fetched (None, Click: over the hourly limit or video, Failed) → "Tap to download"
  (FetchEd3kRoomMedia 1253). Ignored (invalid, over the room's limit) → text only.
- Small files (.txt, .nzb, .dlc, .torrent; rooms with `files`): a line with name and size; a tap
  asks, then fetches; a second tap opens a text in the viewer, or sends a download list to the
  core (AddNzb 724, AddTorrentFile 801, OpenHosterContainer 1109), after a confirm.
- Sending: 📎 picks a picture or video (and small files where the room allows them); checked
  against the room's `mediaMax` and `files` before anything is sent, then PostEd3kRoomMedia 1251
  in 4 MiB parts with a progress bar. A picture's width and height go along.
- Owner: room menu › Files and History: SetEd3kRoomLimits 1250 (largest file, history hours and
  posts, small files).
- `tst_Live::roomMediaRoundTrip`: new room, limits, a text file refused without `files`, a PNG
  posted and loaded back byte for byte.
