# ed3k tunnel: reach the core with no port forward and no VPN

**Status:** design (2026-11-18). Not built. Needs packmule step 2 ([packmule-prompt.md](packmule-prompt.md)).
**ALPN:** `emuleqt-ipc/1`, on ed3k's own QUIC transport (`Protocol.md` §4). No new ed3k wire messages.

## Idea

The eMuleQt core already runs an ed3k node with a stable node key. It keeps relay reservations
while it's behind NAT (`Protocol.md` §9.4), and anyone can reach it by node ID with relay and
hole punching (§9.5). The phone links packmule, runs a small leaf node of its own, and dials the
**core's node ID** instead of `host:port`. The QUIC connection carries the same IPC bytes
(length + CBOR frames) the TCP socket carries today. Everything above the socket stays as it is:
`CoreClient`, `StreamProxy`, rooms, search.

```
phone (packmule leaf)                relay R (any ed3k ROUTER)          core (eMuleQt + packmule)
  Kad: lookup Peer(core node id) ─► relays4/6, eps
  ── Punch{peer_id=core} ──────────► forward over the core's reservation ──►
  ◄──────────────────────── Punch answer, endpoints ─────────────────────
  ══ QUIC, ALPN emuleqt-ipc/1, server key = core node key ══════════════════►
     one bidi stream: IPC Handshake(token) … ReadStream … pushes
```

## Pairing: the same QR code

The "Pair Phone..." dialog adds three parameters to the existing link. An older app ignores them.

```
qdonkey://pair?h=<host>&p=<port>&fp=<cert sha256>&t=<token>
              &n=<core node id, 32 hex>&ps=<pair secret, 32 hex>[&r=<relay endpoint>,...]
```

| Param | Meaning |
|---|---|
| `n` | core node ID, `H("ed3k v1 node id", key)[0..16)`. Pins the core: the phone accepts only a QUIC peer whose key hashes to it. In the tunnel it replaces `fp`. |
| `ps` | one-time pair secret, random 128 bit. Lives only in the core's memory, for 10 min *(initial)* or until used. Shown only when "Include core token" is ticked. |
| `r` | optional: the core's current relays (`ip:port`). The first dial needs no Kad lookup; later dials look up the core's `Peer` record. |

- **Pairing over the tunnel:**
  - The first stream on `emuleqt-ipc/1` from an unknown node key must start with
    `PairProof = HMAC-SHA256(ps, "qdonkey-pair" || phone node key)`.
  - The core checks it, adds the phone's node key to its tunnel allow-list with a name ("Phone 1",
    editable), and drops `ps`.
  - Then the normal IPC handshake follows, with the token.
- **Known phones** skip the proof: the allow-list is checked when the QUIC handshake ends (packmule
  `ed3k_stream_listen(alpn, allow)`).
- **Unknown keys** with no valid proof: the stream is closed after the first frame. At most 4 *(initial)*
  unpaired streams at a time, so nobody can make the core do the HMAC check at will.
- **Pairing on the LAN first:** the phone sends its node ID in a new IPC request (`RegisterTunnelPeer`,
  an id to be assigned in eMuleQt's `IpcProtocol.h`). No `ps` needed, because the token already
  proves the phone may connect.
- **Revoke:** Options › General › Core lists the paired phones with a Remove button. Removing one
  closes its open tunnel.

## Connect order on the phone

Like happy eyeballs:
1. Dial `h:p` straight away. This is the LAN or VPN case, and it's fastest.
2. If there's no TCP connect within 1.5 s *(initial)*, or the network isn't Wi-Fi, also start the tunnel.
3. The first to finish the IPC handshake wins, and the other is closed.

The connect page shows "via ed3k" while the tunnel is in use, as a reminder that the path may be
slower.

## Security inside the tunnel

- QUIC TLS 1.3 authenticates the core by its node key, pinned by `n`. The core authenticates the
  phone by its node key (allow-list). Traffic is encrypted and obfuscated (§4).
- **No inner IPC TLS** (`fp`) on this path. Encrypting twice costs phone CPU and gives no extra
  guarantee. The IPC token is still required: it means "may control this core", while the key only
  means "is a paired phone".
- The tunnel ALPN is only open while the core has **at least one paired phone** and the pref
  `ipc.tunnel` *(new, default on once a phone is paired)* is on.

## Reachability limits

The ed3k relay forwards only `Punch` messages, not data (§9.4; data relay is listed as future
work in §16). So the tunnel works when:

| Core | Phone | Works? |
|---|---|---|
| open (ed3k UDP port forwarded or UPnP) | anything | yes, direct dial |
| cone NAT | cone NAT or open | yes, hole punch |
| cone NAT | symmetric (many mobile CGNATs) | usually yes: the core's side is predictable (§9.5 lead rules) |
| symmetric | symmetric | **no**. Fallbacks: IPv6 (mobile networks mostly have it, and a v6 core is often directly dialable), a `hops` path once that extension exists (a 0-hop path relays a stream), or a gateway node (see [gateway-extension.md](gateway-extension.md)) that also forwards this ALPN, an open point |

## Pieces of work

**packmule (step 2 of the prompt):**
- extra ALPNs on the existing transport
- byte streams through the FFI (`ed3k_stream_*`)
- allow-list
- dial by node ID

**eMuleQt core:**
- `Ed3kTunnelBridge` registers the ALPN.
- Each accepted stream is wrapped as a `QIODevice` and handed to `IpcServer` as one more client.
  `IpcConnection` already frames any byte stream.
- `PairProof` check, the `ps` lifetime, the allow-list in prefs (`ipc.tunnelPeers`: key and name),
  IPC `RegisterTunnelPeer`, and a ToDo for the revoke UI.

**eMuleQt GUI:**
- `PhonePairDialog` adds `n`, `ps` and `r` (needs the node ID and relays from the core: extend
  `GetIpcIdentity` 1232).
- a list of paired phones

**qDonkey:**
- `QDONKEY_WITH_PACKMULE=ON`, and a `TunnelTransport` that gives `CoreClient` a `QIODevice`
  instead of a `QSslSocket`.
- `PairLink` parses `n`/`ps`/`r`. `CoreProfiles` stores the node ID (and, until Keychain, the token).
- start the leaf node in the mobile power profile, and suspend/resume it with the app
- **shared with chat-only mode:** the same leaf node, the same packmule build

## Open points

- Should the phone's leaf node be visible at all to other ed3k nodes beyond the relay (NO_ROUTER,
  no records published)? Proposal: publish nothing and do Kad lookups only.
- Battery cost of keeping the leaf up in the background: none planned. The tunnel is only up
  while the app is in the foreground, and pushes while it's closed go through the gateway (chat
  only).
- Throughput of a hole-punched path from a phone: measure it with `tst_Live` streaming over the tunnel.
