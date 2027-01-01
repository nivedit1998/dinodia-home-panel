# Panel and Hub messages, version 1

**Draft 5, agreed by Codex on 31 December 2026. Built so far, against a disposable test Hub only: pairing, sign-in, snapshot, events, and commands for the everyday controls the tenant app has: power, brightness, colour temperature, target, mode, position and volume.** Examples are in `examples/`; all are made up. `node contract/check.cjs "../Hub OS/Dev"` checks them with the Hub's own validators and the panel's strict schema (`contract/schema.cjs`), including messages that must be refused.

## Principles

1. **The Hub describes, the panel draws.** The panel never looks at brand, model or protocol. It draws each control from `valueType`, `interactionKind`, `semanticRole` and `constraints`. A new device that uses these needs a Hub update only.
2. **Reuse `dinodia.v1`.** Envelope, areas, devices, controls and state evidence version 2 keep today's exact shapes. The tenant routes, tokens and shapes do not change.
3. **The Hub decides, twice.** It filters what the panel sees and checks every command again at dispatch. What the panel shows is never authority.
4. **Local only.** Panel routes answer on the LAN HTTPS listener, never through CloudURL. Off by default; with no paired panel there is no new traffic.

## What works after a Hub update alone

| Hub sends | Panel |
|---|---|
| New device with known control types | Works |
| Unknown device kind or `semanticRole` | General picture; control drawn by its type |
| Unknown `interactionKind` | Shown as a reading, never operated (the Hub already requires it to be read-only) |
| Unknown `valueType` | That control is left out; the rest of the device works |
| Extra fields | Ignored |
| A new kind of control, picture or screen | Needs a panel update |

Panel limits today: 8 tiles and 3 heaters per room, 4 controls beyond the standard ones, 6 choices per control, no free text. The Hub does not trim to these, but its room chooser warns when a room is over them. The panel says "+3 more in the app" rather than hiding the fact. Hard limits per panel: 64 rooms, 96 devices, 64 controls per device, 512 KB per message; over that the Hub refuses the room choice.

**Strict and tolerant.** The Hub sends only what its own current validators accept, and checks each panel message against the exact panel schema before it leaves; that is where a mistake is stopped. A panel may be older than its Hub, so it skips a control whose `valueType` it does not know, treats an unknown `interactionKind` or reason as read-only, and ignores extra fields. It refuses a whole message only when the envelope, Home, panel or an ID is wrong. Requests from a panel are always checked exactly: an extra field is refused.

The panel sends `X-Dinodia-Panel-Contract: 1`. Additions that an old panel can ignore keep version 1. Anything else is version 2, and the Hub serves both until no paired panel needs the old one. Its own software version goes in `X-Dinodia-Panel-Version`.

**Panel software.** With a session, `GET /firmware` gives `{updates:[{board,version,size,sha256,signature}]}` and `GET /firmware/<sha256>/<n>` gives piece n (64 KB, the last one shorter). The signature is Ed25519 by the release key over `DINODIA-PANEL-UPDATE-1`, board, version, size and sha256, each followed by a newline, so a Hub cannot make up an update. The panel takes only its own board and a higher version. A Hub without this answers 404.

## Routes

Prefix `/api/dinodia/panel/v1`, on the LAN HTTPS listener only. The Hub admits a request by the listener it arrived on, from an explicit list that includes the WebSocket upgrade, never by a header. The same path through CloudURL or loopback is a 404.

| Route | Purpose | Example |
|---|---|---|
| `POST /pairing`, `POST /pairing/{id}/confirm` | First connection | `pairing.json` |
| `POST /session/challenge`, `POST /session` | Signed sign-in, renewed without internet | `session.json` |
| `GET /snapshot` | Everything this panel may see | `snapshot.json` |
| `GET /events?stream=S&after=N` (WebSocket) | Changes | `event-*.json` |
| `POST /commands`, `GET /commands/{commandId}` | One request, and its outcome | `command*.json` |
| `GET /floorplan` | Rooms by floor | `floorplan.json` |
| `POST /floorplan/refresh` | Someone tapped "Refresh floor plan" | body `{}` |

