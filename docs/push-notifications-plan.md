# Plan: message notifications while the app is asleep (iOS + Android)

**Status:** 2026-12-26. Step 1 (local notifications) is built, step 2 for friends' messages. The rest is a plan.

**Decided 2026-12-26:** paid Apple Developer Program: yes. Google Play: yes. The project runs the
relay and keeps it online. Notifications show the message text by default.

## Short answer

Over the core link it can't. Once the phone freezes the app, no socket of ours is read, on either
system. The core keeps running, so the core has to **send a push through a service the phone's
system listens to**:

- **iOS:** Apple's push service (APNs). No other way exists for an app that is not running.
- **Android:** UnifiedPush (a distributor app such as ntfy) or Google's FCM. A permanent link of our
  own is possible too, at a battery cost.

```
peer ── ed3k ──► core (always on) ── encrypted Web Push POST ──┬─► UnifiedPush server / FCM ─► Android
                                                               └─► our push relay ─► APNs ───► iPhone
                      tap on the notification ─► app opens the chat, normal core link, chat log loads
```

The push only tells. The message itself stays in the core's chat log (`GetEd3kChatLog` 1009) and
is loaded over the normal link.

## What happens today

| State | New chat message or room post |
|---|---|
| App in front | toast, unread count |
| Background, link held (60 s; iOS runs about 30 s of it; Android without battery saving 10 min) | **system notification** with sender and text (`ChatNotices`); a tap opens the chat |
| Asleep or closed | friends' messages: the closed-app check (`FinishCheck`) reads the core's chat log and tells what is new. Room posts: nothing until the app is open |
| Chat-only mode | as "Background": the phone's node is kept for about 25 s, then stops |

The check runs every 30 min at best on Android, and when iOS likes (often hours). Fine for a finished
download, too late for a chat.

Settings (Core page, App group): "Tell me about chat messages", "Show who wrote and the text" (both on by
default), "Also while the app is closed". Details: [app-management.md](app-management.md) "Chat notifications".

## Limits that decide the design

| Fact | Effect |
|---|---|
| A free Apple team can't use push; the current iPhone builds are signed by one | the paid account comes first (decided); then sign with that team |
| APNs takes pushes only from the holder of our signing key (`.p8`) | the key can't ship in an open-source core: iOS needs a small relay run by us |
| Silent pushes: 2-3 per hour at most, delivery not guaranteed [1] | use visible alerts, never silent ones, for messages |
| A Notification Service Extension may change an alert before it shows: `mutable-content: 1`, about 30 s; if it fails the original text shows [2] | the text can be encrypted end to end; the original text is a neutral "New message" |
| APNs and FCM payload: 4096 bytes [3][4] | preview only: text cut to 1 KiB |
| UnifiedPush messages MUST be encrypted by RFC 8291, at most 3993 bytes of clear text [5] | one format for all: RFC 8291 Web Push |
| FCM lowers high priority for apps whose messages show no notification [6] | every push shows one |
| Doze suspends network access [7] | no hope for a plain background socket |

## Design

### One protocol in the core

The core speaks **Web Push only** (RFC 8030 POST, RFC 8291 encryption, VAPID RFC 8292). It doesn't
know whether an endpoint belongs to ntfy, FCM or our relay. The room gateway (`gateway.md` §5,
`gwSetPush`) already takes a push URL, so chat-only mode can use the same endpoints later.

### Registration

1. The app makes a P-256 key pair and a 16-byte auth secret; the private part goes to
   `platform::secret`. iOS: a shared Keychain group, so the extension can read it.
2. It gets an endpoint URL: from UnifiedPush, or from our relay for its APNs token.
3. On each login it sends the core `RegisterPush`: device id, endpoint, public key, auth secret,
   language, wanted events. New IPC messages: `RegisterPush`, `RemovePush`, `SetPushAway`,
   `TestPush`. Ids: next free ones; inside the range of `isEd3kRequest` only if the ed3k module
   answers them.
4. The core stores it with the profile. Dropped on unpairing, on HTTP 404/410 from the push
   server, and after 60 days without a login.

### When the core sends

An open socket does **not** mean the phone is listening: a frozen iPhone keeps it open. So the app
says so:

- To the background: `SetPushAway [true]`, before the link is held. From then on pushes tell, not
  the link, so nothing is told twice.
