{
  description = "uvc-kvm-viewer: Linux-native USB KVM viewer (SDL3, V4L2, CH9329)";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";

  outputs = { self, nixpkgs }:
    let
      systems = [ "x86_64-linux" "aarch64-linux" ];
      forAllSystems = f: nixpkgs.lib.genAttrs systems (system: f nixpkgs.legacyPackages.${system});
    in
    {
      devShells = forAllSystems (pkgs: {
        default = pkgs.mkShell {
          nativeBuildInputs = with pkgs; [
            meson
            ninja
            pkg-config
          ];
          buildInputs = with pkgs; [
            sdl3
            libjpeg_turbo
          ];
          packages = with pkgs; [
            v4l-utils # v4l2-ctl
            usbutils # lsusb
            evtest
          ];
        };
      });
    };
}