All but pairing and session need `Authorization: Bearer <session>`; the session never appears in a URL or a log. Errors use the Hub's existing `{ "error": { code, message, requestId, retryable } }`.

## Snapshot

Areas, devices, controls and states are the unchanged `dinodia.v1` shapes with state evidence version 2. `data.panel` is the panel's own part, with its own strict schema:

- `panelId`, `name`.
- `viewRevision`: goes up whenever rooms, names, devices, a lock or boiler restriction, or automatic heating change. It never goes down or repeats, so automatic then manual gives two new values.
- `deviceNames`: device ID to final name (override, then customer label, then technical label). Every device has one. Area names use the shared `overrideName`.

Rules:

- Only active chosen areas, and permanent property devices in them. Tenant devices never appear, nor any trace of them. A device whose room or class is unclear is left out.
- A control the panel may not operate is read-only in full (`writable: false`, `interactionKind: read_only`, `automatable: false`, no idempotency or confirmation) with a reason: `automatic_heating` (only the boiler mapped to the enabled controller) or `panel_view_only` (anything that locks, whatever the vendor calls it). `descriptorRevision` does not change for this.
- No area chosen: a valid snapshot with empty lists.

## Events

`streamId` and `sequence` belong to one panel and count only its own messages, from the snapshot's number with no gaps. The Hub maps them to its internal journal in memory, so nothing shows that other things happened in the home. The stream is bound to panel, Home, Hub start and room choice; when any of those changes there is a new stream and a new snapshot.

- State change and command result: as today, for this panel only.
- `{ "changed": "catalog" }`: read the snapshot again. Sent once, after commit, when `viewRevision` goes up. It does not say what changed.
- `{ "changed": "floorplan" }`: optional; only when the Hub already knows. Never causes a cloud call.
- Close `4409`, a wrong stream, a number the Hub no longer has or has not reached, or a gap: read the snapshot. Controls stay off until it arrives.
- Close `4401`: sign in again. An open socket closes when its session ends.

When the room choice shrinks, the Hub closes the stream first. The panel removes what is no longer in the new snapshot from memory and storage before it draws again.

## Commands

As a `dinodia.v1` command with `panelId` and `viewRevision` in place of `homeMembershipId`. Receipts and `idempotencyKey` belong to the panel, apart from tenants'.

- Checked again immediately before dispatch: panel still paired, room, device, `descriptorRevision`, `viewRevision`, lock and boiler. A stale `viewRevision` is `denied` with `VIEW_CHANGED`.
- Outcomes as in the Hub: `accepted`, then `applied`, `failed`, `denied`, `uncertain` or `timed_out`. `applied` is not proof: the tile settles when the device reports the value.
- After a lost connection the panel reads the snapshot, then asks once for each unfinished command (`GET /commands/{id}`), at most 8. It never sends a command again. Still unknown: it shows what the device reports.

## Pairing

**The panel shows a QR code; the operator scans it in Hub OS.** The QR carries a random one-time secret from the panel to the operator's signed-in Hub page. The secret travels only in that authenticated operator request. It is never sent in a panel's discovery or pairing request. At 128 random bits it cannot be guessed or searched, so no password protocol is needed.

1. The panel makes a new P-256 key and a 16-byte secret `S`, and shows the QR `DINODIA-PANEL:1:<S>:<F>`: `S` as 26 Crockford base32 characters, `F` the SHA-256 of its public key. It lasts 5 minutes, then a new key and QR are made. There is no typed version.
2. A currently authorised operator opens **Add panel** on the intended Hub, chooses a name and rooms, and scans.
   - Before it takes the QR the Hub checks a verified HTTPS operator session, current authority for this Home, and its usual CSRF and origin rules.
   - The page reads the photo in the browser and sends only the text, in a request body of at most 1 KB. The photo never leaves the browser. Neither photo nor secret goes into a URL, log, telemetry, cloud relay or storage.
   - The Hub keeps `S`, `F`, the choices and the operator session in memory for 5 minutes. One at a time; a second scan replaces the first, which is then refused.
