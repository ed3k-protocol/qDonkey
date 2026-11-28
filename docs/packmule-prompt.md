# Prompt: packmule work for qDonkey

Paste into a session working in `eMuleQt/libs/packmule`. Three steps; each ends with tests passing and a short note in packmule's `docs/`.

---

Work in `libs/packmule` and follow its `.claude/CLAUDE.md`: never panic, never change the spec, spec suggestions go to `docs/ed3k-spec/docs/*.local.md`.

The goal is to support **qDonkey**, the phone app for eMuleQt (`libs/qDonkey`, see `docs/architecture.md` and `docs/gateway-extension.md` there).

## Step 1: mobile builds

> **Status 2026-11-18:** builds done without code changes (the crates build for Android and iOS
> as they are): CMake per target, `scripts/build-mobile.sh`, notes in packmule `docs/tunnel.md`
> "Phones".
>
> **Status 2026-11-20:** power profile `ed3k_config.power = ED3K_POWER_MOBILE` (C++
> `Config::mobile`: leaf, no index node, hopping refused, relays at index nodes first) and
> `ed3k_node_suspend` / `ed3k_node_resume` / `ed3k_node_suspended` (C++ `Engine::suspend`,
> `resume`, `suspended`) built with tests (packmule `docs/tunnel.md` "Power profile and
> suspend"). Host-owned sockets only: ToDo the same for an engine from `ed3k_open`. Kept within
> the spec: other connections still PING every 20 s and Kad re-store intervals are the spec's;
> ToDo a wider leaf PING once the spec has one (`docs/ed3k-spec/docs/mobile-keepalive.local.md`).

- `packmule-ffi` as a staticlib for these targets:
  - `aarch64-linux-android` (cargo-ndk, API 28+)
  - `aarch64-apple-ios`
  - `aarch64-apple-ios-sim`
- Gate the desktop-only parts of `packmule-udp` (D-Bus LAN discovery and the like) with `cfg`. The core crate is sans-I/O and should build unchanged; prove it.
- Add `scripts/build-mobile.sh` (CI-able). It writes `target/<triple>/release/libpackmule_ffi.a` plus `include/ed3k.h`, and checks the header is current.
- **Mobile power profile** (an FFI config field):
  - no `ROUTER`, no `INDEX`, no `HOP`
  - keepalive and re-store intervals for a leaf
  - `ed3k_node_suspend()` / `ed3k_node_resume()`, called by the host on app background and foreground: close sockets, keep state, re-dial relays on resume.
- **Tests:** existing tests unchanged; a test that runs a node through suspend and resume and still answers.

## Step 2: tunnel ALPN `emuleqt-ipc/1` (no new wire messages)

> **Status 2026-11-18:** built as `ed3k_tunnel_*` (packmule `docs/tunnel.md`).

- Let a host register extra ALPNs on the existing QUIC transport. Expose bidirectional byte streams for them:
  - `ed3k_stream_listen(alpn, allow: [node_id])`
  - `ed3k_stream_open(node_id, alpn)`
  - `ed3k_stream_read` / `ed3k_stream_write` / `ed3k_stream_close`
  - events for accepted, readable and closed
- Dial by node ID through the existing relay, hole-punch and QUIC NAT-T path (§9.4–9.5).
- Accept only peers whose node key is in the host's allow-list (the phones paired with this core). An unknown key may open at most a few streams so the host can check a pairing proof on the first frame and then add the key (design: `libs/qDonkey/docs/ed3k-tunnel.md`).
- **Purpose:** the eMuleQt core accepts its IPC byte stream over this ALPN, so a phone reaches the core with no port forward and no VPN. Pairing (the QR code) adds the core's node ID and a one-time pair secret to the link: `qdonkey://pair?...&n=<node id>&ps=<secret>`.
- Spec: host ALPNs are in `Protocol.md` §4.1, their budget in §4.6 (ruled 2026-11-20); packmule counts them in the host-address row.
- **Tests:** two in-process engines, one behind a simulated NAT behind a relay; open a stream, move 10 MiB both ways, refuse a peer not in the allow-list.

## Step 3: room gateway

> **Status 2026-11-26:** built in packmule: server in `room_service::gw` with
> `ext::gateway::server` (the room service holds the rooms, so the server lives beside it),
> client `ext::gateway::client`, FFI `ed3k_gw_*` (`docs/ffi.md` "Room gateway"), C++
> `Engine::gw*`, `packmule-node --gateway`. Tests in `tests/engine/gateway.rs`. A delegation can
> be shorter than 7 d (`set_delegation_secs`). 2026-11-27: spec draft 0.3 rulings built
> (`GwHold.admit`, time failure, `ROOM_LEFT`); state blobs `ED3K_STATE_GATEWAY` (gateway
> accounts, delegations) and `ED3K_STATE_GW_ROOMS` (the phone's held rooms: keys, history), and
> `ed3k_gw_hold(…, admit)`. 2026-11-28: `ChatOnlyPage.qml` is the client (qDonkey
> `src/chat/ChatController`, `docs/gateway-extension.md` "qDonkey client").

The spec is `docs/ed3k-spec/extensions/gateway.md` (draft 0.2, vectors in `tests/vectors-v1.md` *Room gateway*): bit 22 `GATEWAY`, message types 64 `GwRequest` / 65 `GwEvent` on `ed3k/1` (no own ALPN), delegated presence and closed-room proof, `gw` flag in `RoomJoin`/`RoomState`.

**Server side**, in a new `src/ext/gateway/`, sans-I/O like `room_service`:
- accounts keyed by the phone's node key, with a key puzzle on `hello`, limits and quotas
- `GwDelegation` checks (signature, `not_after` ≤ 7 d, ban ends it)
- holding rooms through `room_service` for the delegating member: `RoomJoin`, presence and `SUB` re-store carry the delegation
- delegated presence and delegated `member_proof` (gateway.md §3.2), only towards neighbours that set `gw` (§3.3)
- history = room.md §4.3 history (room info's `keep_hours`/`keep_posts`, sealed stays sealed), `since` resume

**Neighbour side** (every `ROOM` node): set `gw`, accept delegated presence and proof (gateway.md §3).

**Client side:**
- FFI `ed3k_gw_*`: connect, hold, release, post, since, members, key_ack, and events; account puzzle (gateway.md §1.1).
- Posts are signed and sealed locally with the existing `ed3k_room_*` helpers.
- The member key never leaves the phone.

**Node:** `packmule-node --gateway [--gateway-rooms N --gateway-store-mib M]`.

**Tests:**
- a gateway, a phone engine and two room peers in-process
- a public room: posts flow both ways
- a closed room: the gateway's store and logs hold only ciphertext, and the phone reads after `key_ack`
- delegation expiry stops presence
- a ban ends the delegation
- quota refusal
- the phone offline for 2 h catches up with `since`

## Hand-back to qDonkey

Once step 1 builds:
- `QDONKEY_WITH_PACKMULE=ON` links `packmule-ffi`.
- `ChatOnlyPage.qml` becomes the gateway client (step 3, built 2026-11-28), and the connect page offers "via ed3k" (step 2).
