# Open Agent-WM & Voice-Era Protocol Specification (v1)

**Status:** Normative v1 (`agent-wm.v1`)
**Reference implementations:** [`bleed`](https://github.com/ribelo/bleed) (full Wayland desktop compositor) and [`argos`](https://github.com/ribelo/argos) (headless Agent-WM daemon).

This specification defines a vendor-neutral, capability-negotiated control protocol for Wayland compositors and headless desktop servers that host isolated AI agent workspaces and zero-focus-steal voice routers. Any compositor, headless runner, AI agent harness, or voice daemon can implement the Core Profile without lock-in to a specific compositor, language, or runtime.

---

## 1. Design Principles

1. **Identity equals socket.** A server derives the caller's principal (`human` on World `1`, or `agent` on World `N >= 2`) from the Unix domain control socket the client connected to. Callers cannot escalate principals through request parameters.
2. **Capability negotiation first.** Clients call `hello` to discover the caller principal, World ID, and supported capabilities before invoking optional extensions.
3. **Zero focus theft.** Addressing a window by ID or phonetic handle (`UtteranceLease`, semantic status, captures, Stage) must never steal real Human keyboard or pointer focus unless the Human explicitly invokes a focus action.
4. **Canonical vs. Presented capture separation.** Agents, DVR recorders, and filtered Stage casts receive pre-effect, unwarped, un-blooded, redacted `Canonical` output; visual spectacle effects belong strictly to `Presented` Human frames.
5. **Flat MCP tool schemas.** Every MCP tool schema mirroring this protocol MUST use a flat top-level JSON Schema `object` with `additionalProperties: false` and MUST NOT use top-level `oneOf`, `anyOf`, or `allOf`.

---

## 2. Transport, Framing, and Errors

### 2.1 Control Socket (JSON-RPC 2.0)

- Transport: `AF_UNIX` `SOCK_STREAM` socket.
- Framing: newline-delimited JSON-RPC 2.0 (`\n`-terminated UTF-8 requests and responses).
- Binary frame transfer (optional, e.g. `shot`, `dvr_frame`): single request carrying an `SCM_RIGHTS` sealed memfd in ancillary control data alongside the JSON metadata reply.
- Strict input validation: unknown parameter fields MUST be rejected with `-32602` (`InvalidParams`).

### 2.2 Standard Error Codes

| Code | Name | Meaning |
|---:|---|---|
| `-32602` | `InvalidParams` | Malformed JSON, unknown fields, unsupported `hello` capability, invalid range/TTL, unknown or expired lease |
| `-32001` | `PendingPermission` | Action requires Human approval; returns `req_id` without blocking the compositor loop |
| `-32002` | `UnknownOutput` | Output ID does not exist |
| `-32003` | `UnknownWindow` | Window ID or phonetic handle does not exist or is invisible to the caller principal |
| `-32004` | `BlockedByTakeover` | Target client is currently locked by Human Takeover |
| `-32005` | `CaptureFailed` | Pixel capture or frame export failed |
| `-32006` | `BackendFailed` | Runtime constraint (`Busy`, `SessionLocked`, `WorldFrozen`, `permission denied`, `human control required`) |
| `-32007` | `UnknownWorld` | World ID does not exist or is outside the caller's principal boundary |

### 2.3 MCP Surface

Servers exposing MCP over stdio (`bleed mcp`, `argos mcp`) mirror the control-socket verbs with flat JSON Schema objects (`additionalProperties: false`, no top-level `oneOf`/`anyOf`/`allOf`). Principal isolation is identical to the underlying control socket.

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
| `actions.v1` | Extension | Canonical `actions` catalog + `action` reducer |
| `dry_run.v1` | Extension | Non-mutating action/batch preview (`dry_run: true`) |
| `undo.v1` | Extension | Bounded desk/layout undo & redo ring (`LayoutUndo` / `LayoutRedo`) |
| `batch.commit_gate.v1` | Extension | Atomic multi-window layout/resize `batch` with `CommitGate` latching |
| `agents.v1` | Extension | Multi-World management (`peek`, `takeover`, `release`, `rehome`, HUD permission asks) |
| `dvr.v1` | Extension | Event-driven 2-tier Agent DVR (`dvr_list`, `dvr_step`, `dvr_stats`, `dvr_frame`) |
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
- **Addressing:** Methods accepting `{ win_id?, handle? }` accept either identifier (case-sensitive canonical handle). Supplying neither or an unknown/invisible target fails with `-32602` or `-32003`.

### 4.2 Semantic Scene Graph (`scene_graph.v1`)

#### `scene_graph`
- **Params:** `{ "world_id"?: u64, "include"?: ["neighbors" | "painting_fps"] }`
- **Reply:** `{ "windows": [GraphWindow] }`
- **GraphWindow fields:**
  - `win_id: u64`, `handle: str`, `world_id: u64`, `output_id: u64`, `workspace_id: u64 | null`
  - `app_id: str`, `title: str`
  - `rect: { x, y, w, h }`, `target_rect: { x, y, w, h }`
  - `layout: { kind, column, slot, floating, fullscreen, minimized, tabbed }`
  - `focused: bool`, `tags: [str]`, `idle_ms: u64`, `ask_pending: bool`, `anr: bool`, `status: str | null`
  - Optional telemetry (omitted unless requested in `include`):
    - `neighbors: { left, right, up, down }` (nullable `u64` IDs)
    - `painting_fps: u64`
- **Isolation:** An `agent` caller receives ONLY windows in its own World and, on compositors offering permission-mediated Human targeting, non-`block_out` Human World `1` windows; it NEVER sees windows belonging to other Agent Worlds (`world_id >= 2 && world_id != caller`) or windows protected by `block_out: ["agent"]` (including swallowed children). Requesting another Agent World from an `agent` socket fails with `-32007` (`UnknownWorld`).

#### `set_window_status`
- **Params:** `{ "win_id"?: u64, "handle"?: str, "status": str | null }`
- **Behavior:** Sets or clears the semantic status string visible in `scene_graph` (and ambient border telemetry if supported). Enforces caller principal isolation and `block_out` visibility.

### 4.3 Utterance Lease (`utterance_lease.v1`)

Enables voice routers and AI assistants to stream partial transcripts and commit final text directly into a target window **without moving real Human focus** and **without touching the system clipboard**.

- **Bounds:** Default TTL `15,000 ms`, maximum TTL `60,000 ms`, maximum text payload `16,384 bytes`, deferred human-typing idle threshold `300 ms`.
- **Single-lease-per-window:** Acquiring a second lease on a window that already has an active lease fails with `Busy` (`-32006`).
- **Delivery modes:**
  - `live`: target client has no conflicting sibling surface focused or leased; compositor spoofs `wl_keyboard.enter` + `zwp_text_input_v3.enter` on the target without altering `xdg_toplevel` `activated` state, leaving real focus, or republishing clipboard selection.
  - `deferred`: another window of the same Wayland client holds real focus or another active lease; commits buffer and deliver cleanly once the sibling lease ends or Human typing pauses for `>= 300 ms`, restoring real focus afterward.
- **Sinks:** `text_input` (`zwp_text_input_v3` preedit + commit), `keymap` (temporary Unicode keymap fallback with clean XKB + modifier restore), or `pending`. Clipboard paste is strictly forbidden.
- **Revalidation:** Every tick, sync, rehome, update, and commit revalidates principal ownership, visibility, `block_out`, Takeover lock, TTL expiry (before renewing), and freeze state of BOTH target and caller Worlds.

#### Methods
1. `lease_acquire`: `{ win_id?, handle?, ttl_ms? }` -> `{ lease_id, win_id, handle, delivery, sink, ttl_ms }`
2. `lease_update`: `{ lease_id, partial }` -> refreshes TTL (only if not yet expired) and streams preedit to `text_input` or HUD preview.
3. `lease_commit`: `{ lease_id, text }` -> `{ lease_id, delivered, deferred, sink }`
4. `lease_abort`: `{ lease_id }` -> detaches lease immediately without committing text.
5. `lease_events`: `{}` -> bounded list (up to 64) of `{ lease_id, win_id, reason, owner_world }` scoped to caller principal.

#### Standard `LeaseEnded` Reasons
`committed`, `aborted`, `expired`, `target_gone`, `preempted`, `human_busy`, `session_locked`, `world_frozen`, `no_text_sink`, `taken_over`, `revoked`.

---

## 5. Full Compositor Extensions

Servers advertising these capabilities in `hello` MUST satisfy the corresponding contracts:

### 5.1 Canonical Actions, Dry-Run & Layout Undo (`actions.v1`, `dry_run.v1`, `undo.v1`)
- `actions` returns the complete generated `ActionSpec` catalog (`name`, `bind`, `category`, `undoable`, `description`, `args_schema`).
- `action` executes a typed action (or `Chain`) with optional `dry_run: true`. `dry_run: true` MUST NOT mutate desk state, enqueue permission asks, or consume grants.
- Human-only actions (`RunScript`, `ResolvePermission`, `Takeover`, `SwitchVt`, `Stage*`, `FreezeWorld`, `SetSpectaclePreset`, `TriggerBloodPulse`, `DemoBloodExplosion`, etc.) MUST reject `agent` principals even inside `Chain` or `dry_run`.
- `LayoutUndo` / `LayoutRedo` operate over a bounded desk history ring, grouping contiguous mutations within nested chains into a single undo step.

### 5.2 Atomic Resize Batch (`batch.commit_gate.v1`)
- `batch`: `{ ops: [...], dry_run?: bool, timeout_ms?: u32 }`
- `dry_run: true` previews target rects and sends zero Wayland configure bytes.
- Live execution latches affected surfaces behind a Wayland `CommitGate` until all matching configure serials commit (or deadline expires with clean top-left cropping for laggards), recording one reversible undo step.

### 5.3 Multi-World Agent Isolation & Permissions (`agents.v1`)
- `peek`, `takeover`, `release`, `rehome`, `pending_permissions`, `resolve_permission`.
- Sensitive actions on Human World 1 from an Agent socket return `-32001` (`PendingPermission`) with a `req_id` and surface a Human approval flow (`once`, `session`, `always`, `deny`).

### 5.4 Event-Driven 2-Tier Agent DVR (`dvr.v1`)
- `dvr_list`, `dvr_step`, `dvr_stats`, `dvr_frame` (over `SCM_RIGHTS`).
- Event- and damage-driven capture from `Canonical` pre-spectacle tap (never `Presented`), with immediate redaction purge on `block_out` rule changes and World close/reuse, and rejection under `SessionLocked`.

### 5.5 Stage Synthetic Screencast Output (`stage.v1`)
- `stage_set`, `stage_add`, `stage_remove`, `stage_clear`, `stage_status` (Human-only mutations).
- Exposes a capture-only synthetic output projecting only explicitly selected visible windows, enforcing combined `Agent` + `Screencast` `block_out` rules and shared-buffer alias blocking.

### 5.6 World Freeze (`world.freeze.v1`)
- `world_freeze`, `world_thaw` (Human-only, `world_id >= 2`).
- Pauses Wayland socket dispatch and freezes the World's cgroup v2 slice (reporting `partial: true` if any foreign/unknown-PID client is connected), deferring outgoing seat leaves and frame callbacks until thaw, backed by an out-of-process thaw guard on compositor crash.

### 5.7 Literal Blood Visual Spectacle (`spectacle.v1`)
- `spectacle_set`, `spectacle_pulse`, `spectacle_demo`, `spectacle_status` (Human-only).
- Strictly confined to `Presented` Human frames; zero cost and automatic return to `Tier0DirectScanout`/`Tier1Flat` once animations settle; zero leakage into `Canonical`, DVR, Stage, or redacted recordings.

---

## 6. Conformance Verification

Run the built-in protocol conformance suite against any Unix control socket speaking `agent-wm.v1`:

```sh
bleed conformance --socket /path/to/control.sock
```

The runner negotiates `hello`, verifies all Core Profile invariants (`hello` negative capability check, `scene_graph`, `handles.phonetic.v1`, `set_window_status`, `utterance_lease.v1`), and verifies every advertised extension capability, exiting `0` only when all checks pass.
