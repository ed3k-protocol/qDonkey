# ed3k tunnel: reach the core with no port forward and no VPN

**Status:** built 2026-11-18: desktop, Android and iOS (packmule links on all three; how to build:
[mobile-builds.md](mobile-builds.md)). packmule side: `libs/packmule/docs/tunnel.md`.
**ALPN:** `emuleqt-ipc/1`, a host ALPN on ed3k's own QUIC transport (`Protocol.md` §4.1, budget §4.6). No new ed3k wire messages.

## Idea

The eMuleQt core already runs an ed3k node with a stable node key. It keeps relay reservations
while it's behind NAT (`Protocol.md` §9.4), and a node that knows its endpoints and relays can
reach it with hole punching (§9.5). The phone links packmule, runs a small leaf node of its own,
and dials the **core's node ID** at those endpoints and relays instead of `host:port`.

ed3k has no lookup by node ID (a node's Kad position follows its address, §6.3). So the pair
link carries a friend link to look the core up with, and the phone learns its endpoints and relays from
`GetIpcIdentity` on every connect. When both changed while the phone was away (new home IP and
new relays), the phone **looks the core up by its key** (next section). The QUIC connection carries the same IPC bytes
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

## Finding the core after its address changed

Uses the ed3k `friend` extension (`extensions/friend.md` §1, §4) unchanged:

- A paired phone whose node key the core knows becomes an **ed3k friend** of the core's node
  (named "qDonkey Phone N" in the friend list). The core learns the key from QUIC when the phone
  opens a tunnel, or from `RegisterTunnelPeer`'s third field after a LAN login.
- So the core stores a sealed record of its endpoints and relays for that phone in Kad, at a
  place that only the two of them can compute and that changes daily (re-stored every 4 h and on
  every address change).
- `GetIpcIdentity` also answers `friendLink` (the core's `ed3k:friend` link, i.e. its key) and
  `seeds` (up to 8 of its Kad contacts). The phone keeps both in the profile.
- `TunnelLink`: not open after 4 s *(initial)* → the leaf adds the core's link as a friend,
  bootstraps Kad from `seeds` + relays (`KadBootstrapped`, or 8 s), and runs `friendFind`.
  `FriendFound` means a connection whose handshake proved the key; the tunnel then dials that
  address, and the stale dial still running is dropped. The found address goes into the profile
  first.
- Unpairing (`RemoveTunnelPeer`, Options Remove) drops the friend, so the core stops storing its
  record for that phone.
- Live: a cold leaf with only a TEST-NET endpoint found the core over the real ed3k Kad and
  connected in 10.5 s.

## Pairing: a QR code without an address

Options › General › Core › **Pair Phone...** (2026-12-25; was part of the Create Connect Script
dialog, with the core's address in the link). The link names the core's key, never its address: the
phone finds the core in Kad.

```
qdonkey://pair?n=<core node id, 32 hex>&ps=<pair secret, 32 hex>&f=<open friend link>
              &s=<node hex>@<ip:port>,...[&l=<ip:port>,...]&t=<token>
```

| Param | Meaning |
|---|---|
| `n` | core node ID, `H("ed3k v1 node id", key)[0..16)`. Pins the core: the phone accepts only a QUIC peer whose key hashes to it |
| `ps` | one-time pair secret, random 128 bit. Lives only in the core's memory, for 10 min *(initial)* or until used |
| `f` | an **open link** of the core (`ed3k:friend?key=..&s=..`, friend.md §2). The phone is no friend yet, so the core stores one more sealed record under this link's secret. Taken back when no pair secret is out any more, also one left by an earlier run (known by its name) |
| `s` | up to 4 Kad contacts of the core, where the phone's leaf starts (other nodes, not the core) |
| `l` | the core's private IPv4 addresses with its ed3k port: only a shortcut on the same network, because many routers do not loop their public address back. None when the core is bound to a VPN |
| `t` | the IPC token |

- Without seeds, or with no address or relay to publish, the core cannot be found yet: the dialog
  says so. With ed3k or its friends extension off there is no code.
- The phone saves the core under the made-up host `ed3k-<node id>` ("Core 93a270cd"); a core
  saved with an address and the same node ID is used instead.
- `TunnelLink` without known addresses: `l` addresses in its own subnets (2 s each) and, at the same
  time, the look by key. Not found (the record may still be on its way, or IPv6 Kad is not up yet):
  again after 3 s, for up to 2 min; only then the link fails and `CoreClient` starts over. The
  search asks 8 nodes per family, as many as the store went to: full nodes answer `BUSY`.
- `TunnelLink::step()` → `Core.stepText`: Kad bootstrap, look (try n), connect, login; shown on the
  connect page. No puzzle is involved in pairing or in the tunnel.
- Links with an address still work (`h`, `p`, `fp`, `u`, `e`, `r`: older desktops), and so does
  entering address and token by hand.

- **Pairing over the tunnel:**
  - Every tunnel starts with a 48-byte preamble: `"qdonkey-tunnel/1"` (16 bytes) and
    `PairProof = HMAC-SHA256(ps, "qdonkey-pair" || phone node ID)` (32 bytes), zeros once
    paired. QUIC already proved the key behind the node ID.
  - The core checks it, adds the phone's node key to its tunnel allow-list with a name ("Phone 1";
    Rename in the Messages window changes it), and drops `ps`.
  - Then the normal IPC handshake follows, with the token.
- **Known phones** skip the proof: the allow-list is checked when the QUIC handshake ends (packmule
  `tunnel_listen` / `tunnel_allow`).
- **Unknown keys** with no valid proof: the stream is closed after the first frame. At most 4 *(initial)*
  unpaired streams at a time, so nobody can make the core do the HMAC check at will.
- **Pairing on the LAN first:** after every direct login the phone sends its node ID and node
  key with IPC `RegisterTunnelPeer` (1233). No `ps` needed, because the token already proves the
  phone may connect. A repeat keeps the name.
- **Revoke:** Options › General › Core › Paired phones, Remove (applies on Apply); IPC
  `GetTunnelPeers` (1234) / `RemoveTunnelPeer` (1235). Removing one closes its open tunnel and
  drops it as an ed3k friend.

## Connect order on the phone

Happy eyeballs (RFC 8305 style):

1. Dial `h:p` straight away. This is the LAN or VPN case, and it's fastest.
2. After a 300 ms *(initial)* head start, or at once when the direct dial fails, the tunnel
   starts **next to it** (public endpoints and relays first, then `h:u`, the look by key from
   8 s without an answer on).
3. The first way through wins: direct after its TLS pin check, the tunnel when its loopback
   port connects. The other is dropped (its tunnel closed).
4. Only when both failed is the link lost; a reconnect races both again.

**Back from the background:** iOS takes the UDP socket of a frozen app, without a word. A held link
that does not answer the ping within 2 s, and a tunnel that failed, therefore suspend the leaf: the
next dial gets a new socket, else neither the known address nor Kad ever answers (`tst_Live
tunnelAfterSuspend`). The core's last public addresses are kept while it cannot name its own (just
started), per family. `tst_Live findsCoreInKad` measures the cold look by key: 13-21 s.

**Dead socket while chat is on, network change:** with chat on the leaf serves the friends too, so it
is not replaced for every failed tunnel, only when it heard nothing at all: a dial that hears nothing
for 6 s over a socket older than the dial, or a return to the front after a silence that long, opens
a new socket and dials again (`CoreClient::renewQuietLeaf`, `LeafNode::quietMs`). A network change
(`QNetworkInformation`) checks a live link with a ping, and dials at once instead of waiting for the
next try. Test: `tst_Live tunnelAfterFreezeWithChat` with `QDONKEY_TEST_TUNNEL=1`.

**Mobile data:** when `h` is a LAN address (RFC 1918, ULA, link-local) and the phone is on
mobile data (`QNetworkInformation` transport medium Cellular), the direct dial is skipped and
the tunnel starts at once. VPN ranges such as Tailscale's 100.64/10 are dialled as always.

The connect page says "(direct and via ed3k)" while both race; the header shows "via ed3k"
while the tunnel carries the link, as a reminder that the path may be slower.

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
| symmetric | symmetric | **no**. Fallbacks: IPv6 (mobile networks mostly have it, and a v6 core is often directly dialable), a `hops` path once that extension exists (a 0-hop path relays a stream), or a gateway node (see [gateway-extension.md](gateway-extension.md); chat only, it forwards no ALPN) |

After 3 failed punch tries the core is marked unreachable for 30 min (§9.5 step 5); the mark ends
when the phone's own address changes (local socket or adopted endpoint), so switching Wi-Fi ↔
mobile retries at once. packmule: `Reach::moved`.

## What was built (2026-11-18)

**packmule** (`docs/tunnel.md` there): host ALPNs on the QUIC binding, `TunnelService`, FFI
`ed3k_tunnel_*` / `ED3K_EV_TUNNEL_*`, C++ `Engine::tunnel*`; engine test through two cone NATs.

**eMuleQt core:**
- `src/daemon/Ed3kTunnelBridge`: listens on `emuleqt-ipc/1`, allow-list from `ipc.tunnelPeers`,
  preamble and proof check, pair secrets (10 min, at most 4, in memory), the loopback pipe into
  `IpcServer::adoptTunnel`; paired phones with a known key are ed3k friends (`Ed3kFriends`).
- IPC: `GetIpcIdentity` 1232 takes `[pair]` and answers `tunnel`, `nodeId`, `endpoints`, `relays`,
  `udpPort`, `friendLink`, `seeds`, `pairSecret`; `RegisterTunnelPeer` 1233 `[id, name, key?]`,
  `GetTunnelPeers` 1234, `RemoveTunnelPeer` 1235.
- prefs `ipc.tunnel`, `ipc.tunnelPeers` (`<id hex>[/<key hex>] <name>` per line).

**eMuleQt GUI:** `PhonePairDialog` asks for a pair secret and writes the link.
Options › General › Core › Paired phones: the list with Remove.

**qDonkey:**
- `QDONKEY_WITH_PACKMULE` (default on when cargo is there, phones included; packmule's CMake
  picks the Rust target from the Android ABI / iOS SDK).
- `src/tunnel/LeafNode`: the phone's node (leaf, extensions off but friend and flood
  protection, Kad only for a look, packmule mobile power profile), key seed in the secret store
  (iOS Keychain / Android Keystore); suspended when the app is (Android: after the background
  grace) or, with battery saving, on a direct link; resumed with the next tunnel.
- `src/tunnel/TunnelLink`: dial, look by key, preamble, loopback port for `CoreClient` (plain
  there).
- `CoreClient`: direct and tunnel race (happy eyeballs); `viaTunnel`; after login refreshes the
  tunnel data and registers the phone (ID and key) on the LAN.
- `PairLink` parses both kinds of link; `CoreProfiles` keeps the tunnel data plus `friendLink`, `seeds`, `lan`.
- `tst_Live::tunnelConnects` (`QDONKEY_TEST_TUNNEL=1`): pair with the proof, a request through
  the tunnel, again as a paired phone, then a cold leaf with stale addresses that finds the core
  by key, unpaired by the core.
- Header label "via ed3k".

## Open points

- The phone's leaf stores its own friend records for the core while it runs (friend.md stores
  one per friend both ways); they are never read. packmule has no "look only" friend form.
- Battery: the leaf is down while the app is in the background (Android without battery saving:
  after a 10 min grace that keeps the link for finish notifications), and with battery saving it
  also stops while the link is direct ([app-management.md](app-management.md)). Pushes while the
  app is closed go through the gateway (chat only).
- Throughput of a hole-punched path from a phone: measure it with `tst_Live` streaming over the tunnel.
