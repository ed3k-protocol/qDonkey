# Extension draft: room gateway (`gateway`)

**Status:** proposal 0.1 (2026-11-18), for qDonkey chat-only mode. Not in the spec yet. The copy for the spec is `docs/ed3k-spec/docs/gateway-extension.local.md`.
**Extends:** `room.md` §1, §4, §6; `pubsub.md` §5; `Protocol.md` §2, §9.4.
**Capability:** bit 21, `GATEWAY` (next free). Message types 46 `GwRequest` and 47 `GwEvent` (next free). ALPN `ed3k-gw/1`.
**Required of every `ROUTER`:** for neighbours: accept a delegated `RoomJoin` and presence (§3). Nothing else.

A phone can't be a good room member. It sleeps, its NAT changes, and it can't re-store `SUB` every 30 min. A **gateway** is a public node that keeps room membership on behalf of a **thin client** (the phone). The phone keeps its keys:

- Member keys stay on the phone. **Posts are signed and sealed on the phone.**
- The gateway holds a **delegation** the phone signed. It is a member "for" the phone and relays and stores posts, but can't write posts as the phone.
- **Closed room:** key drops are wrapped to the phone's member key. The gateway passes on ciphertext only and never reads a post.
- **Private room:** the gateway needs `k` (targets, join proof), so it can read posts. The phone app says so.
- **Public room:** nothing to hide.

## 1. Session

- **Transport:** QUIC with the node identity (`Protocol.md` §3), ALPN `ed3k-gw/1`. The phone dials a gateway like any node (relay, hole punch). One bidi stream carries `GwRequest`/`GwEvent` frames.
- **Account = phone node key.**
  - The first `GwRequest.hello` carries a key puzzle (`key-puzzle.md`, level set by the gateway) to slow down mass accounts.
  - The gateway answers with its limits: `rooms_max` (initial 16, = `ROOMS_MAX`), `store_posts` (initial 1000 per room), `store_secs` (initial 86400), `rate` (posts/min).
- **Quotas:** a gateway MAY drop accounts unused for 30 days *(initial)*.

## 2. Requests (phone → gateway)

| Request | Fields | Answer |
|---|---|---|
| `hello` | puzzle, agent | limits |
| `hold` | room link (without `s` for closed rooms, see §4), delegation (§3), nick | room state |
| `release` | room id | — |
| `post` | room id, signed post (sealed where the room seals) | post id |
| `since` | room id, time | posts after it (from the store) |
| `members` | room id | member list as `RoomState` has it |
| `key_ack` | room id, generation | — (closed: the phone has `g`) |

## 3. Delegation

```
GwDelegation { room_id, member_key, gateway_node_key, not_after (≤ 7 d), nonce }
signature = Ed25519(member_key, "ed3k-gw-delegation" || fields)
```

- The gateway sends `RoomJoin` with the delegation attached. A neighbour checks the signature against `member_key` and that `gateway_node_key` is the sending node.
- **Presence** (every 5 min) is signed by the gateway node key and carries the delegation. It counts as the member's presence until `not_after`. The phone renews the delegation each time it connects.
- **Posts never use the delegation.** Each one is signed by the member key on the phone, unchanged from `room.md` §4.
- Ban (`room.md` §6) of the member ends every delegation for that member key.

## 4. Closed rooms

- `member_proof` (`room.md` §4.2) is signed on the phone for each join; the gateway asks with a `GwEvent.sign` challenge.
- `KeyDrop` stays wrapped to the member key, X25519 from it. The gateway forwards it and the phone unwraps `g`.
- New generation: the gateway forwards the drop and keeps sealed posts for the phone; they are readable once it holds `g`.

## 5. Events (gateway → phone)

`post` (room, post), `posts_removed`, `presence`, `notice`, `key_drop`, `sign` (challenge to sign with a member key), `state` (room info changed), `bye` (account dropped, reason).

## 6. Push while the phone sleeps

Out of band and optional:
- The gateway MAY POST "room X has new posts" (no content) to a UnifiedPush endpoint the phone registered.
- APNs/FCM need operator credentials: a matter for each operator, not this spec.
- Without push, the phone polls `since` on wake (iOS background fetch, Android WorkManager).

## 7. Alternatives considered

- **gRPC (tonic) front:** brings tokio and hyper into a sans-I/O crate, a second TLS identity, and no hole punching. A gateway behind NAT would be unreachable. Kept as a possible optional front in `packmule-node` for third-party clients.
- **Phone as a short-lived leaf member:** works today in the foreground (friends-only leaf style: `NO_ROUTER`, `ROOM` + `PUBSUB` only). But it gets no posts while asleep beyond the 24 h `RoomState` catch-up, and drains battery re-storing `SUB`. Kept as the fallback when no gateway is reachable.
- **Gateway holds member keys:** simpler, but the operator could post as the user. Rejected.

## 8. Open points

- Should presence by delegation be shown as "via gateway" to other members?
- Gateway discovery: capability bit in node info, plus an `ed3k:gw?node=…` link; a list in bootstrap sources?
- Gateways cost bandwidth with no reward: tie to `credit.md` (paid hold per room-month)?
- Rate of `sign` challenges for large closed rooms.
