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

        # Pinned sources of cmake/deps.cmake, handed to FetchContent through
        # FETCHCONTENT_SOURCE_DIR_<NAME> since the Nix sandbox has no network. `git`/`rev` and `url`
        # mirror cmake/deps.cmake: `nix flake check` (checks.deps-pinned) fails when they drift.
        # googletest is left out: the package builds without tests.
        github = owner: repo: rev: hash: {
          git = "https://github.com/${owner}/${repo}.git";
          inherit rev;
          src = pkgs.fetchFromGitHub {
            inherit
              owner
              repo
              rev
              hash
              ;
          };
        };
        inria = repo: rev: hash: {
          git = "https://gitlab.inria.fr/crossett/${repo}.git";
          inherit rev;
          src = pkgs.fetchFromGitLab {
            domain = "gitlab.inria.fr";
            owner = "crossett";
            inherit repo rev hash;
          };
        };
        archive = url: hash: {
          inherit url;
          src = pkgs.fetchzip { inherit url hash; };
        };
        deps = {
          spdlog = github "gabime" "spdlog" "v1.17.0" "sha256-bL3hQmERXNwGmDoi7+wLv/TkppGhG6cO47k1iZvJGzY=";
          json = archive "https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz" "sha256-cnGfiVhXzqfj5Fay823wntWcTnbh8r2SefDLslb1Dh0=";
          muparser = archive "https://github.com/beltoforion/muparser/archive/refs/tags/v2.3.5.zip" "sha256-CE3xgJr2RNsNMrj8Cf6xd/pD9M1OlHEclTW6xZV5X30=";
          piplib =
            github "periscop" "piplib" "89090bfd8497c5a196ec1b1e3f314d9f8e20dacb"
              "sha256-+mSG0KyWPP8V2YxdLoxUn/MdHcdFzcOnaHip/Wvd9Mg=";
          osl =
            github "periscop" "openscop" "2f8617355f095c05ef78cd3762c2fd1cdb9a629f"
              "sha256-LdKTvA3RR98JQcZdIZ4/Vu2q7OoUQOjm2brb7D2AW0Q=";
          candl =
            github "periscop" "candl" "6820f76b7b6b29222ba9cd1e6c0cc4e08b561dc8"
              "sha256-zFGD8Bag9KrrfQYooiVuv6h6XlusYaCVzGWdu2zL628=";
          polylib =
            github "vincentloechner" "polylib" "9822337ad3f75477a4c8d860e361d92e47bffe0c"
              "sha256-84ETFvHluX58JJUau19gSDkKmq7I8au81s1McxjwrhM=";
          isl =
            github "bondhugula" "isl-for-pluto" "0114734350a32cbc6811cfc12693f3f40d14621b"
              "sha256-pKdqZDe2ODOTfjRN8uidTd4IdrjtSq8vZMtotr99Lbw=";
          pluto =
            inria "pluto-openscop" "dacbfd98ee9b71de6c7ed52c1c68495a972937b4"
              "sha256-PUMgvxW2SbGN3PZBgSQuoCNKVaGvmEWoH1XGpAZ1XpU=";
          cloog =
            github "periscop" "cloog" "059654afb0a7b2716073167423afd06002886cad"
              "sha256-BIu7hD0hpZGWt1BnFfj+85PI62LekGcP21SGQtzMRCw=";
          clan =
            github "Fley14" "clan" "cc911383c37624af7cf874d36b99ad3c092daafc"
              "sha256-xB6610bAwFV/+0kJ5LKLGZPSrZbGgWi978ibtAVVDiI=";
          barvinok = rec {
            git = "https://repo.or.cz/barvinok.git";
            rev = "barvinok-0.41.8";
            src = pkgs.fetchgit {
              url = git;
              inherit rev;
              fetchSubmodules = false;
              hash = "sha256-jHno6X1EOuv4aR+/+F8r5gbI7uLrMhuPvbYY9VG93fg=";
            };
          };
          trahrhe =
            github "Zetsyog" "trahrhe-blitzcrank" "57793fa8169adb0588367e70c68b519b65991a26"
              "sha256-8E6ZpniYNFIA9/ycUMy7HTuDA+L6U1cWoCwZGDIiU9c=";
        };

        # The version comes from CMakeLists.txt (PESTO_VERSION_*), the single source of truth.
        cmakeLists = builtins.readFile ./CMakeLists.txt;
        versionField =
          name:
          let
            m = builtins.match ".*\nset\\(PESTO_VERSION_${name} ([^ )]+)\\).*" cmakeLists;
          in
          if m == null then throw "flake.nix: PESTO_VERSION_${name} not found in CMakeLists.txt" else builtins.head m;
        pestoVersion = "${versionField "MAJOR"}.${versionField "MINOR"}.${versionField "PATCH"}";

        pesto = pkgs.stdenv.mkDerivation {
          pname = "pesto";
          version = pestoVersion;
          # Only what the build reads, so that edits to tests or docs do not rebuild pesto.
          src = lib.fileset.toSource {
            root = ./.;
            fileset = lib.fileset.unions [
              ./CMakeLists.txt
              ./cmake
              ./lib
              ./cli
              ./LICENSE
            ];
          };

          nativeBuildInputs = with pkgs; [
            cmake
            pkg-config
            git
            bison
            flex
            maxima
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
            name: dep: lib.cmakeFeature "FETCHCONTENT_SOURCE_DIR_${lib.toUpper name}" "${dep.src}"
          ) deps;

          # pesto runs maxima (trahrhe), a C preprocessor (gcc) and clang-format at runtime. The
          # compilers are appended so that ones already on PATH take precedence.
          postInstall = ''
            wrapProgram $out/bin/pesto \
              --prefix PATH : ${lib.makeBinPath [ pkgs.maxima ]} \
              --suffix PATH : ${
                lib.makeBinPath [
                  pkgs.stdenv.cc
                  pkgs.llvmPackages.clang-unwrapped # clang-format
                ]
              }
          '';

          meta = {
            description = "A polyhedral loop nest optimizer";
            license = lib.licenses.mit;
            platforms = lib.platforms.linux;
            mainProgram = "pesto";
          };
        };

        # cmake/deps.cmake's script-mode listing ("name|url|rev"), as the pins above describe it.
        pinnedDeps = lib.concatMapStrings (name: ''
          ${name}|${deps.${name}.git or deps.${name}.url}|${deps.${name}.rev or ""}
        '') (lib.attrNames deps);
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

          # The pins above match cmake/deps.cmake.
          deps-pinned =
            pkgs.runCommand "pesto-deps-pinned"
              {
                nativeBuildInputs = [ pkgs.cmake ];
                expected = pinnedDeps;
                passAsFile = [ "expected" ];
              }
              ''
                cmake -DPESTO_DEPS_LIST=ON -P ${./cmake/deps.cmake} | grep -v '^googletest|' | sort > actual
                sort "$expectedPath" > expected
                if ! diff -u expected actual; then
                  echo "flake.nix pins (-) differ from cmake/deps.cmake (+): update flake.nix" >&2
                  exit 1
                fi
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
            bison
            flex

            # trahrhe
            libyaml
            gmp
            ntl
            maxima
            libmpc
            cddlib
            glpk

            shfmt
            bc
            cmake-format
            likwid

            gitlab-ci-local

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
