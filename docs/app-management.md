# App management: core extras, notifications, battery, QR scanner, room media

Built 2026-11-19, extended 2026-11-20 (turtle limits in force, closed-app notifications, slim eD2K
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

- Three lists: **ed3k** (GetEd3kDownloads 1140, push 1180), **eD2K** (GetDownloads 110, polled
  every 2 s only while that list is shown: its rows carry part maps), **Uploads** (GetUploads 120).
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
  app asks slim always, so the eD2K list is polled whenever the page is active (tab count), and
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
- **Android, battery saving off:** the link (and a tunnel's leaf) stays up 10 min after the app
  went to the background (`AppSettings::backgroundGraceMs`), pages are not polled meanwhile;
  pushes still arrive, so a finish is notified then. iOS suspends the app within seconds: the
  link drops at once and the next login tells what finished.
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
- ToDo: push while closed without polling (needs the gateway or OS push, see
  [gateway-extension.md](gateway-extension.md)).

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
- Android: the link drops at once when the app goes to the background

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
