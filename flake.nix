{
  description = "pnyx: pure-Blood, human-first scrollable tiling Wayland compositor with opt-in god-mode Agent Worlds";

  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
    bwl.url = "github:ribelo/bwl/c3d0e6fb2b17f41b4f31bd9eb7d5ea29432897a1";
    bwl.inputs.nixpkgs.follows = "nixpkgs";
    blood-src = {
      url = "github:anomalyco/blood/c3b7430d145ebedb7248e0b92a86780d14c8c211";
      flake = false;
    };
    bgpu-src = {
      url = "github:Joseluk/bgpu/v0.1.3";
      flake = false;
    };
  };

  outputs =
    {
      self,
      nixpkgs,
      blood-src,
      bwl,
      bgpu-src,
      ...
    }:
    let
      system = "x86_64-linux";
      pkgs = import nixpkgs { inherit system; };
      blood = bwl.packages.${system}.blood;
      nativeDeps = [
        pkgs.vulkan-headers
        pkgs.vulkan-loader
        pkgs.libdrm
        pkgs.libgbm
        pkgs.seatd
        pkgs.libinput
        pkgs.systemdMinimal
        pkgs.libxkbcommon
        pkgs.wayland
      ];
      pnyxPkg = pkgs.clangStdenv.mkDerivation {
        pname = "pnyx";
        version = "0.0.1-dev";
        src = pkgs.lib.cleanSourceWith {
          src = self;
          filter = path: type:
            let base = baseNameOf path; in
            base != ".reference" && base != ".blood" && base != "result" && !(pkgs.lib.hasSuffix ".log" base);
        };

        hardeningDisable = [ "fortify" ];

        nativeBuildInputs = [
          blood
          pkgs.pkg-config
          pkgs.patchelf
        ];

        buildInputs = nativeDeps;

        BLOOD_TOOLCHAIN = "local";
        BLOOD_CC = "${pkgs.clangStdenv.cc}/bin/clang";
        NIX_CFLAGS_COMPILE = "-isystem ${pkgs.libdrm.dev}/include/libdrm";

        buildPhase = ''
          runHook preBuild
          export HOME="$TMPDIR/home"
          export XDG_CACHE_HOME="$TMPDIR/cache"
          mkdir -p "$HOME" "$XDG_CACHE_HOME" "$TMPDIR/ws"

          # Stage pnyx, bwl, and blood's first-party pkg/* under $TMPDIR/ws (outside $XDG_CACHE_HOME)
          # so nix build runs 100% offline inside the pure Nix sandbox.
          cp -r . "$TMPDIR/ws/pnyx"
          cp -r "${bwl}" "$TMPDIR/ws/bwl"
          chmod -R u+w "$TMPDIR/ws/bwl"
          cp -r "${bgpu-src}/pkg/bnaga" "$TMPDIR/ws/bnaga"
          chmod -R u+w "$TMPDIR/ws/bnaga"
          cp -r "${blood-src}/pkg" "$TMPDIR/ws/pkg"
          chmod -R u+w "$TMPDIR/ws/pkg"

          cat > "$TMPDIR/ws/workspace.blood" <<'WS'
Workspace {
    toolchain: "0.0.28"
    members: [
        "pnyx"
        "pnyx/vendor/bgpu-vk"
        "pnyx/vendor/psychoscript"
        "bnaga"
        "bwl"
        "pkg/abi"
        "pkg/color"
        "pkg/gpu"
        "pkg/image"
        "pkg/jsonrpc"
        "pkg/math"
        "pkg/mcp"
        "pkg/mcp/stdio"
        "pkg/motion"
        "pkg/regex"
        "pkg/svg"
        "pkg/toml"
        "pkg/ui/tokens"
        "pkg/verify"
        "pkg/xml"
    ]
}
WS

          rewrite_pkg() {
            local file="$1"
            local prefix="$2"
            sed -i \
              -e 's|Dep { name: "abi", source: \.Blood|Dep { name: "abi", source: .Path { path: "'"$prefix"'pkg/abi" }|g' \
              -e 's|Dep { name: "color", source: \.Blood|Dep { name: "color", source: .Path { path: "'"$prefix"'pkg/color" }|g' \
              -e 's|Dep { name: "gpu", source: \.Blood|Dep { name: "gpu", source: .Path { path: "'"$prefix"'pkg/gpu" }|g' \
              -e 's|Dep { name: "image", source: \.Blood|Dep { name: "image", source: .Path { path: "'"$prefix"'pkg/image" }|g' \
              -e 's|Dep { name: "jsonrpc", source: \.Blood|Dep { name: "jsonrpc", source: .Path { path: "'"$prefix"'pkg/jsonrpc" }|g' \
              -e 's|Dep { name: "math", source: \.Blood|Dep { name: "math", source: .Path { path: "'"$prefix"'pkg/math" }|g' \
              -e 's|Dep { name: "mcp", source: \.Blood|Dep { name: "mcp", source: .Path { path: "'"$prefix"'pkg/mcp" }|g' \
              -e 's|Dep { name: "mcp\.stdio", source: \.Blood|Dep { name: "mcp.stdio", source: .Path { path: "'"$prefix"'pkg/mcp/stdio" }|g' \
              -e 's|Dep { name: "motion", source: \.Blood|Dep { name: "motion", source: .Path { path: "'"$prefix"'pkg/motion" }|g' \
              -e 's|Dep { name: "regex", source: \.Blood|Dep { name: "regex", source: .Path { path: "'"$prefix"'pkg/regex" }|g' \
              -e 's|Dep { name: "svg", source: \.Blood|Dep { name: "svg", source: .Path { path: "'"$prefix"'pkg/svg" }|g' \
              -e 's|Dep { name: "toml", source: \.Blood|Dep { name: "toml", source: .Path { path: "'"$prefix"'pkg/toml" }|g' \
              -e 's|Dep { name: "ui\.tokens", source: \.Blood|Dep { name: "ui.tokens", source: .Path { path: "'"$prefix"'pkg/ui/tokens" }|g' \
              -e 's|Dep { name: "verify", source: \.Blood|Dep { name: "verify", source: .Path { path: "'"$prefix"'pkg/verify" }|g' \
              -e 's|Dep { name: "xml", source: \.Blood|Dep { name: "xml", source: .Path { path: "'"$prefix"'pkg/xml" }|g' \
              -e 's|source: \.Git { url: "https://github.com/ribelo/bwl", rev: "c3d0e6fb2b17f41b4f31bd9eb7d5ea29432897a1" }|source: .Path { path: "'"$prefix"'bwl" }|g' \
              -e 's|source: \.Git { url: "https://github.com/Joseluk/bgpu", tag: "v0.1.3", path: "pkg/bnaga" }|source: .Path { path: "'"$prefix"'bnaga" }|g' \
              "$file"
          }

          rewrite_pkg "$TMPDIR/ws/pnyx/package.blood" "../"
          rewrite_pkg "$TMPDIR/ws/pnyx/vendor/psychoscript/package.blood" "../../../"
          rewrite_pkg "$TMPDIR/ws/bwl/package.blood" "../"
          rewrite_pkg "$TMPDIR/ws/pkg/mcp/package.blood" "../../"
          rewrite_pkg "$TMPDIR/ws/pkg/mcp/stdio/package.blood" "../../../"
          rm -f "$TMPDIR/ws/pnyx/workspace.blood" "$TMPDIR/ws/pnyx/package.lock" "$TMPDIR/ws/bwl/package.lock"

          (cd "$TMPDIR/ws/pnyx" && blood build --opt 3 -o "$TMPDIR/ws/pnyx/pnyx")
          cp "$TMPDIR/ws/pnyx/pnyx" ./pnyx
          runHook postBuild
        '';

        installPhase = ''
          runHook preInstall
          mkdir -p "$out/bin" "$out/share/wayland-sessions"
          cp pnyx "$out/bin/pnyx"
          chmod +x "$out/bin/pnyx"

          # Ensure all runtime libraries resolve via RUNPATH without LD_LIBRARY_PATH (for greetd/systemd).
          old_rpath="$(patchelf --print-rpath "$out/bin/pnyx" || true)"
          extra_rpath="${pkgs.lib.makeLibraryPath nativeDeps}"
          if [ -n "$old_rpath" ]; then
            patchelf --set-rpath "$old_rpath:$extra_rpath" "$out/bin/pnyx"
          else
            patchelf --set-rpath "$extra_rpath" "$out/bin/pnyx"
          fi

          cat > "$out/share/wayland-sessions/pnyx.desktop" <<'DESKTOP'
[Desktop Entry]
Name=Pnyx
Comment=Scrollable-tiling Wayland compositor
Exec=pnyx --kms
Type=Application
DesktopNames=pnyx
DESKTOP

          # The binary is the only source of this file.
          mkdir -p "$out/share/xdg-desktop-portal"
          "$out/bin/pnyx" portals-conf > "$out/share/xdg-desktop-portal/pnyx-portals.conf"
          runHook postInstall
        '';

        passthru.providedSessions = [ "pnyx" ];

        meta = {
          description = "Pure-Blood scrollable tiling Wayland compositor with opt-in Agent Worlds";
          license = pkgs.lib.licenses.mit;
          platforms = [ "x86_64-linux" ];
          mainProgram = "pnyx";
        };
      };
      devShell = (pkgs.mkShell.override { stdenv = pkgs.clangStdenv; }) {
        hardeningDisable = [ "fortify" ];

        nativeBuildInputs = [
          blood
          pkgs.pkg-config
          pkgs.shaderc
          pkgs.wayland-scanner
          pkgs.wayland-protocols
          pkgs.wlr-protocols
          pkgs.wayland-utils
          pkgs.xwayland-satellite
          pkgs.foot
        ];

        buildInputs = nativeDeps;

        # Expose Nix library paths to Blood's clang invocations (both C compiles and linking).
        BLOOD_TOOLCHAIN = "local";
        BLOOD_CC = "${pkgs.clangStdenv.cc}/bin/clang";
        NIX_CFLAGS_COMPILE = "-isystem ${pkgs.libdrm.dev}/include/libdrm";
        LD_LIBRARY_PATH = pkgs.lib.makeLibraryPath nativeDeps;

        BWL_WAYLAND_XML = "${pkgs.wayland-scanner}/share/wayland/wayland.xml";
        BWL_WAYLAND_PROTOCOLS_DIR = "${pkgs.wayland-protocols}/share/wayland-protocols";
        BWL_WLR_PROTOCOLS_DIR = "${pkgs.wlr-protocols}/share/wlr-protocols";
      };
    in
    {
      packages.${system} = {
        pnyx = pnyxPkg;
        default = pnyxPkg;
      };

      devShells.${system} = {
        default = devShell;
        # Keep the normal shell on the user's GPU. CI has no render node.
        ci = devShell.overrideAttrs (old: {
          nativeBuildInputs = old.nativeBuildInputs ++ (with pkgs; [ ffmpeg fontconfig util-linux python3 ]);
          FONTCONFIG_FILE = pkgs.makeFontsConf {
            fontDirectories = with pkgs; [ dejavu_fonts unifont noto-fonts noto-fonts-cjk-sans noto-fonts-color-emoji ];
          };
          VK_DRIVER_FILES = "${pkgs.mesa}/share/vulkan/icd.d/lvp_icd.x86_64.json";
          __EGL_VENDOR_LIBRARY_FILENAMES = "${pkgs.mesa}/share/glvnd/egl_vendor.d/50_mesa.json";
          LIBGL_DRIVERS_PATH = "${pkgs.mesa}/lib/dri";
          BLOOD_JOBS = "2";
          # Resolve native cohort dependencies even without LD_LIBRARY_PATH.
          NIX_LDFLAGS = "-rpath ${pkgs.lib.makeLibraryPath nativeDeps}";
        });
      };
    };
}
