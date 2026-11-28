# Room gateway

Promoted to the ed3k spec on 2026-11-26: [`extensions/gateway.md`](../../../docs/ed3k-spec/extensions/gateway.md)
(bit 22 `GATEWAY`, message types 64/65 on `ed3k/1`, delegated presence and closed-room proof).
Test vectors: `docs/ed3k-spec/tests/vectors-v1.md`, *Room gateway*.

## qDonkey client (built 2026-11-28)

`ChatController` (QML `Chat`, `src/chat/`) on the phone's leaf node (`LeafNode`, rooms on), page
`ChatOnlyPage.qml` / `ChatRoomPage.qml`.

- **Gateway:** typed as `<node ID hex>@ip:port`. The leaf dials it (`gwConnect`). Down: redial
  5 s doubling to 5 min while in front; the next foreground connects again (`gwReconnect`).
- **Account puzzle:** solved off-thread in chunks of 4 tries (`gwPuzzleSolve`), progress in the
  header, then `gwSetPuzzle`.
- **Member key:** a fresh seed per room. Seed, link (`s` is a credential), nick and admit sit in
  the secret store (`chat/rooms`). Holds go out again at every start.
- **Closed room:** "Copy My Member Key" (base32, as the desktop admits it), then paste the
  moderator's `ed3k-admit:` code: the room is held again with `admit` (gateway.md §2).
- **Room state** (`ED3K_STATE_GW_ROOMS`): every 5 min when changed, on background and at quit,
  in `chat-rooms.dat` sealed with ChaCha20 (`roomMediaCrypt`) and a fresh key per save kept in
  the secret store. Put back before the holds.
- **What the gateway reads:** a closed room shows "sealed at the gateway", any other "the gateway
  can read" (gateway.md intro: a private room's `k_data` follows from `k`).
- Text posts only, no room media. The phone's own nick shows on the next presence.
- ToDo: UnifiedPush (`gwSetPush`, §5) once the app has a push distributor.
- Test: `tst_ChatOnly` runs a gateway engine on loopback (a named network,
  `LeafNode::setNetwork`, no puzzle). It holds, posts, then restarts the engine and gets the room,
  key and post back.
