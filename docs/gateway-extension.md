# Room gateway

Promoted to the ed3k spec on 2026-11-26: [`extensions/gateway.md`](../../../docs/ed3k-spec/extensions/gateway.md)
(bit 22 `GATEWAY`, message types 64/65 on `ed3k/1`, delegated presence and closed-room proof).
Test vectors: `docs/ed3k-spec/tests/vectors-v1.md`, *Room gateway*.

## qDonkey client (built 2026-11-28)

`ChatController` (QML `Chat`, `src/chat/`) on the phone's leaf node (`LeafNode`, rooms on), page
`ChatOnlyPage.qml` / `ChatRoomPage.qml`.

- **Gateway:** `<node ID hex>@host:port`, host an IP or a DNS name (looked up at every dial, the
  first address of each family is used; the node ID pins the node). The setup page is filled with
  `ChatController::defaultGateway()` (seed node `ed3k.emule-qt.org`), "Restore Default Gateway"
  brings it back. A gateway is an `emulecored` with `ed3k.roomGateway` on (default off; Options › ed3k ›
  Extended › Rooms) or `packmule-node --gateway`; check the default one with
  `QDONKEY_TEST_GATEWAY=1 tst_ChatOnly defaultGatewayServes`. The leaf dials it (`gwConnect`). Down: redial
  5 s doubling to 5 min while in front; the next foreground connects again (`gwReconnect`).
- **Account puzzle:** the gateway sets the bits (`ed3k.roomGatewayPuzzleBits`, default 10, 0 = none), solved off-thread in chunks of 4 tries (`gwPuzzleSolve`), progress in the
  header, then `gwSetPuzzle`. The page shows the step (address lookup, connect, puzzle, account) and
  an estimate: bar = chance to be done by now, text = tries, usual tries (2^bits) and usual time at
  the measured speed. Each try is a new draw, so there is no exact countdown.
- **Member key:** a fresh seed per room. Seed, link (`s` is a credential), nick and admit sit in
  the secret store (`chat/rooms`). Holds go out again at every start.
- **Identity export/import** (2026-12-26): `ed3k:member?c=<code>`, an app format, not the spec's
  (`src/core/utils/RoomIdentity.h`): base64url of the CBOR array `[1, room key, id, s, member key
  seed, nick, title, admit]`. Whoever has it posts as that member and it can't be taken back:
  warned about, never logged, shown only on demand.
  - Out: qDonkey room menu or long press on a room (Chat Only) › Export Identity...; desktop
    IRC › Rooms (ed3k) › Export identity... (IPC 1272, local GUI only: a phone paired with a core
    can't fetch it); Pair Phone takes several (`i=`, docs/architecture.md).
  - In: qDonkey Chat Only › menu › Import Identity... (scan, picture, paste), a tapped link or a
    pair code. Always asked. A room held as another member: not picked, says it is replaced.
  - An owner's room key is not in it: the phone is a moderator at most. The core knows an admit only
    if imported since this version; else paste the `ed3k-admit:` code again.
  - Two devices at once under one key: room.md §11 leaves it open. Nothing stops it; meant for a
    move or a backup.
- **Closed room:** "Copy My Member Key" (base32, as the desktop admits it), then paste the
  moderator's `ed3k-admit:` code: the room is held again with `admit` (gateway.md §2).
- **Room state** (`ED3K_STATE_GW_ROOMS`): every 5 min when changed, on background and at quit,
  in `chat-rooms.dat` sealed with ChaCha20 (`roomMediaCrypt`) and a fresh key per save kept in
  the secret store. Put back before the holds. Posts the gateway has not answered yet are in it too (docs/app-management.md, Sending).
- **What the gateway reads:** closed rooms and private rooms made since 2026-12-28 show "sealed at the
  gateway", public and older private rooms "the gateway can read". New private rooms have a 33-byte
  `s` (`0x02 ‖ 32 random bytes`), their `k_data` doesn't follow from `k`
  (`docs/ed3k/gateway-e2e-private-rooms.local.md`). Nicks, title, times and sizes the gateway still sees.
- Text posts only, no room media. The phone's own nick shows on the next presence.
- ToDo: UnifiedPush (`gwSetPush`, §5) once the app has a push distributor.
- Test: `tst_ChatOnly` runs a gateway engine on loopback (a named network,
  `LeafNode::setNetwork`, no puzzle). It holds, posts, then restarts the engine and gets the room,
  key and post back.
