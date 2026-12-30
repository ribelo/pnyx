# bleed

[![CI](https://github.com/ribelo/bleed/actions/workflows/ci.yml/badge.svg)](https://github.com/ribelo/bleed/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

Pure-Blood, human-first scrollable tiling Wayland compositor ("better `niri`") with an orthogonal opt-in god-mode Agent WM layer (`agents.enabled = true | false`), built from the wire protocol up on [`bwl`](https://github.com/ribelo/bwl).

Part of the pure-Blood Wayland desktop stack: [**`bwl`**](https://github.com/ribelo/bwl) -> [**`argos`**](https://github.com/ribelo/argos) -> [**`skybleed`**](https://github.com/ribelo/skybleed) -> **`bleed`**.

Status: **0.0.1-dev experimental**. Built and tested with Blood `0.0.24` on `x86_64` Linux (offline reproducible Nix package `packages.x86_64-linux.bleed` including embedded `bnaga` WGSL->SPIR-V compiler and `bgpu-vk` Vulkan 1.3 bindings, `0` `bleed` lint findings). Verified live with real Wayland clients (`foot`, Firefox, Google Chrome, `xwayland-satellite 0.8.3`), live RTX 5070 Ti Vulkan 1.3 + DMA-BUF + explicit sync (`linux-drm-syncobj-v1`) rendering, Lavapipe CPU fallback, and live [`skybleed`](https://github.com/ribelo/skybleed) `--backend bleed` end-to-end automation.

- **Open Agent-WM & Voice-Era Protocol Spec (v1):** [docs/agent-wm-protocol.md](docs/agent-wm-protocol.md) (`bleed conformance --socket <path>` verifies both `bleed` and headless `argos`).
- **Turnkey Showcase:** `bleed demo` runs an out-of-the-box multi-World AI agent, Live-View PiP, Layout Undo Ring, 2-Tier Agent DVR filmstrip, and Literal Blood Vulkan 1.3 spectacle showcase.

## Why

Wayland compositors were designed around one human seat, forcing AI desktop agents either onto brittle host-input hacks or completely invisible headless containers. `bleed` treats human productivity as the primary goal while making isolated multi-agent Worlds a clean first-class primitive:

- **Zero `wlroots`, zero `libwayland-server`, zero GLES2/Pixman, zero in-tree XWayland:** Wayland wire protocol, `bwl.World` multi-socket/seat/output state machines, and 19 daily-driver desktop protocols live in pure Blood (`bwl`). Rendering uses Vulkan 1.3 + `zwp_linux_dmabuf_v1` + `wp_linux_drm_syncobj_v1` explicit sync (with Lavapipe CPU fallback). X11 apps run through a lazy per-World filesystem-only `xwayland-satellite` supervisor.
- **Human-first scrollable tiling:** Dynamic workspaces, horizontal/vertical strips per output, sticky floating windows, scratchpads, modal dialogs, live GPU Overview + logarithmic zoom, `pkg/motion` springs, TOML configuration (`~/.config/bleed/config.toml`) with `inotify` parent-directory watch + atomic symlink-swap live reload + HUD error rollback, modal binding submaps, synchronous multi-action chains, gesture binds, `wlr-layer-shell`, and `ext-session-lock-v1`.
- **Orthogonal Agent Worlds (`agents.enabled = true | false`):** Strictly compiled-in but disabled until enabled. Each Agent World gets its own Wayland socket, synthetic output, clipboard, focus state, and control socket (identity = socket; zero `bwrap` cages). Project any Agent World onto a real monitor in read-only `PEEK` mode with a live cyan ghost cursor and click ripples, take over or release client connections cleanly mid-drag, or re-home clients between Human and Agent Worlds.
- **Built-in Vulkan HUD `allow / ask / deny`:** Verbs that disturb the human (human clipboard read/write, human window mutations, re-homing) return `Pending(req_id)` immediately without blocking the event loop and surface a clickable Vulkan HUD banner (`Allow once` / `Session` / `Always` / `Deny`) plus focus-free Mod-chords. `block-out-from: agent` and `block-out-from: screencast` hide sensitive windows from captures and agent listings.
- **Native JSON-RPC, flat-schema `bleed mcp`, and embedded PsychoScript:** Control socket serves sealed `SCM_RIGHTS` memfd captures, `damage_seq`/`damage_rects`, rect-scoped `input_batch`, `wait`, clipboard gates, takeover/rehome, `scene_graph`, `UtteranceLease`, `Stage`, `World Freeze`, 2-tier Agent DVR, and bounded event subscriptions. `bleed mcp` exposes flat-schema stdio MCP tools (`pkg/mcp.stdio`) with socket-derived World principal; `bleed eval` runs confined in-process [PsychoScript](https://github.com/anomalyco/psychoscript) TypeScript automations with fuel budgets and structured journals.
- **Native `skybleed` integration:** `skybleed --backend bleed --bleed-socket <agent.ctl>` connects directly to an Agent World's control socket with zero focus theft and zero host desktop interference.

## Window-open shaders

Set `[spectacle]` in `~/.config/bleed/config.toml`. The opening can differ from the close effect:

```toml
[spectacle]
preset = "crimson"
open_effect = "slit"
```

For a clean reveal choose `slit` (320 ms, a filament of light opens like a projector gate), `ink_bleed` (480 ms, sumi drops wick through washi before the colour arrives), `focus_pull` (380 ms, a fast lens racks past its mark and back) or `meniscus` (480 ms, the window is lifted out of dark water).

For a crimson reveal choose `razor_slash` (420 ms, one stroke of steel, a held breath, then the wound opens), `darkroom` (640 ms, a print develops under safelight until the door opens), `splatter` (460 ms, blood on invisible glass) or `drip` (560 ms, a viscous curtain).

These eight draw light, shadow and drops past the edge of the window, by a ninth of its shorter side and at most 120 px. Each ends on the exact pixels of the window.

Also available: `blood` (preset duration), or `off` (ordinary window-open motion). If omitted, only `visceral` uses a map shader, `blood`. The existing `map_surge = false` switch disables map shaders; `preset = "off"` disables the entire spectacle.

## Architecture

Every subsystem sits behind a narrow Blood `service` boundary with deterministic simulation and `pkg/verify` bounded state-space proofs:

| Layer / Module | Role |
|---|---|
| `layout_engine.blood`, `layout_extras.blood` | Pure-Blood scrollable strip, dynamic workspaces, floating/scratchpad/modals, Overview DnD, `pkg/motion` springs, `pkg/verify` exhaustive proofs |
| `policy_types.blood`, `agent_control.blood`, `agent_wm.blood` | `allow/ask/deny` policy table, composable `AgentControl` layers (`TakeoverGuard` -> `PolicyGate` -> `Journal`), ghost cursor, read-only peek, HUD ask queue, 540-state/6,384-edge `pkg/verify` proof |
| `renderer_types.blood`, `renderer_vulkan.blood`, `vulkan_backend.blood`, `vulkan_shaders.blood`, `dmabuf_vulkan.blood` | `service Renderer`: pure-Blood Vulkan 1.3 dynamic rendering via [`bgpu-vk`](https://github.com/Joseluk/bgpu) + WGSL shaders compiled at runtime via [`bnaga`](https://github.com/Joseluk/bgpu), built-in 8x8 bitmap HUD glyph atlas, DMA-BUF + binary `SYNC_FD` release fences, sealed memfd capture, persistent capture worker, live `VK_ERROR_DEVICE_LOST` recovery |
| `display_types.blood`, `session_types.blood`, `input_types.blood`, `hw_backends.blood`, `kms_runtime.blood`, `c/bleed_hw.c` | Bare-metal atomic DRM/KMS (`--kms`), per-CRTC page-flip scheduling, direct scanout, `libseat` (`logind`/`seatd`), `libinput` per-device config/gestures, `drmDropMaster` watchdog |
| `config.blood`, `keybinds.blood`, `desktop_services.blood` | Ordered `pkg/toml` config, `inotify` live reload, modal submaps, `xwayland-satellite` supervisor, `wlr-layer-shell` + `ext-session-lock-v1`, `portals-conf` |
| `control_types.blood`, `control_rpc.blood`, `mcp_server.blood`, `psychoscript_eval.blood` | Native JSON-RPC + `SCM_RIGHTS` capture, flat-schema `bleed mcp` stdio server, embedded PsychoScript VM (`bleed eval`) |

## Install / Build

### With Nix (recommended, 100% offline pure sandbox)

```sh
nix build --accept-flake-config .#bleed
./result/bin/bleed --version
./result/bin/bleed doctor
```

`packages.x86_64-linux.bleed` patches `RUNPATH` for all runtime shared libraries and ships `share/wayland-sessions/bleed.desktop` (`passthru.providedSessions = [ "bleed" ]`) for display managers such as `greetd` / `tuigreet`, and `share/xdg-desktop-portal/bleed-portals.conf`, the output of `bleed portals-conf`.

### Development shell

```sh
nix develop --accept-flake-config -c bash -lc 'export TMPDIR=/tmp; blood pkg fetch'
nix develop --accept-flake-config -c bash -lc 'export TMPDIR=/tmp; blood check'
nix develop --accept-flake-config -c bash -lc 'export TMPDIR=/tmp; blood test'
nix develop --accept-flake-config -c bash -lc 'export TMPDIR=/tmp; BLOOD_RT_SCRUB=1 BLOOD_RT_NOCACHE=1 blood test'
nix develop --accept-flake-config -c bash -lc 'export TMPDIR=/tmp; blood lint bleed'
nix develop --accept-flake-config -c bash -lc 'export TMPDIR=/tmp; blood build --opt 3 -o ./bleed'
```

## CLI Quickstart

```sh
# Hardware, Vulkan 1.3, DRM connectors/modifiers, libinput, and FFI link diagnostics
bleed doctor

# Nested Wayland window inside your existing compositor (e.g. niri)
bleed --nested --width 1280 --height 800 --config ~/.config/bleed/config.toml

# Headless Vulkan compositor (e.g. CI or Agent World automation; add --software for Lavapipe)
bleed --headless --width 1280 --height 800 \
  --socket bleed-0 --agent-socket bleed-agent-1 --control-socket "$XDG_RUNTIME_DIR/bleed.ctl"

# Bare-metal DRM/KMS session on a TTY (managed by libseat / systemd-logind)
bleed --kms --config ~/.config/bleed/config.toml

# Print xdg-desktop-portal configuration for XDG_CURRENT_DESKTOP=bleed
bleed portals-conf

# Run the stdio MCP server against a Human or Agent World control socket
bleed mcp --socket "$XDG_RUNTIME_DIR/bleed-agent-1.ctl"

# Verify any Unix control socket against the Open Agent-WM v1 protocol spec
bleed conformance --socket "$XDG_RUNTIME_DIR/bleed.ctl"

# Run the turnkey 5-act showcase (multi-World PiP, Layout Undo, DVR Filmstrip, UtteranceLease, Blood Explosion)
bleed demo --preset visceral

# Run an embedded PsychoScript automation directly against a World control socket
bleed eval --socket "$XDG_RUNTIME_DIR/bleed-agent-1.ctl" 'bleed.windows()'
```

### Connecting `skybleed` to a `bleed` Agent World

```sh
skybleed --backend bleed --bleed-socket "$XDG_RUNTIME_DIR/bleed-agent-1.ctl" conformance
skybleed --backend bleed --bleed-socket "$XDG_RUNTIME_DIR/bleed-agent-1.ctl" eval --code '
  desktop.click(640, 435);
  desktop.type("hello from skybleed");
  return desktop.settle();
'
```

## Concurrent input on the Human desktop

By default, Agent Worlds add no seats to the Human desktop. To let two agents work in separate Human windows without taking over seat0:

```toml
[agents]
enabled = true
worlds = ["research", "build"]
concurrent_seats = true
```

Each agent gets a dedicated seat visible to all Human clients. Access still needs an input lease. The Human sees a colored cursor, World label and 2 px scope outline. To end grant 7 from the Human socket, run `bleed msg agent-revoke '{"grant_id":7}'` (RPC `agent.revoke`).

The nested test verified simultaneous typing and dragging with two separate foot processes and with foot plus Mousepad, while the Human moved and typed into a third foot. FeatherPad has separate-process measurements only. Keep Chrome and Electron in isolated Worlds. See [the input lease protocol and support matrix](docs/agent-wm-protocol.md#58-concurrent-seats-and-scoped-input-seatsv1-input_leasev1).

## Known Limitations & Roadmap

- **Linux `x86_64` only** (Vulkan 1.3, DRM/KMS, `libseat`, `libinput`, `xkbcommon`).
- **Live bare-metal TTY KMS bringup:** `--kms` atomic modesetting, `libseat` lifecycle, watchdog, and hardware probing (`bleed doctor` on RTX 5070 Ti `DP-4` 4K + `HDMI-A-2` 1080p) are implemented and unit/integration tested; physical multi-monitor TTY2 sign-off and empirical tearing verification are in progress.
- **Screen capture is SHM only:** `wlr-screencopy-v1` and `ext-image-copy-capture-v1` are implemented with `block_out = ["screencast"]` redaction and live-verified with `grim` and `wf-recorder`. Zero-copy DMA-BUF screencopy is deferred to the M21 presentation tranches.

## Contributing

Pull requests are welcome, especially for AMD/Intel/multi-GPU DRM/KMS testing, `xdg-desktop-portal` / screencopy integration, NixOS/Home Manager modules, and Wayland client compatibility traces. Run `blood check`, `blood test`, `BLOOD_RT_SCRUB=1 BLOOD_RT_NOCACHE=1 blood test`, and `blood lint bleed` before opening a PR.

## License

MIT. See [LICENSE](LICENSE).
