#!/usr/bin/env python3
"""Build/verify the fixed CL03 browser package; no discovery or compilation.

The manifest checks integrity, not authenticity. Authenticate the archive's
SHA-256 through a separately trusted qualification record before using it.
"""

import argparse
import gzip
import hashlib
import io
import json
import os
from pathlib import Path, PurePosixPath
import re
import stat
import subprocess
import sys
import tarfile
import tempfile


ROOT = Path(__file__).resolve().parent.parent
WEB_FILES = (
    "index.html", "harness.mjs", "session.mjs", "worker.mjs", "turtle.mjs",
    "protocol.mjs", "styles.css", "examples/square.lgo",
)
RUNTIME_FILES = ("pico-logo.mjs", "pico-logo.wasm", "build.json")
EMSCRIPTEN_REVISION = "7a5d93b50f6a3a35e85a0d2fc9e667b8498e6aed"
COMPILER_FILES = {"emcc", "emcc.py", "emscripten-version.txt", "emscripten-revision.txt",
                  "LICENSE", "bin/clang", "bin/wasm-ld", "bin/wasm-opt"}
# Observed in the actual 4.0.23 link map; additional libraries require review.
LINKED_ARCHIVES = {"libc-debug.a", "libcompiler_rt.a", "libemmalloc-debug.a", "libstubs-debug.a"}
BUILD_FLAGS = [
    "-std=c11", "-O2", "-g0", "-DMAX_OP_STACK_DEPTH=512",
    "--no-entry", "-sMODULARIZE=1", "-sEXPORT_ES6=1",
    "-sEXPORT_NAME=createPicoLogo", "-sENVIRONMENT=web,worker,node",
    "-sDYNAMIC_EXECUTION=0", "-sFILESYSTEM=0", "-sMALLOC=emmalloc",
    "-sALLOW_MEMORY_GROWTH=0", "-sINITIAL_MEMORY=33554432", "-sSTACK_SIZE=1048576",
    "-sABORTING_MALLOC=0", "-sASSERTIONS=1",
    "-sEXPORTED_FUNCTIONS=['_logo_wasm_create','_logo_wasm_eval','_logo_wasm_destroy','_malloc','_free']",
    "-sEXPORTED_RUNTIME_METHODS=['HEAPU8']",
]
PROFILE = {"memoryBytes": 33554432, "stackBytes": 1048576,
           "memoryGrowth": False, "filesystem": False,
           "singleTurtle": True, "boundaryMode": "window"}