3. The panel asks every Hub it finds by mDNS: `POST /pairing` with its public key and `panelNonce`. mDNS is only a hint: it looks for `_https._tcp` services named `Dinodia OS …` (not `Dinodia OS Setup …`) at a private address, ignores the TXT path, and takes the name to ask for (SNI and Host) from the certificate itself, as the announced host is the Pi's own name. A Hub with no open Add panel, or whose `F` is not this key's, answers 404.
4. The Hub answers with `pairingId`, `hubNonce`, `binding`, `pins`, `scopeHash` and `hubProof = HMAC-SHA256(S, "hub" | T)`. **The Hub proves itself first.** The panel continues only if the proof is right and `pins.current` equals the SPKI hash of the certificate this connection's TLS handshake proved. With two Hubs in one building it finds the right one by itself, and gives nothing useful to a false one.
5. The panel sends `confirm` with `panelProof = HMAC-SHA256(S, "panel" | T)` and a signature over `T`. The Hub checks both, checks the key against `F` again and that the operator is still authorised. One durable write then saves the panel (key, binding, rooms) and uses up the enrolment. **That write is the commit.**
6. The Hub answers with `panelId`, `viewRevision` and `done = HMAC-SHA256(S, "done" | T | panelId | viewRevision)`, then erases `S`. The panel checks `done`, saves its trust in one write, and erases `S`.

**Before trust.** On a connection not yet matched to a saved pin the panel sends only steps 3 and 5, and step 5 only after step 4 passed on that same connection. No redirects, no plain HTTP, no other request. It then closes that connection and opens a new one, checked against the saved pin, for its first sign-in and snapshot.

**Lost final answer.** The Hub keeps, in memory for the rest of the 5 minutes, only the pairing ID, the SHA-256 of the accepted `confirm` body, the binding and rooms it was for, and the answer it already worked out. A repeat gets that same answer only if every one of these holds, checked afresh on each repeat:

- the pairing ID and the body digest are exactly the same;
- the operator session is still active **and** that operator still has current authority for this Home. An active session alone is not enough;
- Hub ID, installation, Home and identity generation are unchanged;
- the rooms are unchanged and the panel is still paired.

Sign-out, loss of authority, any change of binding, a room or owner change, a removal, a restart or time-out also **clears** the kept answer, so it does not come back if the change is undone. The panel keeps `S` in memory until `done` is verified or time runs out, and may repeat `confirm` on a new connection only if its certificate matches the one proved in step 4.

| If | Then |
|---|---|
| Before the commit: operator cancels, signs out or loses authority; 5 minutes pass; Hub restarts | Nothing is saved. The panel makes a new QR |
| After the commit, and the answer never arrives | The panel makes a new key and QR. The old entry stays listed as "never connected" for the operator to remove. It never becomes a second working panel, because its key is gone |
| A removed panel repeats `confirm` | Refused. Nothing brings a removed entry back |
| A Hub's proof is wrong | The panel ignores that Hub |
| Wrong `panelProof`, signature or key | Refused; 5 in all end the attempt |
| Two confirmations at once | The commit is one write and happens once. An exact duplicate waits for it, then gets the kept answer after the checks above. Any other confirmation gets 409 and never commits |

Limits: 4 open connections, 4 KB per message, 20 requests a minute. Anyone who can see the QR in those 5 minutes, including through a camera or a shared screen, is trusted; the operator sees the added panel and can remove it.

**Rooms.** `scopeHash` is opaque to the panel, so no room or name is given out before pairing ends. The Hub works it out from the operator's choice when it answers step 4 and again at the commit, and refuses if they differ. The panel first learns its rooms from the snapshot.

