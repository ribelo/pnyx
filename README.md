# pnyx

Scrollable tiling Wayland compositor for Linux, written in [Blood](https://blood-lang.org/) on top of [`bwl`](https://github.com/ribelo/bwl), with isolated Agent Worlds and concurrent multi-seat input.

![pnyx showcase](assets/pnyx.gif)

<sub>Recorded live from nested <code>pnyx</code> at 1080p60 in real time (1x): window-open shaders, four agents drawing on their own Wayland seats while the human works on <code>seat0</code>, overview drag-and-drop, and a 64-window fork bomb.</sub>

## What it is

`pnyx` starts from the Wayland wire protocol up. There is no `wlroots`, no `libwayland-server`, no Pixman, and no in-tree XWayland:

- **Wire and state:** Wayland transport, protocol bindings, and `bwl.World` (socket, seats, outputs, clipboard, focus) come from [`bwl`](https://github.com/ribelo/bwl). X11 apps run lazily per World via `xwayland-satellite`.
- **Rendering:** Vulkan 1.3 dynamic rendering via [`bgpu-vk`](https://github.com/Joseluk/bgpu), WGSL shaders compiled through [`bnaga`](https://github.com/Joseluk/bgpu), `zwp_linux_dmabuf_v1`, and `wp_linux_drm_syncobj_v1` explicit sync, with Lavapipe as a CPU fallback. Bare-metal `--kms` uses atomic DRM/KMS, `libseat`, and `libinput`.
- **Tiling:** Horizontal or vertical scrollable strips per monitor, dynamic workspaces, floating and scratchpad windows, modal dialogs, live Overview with drag-and-drop insertion hints, spring motion, `wlr-layer-shell`, `ext-session-lock-v1`, and live-reloaded TOML configuration (`~/.config/pnyx/config.toml`) with rollback on error.
- **Agent Worlds (opt-in):** Disabled by default (`agents.enabled = false`). When enabled, each Agent World gets its own Wayland socket, synthetic output, focus, clipboard, and control socket. You can peek an Agent World on a monitor in read-only mode, take over or re-home a client live, or hide sensitive windows with `block_out = ["agent", "screencast"]`. Actions that touch the human desktop go through a compositor-native Vulkan HUD (`allow / ask / deny`).
- **Control interfaces:** Unix JSON-RPC (`pnyx msg`, `SCM_RIGHTS` memfd captures, damage sequence tracking, input leases, DVR, event stream), stdio MCP (`pnyx mcp`), embedded [PsychoScript](https://github.com/anomalyco/psychoscript) (`pnyx eval`), and a protocol conformance check (`pnyx conformance`) shared with [`argos`](https://github.com/ribelo/argos). Full spec in [docs/agent-wm-protocol.md](docs/agent-wm-protocol.md).

## Concurrent seats

Agent Worlds add no seats to the human desktop by default. Turning on `concurrent_seats` exposes one extra `wl_seat` per Agent World on the human desktop so agents can type, click, and drag in leased windows without taking `seat0` focus:

```toml
[agents]
enabled = true
worlds = ["research", "build"]
concurrent_seats = true
```

Each active lease renders a colored agent cursor, World label, and 2 px scope outline in presented frames only (never visible in captures or screencasts). Revoke any grant immediately from the human socket with `pnyx msg agent-revoke '{"grant_id":7}'`.

Live multi-seat testing covers concurrent typing and dragging across separate `foot` processes and `foot` + `Mousepad` while the human types and Mod-drags on `seat0` with zero spurious leave events. `FeatherPad` works in separate processes only; keep Chromium and Electron in isolated Agent Worlds. See the [support matrix and lease protocol](docs/agent-wm-protocol.md#58-concurrent-seats-and-scoped-input-seatsv1-input_leasev1).

## Window-open shaders

Configure `[spectacle]` in `~/.config/pnyx/config.toml`. The open shader can differ from the close effect:

```toml
[spectacle]
preset = "crimson"
open_effect = "slit"
```

Clean reveals: `slit` (320 ms), `ink_bleed` (480 ms), `focus_pull` (380 ms), `meniscus` (480 ms).
Crimson reveals: `razor_slash` (420 ms), `darkroom` (640 ms), `splatter` (460 ms), `drip` (560 ms).

All eight bleed past the window edge by a ninth of its shorter side (clamped to 24 to 120 px) and settle onto the exact window pixels. `blood` uses the preset duration; `off` disables the map shader; `preset = "off"` disables spectacle effects altogether.

## Build

Requires Linux `x86_64` and Nix (builds offline in the Nix sandbox, patching `RUNPATH` and shipping `pnyx.desktop` and `pnyx-portals.conf`):

```sh
nix build --accept-flake-config .#pnyx
./result/bin/pnyx --version
./result/bin/pnyx doctor
```

Development shell (Blood, Vulkan/DRM/libseat/libinput headers, `shaderc`, `wayland-protocols`, `xwayland-satellite`, `foot`):

```sh
nix develop --accept-flake-config -c bash -lc 'export TMPDIR=/tmp; blood pkg fetch'
nix develop --accept-flake-config -c bash -lc 'export TMPDIR=/tmp; blood check'
nix develop --accept-flake-config -c bash -lc 'export TMPDIR=/tmp; BLOOD_RT_SCRUB=1 BLOOD_RT_NOCACHE=1 blood test'
nix develop --accept-flake-config -c bash -lc 'export TMPDIR=/tmp; blood lint pnyx'
```

## Run

```sh
# Nested inside an existing Wayland session
pnyx --nested --width 1280 --height 800 --config ~/.config/pnyx/config.toml

# Bare-metal DRM/KMS on a TTY (libseat / logind)
pnyx --kms --config ~/.config/pnyx/config.toml

# Headless Vulkan (add --software for Lavapipe)
pnyx --headless --width 1280 --height 800 \
  --socket pnyx-0 --agent-socket pnyx-agent-1 --control-socket "$XDG_RUNTIME_DIR/pnyx.ctl"

# Validate config, print portal config, or run stdio MCP
pnyx config check --config ~/.config/pnyx/config.toml
pnyx portals-conf
pnyx mcp --socket "$XDG_RUNTIME_DIR/pnyx-agent-1.ctl"
```

## Status

`0.0.1-dev` experimental, Linux `x86_64` only. Nested and headless Vulkan sessions are verified live against `foot`, Firefox, Chrome, Rnote, Mousepad, and `xwayland-satellite`. Bare-metal multi-monitor `--kms` bringup is implemented and tested against connector fixtures; physical TTY sign-off is in progress. Screen capture (`wlr-screencopy-v1`, `ext-image-copy-capture-v1`) is SHM-only for now.

Part of the Pure-Blood Wayland stack alongside [`bwl`](https://github.com/ribelo/bwl) (protocol & multi-World core), [`argos`](https://github.com/ribelo/argos) (headless Agent WM), and [`skybleed`](https://github.com/ribelo/skybleed) (visual reflex runner).

## License

MIT. See [LICENSE](LICENSE).

## Live worker upgrade (experimental)

![pnyx live worker upgrade and automatic rollback](assets/live-worker-upgrade.webp)

<sub>Recorded live in real time (1x) from nested <code>pnyx</code>: typing in an unsaved buffer across <code>pnyx msg upgrade</code> (epoch 1 to 2) and <code>kill -9</code> rollback to epoch 3 with the same client PID and zero Wayland reconnects.</sub>

Use the Human control socket to start an upgrade and watch it finish:

    pnyx msg upgrade /absolute/path/to/pnyx
    pnyx msg upgrade-status

| Boundary | Persistent Hub | Replaceable Worker |
|---|---|---|
| **Owns** | Wayland client sockets, window state, seats & held keys/buttons, effect application, KMS validation & submission, local/fallback/shell/Agent/locked/effect rendering | Workspace geometry projection, configured key-action selection, KMS plane/flip planning, detached Vulkan rendering for plain nested windows |
| **Crash impact** | Ends the Wayland session | Automatic rollback to the sealed rollback image on a fresh epoch; clients stay connected and held input state is preserved |

The JSON-RPC methods are `upgrade` with `{"path":"/absolute/path/to/pnyx"}` and
`upgrade_status`. Only give the hub trusted native executables. The initial
reply acknowledges a request, not a successful promotion. Poll until the new
build and epoch are serving, or inspect `fault`. A second upgrade is refused
while one is pending. Closing the requesting socket does not cancel the job.

The desktop hub retains client connections, window state, input holds and the
seat. Worker artifacts are sealed copies, including the rollback target. The
worker projects workspace geometry, links configured key actions, and proposes
plane and flip choices. For plain nested windows it builds the scene graph and
renders detached window images on its own Vulkan device. The hub still owns
input holds, effect application, KMS validation and submission. It renders
locked frames, retained effects, shell and Agent overlays locally. Worker
and hub must agree on the wire schema; older workers are refused.
An upgrade replaces the worker, not the hub. A hub crash still ends the session.

KMS rendering, including fallback composition, stays in the hub. Nested scenes
also stay local when they need per-window effects, HDR, blur, privacy filters,
active layout animations, or other layers the detached renderer cannot draw.
A failed candidate leaves the old worker serving. If the active worker dies,
the hub replays current desktop state into the pinned rollback image under a
fresh epoch. Repeated recovery failures leave the hub in Stranded: the session
and local rendering remain available, but automatic retries stop. Request a
new, trusted build to resume. Quarantine follows the build, not its pathname.