NOTICE_HASHES = {
    "licenses/tailwindcss-MIT.txt": "60e0b68c0f35c078eef3a5d29419d0b03ff84ec1df9c3f9d6e39a519a5ae7985",
    "licenses/pcg-MIT.txt": "67cce7e631a9068dad37306bd8fbf51753c918bcbd3acaf312b8ecc4707a3dae",
    "licenses/pico-logo-MIT.txt": "56797e8f6e7dc62df3b6478ec470142b00fe3e20ace88c51f7ecbef77845a28e",
    "licenses/emscripten-MIT-NCSA.txt": "620a78084fc7ca97c0b5dea9abf891f3ffcadfdbf305276f099c9c4e12fc1d86",
    "licenses/emscripten-runtime-notices.txt": "baa6e9f64c97b6c82b7acb4f0ce5c7b5ef5acc604b74f4bde315ff6e3d757d59",
    "licenses/emscripten-AUTHORS.txt": "8585fa1b981f576f52806833481323007ccac5c00f31a873215e31c0f42820f0",
    "licenses/musl-MIT.txt": "f9bc4423732350eb0b3f7ed7e91d530298476f8fec0c6c427a1c04ade22655af",
    "licenses/musl-extra-notices.txt": "459535eaca798b770b7173fd7b521f88e087e9ac68f906dbcb78c9a17d98cc32",
    "licenses/musl-math-notices.txt": "9beab8831a8c3e2dd7126b254ceb59c88d21f6b0d7e8784dceab4f57c42eb99e",
    "licenses/compiler-rt-Apache-LLVM.txt": "1a8f1058753f1ba890de984e48f0242a3a5c29a6a8f2ed9fd813f36985387e8d",
}
# These names are also emitted in the runtime's separate notice inventory.
PROVIDER_NOTICES = {
    "JSMN-LICENSE.txt": (1061, "4675b94a50d2afe811c52785463c854f1156056632cce17cc7133939eac8ed55"),
    "INIH-LICENSE.txt": (1510, "9ae3b39e83e9158e44b67733baa3bb2d84e80efdcfb14a5820210a42c7abdf7f"),
    "CRISPLIB-LICENSE.txt": (1078, "bddd7c54c915cd4bf69a13658cc866ae8c913178ce2d807acb53fa1538835e14"),
}
# The first path in each tuple identifies the independently selected provider.
CRISPLIB_MODULE_INPUTS = {
    "CRISPLIB_LOGO": ("crc16.c", "interpreter.c", "parts.h", "include/crisp/crc16.h"),
    "CRISPLIB_LOGO_SEARCH": ("search.c", "search-interpreter.c", "search-arguments.h",
                             "search-number.h", "include/crisp/search.h"),
    "CRISPLIB_LOGO_SORT": ("sort.c", "sort-interpreter.c", "sort-arguments.h", "search-number.h",
                           "include/crisp/sort.h", "include/crisp/search.h"),
    "CRISPLIB_LOGO_Q8": ("c/core/q8.c", "bindings/logo/q8-interpreter.c",
                         "bindings/logo/q8-number.h", "include/crisp/q8.h", "include/crisp/search.h"),
    "CRISPLIB_LOGO_BASE64": ("c/core/base64.c", "bindings/logo/base64-interpreter.c",
                             "bindings/logo/base64-number.h", "bindings/shared/base64-stage.h",
                             "include/crisp/base64.h"),
    "CRISPLIB_LOGO_BASE64_ENCODE": ("c/core/base64_encode.c", "bindings/logo/base64_encode-interpreter.c",
                             "bindings/logo/base64_encode-number.h", "bindings/shared/base64_encode-stage.h",
                             "include/crisp/base64_encode.h"),
    "CRISPLIB_LOGO_INI": ("c/core/ini.c", "bindings/logo/ini-interpreter.c",
                          "bindings/logo/ini-number.h", "bindings/shared/ini-stage.h",
                          "include/crisp/ini.h", "vendor/inih/ini.c", "vendor/inih/ini.h"),
    "CRISPLIB_LOGO_JSON": ("c/core/json.c", "bindings/logo/json-interpreter.c",
                           "bindings/logo/json-number.h", "bindings/shared/json-stage.h",
                           "include/crisp/json.h", "vendor/jsmn/jsmn.h"),
    "CRISPLIB_LOGO_HEX": ("hex.c", "hex-interpreter.c", "hex-number.h", "include/crisp/hex.h"),
    "CRISPLIB_LOGO_PRNG": ("prng.c", "prng-interpreter.c", "prng-number.h", "include/crisp/prng.h"),
}
FILES = {name: 0o644 for name in (
    *WEB_FILES, *("runtime/" + name for name in RUNTIME_FILES),
    *NOTICE_HASHES, "README.md",
)}
MEMBERS = {**FILES, "manifest.json": 0o644}
ALL_MEMBERS = {*MEMBERS, *("licenses/" + name for name in PROVIDER_NOTICES)}
DIRECTORIES = {"runtime", "examples", "licenses"}
MAX_WASM = 8 * 1024 * 1024
MAX_TEXT = 512 * 1024
HEX40 = re.compile(r"[0-9a-f]{40}\Z")
HEX64 = re.compile(r"[0-9a-f]{64}\Z")
README = b"""# Pico Logo standalone browser package

Serve this directory through a local HTTP server and open index.html:

    python3 -m http.server 8000 --bind 127.0.0.1

The complete runtime is local. No CDN, remote package download, external
fonts, artwork, inherited games or firmware filesystem image is required.
Keep the directory intact; loading via file:// is not supported. Offline
means a locally served complete package without access to the Internet;
this package does not install a service worker or promise browser caching.

This is the CL03 standalone interpreter harness. Logo runs in an owned Web
Worker. Stop terminates and retires that worker. Disposal retires the owner.
Source/input, console bytes, turtle events and worker messages have separate
limits. The interface displays source errors and draws the initial
single-turtle graphics subset.

It is not a Logo compiler or the Brickwright integration. Unsupported
graphics, asynchronous interactive input, sound, filesystem access and
firmware/device operation retain their separate roadmap milestones.

The runtime is built with pinned Emscripten 4.0.23. runtime/build.json
records compiler/source inputs, build flags and generated output hashes.
manifest.json binds those files to the exact browser files in this archive.
Its source identity describes the packaging checkout; runtime/build.json
describes the compilation checkout. Different revisions are legitimate only
when the recorded compilation input bytes still match. Neither JSON file is
a signed attestation. Authenticate the whole archive against the SHA-256 in
a separately trusted release or qualification record. Self-consistency alone
does not establish who built or reviewed a package.

Runtime notices are in licenses/. Emscripten's compiler, LLVM toolchain,
Python, Node and the test browser are build/test tools; their executables
are not distributed in this archive. Generated Emscripten loader/runtime
code and linked C library/compiler builtins are redistributed and have their
own preserved notices. The application and original example use MIT.
The palette uses Tailwind Labs' MIT-licensed colours. The PCG source carries
Copyright 2014-2019 Melissa O'Neill <oneill@pcg-random.org>, and the PCG
Project contributors. The upstream MIT license records the 2014-2017 notice.
The portable math notice collection includes optional functions the linker
may remove; complete notice inclusion is not a claim that they all execute.

Portable additions: Copyright 2026 CrispStrobe contributors, under MIT.
Source: https://github.com/CrispStrobe/pico-logo
Upstream: https://github.com/BlairLeduc/pico-logo
"""