**Checks on input.** Base64url must be canonical and exactly the right length: 32 bytes for nonces, proofs and hashes, 64 for signatures, 91 for the public key, which must be a valid P-256 point. Pins must be canonical `sha256/` base64 of 32 bytes. Anything else is refused before any cryptography. MACs are compared in constant time.

**Encoding.** `T = SHA-256` of, in order: `dinodia-panel-pairing-v1`, `pairingId`, `hubId`, `installationId`, `homeId`, `identityGeneration`, panel public key, current pin, current pin generation, next pin or empty, next generation or empty, `panelNonce`, `hubNonce`, `scopeHash`. Every part, here and below, is a 4-byte big-endian length then its bytes. Text and pins are UTF-8, numbers are decimal text, keys, nonces, `T` and hashes are raw. `scopeHash` is SHA-256 over the parts panel name then chosen area IDs, sorted by bytes; it ties the operator's choice to the pairing. Nonces are 32 random bytes. Keys are ECDSA P-256 as SPKI DER; signatures are SHA-256, 64-byte `r|s`. Binary fields are base64url without padding. Pins keep the Hub's own form, `sha256/<base64>` of the certificate's SPKI.

## Session

The panel signs the parts `dinodia-panel-session-v1`, `hubId`, `installationId`, `homeId`, `identityGeneration`, `panelId`, `challengeId`, `nonce`. A challenge lasts 60 seconds, works once and belongs to one panel. A session is 32 random bytes, lasts 10 minutes, lives in the Hub's memory (so a restart ends it) and is checked against current policy on every request. A panel that does not exist gets the same challenge reply as one that does.

## Certificate

- **What a pin check is.** The panel completes a normal TLS 1.2 or 1.3 handshake, in which the Hub proves it holds the certificate's key, and compares the SHA-256 of that certificate's SPKI with a pin it saved. A pin written in a message is never what a connection is checked against, except that pairing step 4 requires the two to be equal.
- **No clock.** The panel deliberately ignores the certificate's dates, so a cold start without internet works. The cost: a certificate past its date is still accepted until the Hub moves on. No other check is relaxed, and no match means no connection.
- **New certificate.** Each session answer carries `pins`. The panel uses them only if the connection matched a saved pin and the sign-in was for the same Hub, installation, Home and identity generation. It saves a `next` whose generation is higher than any it holds. The same generation with a different pin, a lower one, or a different `current` is refused, the old pins stay, and the panel says so.
- When a connection first matches `next`, one write makes it `current` and deletes the old pin.
- Pins missing, damaged or older than the panel's own counter, a missed `next`, or a replaced Hub: the panel must be paired again by an operator. The Hub does not wait for panels before changing its certificate, and today's tenant and Platform gate stays as it is.

## Removal

- **Remove panel** needs an authorised operator on the local network. In order: the removal is written to disk; challenges, sessions, streams and any open pairing end; waiting commands are refused; only then "Removed" is shown. Nothing new leaves the Hub for that panel after the write. A command already sent to a device may finish. A crash before the write means not removed, and the screen says so.
- Signing in, and each snapshot, event, plan and command, checks that same saved record immediately before it answers. The same applies when rooms are taken away and when the owner changes.
- The Hub keeps a removed panel's ID, public key and removal date for 400 days, only to be able to tell it. It never gives access. A removed panel gets `PANEL_REMOVED` only in answer to a correctly signed sign-in, and obeys it only on a connection matching its saved pin: it then erases its key, pins, Wi-Fi, names, readings and plan and returns to setup. The same error anywhere else changes nothing. After 400 days it simply cannot sign in.
- **Owner change.** The Hub remembers the OWNER membership ID it paired under. A different, missing or second active owner in an accepted configuration, deregistration, a new installation or a new Hub identity ends every panel. An offline Hub cannot know; handover needs a removal at the property or a completed sync.
- **Restore.** Panel records are kept outside Home backups, and the Hub's restore always ends every panel. If the record file is missing, unreadable or behind the counter in the Hub's other security state, every panel is ended. These cannot notice an old image of the whole card being put back, because both go back together. So writing a card image is not a supported way to restore a Hub with panels: the procedure must end all panels as its first step, before the Hub joins a network. This limit is accepted, not solved. A panel whose correctly signed sign-in gets `401 SIGN_IN_REQUIRED` three times running from its pinned Hub offers **Pair again**. It erases nothing until a new pairing succeeds, and carries on by itself if the Hub knows it again.
- **Lost connection.** Controls stop at once and readings are greyed with their age. After 24 hours of **running** without a session the panel deletes rooms, readings and plan and shows only "Can't reach your Hub"; it stays paired. Time without power is not counted.
- **Cold start.** Saved rooms, readings and plan stay hidden until the panel has signed in and has a new snapshot, so unplugging it never extends what it shows.

