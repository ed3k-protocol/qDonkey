# ed3k tunnel: reach the core with no port forward and no VPN

**Status:** built 2026-11-18, desktop (macOS) only. Phones need packmule's mobile builds (step 1 of
[packmule-prompt.md](packmule-prompt.md)). packmule side: `libs/packmule/docs/tunnel.md`.
**ALPN:** `emuleqt-ipc/1`, on ed3k's own QUIC transport (`Protocol.md` §4). No new ed3k wire messages.

## Idea

The eMuleQt core already runs an ed3k node with a stable node key. It keeps relay reservations
while it's behind NAT (`Protocol.md` §9.4), and a node that knows its endpoints and relays can
reach it with hole punching (§9.5). The phone links packmule, runs a small leaf node of its own,
and dials the **core's node ID** at those endpoints and relays instead of `host:port`.

ed3k has no lookup by node ID (a node's Kad position follows its address, §6.3). So the pair
link carries the core's endpoints and relays, and the phone refreshes them from
`GetIpcIdentity` on every connect. ToDo: when both changed while the phone was away (new home
IP and new relays), only a direct connection (LAN, VPN) heals it; a friend place record
(`friend.md` §4) could find the core then. The QUIC connection carries the same IPC bytes
(length + CBOR frames) the TCP socket carries today. Everything above the socket stays as it is:
`CoreClient`, `StreamProxy`, rooms, search.

```
phone (packmule leaf)                relay R (any ed3k ROUTER)          core (eMuleQt + packmule)
  eps + relays from the pair link / last GetIpcIdentity
  ── ed3k/1 dial, else Punch{peer_id=core} ─► forward over the core's reservation ──►
  ◄──────────────────────── Punch answer, endpoints ─────────────────────
  ══ QUIC, ALPN emuleqt-ipc/1, server key = core node key ══════════════════►
     one bidi stream: IPC Handshake(token) … ReadStream … pushes
```

## Pairing: the same QR code

The "Pair Phone..." dialog adds these parameters to the existing link. An older app ignores them.

```
qdonkey://pair?h=<host>&p=<port>&fp=<cert sha256>&t=<token>
              &n=<core node id, 32 hex>&ps=<pair secret, 32 hex>&u=<ed3k udp port>
              [&e=<ip:port>,...][&r=<node hex>@<ip:port>,...]
```

| Param | Meaning |
|---|---|
| `n` | core node ID, `H("ed3k v1 node id", key)[0..16)`. Pins the core: the phone accepts only a QUIC peer whose key hashes to it. In the tunnel it replaces `fp`. |
| `ps` | one-time pair secret, random 128 bit. Lives only in the core's memory, for 10 min *(initial)* or until used. Shown only when "Include core token" is ticked. |
| `u` | the core's ed3k UDP port: `h:u` is the LAN way, tried when the public way fails |
| `e` | the core's public ed3k endpoints (none while it doesn't know them) |
| `r` | the core's current relays, `<node id hex>@ip:port` (none while it's open) |

- **Pairing over the tunnel:**
  - Every tunnel starts with a 48-byte preamble: `"qdonkey-tunnel/1"` (16 bytes) and
    `PairProof = HMAC-SHA256(ps, "qdonkey-pair" || phone node ID)` (32 bytes), zeros once
    paired. QUIC already proved the key behind the node ID.
  - The core checks it, adds the phone's node key to its tunnel allow-list with a name ("Phone 1",
    editable), and drops `ps`.
  - Then the normal IPC handshake follows, with the token.
- **Known phones** skip the proof: the allow-list is checked when the QUIC handshake ends (packmule
  `ed3k_stream_listen(alpn, allow)`).
- **Unknown keys** with no valid proof: the stream is closed after the first frame. At most 4 *(initial)*
  unpaired streams at a time, so nobody can make the core do the HMAC check at will.
- **Pairing on the LAN first:** after a direct login the phone sends its node ID with IPC
  `RegisterTunnelPeer` (1233). No `ps` needed, because the token already proves the phone may
  connect.
- **Revoke:** IPC `GetTunnelPeers` (1234) / `RemoveTunnelPeer` (1235); removing one closes its
  open tunnel. ToDo: a list with a Remove button in Options › General › Core.

## Connect order on the phone

1. Dial `h:p` straight away. This is the LAN or VPN case, and it's fastest.
2. No TCP connect within 1.5 s *(initial)*, or refused: drop it and start the tunnel (public
   endpoints and relays first, then `h:u`).
