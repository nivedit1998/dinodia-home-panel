# Panel and Hub messages, version 1

**Draft for Codex's review. Nothing in Hub OS implements this yet.** Examples are in `examples/`; all are made up. `node contract/check.cjs "../Hub OS/Dev"` checks them with the Hub's own validators.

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

Panel limits today: 8 tiles and 3 heaters per room, 4 controls beyond the standard ones, 6 choices per control, no free text. The Hub should not trim to these.

The panel sends `X-Dinodia-Panel-Contract: 1`. Additions that an old panel can ignore keep version 1. Anything else is version 2, and the Hub serves both until no paired panel needs the old one. Panel software updates are separate later work.

## Routes

Prefix `/api/dinodia/panel/v1`. All but pairing and session need `Authorization: Bearer <session>`.

| Route | Purpose | Example |
|---|---|---|
| `POST /pairing`, `POST /pairing/{id}/reveal`, `GET /pairing/{id}` | First connection | `pairing-*.json` |
| `POST /session/challenge`, `POST /session` | Signed sign-in, renewed without internet | `session-*.json` |
| `GET /snapshot` | Everything this panel may see | `snapshot.json` |
| `GET /events?after=N` (WebSocket) | Changes | `event-*.json` |
| `POST /commands` | One request | `command*.json` |
| `GET /floorplan` | Rooms by floor | `floorplan.json` |

Errors use the Hub's existing `{ "error": { code, message, requestId, retryable } }`.

## Snapshot

As `/api/dinodia/v1/snapshot` with evidence version 2, plus `data.panel`: `panelId`, `name`, `policyRevision`.

- Only active chosen areas, and permanent property devices in them. Tenant devices never appear, nor any trace of them.
- Names are final: area `overrideName`, or null to use `originalName`; device `name` is override, then customer label, then technical label. `name` is new and exists only here.
- A control the panel may not operate has `writable: false` with a reason: `automatic_heating` (only the boiler mapped to the enabled controller) or `panel_view_only` (locks). There is no separate boiler flag.
- No area chosen: a valid snapshot with empty lists.

## Events

- State change and command result: as today, scoped to this panel.
- `{ "changed": "catalog" }`: re-read the snapshot. Sent once, after commit, for a rename, move, add, remove, room choice or automatic-heating change. It does not say what changed.
- `{ "changed": "floorplan" }`: optional; only when the Hub already knows. Never causes a cloud call.
- Close `4409`: cursor lost, re-read the snapshot. Close `4401`: sign in again. `PANEL_REMOVED` on sign-in: erase and return to setup.
- Sequence numbers may skip (the panel is not told about things it may not see). A skip is not an error.

## Commands

As a `dinodia.v1` command with `panelId` in place of `homeMembershipId`. `idempotencyKey` and receipts belong to the panel, apart from tenants'.

- Refused at dispatch if the room, device, `descriptorRevision`, writability or automatic heating changed since.
- `accepted` then `applied`, `failed` or `denied`. `applied` is not proof: the tile settles when the device reports the value.
- The panel never sends anything it could not send at once: nothing is queued or repeated after a lost connection.

## Pairing

The panel shows six digits and the operator types them into Hub OS, as on today's setup screens. The digits also prove that nobody sits between the two.

1. In Hub OS a currently authorised operator opens **Add panel** (5 minutes, single use), chooses rooms and a name.
2. The panel finds Hubs by mDNS. If there are several, it lists them by serial for the person to choose.
3. Panel: `POST /pairing` with its public key and `commitment = SHA-256(panelNonce)`. The Hub answers with `pairingId` and `hubNonce`.
4. Panel: `reveal` with `panelNonce`. The Hub checks it against the commitment.
5. Both work out the digits: first 8 bytes of `SHA-256("dinodia-panel-pairing-v1" | pairingId | panelPublicKey | hubSpkiPin | panelNonce | hubNonce)` modulo 1,000,000. Each part is a 4-byte big-endian length then its bytes: UTF-8 for the two strings, raw bytes for the rest. `hubSpkiPin` is the certificate the panel actually saw.
6. The operator types the panel's digits. A match grants access. One wrong try ends the pairing.
7. The panel keeps the Hub ID, Home ID, current and next certificate pins, and then asks the person to check that Hub OS says "Connected".

Keys are ECDSA P-256; the private key never leaves the panel. Sign-in signs `"dinodia-panel-session-v1" | hubId | panelId | challengeId | nonce`, encoded as in step 5. Challenges last 60 seconds and work once; sessions last 10 minutes and are checked against current policy on every request.

`nextSpkiPin` comes with every session, so a panel learns of a new certificate before it is used. A panel that missed it pairs again. There is no way to skip the certificate check.

Removal, new owner, deregistration, Hub replacement, and a restore that cannot prove its panel records are current all end the panel's access.

## Floor plan

`{ homeId, revision, floors: [{ level, areas: [{ areaId, x, y, width, height }] }] }`, on the Platform's 48 x 64 grid. Only chosen rooms, and only floors that hold one. `If-None-Match` with the last `ETag` returns 304. The ETag covers the plan revision **and** `policyRevision`, so changing rooms always refreshes it. The panel shows its saved copy first and asks only at start-up, on "Refresh floor plan", or after `changed: floorplan`.

## Questions for Codex

1. Does the commit-then-reveal pairing hold up, including against a false Hub on the same Wi-Fi? Is step 7's check enough for the panel's side?
2. Are `writable: false` plus `unsupportedReason` right for the boiler, instead of a new field? It leaves `descriptorRevision` alone.
3. Can panel events use the existing sequence with skips, or must they have their own?
4. Is `name` on the device acceptable in a panel-only projection, given that the shared validator refuses extra keys?
5. Which existing signal proves an owner change to the Hub?
6. Is separate storage for panel records, outside Home backups, practical now?