JSON_GUIDE = b"""
This runtime also includes the CrispLib bounded JSON tokenizer. Stage successive
ASCII bytes with cljsonput, count tokens with cljsontokens, and read token kinds,
spans or child counts with cljsonfield. The CrispLib and jsmn MIT notices are in
licenses/CRISPLIB-LICENSE.txt and licenses/JSMN-LICENSE.txt.
"""


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def package_guide(receipt):
    notices = {item["path"] for item in receipt.get("notices", [])}
    guide = README
    if "JSMN-LICENSE.txt" in notices:
        guide += JSON_GUIDE
    if "INIH-LICENSE.txt" in notices:
        guide += b"\nThis runtime includes the bounded CrispLib INI reader. Stage the section, key and document with cliniput, then read the value length or bytes with clinifield. See licenses/INIH-LICENSE.txt.\n"
    if "-DCRISPLIB_LOGO_Q8=1" in receipt["flags"]:
        guide += b"\nUse clq8mul a b for saturating Q8.8 multiplication. Both inputs and the result are signed integer counts of 1/256.\n"
    if "-DCRISPLIB_LOGO_BASE64=1" in receipt["flags"]:
        guide += b"\nUse clb64put index byte to stage padded Base64. clb64read capacity (-1) returns its decoded length, and clb64read capacity index reads a decoded byte.\n"
    if "-DCRISPLIB_LOGO_BASE64_ENCODE=1" in receipt["flags"]:
        guide += b"\nStage up to 93 bytes with clb64eput index byte. clb64eread capacity (-1) gives the padded Base64 length; an index reads that output byte.\n"
    return guide


