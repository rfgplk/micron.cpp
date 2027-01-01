#!/usr/bin/env python3
"""Stage pinned AOCL-LibM and fdlibm builds privately for run_vs_math.py."""
# copyright since 2024 david lucius severus
# distributed under the boost software license version one point zero
import argparse
from pathlib import Path
import shutil
import subprocess as sp
import tempfile

BIN = Path(__file__).resolve().parents[1] / "bin"
AOCL = "155b5ab00879dd0d4fcf89aa602415ced5546218"
FDLIBM = "61c059fed98e2ed8d26ca39617321134b33e535a"


def checkout(repo, revision, local=None):
    target = BIN / repo.split("/")[-1]
    if not target.exists():
        with tempfile.TemporaryDirectory(dir=BIN) as tmp:
            git = ["git", "-C", tmp]
            sp.run([*git, "init", "-q"], check=True)
            source = local.resolve() if local and local.is_dir() else f"https://github.com/{repo}.git"
            sp.run([*git, "fetch", "-q", "--depth=1", source, revision], check=True)
            sp.run([*git, "checkout", "-q", "--detach", "FETCH_HEAD"], check=True)
            Path(tmp).rename(target)
    git = ["git", "-C", target]
    if (sp.check_output([*git, "rev-parse", "HEAD"], text=True).strip() != revision
            or sp.call([*git, "diff", "--quiet", "HEAD"])):
        raise RuntimeError(f"expected a clean {revision} checkout in {target}")
    return target


def aocl(args):
    src = checkout("amd/aocl-libm-ose", AOCL, args.aocl_source)
    build = BIN / "aocl-build"
    sp.run(["cmake", "-S", src, "-B", build, "-DCMAKE_BUILD_TYPE=Release"], check=True)
    sp.run(["cmake", "--build", build, "-j", str(args.jobs)], check=True)
    library = next(build.rglob("libalm.so"))
    shutil.copyfile(library, BIN / "libalm.so")


def fdlibm():
    src = checkout("freemint/fdlibm", FDLIBM)
    sources = {
        "s": "sin cos tan atan asinh tanh expm1 log1p fabs copysign floor scalbn finite isnan isinf rint issig trunc ceil "
             "cbrt frexp ldexp fpclassify",
        "e": "asin acos atan2 acosh atanh sinh cosh exp exp2 exp10 log log2 log10 pow rem_pio2 sqrt",
        "k": "sin cos tan rem_pio2",
    }
    files = [f"{kind}_{name}{suffix}.c" for kind, names in sources.items()
             for name in names.split() for suffix in ("", "f")]
    # NOTE: disable the x87 replacements and hide aliases that could interpose on the oracle
    exports = BIN / "fd.map"
    exports.write_text("{ global: __ieee754_*; __cbrt; __cbrtf; local: *; };\n")
    compat = [f"-D__{side}_NAMESPACE_{ns}=" for side in ("BEGIN", "END") for ns in ("STD", "C99")]
    sp.run(["gcc", "-std=gnu11", "-Iinclude", *compat, "-D__NO_MATH_INLINES", "-D_IEEE_LIBM", "-D__set_errno(e)=(errno=(e))",
            "-O3", "-march=native", "-ffp-contract=off", "-fno-builtin", "-fPIC",
            "-ffunction-sections", "-fdata-sections", "-shared", "-Wl,-Bsymbolic,--gc-sections,-z,defs",
            f"-Wl,--version-script={exports}", "-o", BIN / "libfdlibm.so", *files, "-lm"], cwd=src, check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--aocl-source", type=Path, default=Path("/code/Git/aocl-libm-ose"))
    parser.add_argument("-j", "--jobs", type=int, default=4)
    parser.add_argument("libraries", nargs="*", help="aocl, fdlibm (default both)")
    args = parser.parse_args()
    libraries = args.libraries or ["aocl", "fdlibm"]
    if args.jobs < 1 or set(libraries) - {"aocl", "fdlibm"}:
        parser.error("invalid job count or library")
    BIN.mkdir(exist_ok=True)
    if "fdlibm" in libraries:
        fdlibm()
    if "aocl" in libraries:
        aocl(args)


if __name__ == "__main__":
    main()