## Floor plan

`{ schemaVersion, homeId, panelId, viewRevision, revision, floors: [{ level, areas: [{ areaId, x, y, width, height }] }] }`, on the Platform's 48 x 64 grid. Only chosen rooms, and only floors that hold one. The `ETag` covers Home, panel, plan revision and `viewRevision`; `If-None-Match` returns 304 only on an exact match, after access is checked. It drops a saved plan whose Home or panel differs, and never draws a room missing from the latest snapshot. It asks only at start-up, when the chosen rooms in a new snapshot differ, on "Refresh floor plan", or after `changed: floorplan`; after a failure, every 30 seconds. The Hub always answers a read from its own copy, so none of this causes a cloud call.

**Refresh.** Only a person's tap sends `POST /floorplan/refresh`, once, never repeated by itself. The Hub checks the session, answers `202 {}` at once and, at most once a minute for the whole Hub, asks the Platform for the plan. If this panel's rooms look different it sends `changed: floorplan`. Too soon, or no internet: still 202, and nothing happens. The panel ignores the answer and reads the Hub's copy as usual.

**Changes by themselves.** With a panel paired, the Hub puts `homePanelFloorplanV1: true` in its signed sync capabilities. The reply may then carry `floorplanVersion`, 64 hex characters that the database works out in one small query. The same value comes with a fetched plan. The Hub fetches only when it differs from the version it last fetched, and keeps its copy when it is missing. `floorplanDigest` in the fetched plan only proves the plan arrived whole. Loss of Home or authority clears the copy.

 A chosen room the plan does not place is shown on a page called "Other rooms", so a missing plan never stops control. The panel keeps the plan in memory only and does not need `If-None-Match`.

## Must be tested before a real home

Hub: CloudURL, loopback and forged-header requests; wrong, expired, replaced, reused, cancelled and parallel pairing; QR of one panel with the key of another; rooms changed mid-pairing; no secret in logs; altered transcript, key, pin, scope and proof; repeated confirm with a wrong pairing ID, after a removal, after authority is lost while the session stays active, and two at the same moment; operator signed out mid-pairing; replayed challenge; session expiry on an open socket; remove against sign-in, against a snapshot and against a waiting command; crash either side of the removal write; restored old records; normal and exceptional transfer, and deregistration; automatic then manual heating with an old command; a private device in a chosen room.
Panel: two Hubs, one of them false; wrong `hubProof` or `done`; redirect or plain HTTP; no snapshot on the pairing connection; conflicting pin generation; cold start without a clock; missed certificate change; `PANEL_REMOVED` from an unpinned Hub; rooms removed while a sheet is open; saved plan from another Home; lost command answer.

## Open before a real home

How the operator's browser trusts the Hub on the local network. The Hub's LAN certificate is its own, which phones warn about, and people open Hub OS through CloudURL today, where Cloudflare carries the traffic. Step 2 uses a local test certificate. The product needs one of: a local page browsers trust, or an explicit decision to accept the CloudURL page for this one request, as for Matter codes now.
