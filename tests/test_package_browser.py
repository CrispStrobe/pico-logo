#!/usr/bin/env python3
"""Exercise the browser packager through its actual CLI against built WASM.

Usage: python3 tests/test_package_browser.py --runtime web/runtime -v
Browser execution of the extracted/relocated package is a separate suite.
"""

import argparse
import copy
import gzip
import hashlib
import io
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile
import tempfile
import unittest


ROOT = Path(__file__).resolve().parent.parent
SCRIPT = ROOT / "scripts/package_browser.py"
RUNTIME = ROOT / "web/runtime"
EXPECTED = {
    "index.html", "harness.mjs", "session.mjs", "worker.mjs", "turtle.mjs",
    "protocol.mjs", "styles.css", "examples/square.lgo",
    "runtime/pico-logo.mjs", "runtime/pico-logo.wasm", "runtime/build.json",
    "licenses/tailwindcss-MIT.txt", "licenses/pcg-MIT.txt",
    "licenses/pico-logo-MIT.txt", "licenses/emscripten-MIT-NCSA.txt",
    "licenses/emscripten-runtime-notices.txt", "licenses/emscripten-AUTHORS.txt", "licenses/musl-MIT.txt",
    "licenses/musl-extra-notices.txt", "licenses/musl-math-notices.txt", "licenses/compiler-rt-Apache-LLVM.txt",
    "README.md", "manifest.json",
}


class BrowserPackageTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory(prefix="logo-browser-package-")
        self.addCleanup(temporary.cleanup)
        self.directory = Path(temporary.name)
        self.archive = self.directory / "browser.tar.gz"
        self.invoke("build", "--runtime", RUNTIME, "--output", self.archive)

    def invoke(self, *args, succeeds=True):
        result = subprocess.run([sys.executable, str(SCRIPT), *map(str, args)],
                                text=True, stdout=subprocess.PIPE,
                                stderr=subprocess.PIPE, timeout=30)
        if succeeds:
            self.assertEqual(result.returncode, 0, result.stderr)
            return json.loads(result.stdout)
        self.assertNotEqual(result.returncode, 0, result.stdout)
        self.assertIn("package_browser:", result.stderr)
        self.assertNotIn("Traceback", result.stderr)
        return result

    def extract(self):
        self.invoke("verify", self.archive)
        package = self.directory / "extracted"
        package.mkdir()
        with tarfile.open(self.archive, "r:gz") as archive:
            for item in archive:
                target = package / item.name
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_bytes(archive.extractfile(item).read())
                target.chmod(item.mode)
        return package

    def mutate_archive(self, transform):
        output = self.directory / "changed.tar.gz"
        with tarfile.open(self.archive, "r:gz") as source, tarfile.open(output, "w:gz") as target:
            records = [(copy.copy(item), source.extractfile(item).read()) for item in source]
            for item, data in transform(records):
                target.addfile(item, io.BytesIO(data) if item.isfile() else None)
        return output

    def write_member(self, package, name, data):
        """Rehash modified content so the specific policy, not checksum, rejects it."""
        (package / name).write_bytes(data)
        manifest_path = package / "manifest.json"
        manifest = json.loads(manifest_path.read_text())
        manifest["files"][name].update(sha256=hashlib.sha256(data).hexdigest(), size=len(data))
        if name == "runtime/build.json":
            manifest["runtimeBuild"]["sha256"] = hashlib.sha256(data).hexdigest()
        manifest_path.write_text(json.dumps(manifest))

    def test_exact_inventory_hashes_modes_notices_and_build_binding(self):
        manifest = self.invoke("verify", self.archive)
        with tarfile.open(self.archive, "r:gz") as archive:
            expected = set(EXPECTED)
            runtime_receipt = json.loads((RUNTIME / "build.json").read_text())
            selected = []
            if "-DCRISPLIB_LOGO_JSON=1" in runtime_receipt["flags"]:
                selected.append(("JSMN-LICENSE.txt", "vendor/jsmn/LICENSE"))
            if "-DCRISPLIB_LOGO_INI=1" in runtime_receipt["flags"]:
                selected.append(("INIH-LICENSE.txt", "vendor/inih/LICENSE.txt"))
            if selected or any(flag in runtime_receipt["flags"] for flag in ("-DCRISPLIB_LOGO_Q8=1", "-DCRISPLIB_LOGO_BASE64=1", "-DCRISPLIB_LOGO_BASE64_ENCODE=1")):
                selected.append(("CRISPLIB-LICENSE.txt", "LICENSE"))
            for name, source in selected:
                expected.add("licenses/" + name)
                self.assertEqual(archive.extractfile("licenses/" + name).read(),
                                 (ROOT / "core/crisplib" / source).read_bytes())
            self.assertEqual(set(archive.getnames()), expected)
            self.assertEqual(len(archive.getnames()), len(expected))
            for name, path in (("pico-logo-MIT.txt", "LICENSE"),
                               ("tailwindcss-MIT.txt", "third_party/tailwindcss/LICENSE"),
                               ("pcg-MIT.txt", "third_party/pcg/LICENSE-MIT.txt")):
                self.assertEqual(archive.extractfile("licenses/" + name).read(),
                                 (ROOT / path).read_bytes())
            for item in archive:
                self.assertEqual(item.mode, 0o644)
                self.assertTrue(item.isfile())
            for path, entry in manifest["files"].items():
                data = archive.extractfile(path).read()
                self.assertEqual(entry["sha256"], hashlib.sha256(data).hexdigest())
                self.assertEqual(entry["size"], len(data))
            receipt_data = archive.extractfile("runtime/build.json").read()
            receipt = json.loads(receipt_data)
            self.assertEqual(manifest["runtimeBuild"]["sha256"],
                             hashlib.sha256(receipt_data).hexdigest())
            self.assertEqual(manifest["runtimeBuild"]["source"], receipt["source"])
            self.assertEqual(receipt["toolchain"]["version"], "4.0.23")
            for output in receipt["outputs"]:
                data = archive.extractfile("runtime/" + output["path"]).read()
                self.assertEqual(output["sha256"], hashlib.sha256(data).hexdigest())
                self.assertEqual(output["size"], len(data))
        self.assertEqual(manifest["authenticity"], "external-sha256-required")

    def test_deterministic_archive_and_external_digest(self):
        other = self.directory / "second.tar.gz"
        result = self.invoke("build", "--runtime", RUNTIME, "--output", other)
        self.assertEqual(self.archive.read_bytes(), other.read_bytes())
        self.assertEqual(result["sha256"], hashlib.sha256(other.read_bytes()).hexdigest())

    def test_extracted_package_survives_spaces_unicode_and_relocation(self):
        package = self.extract()
        relocated = self.directory / "relocated \u03bb browser package"
        shutil.move(package, relocated)
        self.invoke("verify", relocated)
        self.assertEqual((relocated / "runtime/pico-logo.wasm").read_bytes(),
                         (RUNTIME / "pico-logo.wasm").read_bytes())

    def test_extra_missing_duplicate_and_traversal_archive_members_are_refused(self):
        for kind in ("extra", "missing", "duplicate", "traversal"):
            with self.subTest(kind=kind):
                def change(records):
                    if kind == "missing":
                        return records[:-1]
                    if kind == "duplicate":
                        return records + [records[0]]
                    extra = tarfile.TarInfo(
                        "logo/unreviewed-game.lgo" if kind == "extra" else "../outside")
                    extra.size, extra.mode = 4, 0o644
                    return records + [(extra, b"game")]
                self.invoke("verify", self.mutate_archive(change), succeeds=False)
        self.assertFalse((self.directory.parent / "outside").exists())

    def test_archive_refuses_symlinks_hardlinks_fifos_and_mode_changes(self):
        for kind in ("symlink", "hardlink", "fifo", "mode"):
            with self.subTest(kind=kind):
                def change(records):
                    item, data = records[0]
                    if kind == "mode":
                        item.mode = 0o755
                    else:
                        item.type = {"symlink": tarfile.SYMTYPE, "hardlink": tarfile.LNKTYPE,
                                     "fifo": tarfile.FIFOTYPE}[kind]
                        item.linkname, item.size, data = "../../outside", 0, b""
                    return [(item, data)] + records[1:]
                self.invoke("verify", self.mutate_archive(change), succeeds=False)

    def test_concatenated_archive_cannot_hide_extra_members(self):
        extra = io.BytesIO()
        with tarfile.open(fileobj=extra, mode="w") as archive:
            item = tarfile.TarInfo("logo/unreviewed-game.lgo")
            item.size, item.mode = 4, 0o644
            archive.addfile(item, io.BytesIO(b"game"))
        changed = self.directory / "concatenated.tar.gz"
        changed.write_bytes(gzip.compress(
            gzip.decompress(self.archive.read_bytes()) + extra.getvalue()))
        self.invoke("verify", changed, succeeds=False)

    def test_compressed_expansion_and_truncated_stream_are_refused(self):
        expanded = self.directory / "expanded.tar.gz"
        expanded.write_bytes(gzip.compress(b"\0" * (20 * 1024 * 1024)))
        self.invoke("verify", expanded, succeeds=False)
        truncated = self.directory / "truncated.tar.gz"
        truncated.write_bytes(self.archive.read_bytes()[:-8])
        self.invoke("verify", truncated, succeeds=False)

    def test_archive_payload_tampering_is_refused(self):
        def change(records):
            return [(item, b"X" + data[1:] if item.name == "runtime/pico-logo.wasm" else data)
                    for item, data in records]
        self.invoke("verify", self.mutate_archive(change), succeeds=False)

    def test_directory_refuses_extra_files_directories_and_symlinks(self):
        package = self.extract()
        extra = package / "unreviewed.img"
        extra.write_bytes(b"not admitted")
        self.invoke("verify", package, succeeds=False)
        extra.unlink()
        (package / "logo").mkdir()
        self.invoke("verify", package, succeeds=False)
        (package / "logo").rmdir()
        script = package / "worker.mjs"
        script.unlink()
        script.symlink_to(ROOT / "web/worker.mjs")
        self.invoke("verify", package, succeeds=False)

    def test_notice_rewrite_cannot_be_authorized_by_manifest(self):
        package = self.extract()
        self.write_member(package, "licenses/musl-MIT.txt", b"unreviewed replacement\n")
        self.invoke("verify", package, succeeds=False)

    def test_optional_notices_match_selected_compilation_profile(self):
        package = self.extract()
        path = "runtime/build.json"
        original = json.loads((package / path).read_bytes())
        if "-DCRISPLIB_LOGO_INI=1" in original["flags"]:
            flag, source, notice = "-DCRISPLIB_LOGO_INI=1", "vendor/inih/ini.c", "INIH-LICENSE.txt"
        elif "-DCRISPLIB_LOGO_JSON=1" in original["flags"]:
            flag, source, notice = "-DCRISPLIB_LOGO_JSON=1", "vendor/jsmn/jsmn.h", "JSMN-LICENSE.txt"
        elif "-DCRISPLIB_LOGO_BASE64=1" in original["flags"]:
            flag, source, notice = "-DCRISPLIB_LOGO_BASE64=1", "c/core/base64.c", "CRISPLIB-LICENSE.txt"
        elif "-DCRISPLIB_LOGO_BASE64_ENCODE=1" in original["flags"]:
            flag, source, notice = "-DCRISPLIB_LOGO_BASE64_ENCODE=1", "c/core/base64_encode.c", "CRISPLIB-LICENSE.txt"
        elif "-DCRISPLIB_LOGO_Q8=1" in original["flags"]:
            flag, source, notice = "-DCRISPLIB_LOGO_Q8=1", "c/core/q8.c", "CRISPLIB-LICENSE.txt"
        else:
            original["notices"] = [{"path": "JSMN-LICENSE.txt", "size": 0, "sha256": "0" * 64}]
            self.write_member(package, path, json.dumps(original).encode())
            self.invoke("verify", package, succeeds=False)
            return
        for kind in ("missing", "duplicate", "rehash", "missing-source", "missing-flag"):
            with self.subTest(kind=kind):
                receipt = copy.deepcopy(original)
                if kind == "missing":
                    receipt.pop("notices")
                elif kind == "duplicate":
                    receipt["notices"].append(receipt["notices"][0])
                elif kind == "rehash":
                    receipt["notices"][0]["sha256"] = "0" * 64
                elif kind == "missing-source":
                    receipt["inputs"] = [row for row in receipt["inputs"]
                                         if row["path"] != "core/crisplib/" + source]
                else:
                    receipt["flags"].remove(flag)
                self.write_member(package, path, json.dumps(receipt).encode())
                self.invoke("verify", package, succeeds=False)
        self.write_member(package, path, json.dumps(original).encode())
        self.write_member(package, "licenses/" + notice, b"rewritten notice")
        self.invoke("verify", package, succeeds=False)

    def test_manifest_cannot_add_inventory_or_claim_authentication(self):
        package = self.extract()
        path = package / "manifest.json"
        original = path.read_text()
        for kind in ("inventory", "authenticity", "source", "identity"):
            with self.subTest(kind=kind):
                manifest = json.loads(original)
                if kind == "inventory":
                    manifest["files"]["unreviewed"] = {"sha256": "0" * 64, "size": 0, "mode": "0644"}
                elif kind == "authenticity":
                    manifest["authenticity"] = "self-attested"
                elif kind == "source":
                    manifest["source"]["revision"] = "main"
                else:
                    manifest["runtimeBuild"]["sha256"] = "0" * 64
                path.write_text(json.dumps(manifest))
                self.invoke("verify", package, succeeds=False)

    def test_rehashed_build_receipt_cannot_change_toolchain_or_output_identity(self):
        package = self.extract()
        original = (package / "runtime/build.json").read_text()
        for kind in ("version", "output", "duplicate", "non-string-path", "source", "input-path"):
            with self.subTest(kind=kind):
                receipt = json.loads(original)
                if kind == "version":
                    receipt["toolchain"]["version"] = "latest"
                elif kind == "output":
                    receipt["outputs"][0]["sha256"] = "0" * 64
                elif kind == "duplicate":
                    receipt["outputs"][1] = receipt["outputs"][0]
                elif kind == "non-string-path":
                    receipt["outputs"][0]["path"] = []
                elif kind == "source":
                    receipt["source"]["dirty"] = "false"
                else:
                    receipt["inputs"][0]["path"] = "../outside"
                self.write_member(package, "runtime/build.json", json.dumps(receipt).encode())
                self.invoke("verify", package, succeeds=False)

    def test_missing_package_and_nonregular_archive_report_errors(self):
        self.invoke("verify", self.directory / "missing.tar.gz", succeeds=False)
        fifo = self.directory / "fifo.tar.gz"
        os.mkfifo(fifo)
        self.invoke("verify", fifo, succeeds=False)
        link = self.directory / "link.tar.gz"
        link.symlink_to(self.archive)
        self.invoke("verify", link, succeeds=False)

    def test_build_policy_rejects_rehashed_revision_flags_and_profile_changes(self):
        package = self.extract()
        original = (package / "runtime/build.json").read_text()
        for kind in ("revision", "flags", "flag-override", "profile", "compiler-inventory"):
            with self.subTest(kind=kind):
                receipt = json.loads(original)
                if kind == "revision":
                    receipt["toolchain"]["revision"] = "0" * 40
                elif kind == "flags":
                    receipt["flags"] = [flag for flag in receipt["flags"]
                                        if flag != "-sDYNAMIC_EXECUTION=0"]
                elif kind == "flag-override":
                    receipt["flags"].append("-sALLOW_MEMORY_GROWTH=1")
                elif kind == "profile":
                    receipt["profile"]["filesystem"] = True
                else:
                    receipt["toolchain"]["files"] = receipt["toolchain"]["files"][:1]
                self.write_member(package, "runtime/build.json", json.dumps(receipt).encode())
                self.invoke("verify", package, succeeds=False)

    def test_build_policy_rejects_unadmitted_or_malformed_linked_archives(self):
        package = self.extract()
        original = (package / "runtime/build.json").read_text()
        for kind in ("unknown", "missing", "duplicate", "malformed"):
            with self.subTest(kind=kind):
                receipt = json.loads(original)
                if kind == "unknown":
                    receipt["linkedArchives"].append({"name": "libunreviewed.a", "sha256": "0" * 64})
                elif kind == "missing":
                    receipt["linkedArchives"] = []
                elif kind == "duplicate":
                    receipt["linkedArchives"].append(receipt["linkedArchives"][0])
                else:
                    receipt["linkedArchives"][0]["sha256"] = "invalid"
                self.write_member(package, "runtime/build.json", json.dumps(receipt).encode())
                self.invoke("verify", package, succeeds=False)

    def test_bad_and_duplicate_json_are_refused(self):
        package = self.extract()
        manifest = package / "manifest.json"
        for text in ("[]", "null", "{broken", '{"schemaVersion":1,"schemaVersion":1}'):
            with self.subTest(text=text):
                manifest.write_text(text)
                self.invoke("verify", package, succeeds=False)

    def test_stale_compilation_input_is_refused_before_archive_creation(self):
        runtime = self.directory / "stale-runtime"
        shutil.copytree(RUNTIME, runtime)
        receipt_path = runtime / "build.json"
        receipt = json.loads(receipt_path.read_text())
        receipt["inputs"][0]["sha256"] = "0" * 64
        receipt_path.write_text(json.dumps(receipt))
        failed = self.directory / "failed.tar.gz"
        self.invoke("build", "--runtime", runtime, "--output", failed, succeeds=False)
        self.assertFalse(failed.exists())

    def test_existing_output_and_failed_build_leave_no_partial_package(self):
        before = self.archive.read_bytes()
        self.invoke("build", "--runtime", RUNTIME, "--output", self.archive, succeeds=False)
        self.assertEqual(self.archive.read_bytes(), before)
        runtime = self.directory / "invalid-runtime"
        shutil.copytree(RUNTIME, runtime)
        (runtime / "pico-logo.wasm").write_bytes(b"not WASM")
        failed = self.directory / "failed.tar.gz"
        self.invoke("build", "--runtime", runtime, "--output", failed, succeeds=False)
        self.assertFalse(failed.exists())
        self.assertEqual(sorted(path.name for path in self.directory.iterdir()),
                         ["browser.tar.gz", "invalid-runtime"])


if __name__ == "__main__":
    arguments = argparse.ArgumentParser(add_help=False)
    arguments.add_argument("--runtime", type=Path, default=RUNTIME)
    options, remaining = arguments.parse_known_args()
    RUNTIME = options.runtime.resolve()
    unittest.main(argv=[sys.argv[0], *remaining])
