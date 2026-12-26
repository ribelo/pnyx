{
  description = "bleed: pure-Blood, human-first scrollable tiling Wayland compositor with opt-in god-mode Agent Worlds";

  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
    blood-nix.url = "github:sakompella/blood.nix";
    blood-nix.inputs.blood-nightly.url = "github:anomalyco/blood/v0.0.23";
  };

  nixConfig = {
    extra-substituters = [ "https://sakompella.cachix.org" ];
    extra-trusted-public-keys = [
      "sakompella.cachix.org-1:OjPugcb7pcTP4SjrmPXLV1TdP8v6XvoetfHnigyDtiA="
    ];
  };

  outputs =
    {
      self,
      nixpkgs,
      blood-nix,
      ...
    }:
    let
      system = "x86_64-linux";
      pkgs = import nixpkgs { inherit system; };
      blood = blood-nix.packages.${system}.blood-nightly;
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
    in
    {
      devShells.${system}.default = (pkgs.mkShell.override { stdenv = pkgs.clangStdenv; }) {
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
        BLOOD_CC = "${pkgs.clangStdenv.cc}/bin/clang";
        NIX_CFLAGS_COMPILE = "-isystem ${pkgs.libdrm.dev}/include/libdrm";
        LD_LIBRARY_PATH = pkgs.lib.makeLibraryPath nativeDeps;

        BWL_WAYLAND_XML = "${pkgs.wayland-scanner}/share/wayland/wayland.xml";
        BWL_WAYLAND_PROTOCOLS_DIR = "${pkgs.wayland-protocols}/share/wayland-protocols";
        BWL_WLR_PROTOCOLS_DIR = "${pkgs.wlr-protocols}/share/wlr-protocols";
      };
    };
}
