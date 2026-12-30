# bleed

Pure-Blood, human-first scrollable tiling Wayland compositor ("better niri") with an orthogonal opt-in god-mode Agent WM layer (`agents.enabled`), built from the wire protocol up on `bwl`. **Goal:** a rock-solid daily-driver Vulkan 1.3 desktop on `heisenbug` (RTX 5070 Ti, multi-monitor 4K + 1080p) where agents run cleanly in isolated Worlds without ever colliding with the human.

## Route

- **Blood skill (mandatory):** load `space::blood` (`blood` skill) before editing or debugging any `.blood` file, and **immediately reload it whenever it drops out of context** (after compaction or in any fresh subagent). Never guess Blood syntax, `std`, or `pkg/` APIs from memory.
- **Blood reference checkout (`.reference/blood`, gitignored):** local checkout of `anomalyco/blood` (`skills/blood/SKILL.md`, `std/`, `pkg/`, `docs/style.md`, `docs/invariants.md`, `docs/guide/{effects,ffi,packages,traps}.md`). Check `pkg/` and `std/` here before writing any helper, parser, spring, cache, or FFI wrapper.
- **Niri reference checkout (`.reference/niri`, gitignored):** local checkout of `niri-wm/niri`. Use it to study scrollable tiling ergonomics, Wayland protocol edge cases, `xwayland-satellite` socket activation, and the top community pain points `bleed` solves from v1.
- **Hyprland reference checkout (`.reference/hyprland`, gitignored -> `~/projects/github/Hyprland`):** local checkout of `hyprwm/Hyprland`. Use it to study advanced compositor features (rules/tags, bind flags, `sendshortcut`/`render_unfocused`, effects/blur/squircle/shadows, color management/HDR/tearing, protocols, ANR, IPC batching) and identify what `bleed` should adopt or surpass.
- **Sibling repos:** `../bwl` (shared Wayland wire, codegen, `bwl.World`), `../argos` (standalone headless `wl_shm` Agent World and continuous `bwl` regression gate), `../skybleed` (visual reflex runner targeting `Desktop.Bleed`).
- **Visibility today:** write `pub` on exported items and exported `pub struct` fields, and `priv` on hidden items and fields; never leave new items bare.
- **Doc freshness:** query live symbols/docs via `blood map` / `blood show` (do not copy inventories into markdown); keep `AGENTS.md` <= 8 KiB with zero `file:line` refs or broken paths.

## Workflow

Iterate with `blood test` under the flake devShell (auto-syncs default branch unless `--frozen`; piped output is compact). Run `blood check`, scrubbed native tests, and `blood lint` once at the end (plus `blood build` for binaries):

```sh
nix develop --accept-flake-config -c blood pkg fetch                    # once or after package.blood changes
nix develop --accept-flake-config -c blood test -k 'name'               # inner loop
nix develop --accept-flake-config -c blood check                        # finish gate
BLOOD_RT_SCRUB=1 BLOOD_RT_NOCACHE=1 nix develop --accept-flake-config -c blood test
nix develop --accept-flake-config -c blood lint
nix develop --accept-flake-config -c blood build --opt 3 bleed.main -o /tmp/bleed-rel
```

## Docs in the code

`blood map --docs` lists module contents and `blood show --docs <sym>` prints one definition's docs. Update `///` comments, CLI help, and TOML config docs in the same commit as the code.

## Invariants

- **Concurrent seats:** With `agents.concurrent_seats` off, expose no extra Human seats. With it on, route leased input through the assigned non-primary seat only. Keep hidden targets paced and colored cursors, World labels and outlines Presented-only. Human `agent.revoke` ends holds. Preserve the three-client typing and Mod-drag proof with separate processes, no spurious Human wire leaves or foreign keys.

