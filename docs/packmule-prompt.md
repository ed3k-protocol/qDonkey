# Prompt: packmule work for qDonkey

Paste into a session working in `eMuleQt/libs/packmule`. Three steps; each ends with tests passing and a short note in packmule's `docs/`.

---

Work in `libs/packmule` and follow its `.claude/CLAUDE.md`: never panic, never change the spec, spec suggestions go to `docs/ed3k-spec/docs/*.local.md`.

The goal is to support **qDonkey**, the phone app for eMuleQt (`libs/qDonkey`, see `docs/architecture.md` and `docs/gateway-extension.md` there).

## Step 1: mobile builds

> **Status 2026-11-18:** builds done without code changes (the crates build for Android and iOS
> as they are): CMake per target, `scripts/build-mobile.sh`, notes in packmule `docs/tunnel.md`
> "Phones". The host stops the leaf on app suspend and starts it again (qDonkey `LeafNode`), so
> the power profile and `ed3k_node_suspend/resume` below are still open (ToDo), as is the
> suspend/resume test.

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
- Document the ALPN in `docs/transport-bindings.md`. If the spec should name host ALPNs, write the suggestion as `docs/ed3k-spec/docs/host-alpn.local.md`.
- **Tests:** two in-process engines, one behind a simulated NAT behind a relay; open a stream, move 10 MiB both ways, refuse a peer not in the allow-list.

## Step 3: room gateway (only after the draft is ruled)

The draft is `docs/ed3k-spec/docs/gateway-extension.local.md`: bit 21 `GATEWAY`, message types 46 `GwRequest` / 47 `GwEvent`, ALPN `ed3k-gw/1`.

**Server side**, in a new `src/ext/gateway/`, sans-I/O like `room_service`:
- accounts keyed by the phone's node key, with a key puzzle on `hello`, limits and quotas
- `GwDelegation` checks (signature, `not_after` ≤ 7 d, ban ends it)
- holding rooms through `room_service` for the delegating member: `RoomJoin`, presence and `SUB` re-store carry the delegation
- `member_proof` and `sign` challenges forwarded to the phone for closed rooms
- an offline store of posts as received (sealed stays sealed): 24 h / 1,000 per room, `since` resume

**Neighbour side:** accept a delegated `RoomJoin` and presence (§3 of the draft).

**Client side:**
- FFI `ed3k_gw_*`: connect, hold, release, post, since, members, key_ack, and events.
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
- `ChatOnlyPage.qml` becomes the gateway client (step 3), and the connect page offers "via ed3k" (step 2).
