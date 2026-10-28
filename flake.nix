{
  description = "uvc-kvm-viewer: Linux-native USB KVM viewer (SDL3, V4L2, CH9329)";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";

  outputs = { self, nixpkgs }:
    let
      systems = [ "x86_64-linux" "aarch64-linux" ];
      forAllSystems = f: nixpkgs.lib.genAttrs systems (system: f nixpkgs.legacyPackages.${system});
      interFont = pkgs: "${pkgs.inter}/share/fonts/truetype/InterVariable.ttf";
    in
    {
      packages = forAllSystems (pkgs: {
        default = pkgs.stdenv.mkDerivation {
          pname = "uvc-kvm-viewer";
          version = "0.1.0";
          src = pkgs.lib.fileset.toSource {
            root = ./.;
            fileset = pkgs.lib.fileset.unions [
              ./meson.build
              ./meson.options
              ./src
              ./tests
              ./third_party
              ./data
            ];
          };
          nativeBuildInputs = with pkgs; [
            meson
            ninja
            pkg-config
            desktop-file-utils
          ];
          buildInputs = with pkgs; [
            sdl3
            sdl3-ttf
            libjpeg_turbo
            inih
          ];
          mesonFlags = [ (pkgs.lib.mesonOption "font_path" (interFont pkgs)) ];
          doCheck = true;
        };
      });

      devShells = forAllSystems (pkgs: {
        default = pkgs.mkShell {
          nativeBuildInputs = with pkgs; [
            meson
            ninja
            pkg-config
            desktop-file-utils
          ];
          buildInputs = with pkgs; [
            sdl3
            sdl3-ttf
            libjpeg_turbo
            inih
          ];
          packages = with pkgs; [
            v4l-utils # v4l2-ctl
            usbutils # lsusb
            evtest
          ];
          # The default font_path is the Arch location, which does not exist on NixOS.
          env.UVC_KVM_VIEWER_FONT = interFont pkgs;
        };
      });
    };
}
