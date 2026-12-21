"""Inputs pesto must reject with a diagnostic, exit code 1, and no output."""

import argparse
import json
import os
import re
import shutil
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
# pylint: disable=wrong-import-position
import harness  # noqa: E402
from harness import CmdArg  # noqa: E402
# pylint: enable=wrong-import-position


class Args(argparse.Namespace):  # pylint: disable=too-few-public-methods
    """Command-line arguments."""

    pesto: str
    source_dir: Path
    work_dir: Path


def parse_args() -> Args:
    """Parse the command line."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--pesto", required=True)
    parser.add_argument("--source-dir", required=True, type=Path)
    parser.add_argument("--work-dir", required=True, type=Path)
    return parser.parse_args(namespace=Args())


def body(args: Args) -> None:
    """Run every rejection case."""
    work = args.work_dir.resolve()
    work.mkdir(parents=True, exist_ok=True)
    os.environ.update(harness.SANITIZER_ENV, TMPDIR=str(work))

    def reject(name: str, diagnostic: str, *pesto_args: CmdArg) -> None:
        generated = work / "generated.c"
        generated.unlink(missing_ok=True)
        out, err = work / f"{name}.out", work / f"{name}.err"
        with open(out, "wb") as out_file, open(err, "wb") as err_file:
            code = harness.spawn([args.pesto, *pesto_args, "-o", "generated.c"], work, 15,
                                 stdout=out_file, stderr=err_file)
        errors = err.read_text(errors="replace")
        if (code != 1 or not re.search(diagnostic, errors)
                or harness.SANITIZER_REPORT.search(errors) or generated.exists()):
            raise harness.CaseFailed(
                f"{name}: expected diagnostic '{diagnostic}' and exit 1, "
                f"got '{harness.describe_status(code)}'\n{errors}")

    fixtures = args.source_dir / "fixtures"
    shutil.copyfile(fixtures / "pointwise.c", work / "input.c")
    invalid_tiles: list[list[int]] = [[0], [-3, 2], []]
    for tiles in invalid_tiles:
        config = {"passes": [{"uuid": "pluto", "options": {"tile": True, "tile-sizes": tiles}},
                             {"uuid": "codegen-cloog"}]}
        (work / "invalid-tiles.json").write_text(json.dumps(config), encoding="utf-8")
        reject(f"tiles-{json.dumps(tiles, separators=(',', ':'))}", "Tile sizes must be",
               "--config", "invalid-tiles.json", "input.c")

    # CLooG supports these domains (a positive regression exercises that path),
    # while Pluto's importer cannot represent local dimensions in a domain.
    # The default pipeline no longer runs Pluto: ask for it explicitly.
    shutil.copyfile(fixtures / "guarded_stride.c", work / "stride.c")
    pluto_config = {"passes": [{"uuid": "pluto"}, {"uuid": "codegen-cloog"}]}
    (work / "pluto.json").write_text(json.dumps(pluto_config), encoding="utf-8")
    reject("stride", "Pluto does not support local dimensions in domains",
           "--config", "pluto.json", "stride.c")

    # In accesses they are supported, but not by Candl's dependence analysis.
    shutil.copyfile(fixtures / "modulo_access.c", work / "modulo.c")
    candl_config = {"passes": [{"uuid": "pluto", "options": {"isldep": False, "candldep": True}},
                               {"uuid": "codegen-cloog"}]}
    (work / "candl.json").write_text(json.dumps(candl_config), encoding="utf-8")
    reject("modulo-candl", "Pluto does not support local dimensions in accesses",
           "--config", "candl.json", "modulo.c")

    # TpzTiling tiles one top-level loop; CLooG splits this nest in two at a
    # condition on the outer iterator. It used to emit wrong code for it.
    shutil.copyfile(fixtures / "tpz_split.c", work / "tpz_split.c")
    tpz_config = {"passes": [
        {"uuid": "pluto", "options": {"identity": True, "tile": False, "parallel": False,
                                      "intratileopt": False}},
        {"uuid": "skew", "transform": ["x = gap", "y = j", "z = k"]},
        {"uuid": "isl-tpz-tiling"},
        {"uuid": "codegen-cloog"}]}
    (work / "tpz-split.json").write_text(json.dumps(tpz_config), encoding="utf-8")
    reject("tpz-split", "several top-level loops|top-level loops, only one can be tiled",
           "--config", "tpz-split.json", "tpz_split.c")

    # skew's "substitute": one entry per statement, only for iterators the
    # statement lacks; without it, an iterator no sibling loop has is an error.
    shutil.copyfile(fixtures / "trisolv_like.c", work / "trisolv_like.c")
    for name, skew, diagnostic in (
            ("skew-substitute-size", {"substitute": [{"j": "0"}]},
             "'substitute' has 1 entries, but the scop has 3 statements"),
            ("skew-substitute-own", {"substitute": [{"i": "0"}, {}, {"j": "i"}]},
             "has an iterator 'i', it cannot be substituted"),
            ("skew-substitute-name", {"substitute": [{"j": "q"}, {}, {"j": "i"}]},
             "'q' is neither one of its iterators nor a parameter"),
            ("skew-infer", {"transform": ["x = i + q", "y = j"]},
             "cannot infer a value for 'q'.*no sibling loop iterates on it")):
        skew_config = {"passes": [
            {"uuid": "pluto", "options": {"identity": True, "tile": False, "parallel": False,
                                          "intratileopt": False}},
            {"uuid": "skew", "transform": ["x = i + j", "y = j"], **skew},
            {"uuid": "isl-tpz-tiling"},
            {"uuid": "codegen-cloog"}]}
        (work / f"{name}.json").write_text(json.dumps(skew_config), encoding="utf-8")
        reject(name, diagnostic, "--config", f"{name}.json", "trisolv_like.c")

    # Pluto skews the tile loops of this stencil. param-tiling only handles that
    # with its experimental run-time scheduled tiling, which is opt-in.
    shutil.copyfile(fixtures / "stencil.c", work / "stencil.c")
    skewed_config = {"passes": [
        {"uuid": "pluto", "options": {"tile": True, "parallel": True}},
        {"uuid": "param-tiling", "gen-trahrhe": True, "types": ["algebraic"]},
        {"uuid": "codegen-cloog"}]}
    (work / "skewed-tiles.json").write_text(json.dumps(skewed_config), encoding="utf-8")
    reject("skewed-tiles", "the tile loops are skewed.*isl-tpz-tiling",
           "--config", "skewed-tiles.json", "stencil.c")

    # param-tiling computes the tile bounds of a statement group from one
    # statement, and leaves CLooG's guards alone: both used to give wrong code.
    param_config = {"passes": [
        {"uuid": "pluto", "options": {"tile": True, "parallel": True}},
        {"uuid": "param-tiling", "gen-trahrhe": True, "types": ["algebraic"]},
        {"uuid": "codegen-cloog"}]}
    (work / "param-tiling.json").write_text(json.dumps(param_config), encoding="utf-8")
    for fixture, diagnostic in (
            ("param_tiling_coverage", "the first iterations would be skipped"),
            ("param_tiling_tile_guard", "a statement guard uses the tile loop iterator")):
        shutil.copyfile(fixtures / f"{fixture}.c", work / f"{fixture}.c")
        reject(fixture, diagnostic, "--config", "param-tiling.json", f"{fixture}.c")

    source = (work / "input.c").read_text(encoding="utf-8").replace(
        "#pragma endscop",
        "#pragma endscop\n#pragma scop\nfor(i=0;i<n;i++) output[i][0] += 1;\n#pragma endscop")
    (work / "multiple.c").write_text(source, encoding="utf-8")
    reject("multiple-regions", "Only one scop region", "multiple.c")

    leftovers = sorted(work.glob(".pesto-*"))
    if leftovers:
        raise harness.CaseFailed("Temporary workspace leak: " + " ".join(map(str, leftovers)))


def main() -> None:
    """Entry point."""
    args = parse_args()
    harness.main(lambda: body(args))


if __name__ == "__main__":
    main()
