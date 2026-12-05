#!/usr/bin/env python3
"""Build the admitted browser runtime with one exact Emscripten revision.

This script never downloads a toolchain or packages inherited assets. Install
Emscripten 4.0.23 separately, activate it, and pass --emcc if it is not on PATH.
Runtime output is written only after a successful link. The build receipt is
a reproducibility record, not an attestation; authenticate a published archive
against a separately trusted hash before adopting it into another application.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shlex
import shutil
import stat
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent.parent
VERSION = "4.0.23"
REVISION = "7a5d93b50f6a3a35e85a0d2fc9e667b8498e6aed"
MANIFEST = ROOT / "devices/wasm/sources.json"
FLAGS = [
    "-std=c11", "-O2", "-g0", "-DMAX_OP_STACK_DEPTH=512",
    "--no-entry", "-sMODULARIZE=1", "-sEXPORT_ES6=1",
    "-sEXPORT_NAME=createPicoLogo", "-sENVIRONMENT=web,worker,node",
    "-sDYNAMIC_EXECUTION=0", "-sFILESYSTEM=0", "-sMALLOC=emmalloc",
    "-sALLOW_MEMORY_GROWTH=0", "-sINITIAL_MEMORY=33554432",
    "-sSTACK_SIZE=1048576",
    "-sABORTING_MALLOC=0", "-sASSERTIONS=1",
    "-sEXPORTED_FUNCTIONS=['_logo_wasm_create','_logo_wasm_eval','_logo_wasm_destroy','_malloc','_free']",
    "-sEXPORTED_RUNTIME_METHODS=['HEAPU8']",
]


def run(args, *, env=None):
    return subprocess.run(args, cwd=ROOT, env=env, check=True,
                          text=True, stdout=subprocess.PIPE,
                          stderr=subprocess.PIPE).stdout


def sha256(path):
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        while chunk := stream.read(1024 * 1024):
            digest.update(chunk)
    return digest.hexdigest()


def regular(path):
    if not stat.S_ISREG(path.lstat().st_mode):
        raise ValueError(f"not a regular admitted input: {path}")
    return path


def local_input(name):
    """Refuse path traversal, symlinks, and inputs outside the admitted code."""
    path = ROOT / name
    if (path.resolve() != path.absolute() or not path.is_file()
            or ".." in Path(name).parts or Path(name).is_absolute()):
        raise ValueError(f"invalid source path: {name}")
    allowed = (name.startswith("core/") or name.startswith("devices/")
               or name in ("scripts/build_wasm.py", "third_party/pcg/pcg32_impl.h"))
    if not allowed or path.suffix not in (".c", ".h", ".json", ".py"):
        raise ValueError(f"unapproved source input: {name}")
    return regular(path)


def source_state():
    return {
        "revision": run(["git", "rev-parse", "HEAD"]).strip(),
        "tree": run(["git", "rev-parse", "HEAD^{tree}"]).strip(),
        "dirty": bool(run(["git", "status", "--porcelain", "--untracked-files=normal"]).strip()),
    }


def discover_inputs(emcc, sources, common, env):
    # -MM includes repository headers and the included original turtle .c,
    # but excludes SDK/system headers, which belong to the pinned toolchain.
    text = run([str(emcc), *common, "-MM", *sources], env=env)
    names = set(sources)
    for line in text.replace("\\\n", "").splitlines():
        if ":" not in line:
            continue
        _, dependencies = line.split(":", 1)
        for name in shlex.split(dependencies):
            path = Path(name)
            full = path if path.is_absolute() else ROOT / path
            # Compiler dependencies may contain ../ from quoted includes.
            # Normalize only compiler output; manifest paths remain strict.
            if any(part.is_symlink() for part in (full, *full.parents)):
                raise ValueError(f"symlink in compiler input: {name}")
            name = str(full.resolve().relative_to(ROOT))
            local_input(name)
            names.add(name)
    names.update(("scripts/build_wasm.py", "devices/wasm/sources.json"))
    return [{"path": name, "sha256": sha256(local_input(name))}
            for name in sorted(names)]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--emcc", default=os.environ.get("EMCC", "emcc"))
    parser.add_argument("--output", type=Path, default=ROOT / "web/runtime")
    parser.add_argument("--with-crisplib-q8", action="store_true",
                        help="compile signed Q8.8 multiplication under core/crisplib")
    parser.add_argument("--with-crisplib-base64", action="store_true",
                        help="compile bounded Base64 decoding under core/crisplib")
    parser.add_argument("--with-crisplib-base64-encode", action="store_true",
                        help="compile bounded Base64 encoding under core/crisplib")
    parser.add_argument("--with-crisplib-ini", action="store_true",
                        help="compile the bounded inih reader staged under core/crisplib")
    parser.add_argument("--with-crisplib-json", action="store_true",
                        help="compile the bounded jsmn tokenizer staged under core/crisplib")
    parser.add_argument("--with-crisplib-hex", action="store_true",
                        help="compile the hexadecimal decoder under core/crisplib")
    parser.add_argument("--with-crisplib-prng", action="store_true",
                        help="compile the explicit-state PRNG under core/crisplib")
    parser.add_argument("--with-crisplib-sort", action="store_true",
                        help="compile the bounded signed sort under core/crisplib")
    parser.add_argument("--with-crisplib-search", action="store_true",
                        help="compile the reviewed indexed search under core/crisplib")
    parser.add_argument("--with-crisplib-crc16", action="store_true",
                        help="compile the reviewed CrispLib sources staged under core/crisplib")
    parser.add_argument("--work-dir", type=Path,
                        help="Keep linker map and symbol map in this build-only directory.")
    args = parser.parse_args()
    located = shutil.which(args.emcc)
    if not located:
        raise ValueError(f"missing Emscripten {VERSION}: activate the pinned SDK or use --emcc")
    emcc = Path(located).resolve()
    sdk = emcc.parent
    if ((sdk / "emscripten-version.txt").read_text().strip().strip('"') != VERSION
            or (sdk / "emscripten-revision.txt").read_text().strip() != REVISION):
        raise ValueError(f"requires Emscripten {VERSION} at {REVISION}")
    env = os.environ.copy()
    # Caller may set EM_CACHE to a writable scratch directory. The script
    # never modifies the toolchain sources or provisions a different SDK.
    version_output = run([str(emcc), "--version"], env=env).strip()
    if not re.search(r"\b4\.0\.23\b", version_output) or REVISION not in version_output:
        raise ValueError("emcc version output does not match the pinned compiler")

    manifest = json.loads(MANIFEST.read_text())
    if (manifest.get("schema") != "pico-logo-wasm-sources-v1"
            or manifest.get("emscriptenVersion") != VERSION
            or manifest.get("emscriptenRevision") != REVISION):
        raise ValueError("invalid pinned source manifest")
    sources = list(manifest["sources"])
    feature_flags = []
    if args.with_crisplib_crc16:
        sources.extend(("core/crisplib/interpreter.c", "core/crisplib/crc16.c"))
        feature_flags = ["-DCRISPLIB_LOGO=1", "-Icore/crisplib/include"]
    if args.with_crisplib_search:
        sources.extend(("core/crisplib/search-interpreter.c", "core/crisplib/search.c"))
        feature_flags.append("-DCRISPLIB_LOGO_SEARCH=1")
        if "-Icore/crisplib/include" not in feature_flags:
            feature_flags.append("-Icore/crisplib/include")
    if args.with_crisplib_sort:
        sources.extend(("core/crisplib/sort-interpreter.c", "core/crisplib/sort.c"))
        feature_flags.append("-DCRISPLIB_LOGO_SORT=1")
        if "-Icore/crisplib/include" not in feature_flags:
            feature_flags.append("-Icore/crisplib/include")
    if args.with_crisplib_q8:
        sources.extend(("core/crisplib/bindings/logo/q8-interpreter.c", "core/crisplib/c/core/q8.c"))
        feature_flags.extend(("-DCRISPLIB_LOGO_Q8=1", "-Icore/crisplib", "-Icore/crisplib/include"))
    if args.with_crisplib_base64:
        sources.extend(("core/crisplib/bindings/logo/base64-interpreter.c", "core/crisplib/c/core/base64.c"))
        feature_flags.extend(("-DCRISPLIB_LOGO_BASE64=1", "-Icore/crisplib", "-Icore/crisplib/include"))
    if args.with_crisplib_base64_encode:
        sources.extend(("core/crisplib/bindings/logo/base64_encode-interpreter.c", "core/crisplib/c/core/base64_encode.c"))
        feature_flags.extend(("-DCRISPLIB_LOGO_BASE64_ENCODE=1", "-Icore/crisplib", "-Icore/crisplib/include"))
    if args.with_crisplib_ini:
        sources.extend(("core/crisplib/bindings/logo/ini-interpreter.c", "core/crisplib/c/core/ini.c"))
        feature_flags.extend(("-DCRISPLIB_LOGO_INI=1", "-Icore/crisplib", "-Icore/crisplib/include"))
    if args.with_crisplib_json:
        sources.extend(("core/crisplib/bindings/logo/json-interpreter.c", "core/crisplib/c/core/json.c"))
        feature_flags.extend(("-DCRISPLIB_LOGO_JSON=1", "-Icore/crisplib", "-Icore/crisplib/include"))
    if args.with_crisplib_hex:
        sources.extend(("core/crisplib/hex-interpreter.c", "core/crisplib/hex.c"))
        feature_flags.append("-DCRISPLIB_LOGO_HEX=1")
        if "-Icore/crisplib/include" not in feature_flags:
            feature_flags.append("-Icore/crisplib/include")
    if args.with_crisplib_prng:
        sources.extend(("core/crisplib/prng-interpreter.c", "core/crisplib/prng.c"))
        feature_flags.append("-DCRISPLIB_LOGO_PRNG=1")
        if "-Icore/crisplib/include" not in feature_flags:
            feature_flags.append("-Icore/crisplib/include")
    if not sources or len(set(sources)) != len(sources):
        raise ValueError("empty or duplicate source inventory")
    for name in sources:
        local_input(name)
        if not name.endswith(".c"):
            raise ValueError(f"not a translation unit: {name}")

    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    if any((output / name).exists() for name in ("pico-logo.mjs", "pico-logo.wasm", "build.json")):
        raise ValueError("output already contains a runtime; use a new directory for an independent build")
    work = args.work_dir.resolve() if args.work_dir else Path(tempfile.mkdtemp(prefix="pico-logo-wasm-"))
    work.mkdir(parents=True, exist_ok=True)
    target = work / "pico-logo.mjs"
    if target.exists() or (work / "pico-logo.wasm").exists():
        raise ValueError("work directory already contains a runtime")
    common = ["-std=c11", "-DMAX_OP_STACK_DEPTH=512", "-I", str(ROOT)]
    inputs = discover_inputs(emcc, sources, common + feature_flags, env)
    state = source_state()
    command = [str(emcc), *FLAGS, *feature_flags, "-I", str(ROOT),
               f"-ffile-prefix-map={ROOT}=.", f"-fmacro-prefix-map={ROOT}=.",
               *sources, "-lm", "--emit-symbol-map",
               f"-Wl,-Map={work / 'pico-logo.link.map'}", "-o", str(target)]
    subprocess.run(command, cwd=ROOT, env=env, check=True)
    artifacts = []
    notices = []
    notice_files = []
    if args.with_crisplib_json:
        notice_files.append(("vendor/jsmn/LICENSE", "JSMN-LICENSE.txt"))
    if args.with_crisplib_ini:
        notice_files.append(("vendor/inih/LICENSE.txt", "INIH-LICENSE.txt"))
    if args.with_crisplib_q8 or args.with_crisplib_base64 or args.with_crisplib_base64_encode or notice_files:
        notice_files.append(("LICENSE", "CRISPLIB-LICENSE.txt"))
    for source, dest in notice_files:
        shutil.copyfile(regular(ROOT / "core/crisplib" / source), work / dest)
        notices.append({"path": dest, "size": (work / dest).stat().st_size, "sha256": sha256(work / dest)})
    for name in ("pico-logo.mjs", "pico-logo.wasm"):
        path = regular(work / name)
        artifacts.append({"path": name, "size": path.stat().st_size, "sha256": sha256(path)})
    if (work / "pico-logo.wasm").read_bytes()[:8] != b"\0asm\x01\0\0\0":
        raise ValueError("link output is not WebAssembly version 1")

    # Record actual link archive members. Absolute build/cache paths are
    # normalized; this is evidence for runtime-component/license admission.
    map_path = work / "pico-logo.link.map"
    map_text = map_path.read_text()
    linked_archives = sorted(set(re.findall(r"([^\s()]+\.a)\(", map_text)))
    if not linked_archives:
        raise ValueError("link map has no recognized archive members; inspect the actual link before admission")
    linked_inputs = []
    for archive in linked_archives:
        path = Path(archive)
        if not path.is_absolute():
            path = ROOT / path
        regular(path)
        # Cache location is environment-specific, archive basename and hash
        # are the identity; linked member names remain in the retained map.
        linked_inputs.append({"name": path.name, "sha256": sha256(path)})
    tool_files = []
    for name in ("emcc", "emcc.py", "emscripten-version.txt", "emscripten-revision.txt", "LICENSE"):
        tool_files.append({"path": name, "sha256": sha256(regular(sdk / name))})
    # Resolve the actual configured native tools, including SDK symlinks.
    llvm_root = Path(run([str(sdk / "em-config"), "LLVM_ROOT"], env=env).strip())
    binaryen_root = Path(run([str(sdk / "em-config"), "BINARYEN_ROOT"], env=env).strip())
    for name, tool in (("bin/clang", llvm_root / "clang"),
                       ("bin/wasm-ld", llvm_root / "wasm-ld"),
                       ("bin/wasm-opt", binaryen_root / "bin/wasm-opt")):
        tool_files.append({"path": name, "sha256": sha256(regular(tool.resolve()))})
    receipt = {
        "schema": "pico-logo-wasm-build-v1", "schemaVersion": 1,
        "toolchain": {"name": "emscripten", "version": VERSION,
                      "revision": REVISION, "emccVersion": version_output,
                      "files": tool_files},
        "source": state, "inputs": inputs, "flags": FLAGS + feature_flags,
        "linkedArchives": linked_inputs,
        "outputs": artifacts,
        **({"notices": notices} if notices else {}),
        "profile": {"memoryBytes": 33554432, "stackBytes": 1048576,
                    "memoryGrowth": False, "filesystem": False,
                    "singleTurtle": True, "boundaryMode": "window"},
    }
    # Detect accidental edits during compilation before publishing a receipt.
    if state != source_state() or any(
            item["sha256"] != sha256(local_input(item["path"])) for item in inputs):
        raise ValueError("source changed during build; repeat from a stable checkpoint")
    for item in [*artifacts, *notices]:
        shutil.copyfile(work / item["path"], output / item["path"])
    (output / "build.json").write_text(json.dumps(receipt, indent=2, sort_keys=True) + "\n")
    print(json.dumps({"runtime": str(output), "workDir": str(work),
                      "outputs": artifacts}, indent=2))


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, KeyError, subprocess.CalledProcessError) as error:
        print(f"WASM build refused: {error}", file=sys.stderr)
        if isinstance(error, subprocess.CalledProcessError) and error.stderr:
            print(error.stderr, file=sys.stderr)
        sys.exit(1)
