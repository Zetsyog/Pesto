{
  description = "Pesto - a polyhedral loop nest optimizer";

  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
    flake-utils.url = "github:numtide/flake-utils";
  };

  outputs =
    {
      nixpkgs,
      flake-utils,
      ...
    }:
    flake-utils.lib.eachDefaultSystem (
      system:
      let
        pkgs = nixpkgs.legacyPackages.${system};
        inherit (pkgs) lib;

        # cddlib's PostScript manual references texlive, which would otherwise end up in pesto's
        # runtime closure.
        cddlib = pkgs.cddlib.overrideAttrs (o: {
          postInstall = (o.postInstall or "") + ''
            rm -rf $out/share/doc
          '';
        });

        # Pinned sources of cmake/deps.json (the pins cmake/deps.cmake reads), handed to
        # FetchContent through FETCHCONTENT_SOURCE_DIR_<NAME> since the Nix sandbox has no network.
        # Test-only sources (googletest) are left out: the package builds without tests. Bump a pin
        # with utilities/update_dep.sh, which also recomputes its hash.
        deps = lib.mapAttrs (
          _: d:
          if d ? git then
            pkgs.fetchgit {
              url = d.git;
              inherit (d) rev hash;
              fetchSubmodules = false;
            }
          else
            pkgs.fetchzip { inherit (d) url hash; }
        ) (lib.filterAttrs (_: d: !(d.testOnly or false)) (lib.importJSON ./cmake/deps.json));

        # The version comes from the VERSION file (X.Y.Z or X.Y.Z-dev), the single source of truth.
        pestoVersion = lib.fileContents ./VERSION;

        pesto = pkgs.stdenv.mkDerivation {
          pname = "pesto";
          version = pestoVersion;
          # Only what the build reads, so that edits to tests or docs do not rebuild pesto.
          src = lib.fileset.toSource {
            root = ./.;
            fileset = lib.fileset.unions [
              ./CMakeLists.txt
              ./VERSION
              ./cmake
              ./polyhedral
              ./lib
              ./cli
              ./LICENSE
            ];
          };

          nativeBuildInputs = with pkgs; [
            cmake
            pkg-config
            git
            bison # clan
            flex # clan
            makeWrapper
          ];
          buildInputs = with pkgs; [
            gmp
            ntl
            cddlib
          ];

          cmakeFlags = [
            (lib.cmakeBool "PESTO_BUILD_TESTS" false)
          ]
          ++ lib.mapAttrsToList (
            name: src: lib.cmakeFeature "FETCHCONTENT_SOURCE_DIR_${lib.toUpper name}" "${src}"
          ) deps;

          # pesto runs a C preprocessor (gcc) and clang-format at runtime. They are appended so that
          # ones already on PATH take precedence.
          # muparser's pkg-config file joins its prefix with an absolute libdir (an upstream bug):
          # drop it, the CMake packages (lib/cmake/) are what pesto's library users need.
          postInstall = ''
            rm -f $out/lib/pkgconfig/muparser.pc
            wrapProgram $out/bin/pesto \
              --suffix PATH : ${
                lib.makeBinPath [
                  pkgs.stdenv.cc
                  pkgs.llvmPackages.clang-unwrapped # clang-format
                ]
              }
          '';

          meta = {
            description = "A polyhedral loop nest optimizer";
            # pesto is MIT, but the binary statically links barvinok (GPL v2+) and LGPL libraries.
            license = lib.licenses.gpl3Plus;
            platforms = lib.platforms.linux;
            mainProgram = "pesto";
          };
        };
      in
      {
        packages = {
          inherit pesto;
          default = pesto;
        };

        apps.default = flake-utils.lib.mkApp { drv = pesto; };

        checks = {
          inherit pesto;

          # The README workflow: the transformed kernel prints what the original prints.
          smoke =
            pkgs.runCommand "pesto-smoke"
              {
                nativeBuildInputs = [
                  pesto
                  pkgs.stdenv.cc
                ];
              }
              ''
                cp ${./test/workflow/kernel.c} kernel.c
                pesto kernel.c -o kernel.pesto.c
                gcc -O2 -fopenmp kernel.c -o baseline -lm
                gcc -O2 -fopenmp kernel.pesto.c -o transformed -lm
                ./baseline > expected
                OMP_NUM_THREADS=2 ./transformed > actual
                cmp expected actual
                touch $out
              '';
        };

        devShells.default = pkgs.mkShell {
          packages = with pkgs; [
            git
            gcc
            clang-tools # clang-format, clangd

            gdb
            valgrind

            pkgconf
            cmake
            ninja
            bison
            flex

            # trahrhe
            libyaml
            gmp
            ntl
            libmpc
            cddlib
            glpk

            shfmt
            bc
            cmake-format
            likwid

            gitlab-ci-local
            jq # utilities/update_dep.sh
            git-cliff # CHANGELOG.md and release notes (cliff.toml)

            gtest

            # utilities/gen_maxcut.py
            (python3.withPackages (ps: [ ps.sympy ]))
          ];

          shellHook = ''
            export PESTO="$PWD/build/cli/pesto"
            export ROOT_DIR="$PWD/test/pesto-bench/"
            export LD_LIBRARY_PATH="${pkgs.stdenv.cc.cc.lib}/lib''${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
            export NIX_ENFORCE_NO_NATIVE=0
            export POLYCC="''${POLYCC:-$HOME/code/repo/pluto-dev/polycc}"
            export PLUTO="$POLYCC"
            export PATH="$PWD/build/bin:$PATH" # iscc
          '';
        };
      }
    );
}