def json_object(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise ValueError(f"duplicate JSON key: {key}")
        result[key] = value
    return result


def parse_json(data):
    return json.loads(data, object_pairs_hook=json_object)


def digest(value):
    return isinstance(value, str) and HEX64.fullmatch(value) is not None


def source_identity(value):
    return (isinstance(value, dict)
            and isinstance(value.get("revision"), str)
            and HEX40.fullmatch(value["revision"]) is not None
            and isinstance(value.get("tree"), str)
            and HEX40.fullmatch(value["tree"]) is not None
            and type(value.get("dirty")) is bool)


def limit_for(name):
    return MAX_WASM if name == "runtime/pico-logo.wasm" else MAX_TEXT


def read_regular(path, limit):
    info = path.lstat()
    if not stat.S_ISREG(info.st_mode) or info.st_size > limit:
        raise ValueError(f"not an admitted regular file: {path}")
    data = path.read_bytes()
    if len(data) > limit:
        raise ValueError(f"file exceeds package limit: {path}")
    return data


def check_feature_profile(receipt, input_paths):
    sources = {path.removeprefix("core/crisplib/") for path in input_paths
               if path.startswith("core/crisplib/")}
    flags = BUILD_FLAGS.copy()
    expected = []
    if sources:
        if not sources.intersection({"c/core/json.c", "c/core/ini.c", "c/core/q8.c", "c/core/base64.c", "c/core/base64_encode.c"}):
            raise ValueError("unreviewed CrispLib browser package profile")
        required = set()
        for feature, inputs in CRISPLIB_MODULE_INPUTS.items():
            if inputs[0] not in sources:
                continue
            required.update(inputs)
            if feature != "CRISPLIB_LOGO_INI":
                required.add("include/crisp/types.h")
            flags.append(f"-D{feature}=1")
            if feature in ("CRISPLIB_LOGO_JSON", "CRISPLIB_LOGO_INI", "CRISPLIB_LOGO_Q8", "CRISPLIB_LOGO_BASE64", "CRISPLIB_LOGO_BASE64_ENCODE"):
                flags.extend(("-Icore/crisplib", "-Icore/crisplib/include"))
            elif "-Icore/crisplib/include" not in flags:
                flags.append("-Icore/crisplib/include")
        if sources != required:
            raise ValueError("CrispLib sources differ from the selected provider inventory")
        names = []
        if "c/core/json.c" in sources:
            names.append("JSMN-LICENSE.txt")
        if "c/core/ini.c" in sources:
            names.append("INIH-LICENSE.txt")
        names.append("CRISPLIB-LICENSE.txt")
        expected = [{"path": name, "size": PROVIDER_NOTICES[name][0], "sha256": PROVIDER_NOTICES[name][1]}
                    for name in names]
    if receipt.get("flags") != flags:
        raise ValueError("compiler flags differ from the admitted finite-memory browser profile")
    if receipt.get("notices", []) != expected:
        raise ValueError("runtime notices differ from the selected provider inventory")


def check_build(payload):
    receipt = parse_json(payload["runtime/build.json"])
    if (not isinstance(receipt, dict)
            or receipt.get("schema") != "pico-logo-wasm-build-v1"
            or type(receipt.get("schemaVersion")) is not int or receipt["schemaVersion"] != 1
            or not source_identity(receipt.get("source"))):
        raise ValueError("unsupported or incomplete WASM build identity")
    toolchain = receipt.get("toolchain")
    if (not isinstance(toolchain, dict) or toolchain.get("name") != "emscripten"
            or toolchain.get("version") != "4.0.23"
            or toolchain.get("revision") != EMSCRIPTEN_REVISION
            or not isinstance(toolchain.get("emccVersion"), str)
            or not re.search(r"\b4\.0\.23\b", toolchain["emccVersion"])
            or EMSCRIPTEN_REVISION not in toolchain["emccVersion"]):
        raise ValueError("WASM build must identify the pinned Emscripten 4.0.23 revision")
    for label, records in (("compiler", toolchain.get("files")),
                           ("source", receipt.get("inputs"))):
        if not isinstance(records, list) or not records:
            raise ValueError(f"missing {label} input hashes")
        seen = set()
        for item in records:
            if not isinstance(item, dict):
                raise ValueError(f"invalid {label} input hash")
            path = item.get("path")
            if (not isinstance(path, str) or not path or path in seen
                    or "\\" in path or PurePosixPath(path).is_absolute()
                    or any(part in ("", ".", "..") for part in path.split("/"))
                    or not digest(item.get("sha256"))):
                raise ValueError(f"invalid or duplicate {label} input identity")
            seen.add(path)
        if label == "compiler" and seen != COMPILER_FILES:
            raise ValueError("compiler files differ from the pinned inventory")
        if label == "source":
            check_feature_profile(receipt, seen)
    profile = receipt.get("profile")
    if (not isinstance(profile, dict) or set(profile) != set(PROFILE)
            or any(type(profile[key]) is not type(value) or profile[key] != value
                   for key, value in PROFILE.items())):
        raise ValueError("WASM profile differs from the admitted browser runtime")
    archives = receipt.get("linkedArchives")
    if not isinstance(archives, list) or len(archives) != len(LINKED_ARCHIVES):
        raise ValueError("linked runtime archives differ from the reviewed inventory")
    seen = set()
    for item in archives:
        if not isinstance(item, dict):
            raise ValueError("invalid linked runtime archive identity")
        name = item.get("name")
        if (not isinstance(name, str) or name not in LINKED_ARCHIVES or name in seen
                or not digest(item.get("sha256"))):
            raise ValueError("unreviewed or duplicate linked runtime archive")
        seen.add(name)
    outputs = receipt.get("outputs")
    if not isinstance(outputs, list) or len(outputs) != 2:
        raise ValueError("build output inventory must contain loader and WASM only")
    found = set()
    for output in outputs:
        if not isinstance(output, dict):
            raise ValueError("invalid build output")
        name = output.get("path")
        if not isinstance(name, str) or name in found:
            raise ValueError("invalid or duplicate build output")
        if name not in ("pico-logo.mjs", "pico-logo.wasm"):
            raise ValueError("unexpected build output")
        data = payload["runtime/" + name]
        if (type(output.get("size")) is not int or output["size"] != len(data)
                or output.get("sha256") != sha256(data)):
            raise ValueError(f"build output identity mismatch: {name}")
        found.add(name)
    if payload["runtime/pico-logo.wasm"][:8] != b"\x00asm\x01\x00\x00\x00":
        raise ValueError("runtime is not a WebAssembly version 1 module")
    return receipt


def check_payload(payload, modes):
    if not MEMBERS.keys() <= payload.keys():
        raise ValueError("missing required browser package member")
    receipt = check_build(payload)
    notices = {"licenses/" + item["path"]: item["sha256"] for item in receipt.get("notices", [])}
    files_expected = {**FILES, **dict.fromkeys(notices, 0o644)}
    if modes != {**files_expected, "manifest.json": 0o644} or set(payload) != set(modes):
        raise ValueError("package members or modes differ from the fixed allowlist")
    manifest = parse_json(payload["manifest.json"])
    if (not isinstance(manifest, dict) or manifest.get("schemaVersion") != 1
            or manifest.get("product") != "pico-logo-browser"
            or manifest.get("authenticity") != "external-sha256-required"
            or not source_identity(manifest.get("source"))
            or manifest["source"].get("repository") != "https://github.com/CrispStrobe/pico-logo"):
        raise ValueError("unsupported or incomplete browser package manifest")
    files = manifest.get("files")
    if not isinstance(files, dict) or set(files) != set(files_expected):
        raise ValueError("manifest files differ from the fixed allowlist")
    for name in files_expected:
        expected = {"sha256": sha256(payload[name]), "size": len(payload[name]), "mode": "0644"}
        if files[name] != expected:
            raise ValueError(f"payload digest, size or mode mismatch: {name}")
    for name, expected in {**NOTICE_HASHES, **notices}.items():
        if sha256(payload[name]) != expected:
            raise ValueError(f"required notice differs from the reviewed text: {name}")
    if payload["README.md"] != package_guide(receipt):
        raise ValueError("package guide differs from the reviewed text")
    if manifest.get("runtimeBuild") != {
            "receipt": "runtime/build.json", "sha256": sha256(payload["runtime/build.json"]),
            "source": receipt["source"], "toolchainVersion": "4.0.23"}:
        raise ValueError("manifest does not bind the WASM build receipt")
    return manifest


def verify(path):
    payload, modes = {}, {}
    if path.is_symlink():
        raise ValueError("package path must not be a symlink")
    if path.is_dir():
        for directory, directories, filenames in os.walk(path, followlinks=False):
            for name in directories:
                item = Path(directory) / name
                if item.is_symlink() or item.relative_to(path).as_posix() not in DIRECTORIES:
                    raise ValueError(f"unexpected package directory: {item}")
            for name in filenames:
                item = Path(directory) / name
                name = item.relative_to(path).as_posix()
                if name not in ALL_MEMBERS:
                    raise ValueError(f"unexpected package member: {name}")
                payload[name] = read_regular(item, limit_for(name))
                modes[name] = stat.S_IMODE(item.lstat().st_mode)
    else:
        info = path.lstat()
        maximum = MAX_WASM + len(ALL_MEMBERS) * (MAX_TEXT + 1024) + 10240
        if not stat.S_ISREG(info.st_mode) or info.st_size > maximum:
            raise ValueError("package archive must be a bounded regular file")
        # Bound decompression before tarfile reads extended headers. Scan past
        # zero blocks so concatenated archives cannot hide additional members.
        with gzip.open(path, "rb") as stream:
            raw = stream.read(maximum + 1)
        if len(raw) > maximum:
            raise ValueError("expanded package exceeds the archive limit")
        with tarfile.open(fileobj=io.BytesIO(raw), mode="r:", ignore_zeros=True) as archive:
            for item in archive:
                limit = limit_for(item.name)
                if (item.name not in ALL_MEMBERS or item.name in payload
                        or not item.isfile() or not 0 <= item.size <= limit):
                    raise ValueError(f"unexpected or invalid package member: {item.name}")
                with archive.extractfile(item) as stream:
                    payload[item.name] = stream.read(limit + 1)
                modes[item.name] = item.mode
                if len(payload[item.name]) != item.size:
                    raise ValueError(f"truncated package member: {item.name}")
    return check_payload(payload, modes)


def source_metadata():
    def git(*args):
        return subprocess.check_output(["git", "-C", str(ROOT), *args],
                                       text=True, stderr=subprocess.DEVNULL).strip()
    return {"repository": "https://github.com/CrispStrobe/pico-logo",
            "revision": git("rev-parse", "HEAD"), "tree": git("rev-parse", "HEAD^{tree}"),
            "dirty": bool(git("status", "--porcelain"))}


def build(runtime, output):
    payload = {name: read_regular(ROOT / "web" / name, MAX_TEXT) for name in WEB_FILES}
    payload.update({"runtime/" + name: read_regular(runtime / name, limit_for("runtime/" + name))
                    for name in RUNTIME_FILES})
    payload.update({name: read_regular(ROOT / "web" / name, MAX_TEXT) for name in NOTICE_HASHES})
    receipt = check_build(payload)
    payload["README.md"] = package_guide(receipt)
    for notice in receipt.get("notices", []):
        name = notice["path"]
        payload["licenses/" + name] = read_regular(runtime / name, MAX_TEXT)
    # Reject stale binaries after source changes; documentation-only changes
    # are allowed when the recorded compilation input bytes still match.
    for item in receipt["inputs"]:
        if sha256(read_regular(ROOT / item["path"], MAX_TEXT)) != item["sha256"]:
            raise ValueError(f"WASM build input has changed: {item['path']}")
    manifest = {"schemaVersion": 1, "product": "pico-logo-browser",
                "authenticity": "external-sha256-required", "source": source_metadata(),
                "runtimeBuild": {"receipt": "runtime/build.json",
                                 "sha256": sha256(payload["runtime/build.json"]),
                                 "source": receipt["source"], "toolchainVersion": "4.0.23"},
                "files": {name: {"sha256": sha256(data), "size": len(data), "mode": "0644"}
                          for name, data in payload.items()}}
    payload["manifest.json"] = (json.dumps(manifest, indent=2, sort_keys=True) + "\n").encode()
    check_payload(payload, dict.fromkeys(payload, 0o644))
    output.parent.mkdir(parents=True, exist_ok=True)
    temporary = None
    try:
        with tempfile.NamedTemporaryFile(dir=output.parent, delete=False) as raw:
            temporary = Path(raw.name)
            with gzip.GzipFile(filename="", fileobj=raw, mode="wb", mtime=0) as compressed:
                with tarfile.open(fileobj=compressed, mode="w", format=tarfile.USTAR_FORMAT) as archive:
                    for name in sorted(payload):
                        item = tarfile.TarInfo(name)
                        item.size, item.mode, item.mtime = len(payload[name]), 0o644, 0
                        archive.addfile(item, io.BytesIO(payload[name]))
        verify(temporary)
        os.chmod(temporary, 0o644)
        os.link(temporary, output)  # Atomic publication; preserve existing output.
    finally:
        if temporary is not None:
            temporary.unlink(missing_ok=True)
    return {"archive": str(output), "sha256": sha256(output.read_bytes()),
            "size": output.stat().st_size, "members": sorted(payload)}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    create = commands.add_parser("build", help="package the pinned runtime and fixed browser files")
    create.add_argument("--runtime", type=Path, default=ROOT / "web/runtime")
    create.add_argument("--output", type=Path, required=True)
    check = commands.add_parser("verify", help="verify an archive or extracted package without execution")
    check.add_argument("package", type=Path)
    args = parser.parse_args()
    try:
        result = build(args.runtime, args.output) if args.command == "build" else verify(args.package)
        print(json.dumps(result, indent=2, sort_keys=True))
    except (OSError, EOFError, ValueError, UnicodeError, subprocess.CalledProcessError, tarfile.TarError) as error:
        print(f"package_browser: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