- Back in front: `SetPushAway [false]`; the app removes the notifications of chats it shows.
- Link lost or pings unanswered: away. Messages sent into the dead link since the last answered
  ping are pushed as well.

| Event | Source in the core | Default |
|---|---|---|
| Friend message | `Ed3kFriends::chatLogged`, new and not own | on |
| Friend request | `PushEd3kFriendRequest` 1055 | on |
| Room post | `Ed3kRooms::postShown` | replies to me and my nick only; per room: all / replies / off |
| eD2K message | `PushChatMessage` 500 | on |
| Download finished, disk full | `CoreNotifierBridge::raiseNotifierEvent` | as the app's finish setting |

- **Rate:** first message of a chat at once, then at most one per chat in 30 s, with the count.
  A new one replaces the chat's last one (Web Push `Topic`, `apns-collapse-id`).
- **Never pushed:** own messages, muted members, history loaded after a restart, edits.
- **Retry:** 5xx and 429 with backoff, `TTL` 24 h. Nothing is kept over a core restart.

One new class `PushSender` in `src/daemon` beside `CoreNotifierBridge`. OpenSSL has all the crypto.
HTTP through the app's guarded network manager, so proxy and interface pin hold.

### Content and privacy

- Encrypted payload: kind, chat id, sender name, text preview, count, time.
- Setting **Show message text** (default on): off = "New message" with no name or text, and the core
  doesn't send them either.
- What the push server or relay still sees: the endpoint, when a push is sent, its size (padded to
  fixed steps) and the core's IP address. Apple and Google see the same without the IP.
- While the core **hides its address**, pushes go only through its proxy, else not at all.
- Endpoint check as `gateway.md` §5: `https`, no userinfo, global addresses, no redirects. An own
  ntfy server at home needs an explicit "allow a local push server" switch in the core.

## iOS

**Needs first:** the paid account (coming), an APNs key, the push capability on
`org.emule-qt.qdonkey`, `deploy-ios.sh` signing with the paid team.

1. **App** (`Platform_ios.mm`): `registerForRemoteNotifications`, token callbacks (Qt owns the app
   delegate: add the methods from a small category or proxy), the `aps-environment` entitlement.
   The token goes to the relay, the relay's endpoint URL to the core. The token can change: ask at
   every start.
2. **Notification Service Extension:** own small target without Qt (Swift, CryptoKit). Reads the key
   from the shared Keychain group, decrypts, sets title, text and thread id. Any failure leaves
   "New message". CMake builds and embeds it; `deploy-ios.sh` signs both.
3. **Tap:** `UNUserNotificationCenterDelegate` → open that chat, wait for the link.
4. **Relay** (new, small, stateless service on our server, e.g. `push.emule-qt.org`):
   - `POST /register` token → endpoint URL. The URL holds the token sealed with a relay key, so
     the relay has no database.
   - `POST /p/<sealed token>` with the encrypted body → APNs alert "New message",
     `mutable-content: 1`, body as base64 in the payload. 410 from APNs goes back to the core.
   - Limits per token and per address, no logs of tokens or addresses.
   - Base64 grows the body by a third: at most 2.5 KiB encrypted. Enough for a preview.
   - Sandbox and production tokens go to different APNs hosts: keep the kind in the sealed URL.
   - Self-builders with their own Apple team run their own relay: its URL is a build option.

**Fallback, not planned now** (the paid account is coming): the core can post to an **ntfy** topic and the ntfy app shows the
notification; a tap opens `qdonkey://chat/...`. Works with today's free signing. Drawbacks: a second
app, and no end-to-end encryption, so only "New message in qDonkey" is sent. The topic name is a
long random secret.

## Android

1. **UnifiedPush** (first choice, no Google, no server of ours): the connector library in the APK
   and a receiver in Java. With a distributor installed (ntfy, or another), the app gets an
   endpoint and hands it to the core.
2. **FCM fallback:** UnifiedPush's embedded FCM distributor, used when no distributor is installed
   and Play Services exist [5]. Goes into the **Play Store build**; an F-Droid build leaves it out.
   To check first: whether it needs a project of ours.
3. **Own permanent link** (option, default off, for phones with neither): a foreground service with
   a permanent notification that keeps the core link.
   - Not type `dataSync`: 6 h a day at most on Android 15 [8]. `specialUse` fits, and Google Play
     reviews it [9].
   - Needs the battery optimization exemption, set by the user. Highest battery cost of the three.