3. A later reconnect starts with step 1 again.

ToDo: both at once (true happy eyeballs) and Wi-Fi awareness.

The connect page shows "via ed3k" while the tunnel is in use, as a reminder that the path may be
slower.

## Security inside the tunnel

- QUIC TLS 1.3 authenticates the core by its node key, pinned by `n`. The core authenticates the
  phone by its node key (allow-list). Traffic is encrypted and obfuscated (§4).
- **No inner IPC TLS** (`fp`) on this path. Encrypting twice costs phone CPU and gives no extra
  guarantee. The IPC token is still required: it means "may control this core", while the key only
  means "is a paired phone".
- The tunnel ALPN is only open while the core has **at least one paired phone** (or a pair
  secret is out) and the pref `ipc.tunnel` (default on) is on. Paired phones: `ipc.tunnelPeers`.
- In the core a tunnel reaches `IpcServer` through a private loopback pipe and counts as a remote
  client (`IpcServer::adoptTunnel`): token required, no local-only secrets.

## Reachability limits

The ed3k relay forwards only `Punch` messages, not data (§9.4; data relay is listed as future
work in §16). So the tunnel works when:

| Core | Phone | Works? |
|---|---|---|
| open (ed3k UDP port forwarded or UPnP) | anything | yes, direct dial |
| cone NAT | cone NAT or open | yes, hole punch |
| cone NAT | symmetric (many mobile CGNATs) | usually yes: the core's side is predictable (§9.5 lead rules) |
| symmetric | symmetric | **no**. Fallbacks: IPv6 (mobile networks mostly have it, and a v6 core is often directly dialable), a `hops` path once that extension exists (a 0-hop path relays a stream), or a gateway node (see [gateway-extension.md](gateway-extension.md)) that also forwards this ALPN, an open point |

## What was built (2026-11-18)

**packmule** (`docs/tunnel.md` there): host ALPNs on the QUIC binding, `TunnelService`, FFI
`ed3k_tunnel_*` / `ED3K_EV_TUNNEL_*`, C++ `Engine::tunnel*`; engine test through two cone NATs.

**eMuleQt core:**
- `src/daemon/Ed3kTunnelBridge`: listens on `emuleqt-ipc/1`, allow-list from `ipc.tunnelPeers`,
  preamble and proof check, pair secrets (10 min, at most 4, in memory), the loopback pipe into
  `IpcServer::adoptTunnel`.
- IPC: `GetIpcIdentity` 1232 takes `[pair]` and answers `tunnel`, `nodeId`, `endpoints`, `relays`,
  `udpPort`, `pairSecret`; `RegisterTunnelPeer` 1233, `GetTunnelPeers` 1234, `RemoveTunnelPeer` 1235.
- prefs `ipc.tunnel`, `ipc.tunnelPeers`.

**eMuleQt GUI:** `PhonePairDialog` asks for a pair secret and adds `n`, `ps`, `u`, `e`, `r`.
ToDo: the list of paired phones with Remove.

**qDonkey:**
- `QDONKEY_WITH_PACKMULE` (default on for desktop when cargo is there; a phone build fails with
  it until packmule's mobile builds exist).
- `src/tunnel/LeafNode`: the phone's node (leaf, no Kad bootstrap, extensions off), key in
  QSettings (ToDo: Keychain/Keystore).
- `src/tunnel/TunnelLink`: dial, preamble, loopback port for `CoreClient` (plain there).
- `CoreClient`: direct first, tunnel after 1.5 s or a refusal; `viaTunnel`; after login
  refreshes the tunnel data and registers the phone on the LAN.
- `PairLink` parses `n`/`ps`/`u`/`e`/`r`; `CoreProfiles` keeps them.
- `tst_Live::tunnelConnects` (`QDONKEY_TEST_TUNNEL=1`): pair with the proof, a request through
  the tunnel, again as a paired phone, unpaired by the core.
- ToDo: suspend/resume the leaf with the app (packmule's mobile power profile), "via ed3k" on the
  connect page.

## Open points

- The phone's leaf node publishes nothing and does no Kad lookups (none needed so far).
- Battery cost of keeping the leaf up in the background: none planned. The tunnel is only up
  while the app is in the foreground, and pushes while it's closed go through the gateway (chat
  only).
- Throughput of a hole-punched path from a phone: measure it with `tst_Live` streaming over the tunnel.