- **Human-first, god-mode Agent WM (zero security theater):** `bleed` is first a better `niri` for the human, with `agents.enabled = true | false` orthogonal in v1. Isolation exists strictly to prevent **accidental collisions** (focus, cursor, clipboard, X11 windows, sibling agents) — never add `bwrap` cages in `spawn`, restricted argv templates, config-reload confirmation popups, or nanny friction that handicaps agent capability.
- **One unifying primitive (`bwl.World`):** `bwl.World` bundles `{ wayland_socket, seat (with ClipboardState), outputs, focus_policy, pacing_policy }`. `bleed` runs 1 Human World + N Agent Worlds (fixed synthetic `wl_output` projected live into a normal monitor workspace) over one surface/buffer store; `argos` stays standalone as 1 headless Agent World. Extend `bwl` rather than mirroring Wayland state locally.
- **Batteries-included HUD, zero toolkit bloat:** ship a minimal compositor-native Vulkan HUD (bitmap/SDF glyph atlas) for clickable + Mod-chord `ask` prompts, active submaps, TOML reload errors, and agent badges — never depend on `pkg/ui` (pulls `libwayland-client`, XCB, `wgpu-native`, FreeType/HarfBuzz) and never require Quickshell for core UX.
- **Pure Blood core, thin leaf FFI only:** zero `wlroots`, zero `libwayland-server`, zero GLES2/Pixman, zero in-tree XWayland (use lazy per-World filesystem-only `xwayland-satellite`), zero `unsafe` in `.blood`. Confine C FFI strictly to hardware/OS leaves (`libseat`, `libdrm`, `libgbm`, flat Vulkan 1.3 draw-list, `libinput`, `libudev`, `libxkbcommon`) with `@derive(abi.C)` checked-in headers, nullable C returns typed `Option<H>`, `libdrm` `-errno` normalized in C before `fails { std.os.Errno }`, zero C callbacks into Blood, and zero retained Blood pointers in C.
- **Idiomatic Blood (`service`/`layer`/`bundle` vs `enum` & `linear`):**
  - Reuse verified Blood `pkg/` instead of reimplementing: `pkg/motion` (analytical springs), pure `pkg/gpu` helpers (`LeaseTracker`, `FrameRing`, `LruIndex`, `RowLayout`, `DeviceBox`), `pkg/abi`, `pkg/toml` (direct AST + raw parent-dir `inotify` in main poller, never `pkg/watch`), `pkg/color`, `pkg/math`, `pkg/jsonrpc`, `pkg/mcp`, `pkg/verify`, `pkg/log.otlp`, `pkg/otel`.
  - Use `service`/`layer`/`bundle` for capabilities, hardware leaves, and stateless forwarding middleware (`provide { AgentControl.Live, AgentControl.PolicyGate, AgentControl.TakeoverGuard, AgentControl.Journal }` with `mut world` params; never capture `mut` borrows in a layer).
  - Use `enum` for runtime-polymorphic values (`ScrollAxis`, `BleedAction`, `WindowPredicate`) — Blood has no `dyn` trait objects.
  - Use `linear` for singleton OS/GPU handles (`LibseatHandle`, `DrmDevice`, `RendererHandle`, `InotifyFd`); track per-client GPU/fd lifecycles with live resource counters tested under churn.
- **Upstream Blood nightly (no compiler fork):** stay on upstream Blood nightly so cachix and CI stay fast. Whenever `bleed` hits a genuine `std`, `pkg/`, or compiler gap, record it immediately and file a crisp upstream issue on `anomalyco/blood` (through owner `propose`).
- **Trap-free client & wire paths:** Blood traps exit 101 and skip `defer`/`linear` cleanup, killing the whole desktop session. Ban trapping `v[i]` and unchecked arithmetic on untrusted client inputs (use `.get(i)?`, `checked_add`, `fails { ProtocolError }`), keep `pread` for `wl_shm` (never `mmap_shm_*` on client pools to avoid `SIGBUS`), and fuzz wire-to-state paths.
- **Vulkan & NVIDIA reality:** select GPU by PCI path + `VK_EXT_physical_device_drm` (never card number), never treat `DRM_FORMAT_MOD_INVALID` as linear, wait `linux-drm-syncobj-v1` acquire points asynchronously in `std.sys.Poll` via `DRM_IOCTL_SYNCOBJ_EVENTFD` (never stall compositor GPU submit on a client fence), design `service Renderer` as a rebuildable cache over retained descriptors from day 1, and use per-CRTC atomic commits.
- **Pre-alpha, zero back-compat, one canonical thing:** no `@deprecated` shims, compat wrappers, or unimplemented flags. Delete obsolete paths and sweep callers/docs/tests in one commit.
- **Measure first & grep safety:** prove hardware assumptions with live measurements (M0.5 capability table) and layout invariants with `pkg/verify` before optimizing. Never run unignored `grep -r` from repo root without excluding `.reference/` and `.blood/` (prefer `rg`).