4. **Receiver without Qt:** the Java receiver decrypts and shows the notification itself. Starting Qt
   for every message is slow, and the check process has its own traps
   ([mobile-builds.md](mobile-builds.md)). The key therefore must be readable from Java
   (`SecretBox.java`).
5. Channels: Messages (high), Rooms (default), Downloads (exists). A tap opens the chat by intent.

A force-stopped Android app gets no push until it is opened again.

## Steps

| # | Step | Needs | Gives |
|---|---|---|---|
| 1 | **Built.** Local notifications for messages and posts while the link is held; settings; tap opens the chat | nothing | the first 30 s (iOS) / 10 min (Android) |
| 2 | **Built for friends.** Closed-app check also reads the chat log. ToDo: room posts | nothing | late notice: 30 min (Android), hours (iOS) |
| 3 | Core: `PushSender`, Web Push, IPC messages, away state, tests | 1 | base for all pushes |
| 4 | Android: UnifiedPush, Java receiver; then the FCM fallback | 3 | **real-time on Android** |
| 5 | Optional: core posts to a plain ntfy topic (content-free) | 3 | **real-time on iPhone, through the ntfy app** |
| 6 | Relay, APNs, service extension | 3, paid Apple account (coming), server (ours) | **real-time on iPhone, own app** |
| 7 | Chat-only mode: `gwSetPush` with the same endpoint | 4 or 6 | rooms without a core |
| 8 | Android permanent link | 1 | phones without any push service |

Steps 1 and 2 help at once but do not solve it. 3 + 4 and 3 + 6 do.

## Tests

- Core: RFC 8291 example vectors; away state (in front, held, dead socket); one push per chat and
  30 s; own and old messages never; 410 removes; a refused endpoint (loopback, LAN, redirect).
- End to end on desktop: `tst_Live` with a small local HTTPS push server that decrypts.
- iOS: `xcrun simctl push` for the extension's texts, then a real phone: locked 5 min, app swiped
  away, Low Power Mode, after a reboot before the first unlock (key not readable: "New message").
- Android: `adb shell dumpsys deviceidle force-idle`, app killed, both distributors.

## Decisions

| Question | Answer (2026-12-26) |
|---|---|
| Paid Apple Developer Program? | yes |
| Run the relay ourselves? | yes, it stays online. It sees the cores' addresses: say so in the privacy text |
| FCM fallback? | the app goes to Google Play, so FCM is planned for that build beside UnifiedPush. F-Droid: UnifiedPush only |
| Message text in notifications? | shown by default, encrypted on the way; a switch turns it off |

Order from here: 3 → 4, and 6 once the Apple account is there.

## Not checked yet

- How the ntfy app on iPhone behaves in practice. A self-hosted ntfy server forwards a poll request
  through ntfy.sh for instant delivery; what exactly it sends there was only read second-hand.
- Whether Play Store policy accepts our reason for `specialUse`.
- CMake with an app extension in Qt's Xcode project.

## Sources

1. [Apple: Pushing background updates](https://developer.apple.com/documentation/usernotifications/pushing-background-updates-to-your-app)
2. [Apple: Modifying content in newly delivered notifications](https://developer.apple.com/documentation/usernotifications/modifying-content-in-newly-delivered-notifications)
3. [Apple: Generating a remote notification](https://developer.apple.com/documentation/usernotifications/generating-a-remote-notification)
4. [Firebase: message types](https://firebase.google.com/docs/cloud-messaging/customize-messages/set-message-type)
5. [UnifiedPush: Android spec](https://unifiedpush.org/developers/spec/android/), [implementations](https://unifiedpush.org/developers/implementations/)
6. [Firebase: Android message priority](https://firebase.google.com/docs/cloud-messaging/android-message-priority)
7. [Android: Doze and App Standby](https://developer.android.com/training/monitoring-device-state/doze-standby)
8. [Android: foreground service timeouts](https://developer.android.com/develop/background-work/services/fgs/timeout)
9. [Android: foreground service types](https://developer.android.com/guide/components/fg-service-types)
- Free Apple teams and push: [Apple developer forum](https://developer.apple.com/forums/thread/811929)
