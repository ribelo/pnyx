# Open Agent-WM & Voice-Era Protocol Specification (v1)

**Status:** Normative v1 (`agent-wm.v1`)
**Reference implementations:** [`bleed`](https://github.com/ribelo/bleed) (full Wayland desktop compositor) and [`argos`](https://github.com/ribelo/argos) (headless Agent-WM daemon).

This specification defines a vendor-neutral, capability-negotiated control protocol for Wayland compositors and headless desktop servers that host isolated AI agent workspaces and zero-focus-steal voice routers. Any compositor, headless runner, AI agent harness, or voice daemon can implement the Core Profile without lock-in to a specific compositor, language, or runtime.

---

## 1. Design Principles

1. **Identity equals socket.** A server derives the caller's principal (`human` on World `1`, or `agent` on World `N >= 2`) from the Unix domain control socket the client connected to. Callers cannot escalate principals through request parameters.
2. **Capability negotiation first.** Clients call `hello` to discover the caller principal, World ID, and supported capabilities before invoking optional extensions.
3. **Zero focus theft.** Addressing a window by ID or phonetic handle (`UtteranceLease`, semantic status, captures, Stage) must never steal real Human keyboard or pointer focus unless the Human explicitly invokes a focus action.
4. **Canonical vs. Presented capture separation.** Agents, DVR recorders, and filtered Stage casts receive pre-effect, unwarped, un-blooded, redacted `Canonical` output; visual spectacle effects and the Human Filmstrip overlay belong strictly to `Presented` Human frames.
5. **Flat MCP tool schemas.** Every MCP tool schema mirroring this protocol MUST use a flat top-level JSON Schema `object` with `additionalProperties: false` and MUST NOT use top-level `oneOf`, `anyOf`, or `allOf`.

---

## 2. Transport, Framing, and Errors

### 2.1 Control Socket (JSON-RPC 2.0)

- Transport: `AF_UNIX` `SOCK_STREAM` socket.
- Framing: newline-delimited JSON-RPC 2.0 (`\n`-terminated UTF-8 requests and responses).
- Binary frame transfer (optional, e.g. `shot`, `dvr_frame`): single request carrying an `SCM_RIGHTS` sealed memfd in ancillary control data alongside the JSON metadata reply.
- Strict input validation: unknown parameter fields MUST be rejected with `-32602` (`InvalidParams`) across every protocol endpoint (including zero-argument endpoints receiving `{ "unknown": 1 }`).

### 2.2 Standard Error Codes

| Code | Name | Meaning |
|---:|---|---|
| `-32602` | `InvalidParams` | Malformed JSON, unknown fields, unsupported `hello` capability, invalid range/TTL, unknown or expired utterance lease, bad enum/mode |
| `-32001` | `PendingPermission` | Action requires Human approval; returns `req_id` without blocking the compositor loop |
| `-32002` | `UnknownOutput` | Output ID does not exist |
| `-32003` | `UnknownWindow` | Window ID or phonetic handle does not exist or is invisible to the caller principal |
| `-32004` | `BlockedByTakeover` | Target client is currently locked by Human Takeover |
| `-32005` | `CaptureFailed` | Pixel capture or frame export failed |
| `-32006` | `BackendFailed` | Runtime/principal/state constraint: `Busy`, `SessionLocked`, `WorldFrozen`, `permission denied`, `human control required`, or disabled subsystem |
| `-32007` | `UnknownWorld` | World ID does not exist or is outside the caller's principal boundary |
| `-32008` | `LeaseConflict` | `{with: input_lease or utterance_lease, holder: self or other, free_seats: [u32]}` |
| `-32009` | `LeaseEnded` | `{reason}`; unknown, foreign or evicted grants all say `ended` |
| `-32010` | `Stale` | `{win_id, expected_seq, seq}` |
| `-32011` | `NotLeasable` | `{reason}`; never fall back to another seat |
| `-32012` | `NotBound` | `{seat, missing: [str]}` lists missing client devices |
| `-32013` | `Leased` | `{win_id}`; legacy input conflicts with a lease |

### 2.3 MCP Surface

Servers exposing MCP over stdio (`bleed mcp`, `argos mcp`) mirror the control-socket verbs with a server prefix (`bleed_*`, `argos_*`, or neutral `wm_*`):

- Every tool `inputSchema` MUST be a flat JSON Schema object (`"type": "object"`, `"additionalProperties": false`) with NO top-level `oneOf`, `anyOf`, or `allOf`.
- Every MCP tool call enforces the exact same socket-derived principal isolation, `block_out` redaction, Takeover guard, and World Freeze guards as the control socket.
- Successful tool replies return JSON-encoded text content matching the corresponding JSON-RPC result object; protocol errors return MCP tool error payloads carrying the JSON-RPC error code and message.
- Binary frame tools (such as `bleed_dvr_frame`) write the sealed memfd/frame to a private temporary path valid until the next frame request or session exit, returning the frame metadata plus the local path.

---

## 3. Capability Negotiation (`hello`)

Every conforming server MUST implement `hello`.

### Request
```json
{ "client": "optional-client-name", "wants": ["scene_graph.v1", "handles.phonetic.v1"] }
```

### Response
```json
{
  "principal": "human",
  "world_id": 1,
  "capabilities": [
    "scene_graph.v1",
    "handles.phonetic.v1",
    "utterance_lease.v1"
  ]
}
```

### Rules
- `principal` MUST be `"human"` when `world_id == 1` and `"agent"` when `world_id >= 2`.
- If `wants` includes any capability not in `capabilities`, the server MUST fail with `-32602` (`InvalidParams`) naming the unsupported capability.
- `capabilities` MUST reflect live principal and runtime state (for example, `agents.v1`, `world.freeze.v1`, and `spectacle.v1` are never advertised to `agent` callers).

### Standard Capability Identifiers

| Capability | Profile | Description |
|---|---|---|
| `scene_graph.v1` | **Core** | `scene_graph` semantic window graph + `set_window_status` |
| `handles.phonetic.v1` | **Core** | 2,352-word spoken phonetic handles with 8-allocation quarantine |
| `utterance_lease.v1` | **Core** | Zero-focus-steal `lease_acquire`/`update`/`commit`/`abort`/`events` |
| `seats.v1` | Extension | World-scoped seat discovery |
| `input_lease.v1` | Extension | Scoped input grants, renewal, batches and end events |
| `actions.v1` | Extension | Canonical `actions` catalog + `action` reducer |
| `dry_run.v1` | Extension | Non-mutating action/batch preview (`dry_run: true`) |
| `undo.v1` | Extension | Bounded desk/layout undo & redo ring (`LayoutUndo` / `LayoutRedo`) |
| `batch.commit_gate.v1` | Extension | Atomic multi-window layout/resize `batch` with `CommitGate` latching |
| `agents.v1` | Extension | Multi-World management (`peek`, `takeover`, `release`, `rehome`, HUD permission asks) |
| `dvr.v1` | Extension | Event-driven 2-tier Agent DVR (`dvr_list`, `dvr_step`, `dvr_stats`, `dvr_frame`) + GPU Filmstrip (`DvrScrub`/`DvrClose`) |
| `stage.v1` | Extension | Capture-only synthetic `Stage` output (`stage_set`/`add`/`remove`/`clear`/`status`) |
| `world.freeze.v1` | Extension | Cgroup v2 World pause/resume (`world_freeze`, `world_thaw`) |
| `spectacle.v1` | Extension | Human-only visual transitions (`spectacle_set`/`pulse`/`demo`/`status`) |

---

## 4. Core Profile (Required by Full Compositors and Headless Daemons)

Any server claiming `agent-wm.v1` conformance (both full compositors like `bleed` and headless runners like `argos`) MUST implement Sections 3, 4.1, 4.2, and 4.3.

### 4.1 Phonetic Handles (`handles.phonetic.v1`)

Every live window is assigned a stable, human-speakable handle from a deterministic 2,352-word vocabulary built from 48 distinct single words:

```text
amber, birch, cedar, delta, ember, flint, grove, heron, ivory, jasper, kelp, lark,
maple, north, opal, pine, quartz, river, slate, thorn, umber, vale, willow, xenon,
yarrow, zinc, alder, basil, coral, dune, fern, glint, hazel, indigo, juniper, kauri,
lotus, moss, nova, olive, prism, quill, reed, sage, topaz, verge, wren, yew
```

- Slots `0..47` map to the 48 single words in order.
- Slots `48..2351` map to hyphenated pairs `<words[i / 48]>-<words[i % 48]>` where `i = slot - 48`.
- **Quarantine:** When a window closes, its slot MUST remain retired for at least 8 subsequent handle allocations before reuse, and MUST NOT be reused while pinned by a pending permission ask or active `UtteranceLease`.
- **Overflow (>2,352 simultaneous slots):** If all 2,352 slots are occupied, the allocator reclaims the oldest retired slot not currently pinned by a live Ask or active `UtteranceLease`. If all 2,352 slots are simultaneously live or pinned, the window falls back to `""` (empty handle) and remains addressable by numeric `win_id`.
- **Addressing:** Methods accepting `{ win_id?, handle? }` accept either identifier (case-sensitive canonical handle). Supplying neither fails with `-32602`; an unknown or invisible target fails with `-32003`.

### 4.2 Semantic Scene Graph (`scene_graph.v1`)

#### `scene_graph`
- **Params:** `{ "world_id"?: u64, "include"?: ["neighbors" | "painting_fps"] }` (unknown fields or unknown `include` tokens MUST fail with `-32602`).
- **Reply:** `{ "windows": [GraphWindow] }`
- **GraphWindow fields:**
  ```json
  {
    "win_id": 1,
    "handle": "amber",
    "world_id": 1,
    "output_id": 1,
    "workspace_id": 1,
    "app_id": "editor",
    "title": "main.blood",
    "rect": { "x": 0, "y": 0, "w": 640, "h": 800 },
    "target_rect": { "x": 0, "y": 0, "w": 640, "h": 800 },
    "layout": {
      "kind": "Scrolling",
      "column": 0,
      "slot": 0,
      "floating": false,
      "fullscreen": false,
      "minimized": false,
      "tabbed": false
    },
    "focused": true,
    "tags": [],
    "idle_ms": 42,
    "ask_pending": false,
    "anr": false,
    "status": null,
    "neighbors": { "left": null, "right": 2, "up": null, "down": null },
    "painting_fps": 60
  }
  ```
  `neighbors` and `painting_fps` MUST be omitted unless explicitly requested in `include`.
- **Isolation & `world_id` validation:**
  - An `agent` caller receives ONLY windows in its own World and, on compositors offering permission-mediated Human targeting, non-`block_out` Human World `1` windows; it NEVER sees windows belonging to other Agent Worlds (`world_id >= 2 && world_id != caller`) or windows protected by `block_out: ["agent"]` (including swallowed children).
  - If `world_id` is explicitly supplied and does not exist on the server, or is outside the caller's permitted Worlds (e.g. an Agent on World 2 querying World 3 or World 99), the server MUST fail with `-32007` (`UnknownWorld`).

#### `set_window_status`
- **Params:** `{ "win_id"?: u64, "handle"?: str, "status": str | null }` (`status` max 128 bytes; unknown fields fail with `-32602`).
- **Reply:** `{ "changed": bool }`
- **Behavior:** Sets or clears the semantic status string visible in `scene_graph` (and ambient border telemetry if supported). Enforces caller principal isolation (`-32003` / `-32006`) and `block_out` visibility.

### 4.3 Utterance Lease (`utterance_lease.v1`)

Enables voice routers and AI assistants to stream partial transcripts and commit final text directly into a target window **without moving real Human focus** and **without touching the system clipboard**.

- **Bounds:** Default TTL `15,000 ms`, maximum TTL `60,000 ms`, maximum text payload `16,384 bytes`, deferred human-typing idle threshold `300 ms`.
- **Single-lease-per-window:** Acquiring a second lease on a window that already has an active lease fails with `Busy` (`-32006`).
- **Delivery modes:**
  - `live`: target client has no conflicting sibling surface focused or leased; compositor spoofs `wl_keyboard.enter` + `zwp_text_input_v3.enter` on the target without altering `xdg_toplevel` `activated` state, leaving real focus, or republishing clipboard selection.
  - `deferred`: another window of the same Wayland client holds real focus or another active lease; commits buffer and deliver cleanly once the sibling lease ends or Human typing pauses for `>= 300 ms`, restoring real focus afterward.
- **Sinks:** `text_input` (`zwp_text_input_v3` preedit + commit), `keymap` (temporary Unicode keymap fallback with clean XKB + modifier restore), or `pending`. Clipboard paste is strictly forbidden.
- **Revalidation:** Every tick, sync, rehome, update, and commit revalidates principal ownership, visibility, `block_out`, Takeover lock (`-32004`), session lock (`-32006`), TTL expiry (checked BEFORE renewing), and freeze state (`-32006`) of BOTH target and caller Worlds.

#### Methods
1. **`lease_acquire`**
   - Params: `{ "win_id"?: u64, "handle"?: str, "ttl_ms"?: u32 }`
   - Reply: `{ "lease_id": u64, "win_id": u64, "handle": str, "delivery": "live"|"deferred", "sink": "text_input"|"keymap"|"pending", "ttl_ms": u32 }`
2. **`lease_update`**
   - Params: `{ "lease_id": u64, "partial": str }`
   - Reply: `null` (or `{ "ok": true }`) — checks expiry before refreshing TTL and streams preedit to `text_input` or HUD preview.
3. **`lease_commit`**
   - Params: `{ "lease_id": u64, "text": str }`
   - Reply: `{ "lease_id": u64, "delivered": bool, "deferred": bool, "sink": "text_input"|"keymap"|"pending" }`
4. **`lease_abort`**
   - Params: `{ "lease_id": u64 }`
   - Reply: `null` (or `{ "ok": true }`) — detaches lease immediately without committing text and records `"aborted"`.
5. **`lease_events`**
   - Params: `{}`
   - Reply: `{ "events": [{ "lease_id": u64, "win_id": u64, "reason": str, "owner_world": u64 }] }` (bounded to 64 recent entries, scoped to caller principal).

#### Standard `LeaseEnded` Reasons
`committed`, `aborted`, `expired`, `target_gone`, `preempted`, `human_busy`, `session_locked`, `world_frozen`, `no_text_sink`, `taken_over`, `revoked`.

---

## 5. Full Compositor Extensions

Servers advertising any extension capability in `hello` MUST satisfy its normative wire schema and error contract.

### 5.1 Canonical Actions, Dry-Run & Layout Undo (`actions.v1`, `dry_run.v1`, `undo.v1`)

#### Tagged-Union `BleedAction` Wire Format
Unit variants are bare strings. Variants with fields use a single key whose value is an object. Each element below is one action; use `Chain` to send several as one action.

```json
[
  "LayoutUndo",
  "LayoutRedo",
  "ToggleOverview",
  "DvrClose",
  { "SetWorkspaceLayout": { "layout": "Dwindle" } },
  { "DvrScrub": { "world_id": 2, "delta": -1 } },
  { "LeaseAcquire": { "win_id": 1, "ttl_ms": 5000 } },
  { "SetSpectaclePreset": { "preset": "Visceral" } },
  { "Chain": { "actions": ["FocusNext", { "AdjustColumnWidth": { "delta_pct": 10 } }] } }
]
```

#### `actions`
- **Params:** `{}` (unknown fields rejected with `-32602`).
- **Reply:** `[ActionSpec]` where each entry has `{ "name": str, "bind": str, "category": str, "undoable": bool, "description": str, "args_schema": { "type": "object", "properties": {...}, "required": [...], "additionalProperties": false } }`.

#### `action`
- **Params:** `{ "action": <BleedAction>, "dry_run"?: bool }`
- **Reply (`ControlActionResult`):** `{ "applied": bool, "dry_run": bool, "changed": bool, "overview": bool, "zoom": f64, "undo_depth": u64, "redo_depth": u64, "focused": u64 | null, "tiles": [...] }`
- **Rules:**
  - `dry_run: true` MUST NOT mutate desk state, enqueue permission asks, or consume grants.
  - Human-only actions (`RunScript`, `ResolvePermission`, `Takeover`, `SwitchVt`, `Stage*`, `FreezeWorld`, `SetSpectaclePreset`, `TriggerBloodPulse`, `DemoBloodExplosion`, `DvrScrub`, `DvrClose`, etc.) MUST fail with `-32006` (`BackendFailed`: `"human control required"`) for `agent` principals even inside `Chain` or `dry_run`.
  - `LayoutUndo` / `LayoutRedo` operate over a bounded desk history ring, grouping contiguous mutations inside nested `Chain` actions into one undo step.

### 5.2 Atomic Resize Batch (`batch.commit_gate.v1`)

#### `batch`
- **Params (`DeskBatch`):**
  ```json
  {
    "ops": [
      { "target_win_id": 1, "action": { "SetWorkspaceLayout": { "layout": "Dwindle" } } },
      { "target_handle": "birch", "action": { "AdjustColumnWidth": { "delta_pct": 10 } } }
    ],
    "dry_run": false,
    "timeout_ms": 150
  }
  ```
- **Reply (`DeskBatchReply`):**
  ```json
  {
    "dry_run": false,
    "changed": true,
    "gated_windows": [1, 2],
    "windows": [
      {
        "win_id": 1,
        "rect": { "x": 0, "y": 0, "w": 640, "h": 800 },
        "target_rect": { "x": 0, "y": 0, "w": 640, "h": 800 },
        "focused": true
      }
    ]
  }
  ```
- **Rules:** `dry_run: true` previews target rects and sends zero Wayland configure bytes. Live execution latches affected surfaces behind a Wayland `CommitGate` until matching configure serials commit (or `timeout_ms` expires with clean top-left cropping for laggards), recording a single reversible undo step.

### 5.3 Multi-World Agent Isolation & Permissions (`agents.v1`)
- **`peek` (Human-only):** `{ "world_id": u64, "output_id"?: u64 }` -> `null` (`world_id == 1` clears active peek).
- **`takeover` / `release` (Human-only):** `{ "client_id": u64 }` -> `null`. Locks/unlocks an entire Wayland client connection so Agent input/leases fail with `-32004` (`BlockedByTakeover`).
- **`rehome`:** `{ "client_id": u64, "target_world_id": u64 }` -> `null`. Moves a client connection between Worlds after cleanly releasing active pointers/drags/leases (requires Human approval `-32001` from Agent callers; fails with `-32006 WorldFrozen` if either source or destination World is frozen).
- **`pending_permissions`:** `{}` -> `[{ "req_id": u64, "world_id": u64, "operation": str, "win_id": u64 | null }]`.
- **`resolve_permission` (Human-only):** `{ "req_id": u64, "decision": "once"|"session"|"always"|"deny" }` -> `null`.

### 5.4 Event-Driven 2-Tier Agent DVR & GPU Filmstrip (`dvr.v1`)

#### DVR Wire RPCs
- **`dvr_list`:** `{ "world_id": u64, "since_seq"?: u64, "kinds"?: [str], "limit"?: u64 }` -> `{ "items": [WireBookmark], "evicted_before_seq": u64, "next": u64 | null }`
  where `WireBookmark` is `{ "seq", "world_id", "t_ns", "kind", "journal_ordinal", "action_name", "win_id", "handle", "cursor", "damage", "is_key", "bytes" }`.
- **`dvr_step`:** `{ "world_id": u64, "from_seq": u64, "direction": "prev"|"next", "kinds"?: [str] }` -> `{ "item": WireBookmark | null }`.
- **`dvr_stats`:** `{ "world_id": u64 }` -> `{ "world_id": u64, "bytes": u64, "budget_bytes": u64, "entries": u64, "gops": u64, "span_ms": u64, "evicted_before_seq": u64, "hot_thumbnails": u64 }`.
- **`dvr_frame` (single request with `SCM_RIGHTS`):** `{ "world_id": u64, "seq": u64, "format"?: "rgba8"|"png" }` -> `{ "seq", "world_id", "width", "height", "format", "bytes", "blake3", "memfd_attached": true }`.
- **Security:** Event/damage-driven capture strictly from `Canonical` pre-spectacle tap (never `Presented`); immediate redaction purge on `block_out` rule changes and World close/reuse; all DVR reads/exports fail with `-32006 SessionLocked` while locked; Agent callers can query ONLY their own World (`-32007 UnknownWorld` for any other World).

#### Live GPU Filmstrip Contract
- Controlled by Human-only `BleedAction` verbs `DvrScrub { world_id: u64, delta: i32 }` (opens or steps the hot GPU thumbnail strip backward/forward through recorded DVR bookmarks) and `DvrClose` (dismisses the overlay).
- **Strict isolation:** The Filmstrip overlay renders exclusively on Human `Presented` frames (from Tier-1 hot VRAM thumbnails backed by Tier-2 pure-Blood tile-delta GOP frames). It MUST NEVER appear in `Canonical` captures, Agent screenshots, DVR recordings, or `Stage` casts, and MUST dismiss cleanly on session lock or World close.

### 5.5 Stage Synthetic Screencast Output (`stage.v1`)
- **`stage_set` (Human-only):** `{ "mode": "empty"|"windows"|"workspace"|"world", "win_ids"?: [u64], "handles"?: [str], "workspace_id"?: u64, "world_id"?: u64 }` -> `StageStatus`.
- **`stage_add` / `stage_remove` (Human-only):** `{ "win_id"?: u64, "handle"?: str }` -> `StageStatus`.
- **`stage_clear` (Human-only):** `{}` -> `StageStatus`.
- **`stage_status`:** `{}` -> `{ "config": { "enabled": bool, "width": u32, "height": u32, "refresh_mhz": u32 }, "mode": str, "win_ids": [u64], "workspace_id": u64 | null, "world_id": u64 | null }`.
- **Security:** Exposes a capture-only synthetic output projecting only explicitly selected visible windows, enforcing combined `Agent` + `Screencast` `block_out` rules and shared-buffer (DMA-BUF and SHM) alias blocking. Agent mutation calls MUST fail with `-32006` (`human control required`).

### 5.6 World Freeze (`world.freeze.v1`)
- **`world_freeze` / `world_thaw` (Human-only, `world_id >= 2`):**
  - Params: `{ "world_id": u64 }`
  - Reply: `{ "world_id": u64, "frozen": bool, "partial": bool }`
- **Rules:** Pauses Wayland socket dispatch and freezes the World's cgroup v2 slice (reporting `partial: true` if any foreign/unknown-PID client is connected), deferring outgoing seat leaves and frame callbacks until thaw, backed by an out-of-process thaw guard on compositor crash. Agent calls MUST fail with `-32006` (`human control required`); unknown/Human World IDs fail with `-32007` (`UnknownWorld`).

### 5.7 Literal Blood Visual Spectacle (`spectacle.v1`)
- **`spectacle_set` (Human-only):** `{ "preset": "off"|"subtle"|"crimson"|"visceral" }` -> `SpectacleStatus` (setting `"off"` clears active ghosts synchronously before returning).
- **`spectacle_pulse` (Human-only):** `{ "win_id"?: u64, "handle"?: str }` -> `SpectacleStatus`.
- **`spectacle_demo` (Human-only):** `{ "win_id"?: u64, "handle"?: str, "preset"?: "subtle"|"crimson"|"visceral" }` -> `SpectacleStatus` (non-destructive explosion demo leaving the window alive).
- **`spectacle_status` (Human-only):** `{}` -> `{ "preset": str, "close_explosion": bool, "map_surge": bool, "overview_veil": bool, "permission_pulse": bool, "active": bool, "ghosts": u64 }`.
- **Rules:** Strictly confined to `Presented` Human frames; zero cost and automatic return to `Tier0DirectScanout`/`Tier1Flat` once animations settle; zero leakage into `Canonical`, DVR, Stage, or redacted recordings. Agent calls MUST fail with `-32006` (`human control required`).

---

### 5.8 Concurrent seats and scoped input (`seats.v1`, `input_lease.v1`)

Negotiate both capabilities before use. The compositor advertises both even when concurrent Human seats are off. `hello.lease_owner` is `"principal"` in bleed (the control socket's World, never a request field) and `"connection"` in argos. Closing a one-shot bleed connection does not end a grant. Closing an argos connection does.

```toml
[agents]
enabled = true
worlds = ["research", "build"]
concurrent_seats = true  # default false
```

With both switches enabled, each Agent World has one additional real seat in Human World 1. They are static Wayland globals visible to all Human clients, not created per lease. Otherwise no extra seats appear. This is separate from the isolated Agent Worlds. Layout, repeat, pointer, selections, focus and drags on the primary seat belong to the Human.

#### Discovery and ownership

- `seats {world_id?}` defaults to the caller's World and returns `{world_id, focus_policy, seats: [{seat, name, primary, mine}]}`. Seat numbers are local to a World. In World 1 (`single_active`), an Agent sees only its assigned seat through this RPC. A foreign Agent World is not addressable.
- `input_lease_acquire {win_id?, handle?, seat?, classes, region?, ttl_ms?}` names exactly one window by id or handle. It returns `{grant_id, win_id, handle, seat, route, classes, region, ttl_ms, bound: {keyboard, pointer, text_input}, seq}`. Bleed also returns `support: "measured" | "unverified"`. The grant id is opaque, unique across the session's input and utterance leases.
- In World 1 an omitted seat means the caller's own agent seat. Only `real_seat` is valid. Explicit seat 0 fails with `primary_seat`, any other agent's with `foreign_seat`. `LeaseConflict.free_seats` is empty here. On the caller's isolated `per_client_spoofed` World, seat 0 defaults to `spoofed`; additional seats are `real_seat`. The reply always identifies the effective route.
- Bleed grants last 15,000 ms by default, range 1–60,000 ms. `input_lease_renew {grant_id, ttl_ms}` replaces the deadline from now and returns `{grant_id, ttl_ms}` without dropping holds. It cannot revive a grant. Argos can also issue an unlimited grant when TTL is omitted.

#### Admission and delivery

World 1 uses the `InputWindow` permission gate (default Ask, `PendingPermission` before delivery). Revalidate policy, takeover, lock, owner freeze and scope before dispatch. `NotLeasable` reasons include `concurrent_seats_off`, `session_locked`, `blocked`, `owner_world_frozen`, `shared_connection`, `x11` and `unsupported_toolkit`. Use isolated Worlds for Chrome and Electron. A missing required keyboard, pointer, text input, relative pointer or gesture binding returns `NotBound`. A binding does not prove that a toolkit routes input correctly. The measured app-id rows are foot, Mousepad and FeatherPad in independent processes; unknown apps are labelled unverified. Never redirect a refusal to the Human seat.

- `classes` is nonempty. `focus`, `keys` (including modifiers) and `text` share a keyboard domain. `motion`, `buttons`, `scroll`, `relative` and `gestures` share a pointer domain. The last two require an absolute pointer class. A single-active seat can hold only one grant per family. Across seats, one root permits only one keyboard grant; pointer regions must be disjoint. Each child toplevel needs its own grant.
- `region` is an optional half-open `{x,y,width,height}` in logical root coordinates with positive extents and signed 32-bit endpoints. No region means the entire root. Pointer event coordinates are relative to the shot origin; translate to the root and check every generated point, including drag steps, before sending anything.
- `input_lease_batch {grant_id, expect_seq?, events}` accepts 1–256 events and at most 4,096 UTF-8 bytes of typed text, no NUL. Each event has `kind`: `focus`, `key` (`key`, `action` tap/down/up, `mods`), `type` (`text`, `redact`), `pointer` (`pointer_kind` move/click/down/up/drag/scroll, `x,y`, `button`, `clicks` 1–3, `to_x,to_y`, `dx,dy`, click `mods`), `relative` (`dx,dy`), or `gesture` (`gesture`, `fingers`, `dx,dy`, `scale`, `rotation`, `cancelled`). No per-event routing or freshness. With `keys`, republish the grant's held modifiers before the first key/type/pointer. Text never uses a clipboard fallback.
- Check `expect_seq` once at admission. A future sequence, missing history, unknown damage or intersecting change is stale. An older sequence is valid only with a region and complete evidence that intervening damage missed it. Touching edges do not intersect.
- A JSON-RPC error means **zero input emitted**. Once delivery starts, including across yields, report `{applied, total, refused: null | {index, reason}, released, held, seq}`. Indices and complete applied prefixes count source events, not primitives. A refusal can occur within the indexed event; do not retry the whole batch. Both hold sets use `{keys: [u32], buttons: [u32]}`.

#### End, preemption and presentation

`input_lease_release {grant_id}` returns `{released}`. Human-only `agent.revoke {grant_id}` returns `null` and ends that grant as `human_revoked`, as does the matching bind. Human key or button presses inside the leased scope preempt before delivery (`preempted`); motion alone does not. Lock, takeover, policy withdrawal, disabling concurrent seats, owner freeze or closure, target loss, rehome and seat removal terminate affected grants and release holds exactly once. No automatic resume.

`input_lease_events {after?}` defaults to zero and returns `{cursor, events: [{cursor, grant_id, win_id, reason}]}`. Each owner retains the last 64 ends, first reason wins, with cursors strictly greater than `after`. Closing a World discards its history before id reuse. Reasons include `released`, `revoked`, `expired`, `target_gone`, `client_gone`, `client_rehomed`, `seat_removed`, `world_removed`, `owner_world_frozen`, `owner_world_closed`, `taken_over`, `session_locked` and `policy_revoked`.

The Human's Presented frame alone shows a muted World-labelled cursor and non-interactive scope outline, clipped to the target, hidden while locked and suppressed over unrelated direct-scanout fullscreen content. No capture, Stage or DVR frame includes them; same-World activity adds DVR bookmarks only. Hidden leased targets keep normal frame pacing. Agent move/resize requests cannot start Human drags; newly mapped unfocused sibling windows, fullscreen and activation requests must not take Human focus.

#### Same-World support and measured scope

| Target | Evidence or route |
| --- | --- |
| foot, independent processes | Nested run: both agent seats typed and dragged while seat0 typed and moved a third foot. |
| Mousepad, independent process | Same run with Mousepad on seat2. End collapsed the drag selection before typing. Ctrl+S saved the exact expected bytes. |
| FeatherPad, independent process | Measured in the toolkit matrix, not the nested three-client run. Sibling windows sharing a connection are not equivalent. |
| Chrome, Electron, X11 | Use an isolated Agent World, never seat0 fallback. |
| Other app IDs | Unverified even if all required devices bind. |

A headless parent drove the nested compositor through its real Wayland seat. In each run W2 and W3 each issued 12 drags and typed 12 characters. The Human moved a floating foot by (80, 20) pixels with Mod+left drag while typing 12 characters. All three readbacks matched exactly. During agent activity the Human client trace contained only the expected 24 character key events and two Alt transitions, with no keyboard or pointer leaves. This tests separate connections, not concurrent editing in one toolkit process.

Each visible scope has a 2 px outline and a matching World-tagged arrow. Use the Human socket method `agent.revoke` or the bind action `agent-revoke 7` for grant 7. A hidden leased window remains paced even on an inactive workspace.

---

## 6. Conformance Verification

Run the built-in protocol conformance suite against any Unix control socket speaking `agent-wm.v1`:

```sh
bleed conformance --socket /path/to/control.sock [--json] [--allow-empty]
```

The runner negotiates `hello`, verifies all Core Profile invariants (`hello` negative capability check, strict unknown-field `-32602` enforcement, `scene_graph` + foreign `world_id` `-32007` check, `handles.phonetic.v1`, `set_window_status`, `utterance_lease.v1` including `lease_update`, `lease_commit`, `lease_abort`, and `lease_events`), and verifies every advertised extension capability (plus Human-only `-32006` refusal on Agent sockets). By default, exiting `0` requires all checks to pass with zero failures and zero skips (pass `--allow-empty` to permit skipping window-dependent checks on an intentionally empty session).
