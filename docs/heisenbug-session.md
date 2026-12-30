# Running `pnyx` on NixOS alongside `niri`

`pnyx` ships a self-contained Nix package (`packages.x86_64-linux.pnyx`) with:

- `$out/bin/pnyx` (RPATH-patched for Vulkan, DRM/GBM, `libinput`, `seatd`, `libxkbcommon`, and Wayland; no `LD_LIBRARY_PATH` required)
- `$out/share/wayland-sessions/pnyx.desktop` (`Exec=pnyx --kms`, `DesktopNames=pnyx`, `passthru.providedSessions = [ "pnyx" ]`)
- `$out/share/xdg-desktop-portal/pnyx-portals.conf`

You can test `pnyx` in three escalating stages without modifying or risking an existing `niri` session.

## 1. Nested window inside `niri` (zero risk)

`examples/heisenbug.toml` sets `mod_key = "Super"` and `mod_key_nested = "Alt"`, so nested `pnyx` binds use `Alt` and do not collide with outer `niri` (`Super`).

```sh
nix build --accept-flake-config ~/projects/ribelo/pnyx#pnyx -o /tmp/pnyx-pkg
/tmp/pnyx-pkg/bin/pnyx config check --config ~/projects/ribelo/pnyx/examples/heisenbug.toml
/tmp/pnyx-pkg/bin/pnyx --nested --config ~/projects/ribelo/pnyx/examples/heisenbug.toml
```

Inside the nested window, press `Alt+Return` to launch `alacritty`, `Alt+Space` for overview, `Alt+Shift+Q` to close a window, and `Alt+Shift+E` to open the exit confirmation dialog. Choose Exit to quit or press Escape to cancel.

## 2. Direct KMS session on TTY2 (real RTX 5070 Ti + dual monitors, `niri` untouched)

Switch to TTY2 (`Ctrl+Alt+F2`), log in as `ribelo`, and launch `pnyx --kms` directly with the ported config:

```sh
# Optional: stage the config in ~/.config/pnyx/config.toml once
mkdir -p ~/.config/pnyx
cp ~/projects/ribelo/pnyx/examples/heisenbug.toml ~/.config/pnyx/config.toml

# Run pnyx on TTY2 (press Super+Shift+E and confirm Exit to return to TTY2, or Ctrl+Alt+F1 back to niri)
/tmp/pnyx-pkg/bin/pnyx --kms --config ~/.config/pnyx/config.toml 2>~/pnyx-kms.log
```

`pnyx --kms` includes a hardware watchdog (`--watchdog-ms`). Applications started by pnyx receive `WAYLAND_DISPLAY` (the socket basename under `XDG_RUNTIME_DIR`, otherwise the path), `PNYX_SOCKET` (the control socket), `XDG_CURRENT_DESKTOP=pnyx`, `XDG_SESSION_TYPE=wayland` and the configured `[environment]`.

Only KMS installs `SessionActivation`. On startup and reload, it checks whether another live Wayland socket owns the systemd user environment before importing the session variables into systemd and D-Bus. A TTY test alongside niri normally leaves that environment alone. A session identified by `XDG_SESSION_DESKTOP=pnyx`, the `pnyx.service` cgroup, or an explicit `PNYX_FORCE_SESSION_EXPORT` bypasses this check.

From a terminal launched by pnyx:

```sh
pnyx msg -j outputs
pnyx msg -j workspaces
pnyx msg -j windows
pnyx msg -j focused-window
pnyx msg -j action focus-monitor DP-4
pnyx msg -j event-stream
```

The stream starts with `WorkspacesChanged` and `WindowsChanged` snapshots, followed by one JSON event per line. Use the connector name from `outputs`. The `quit` action opens the same exit confirmation dialog as the key binding.

The example selects Adwaita at 24 logical pixels in `[cursor]`. Named cursors use XCursor images at each output's scale. Clients can supply their own pointer surface and hotspot or hide the pointer. Nested rendering and KMS heads without a usable cursor plane composite the image above the desktop.

## 3. Declarative NixOS + Home-Manager wiring (`greetd` / display manager)

Hand this snippet to Nix (`~/nixos-config`) to expose `Pnyx` as an optional session alongside `niri` without altering `niri` or its services:

The desktop entry runs `pnyx --kms` directly. For a systemd-managed session, define `pnyx-session`, `pnyx.service` and `pnyx-shutdown.target` in the host configuration. The compositor package does not install these units or the wrapper.

### `flake.nix` input

```nix
inputs.pnyx = {
  url = "path:/home/ribelo/projects/ribelo/pnyx"; # or github:ribelo/pnyx once pushed
  inputs.nixpkgs.follows = "nixpkgs";
};
```

### NixOS module (`configuration.nix` / desktop host)

```nix
{ inputs, pkgs, ... }:
let
  pnyxPkg = inputs.pnyx.packages.${pkgs.stdenv.hostPlatform.system}.pnyx;
in
{
  environment.systemPackages = [ pnyxPkg ];

  # Registers $out/share/wayland-sessions/pnyx.desktop for greetd / tuigreet / GDM / SDDM.
  services.displayManager.sessionPackages = [ pnyxPkg ];

  # Registers $out/share/xdg-desktop-portal/pnyx-portals.conf alongside niri's portal config.
  xdg.portal.configPackages = [ pnyxPkg ];
}
```

### Home-Manager module (optional config staging)

```nix
{ inputs, ... }:
{
  # Stage the ported config without touching ~/.config/niri/config.kdl.
  xdg.configFile."pnyx/config.toml".source =
    "${inputs.pnyx}/examples/heisenbug.toml";
}
```

### Notes on `heisenbug` helper binds

- **Scratchpads (`Mod+minus`, `Mod+equal`):** Handled natively by `[[scratchpad]]` in `examples/heisenbug.toml` (no external `niri-scratchpad` script needed).
- **Session environment import:** Guarded by `SessionActivation` on KMS startup and reload (no `niri-session-env-import` script needed).
- **Quickshell / `swayidle` / `hyprlock`:** Standard `zwlr_layer_shell_v1`, `ext_idle_notifier_v1`, and `ext_session_lock_v1` work directly on `pnyx`. If `swayidle.service` or `quickshell.service` is bound to `niri.service` in systemd user units, either launch them from `spawn_at_startup` when testing on TTY2 or add `graphical-session.target` binding in Home-Manager.
- **Agents:** `[agents]` defaults to `enabled = false` in `examples/heisenbug.toml`; flip `enabled = true` when you want isolated Agent Worlds (`pnyx --agent-socket ...` / `skybleed --backend pnyx` with a Pnyx-capable client).
