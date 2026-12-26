# bleed

Pure-Blood, human-first scrollable tiling Wayland compositor ("better niri") with an orthogonal opt-in god-mode Agent WM layer (`agents.enabled`), built from the wire protocol up on [`bwl`](https://github.com/ribelo/bwl).

Part of the stack: [`bwl`](https://github.com/ribelo/bwl) -> [`argos`](https://github.com/ribelo/argos) -> [`skybleed`](https://github.com/ribelo/skybleed) -> **`bleed`**.

> **Status:** Early M0 bringup (architecture locked, repo scaffold + NixOS FFI link proof + pure-domain contracts).

## Architecture

- **Zero `wlroots`, zero `libwayland-server`, zero GLES2/Pixman, zero in-tree XWayland:** Wayland wire protocol and `bwl.World` state machines in pure Blood; Vulkan 1.3 + `linux-drm-syncobj-v1` explicit sync; lazy per-World socket-activated `xwayland-satellite`.
- **Human-first scrollable tiling:** dynamic workspaces, horizontal/vertical strips per output, sticky floating windows, scratchpads, modal binding submaps, multi-action binds, `pkg/motion` springs, TOML live reload, built-in lightweight Vulkan HUD.
- **Orthogonal Agent Worlds (`agents.enabled = true | false`):** normal isolated `bwl.World` workspaces projected onto real monitors with visible ghost cursors, read-only human peek, client-granular takeover/release, compositor HUD `allow/ask/deny`, native JSON-RPC + `bleed mcp`, and embedded async PsychoScript.

## Development

```sh
nix develop --accept-flake-config -c blood pkg fetch
nix develop --accept-flake-config -c blood check
nix develop --accept-flake-config -c blood test
BLOOD_RT_SCRUB=1 BLOOD_RT_NOCACHE=1 nix develop --accept-flake-config -c blood test
nix develop --accept-flake-config -c blood lint
```

## License

MIT. See [LICENSE](LICENSE).
