# Panel and Hub messages, version 1

**Draft 2, after Codex's first review; not agreed yet. Nothing in Hub OS implements this.** Examples are in `examples/`; all are made up. `node contract/check.cjs "../Hub OS/Dev"` checks them with the Hub's own validators and the panel's strict schema (`contract/schema.cjs`), including messages that must be refused.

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

The panel sends `X-Dinodia-Panel-Contract: 1`. Additions that an old panel can ignore keep version 1. Anything else is version 2, and the Hub serves both until no paired panel needs the old one. Panel software updates are separate later work.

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

The code goes from the Hub's screen to the panel, so it carries the operator's trust in this one Hub. A shared one-time secret proves both sides to each other; there is no custom number comparison.

1. In Hub OS a currently authorised operator opens **Add panel**, chooses rooms and a name. The Hub shows a random 12-character code (Crockford base32, 60 bits, three groups of four). It lasts 5 minutes, is held in memory only, and there is one at a time. Losing the operator session cancels it.
2. The panel finds Hubs by mDNS and lists them if there are several. This is a hint, not trust. The person types the code on the panel.
3. `POST /pairing` with the panel's public key and `panelNonce`. The Hub answers with `pairingId`, `hubNonce`, `binding` and the pins. The panel stops if `pins.current` is not the certificate it is connected to.
4. Both derive `K = PBKDF2-HMAC-SHA256(code, salt = panelNonce | hubNonce, 10 000 rounds, 32 bytes)`, the code in capitals without dashes, and the transcript hash `T` below.
5. The panel sends `confirm` with `panelProof = HMAC(K, "panel" | T)` and `signature` over `T` with its key. The Hub checks both, uses up the code and saves the panel in one step, then answers with `panelId`, `viewRevision` and `hubProof = HMAC(K, "hub" | T | panelId | viewRevision)`.
6. The panel saves nothing until `hubProof` is right. If not, it forgets everything and says "Couldn't confirm your Hub".

Because the certificate the panel sees is part of `T`, someone in between with another certificate fails both proofs, and cannot search 60 stretched bits in 5 minutes. Knowing a `pairingId` gives nothing: there is no status route. If the answer in step 5 is lost, the same `confirm` within the 5 minutes gets the same answer; after that the operator removes the unused panel and starts again.

Limits: `404` unless Add panel is open; 5 wrong proofs end it; 4 attempts open at once; 4 KB per message.

**Encoding.** `T = SHA-256` of, in order: `dinodia-panel-pairing-v1`, `pairingId`, `hubId`, `installationId`, `homeId`, `identityGeneration`, panel public key, current pin, current pin generation, next pin or empty, next generation or empty, `panelNonce`, `hubNonce`. Every part, here and below, is a 4-byte big-endian length then its bytes. Text and pins are UTF-8, numbers are decimal text, keys and nonces are raw. The labels `panel` and `hub` in the proofs, and what follows them, use the same parts encoding. Nonces are 32 random bytes. Keys are ECDSA P-256 as SPKI DER; signatures are SHA-256, 64-byte `r|s`. Binary fields are base64url without padding. Pins keep the Hub's own form, `sha256/<base64>` of the certificate's SPKI.

## Session

The panel signs the parts `dinodia-panel-session-v1`, `hubId`, `installationId`, `homeId`, `identityGeneration`, `panelId`, `challengeId`, `nonce`. A challenge lasts 60 seconds, works once and belongs to one panel. A session is 32 random bytes, lasts 10 minutes, lives in the Hub's memory (so a restart ends it) and is checked against current policy on every request. A panel that does not exist gets the same challenge reply as one that does.

## Certificate

- The panel trusts by pin only. It does not use its clock, so a cold start without internet works; the pin, not the date, is what was proved at pairing. A certificate that matches no saved pin is refused, always.
- Each session answer carries `pins`: `current` and `next`, each with its certificate `generation`. The panel saves a `next` only from a session on a connection that matched a saved pin, and only if its generation is higher than any it holds.
- When a connection first matches `next`, it becomes `current` and the old one is deleted in the same write. Generations never go back.
- A panel that missed the change, or whose Hub was replaced, says so and pairs again. The Hub does not wait for panels before changing its certificate, and today's tenant and Platform gate stays as it is.

## Removal

- **Remove panel** in Hub OS needs an authorised operator on the local network. The Hub writes the removal to disk first, then ends challenges, sessions and streams, then refuses waiting commands, and only then says "Removed". A command already sent to a device may finish. A crash before the write means not removed and the screen says so.
- Panel records and removals live in a protected file outside Home backups. That does not survive putting back an old card image, so if the Hub cannot show its records are current (its counter is behind the one kept with its other security state, or either is missing), every panel must pair again. Sessions never survive a restart in any case.
- Owner change: the Hub remembers the OWNER membership ID it paired under. A different, missing or second active owner in an accepted configuration, deregistration, a new installation or a new Hub identity ends every panel. A Hub that is offline cannot know; handover needs a removal at the property or a completed sync.
- A removed panel is told `PANEL_REMOVED` only in answer to a correctly signed sign-in. The panel obeys it only on a connection matching its saved pin, then erases its key, pins, Wi-Fi, names, readings and plan and returns to setup. The same error anywhere else changes nothing.
- Lost connection: controls stop at once and readings are greyed with their age. After 24 hours without a session the panel hides and deletes rooms, readings and plan and shows only "Can't reach your Hub"; it stays paired. The panel counts its own running time and saves the count hourly, so restarting it does not start the 24 hours again.

## Floor plan

`{ schemaVersion, homeId, panelId, viewRevision, revision, floors: [{ level, areas: [{ areaId, x, y, width, height }] }] }`, on the Platform's 48 x 64 grid. Only chosen rooms, and only floors that hold one. The `ETag` covers Home, panel, plan revision and `viewRevision`; `If-None-Match` returns 304 only on an exact match, after access is checked. The panel drops a saved plan whose Home or panel differs, and never draws a room missing from the latest snapshot. It asks only at start-up, on "Refresh floor plan", or after `changed: floorplan`.

## Must be tested before a real home

Hub: CloudURL, loopback and forged-header requests; wrong, expired, reused and parallel pairing; two panels racing for one code; altered transcript, key, pin and proof; operator signed out mid-pairing; replayed challenge; session expiry on an open socket; remove against sign-in and against a waiting command; crash either side of the removal write; restored old records; normal and exceptional transfer, and deregistration; automatic then manual heating with an old command; a private device in a chosen room.
Panel: wrong Hub chosen; wrong `hubProof`; cold start without a clock; missed certificate change; `PANEL_REMOVED` from an unpinned Hub; rooms removed while a sheet is open; saved plan from another Home; lost command answer.
