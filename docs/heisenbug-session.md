# Running `bleed` on NixOS alongside `niri`

`bleed` ships a self-contained Nix package (`packages.x86_64-linux.bleed`) with:

- `$out/bin/bleed` (RPATH-patched for Vulkan, DRM/GBM, `libinput`, `seatd`, `libxkbcommon`, and Wayland; no `LD_LIBRARY_PATH` required)
- `$out/share/wayland-sessions/bleed.desktop` (`Exec=bleed --kms`, `DesktopNames=bleed`, `passthru.providedSessions = [ "bleed" ]`)
- `$out/share/xdg-desktop-portal/bleed-portals.conf`

You can test `bleed` in three escalating stages without modifying or risking an existing `niri` session.

## 1. Nested window inside `niri` (zero risk)

`examples/heisenbug.toml` sets `mod_key = "Super"` and `mod_key_nested = "Alt"`, so nested `bleed` binds use `Alt` and do not collide with outer `niri` (`Super`).

```sh
nix build --accept-flake-config ~/projects/ribelo/bleed#bleed -o /tmp/bleed-pkg
/tmp/bleed-pkg/bin/bleed config check --config ~/projects/ribelo/bleed/examples/heisenbug.toml
/tmp/bleed-pkg/bin/bleed --nested --config ~/projects/ribelo/bleed/examples/heisenbug.toml
```

Inside the nested window, press `Alt+Return` to launch `alacritty`, `Alt+Space` for overview, `Alt+Shift+Q` to close a window, and `Alt+Shift+E` to open the exit confirmation dialog. Choose Exit to quit or press Escape to cancel.

## 2. Direct KMS session on TTY2 (real RTX 5070 Ti + dual monitors, `niri` untouched)

Switch to TTY2 (`Ctrl+Alt+F2`), log in as `ribelo`, and launch `bleed --kms` directly with the ported config:

```sh
# Optional: stage the config in ~/.config/bleed/config.toml once
mkdir -p ~/.config/bleed
cp ~/projects/ribelo/bleed/examples/heisenbug.toml ~/.config/bleed/config.toml

# Run bleed on TTY2 (press Super+Shift+E and confirm Exit to return to TTY2, or Ctrl+Alt+F1 back to niri)
/tmp/bleed-pkg/bin/bleed --kms --config ~/.config/bleed/config.toml 2>~/bleed-kms.log
```

`bleed --kms` includes a hardware watchdog (`--watchdog-ms`). Applications started by bleed receive `WAYLAND_DISPLAY` (the socket basename under `XDG_RUNTIME_DIR`, otherwise the path), `BLEED_SOCKET` (the control socket), `XDG_CURRENT_DESKTOP=bleed`, `XDG_SESSION_TYPE=wayland` and the configured `[environment]`.

Only KMS installs `SessionActivation`. On startup and reload, it checks whether another live Wayland socket owns the systemd user environment before importing the session variables into systemd and D-Bus. A TTY test alongside niri normally leaves that environment alone. A session identified by `XDG_SESSION_DESKTOP=bleed`, the `bleed.service` cgroup, or an explicit `BLEED_FORCE_SESSION_EXPORT` bypasses this check.

From a terminal launched by bleed:

```sh
bleed msg -j outputs
bleed msg -j workspaces
bleed msg -j windows
bleed msg -j focused-window
bleed msg -j action focus-monitor DP-4
bleed msg -j event-stream
```

The stream starts with `WorkspacesChanged` and `WindowsChanged` snapshots, followed by one JSON event per line. Use the connector name from `outputs`. The `quit` action opens the same exit confirmation dialog as the key binding.

The example selects Adwaita at 24 logical pixels in `[cursor]`. Named cursors use XCursor images at each output's scale. Clients can supply their own pointer surface and hotspot or hide the pointer. Nested rendering and KMS heads without a usable cursor plane composite the image above the desktop.

## 3. Declarative NixOS + Home-Manager wiring (`greetd` / display manager)

Hand this snippet to Nix (`~/nixos-config`) to expose `Bleed` as an optional session alongside `niri` without altering `niri` or its services:

### `flake.nix` input

```nix
inputs.bleed = {
  url = "path:/home/ribelo/projects/ribelo/bleed"; # or github:ribelo/bleed once pushed
  inputs.nixpkgs.follows = "nixpkgs";
};
```

### NixOS module (`configuration.nix` / desktop host)

```nix
{ inputs, pkgs, ... }:
let
  bleedPkg = inputs.bleed.packages.${pkgs.stdenv.hostPlatform.system}.bleed;
in
{
  environment.systemPackages = [ bleedPkg ];

  # Registers $out/share/wayland-sessions/bleed.desktop for greetd / tuigreet / GDM / SDDM.
  services.displayManager.sessionPackages = [ bleedPkg ];

  # Registers $out/share/xdg-desktop-portal/bleed-portals.conf alongside niri's portal config.
  xdg.portal.configPackages = [ bleedPkg ];
}
```

### Home-Manager module (optional config staging)

```nix
{ inputs, ... }:
{
  # Stage the ported config without touching ~/.config/niri/config.kdl.
  xdg.configFile."bleed/config.toml".source =
    "${inputs.bleed}/examples/heisenbug.toml";
}
```

### Notes on `heisenbug` helper binds

- **Scratchpads (`Mod+minus`, `Mod+equal`):** Handled natively by `[[scratchpad]]` in `examples/heisenbug.toml` (no external `niri-scratchpad` script needed).
- **Session environment import:** Guarded by `SessionActivation` on KMS startup and reload (no `niri-session-env-import` script needed).
- **Quickshell / `swayidle` / `hyprlock`:** Standard `zwlr_layer_shell_v1`, `ext_idle_notifier_v1`, and `ext_session_lock_v1` work directly on `bleed`. If `swayidle.service` or `quickshell.service` is bound to `niri.service` in systemd user units, either launch them from `spawn_at_startup` when testing on TTY2 or add `graphical-session.target` binding in Home-Manager.
- **Agents:** `[agents]` defaults to `enabled = false` in `examples/heisenbug.toml`; flip `enabled = true` when you want isolated Agent Worlds (`bleed --agent-socket ...` / `skybleed --backend bleed`).
