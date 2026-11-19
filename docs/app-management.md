# App management: core extras, notifications, battery, QR scanner, room media

Built 2026-11-19. What the Core and Transfers pages offer beyond the tray, and how the app keeps
its own cost on the phone low.

## Core page

| Item | How |
|---|---|
| **Turtle mode** | core prefs `altSpeed`, `altSpeedUp`, `altSpeedDown` (KiB/s, 0 = unlimited; defaults 10 / 50). While on, `Preferences::maxUpload()` / `maxDownload()` return the turtle pair over the scheduler and the stored limits; the stored pair is not touched, so off restores it. The UL:DL ratio rule holds the turtle pair too. Saved in `bandwidth:`. Any GUI sees it through Get/SetPreferences; the app re-reads prefs every 15th status poll. |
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
- ToDo: eD2K rows without part maps (a slim GetDownloads) for big queues over the tunnel.

## Finish notifications

- **ed3k:** a row seen turning to state 3. The last state per root is kept across reconnects, so a
  download that finished while the app was away is told on the next list. Off the Transfers page
  the ed3k list is fetched every 60 s (pushes may be off, see battery saving).
- **eD2K:** PushNotifierEvent 413 `DownloadFinished` (ungrouped: always sent). `OutOfDiskSpace`
  is told the same way.
- In front: a toast. Not in front: a system notification (`src/platform`): Android
  `NotificationManager` through JNI (channel "Downloads", POST_NOTIFICATIONS asked on the first
  login, API 33+), iOS `UNUserNotificationCenter`; desktop logs only.
- **Android, battery saving off:** the link (and a tunnel's leaf) stays up 10 min after the app
  went to the background (`AppSettings::backgroundGraceMs`), pages are not polled meanwhile;
  pushes still arrive, so a finish is notified then. iOS suspends the app within seconds: the
  link drops at once and the next login tells what finished.
- ToDo: notifications while the app is closed (needs the gateway or OS push, see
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

ToDo: packmule's power profile and suspend/resume API ([packmule-prompt.md](packmule-prompt.md)
step 1) for a leaf that sleeps instead of stopping.

## QR scanner

- `src/scan/QrScanner` (QML `QrScanner`): frames from a `VideoOutput`'s `videoSink`, at most 4
  per second, decoded on a pool thread with **ZXing-C++ v3.1.1** (readers only, QR only,
  fetched by CMake `FetchContent`; option `QDONKEY_WITH_SCANNER`, off = the page says it cannot
  scan). Camera permission through `QCameraPermission`.
- `qml/ScanPopup.qml`: full-screen camera with an aiming frame; "Pick Picture..." decodes a
  screenshot of the code instead (no camera, permission refused).
- Used for the pair link (Connect page: a scanned link pairs at once) and ed3k links (Add Link).
- The scanned text is never logged (a pair link carries the token), only its length.
- Permissions: Android `CAMERA` (feature not required), iOS `NSCameraUsageDescription`, macOS
  desktop bundle `platform/macos/Info.plist.in` (same key, or macOS refuses the camera).
- `tst_Scanner`: codes drawn with eMuleQt's own qrcodegen (Pair Phone dialog), plain and
  rotated in a larger picture, and a blank picture.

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
