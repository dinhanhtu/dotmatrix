{
  description = "dotmatrix: animated dot-matrix backdrops for the terminal";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";

  outputs = { self, nixpkgs }:
    let
      systems = [ "x86_64-linux" "aarch64-linux" "x86_64-darwin" "aarch64-darwin" ];
      forAll = f: nixpkgs.lib.genAttrs systems (system: f nixpkgs.legacyPackages.${system});
      mkPackage = pkgs: pkgs.stdenv.mkDerivation {
        pname = "dotmatrix";
        version = "0.3.2";
        src = self;
        makeFlags = [ "PREFIX=${placeholder "out"}" ];
        doCheck = true;
        checkTarget = "check";
        meta = {
          description = "Animated dot-matrix backdrops for the terminal";
          license = {
            spdxId = "PolyForm-Noncommercial-1.0.0";
            fullName = "PolyForm Noncommercial License 1.0.0";
            url = "https://polyformproject.org/licenses/noncommercial/1.0.0";
            free = false;
          };
          mainProgram = "dotmatrix";
          platforms = pkgs.lib.platforms.unix;
        };
      };
    in
    {
      packages = forAll (pkgs: rec {
        dotmatrix = mkPackage pkgs;
        default = dotmatrix;
      });

      overlays.default = final: _prev: { dotmatrix = mkPackage final; };

      devShells = forAll (pkgs: {
        default = pkgs.mkShell { packages = [ pkgs.gnumake pkgs.gcc pkgs.gdb ]; };
      });
    };
}
