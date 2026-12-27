#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
import importlib.util
from pathlib import Path
import tempfile
import unittest
import zipfile
from unittest.mock import patch

root = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("package_windows", root / "scripts/package-windows.py")
package = importlib.util.module_from_spec(spec)
spec.loader.exec_module(package)


class PackageTests(unittest.TestCase):
    def test_pe_dependencies(self):
        with patch.object(package.subprocess, "run") as call:
            call.return_value.stdout = "  DLL Name: Qt6Core.dll\n DLL Name: KERNEL32.dll\n unrelated"
            self.assertEqual(package.dependencies(Path("objdump"), Path("studio.exe")),
                             ["Qt6Core.dll", "KERNEL32.dll"])

    def test_archive_preserves_layout(self):
        with tempfile.TemporaryDirectory() as temp:
            base = Path(temp)
            runtime = base / "runtime"
            for path in ("bin/rebuild-studio.exe", "lib/kritaplugins/brush.dll",
                         "share/krita/bundles/native.bundle"):
                file = runtime / path
                file.parent.mkdir(parents=True, exist_ok=True)
                file.write_bytes(b"fixture")
            archive = base / "portable.zip"
            package.archive_runtime(root, runtime, archive)
            with zipfile.ZipFile(archive) as zip_file:
                self.assertEqual(set(zip_file.namelist()), {
                    "RebuildStudio/bin/rebuild-studio.exe",
                    "RebuildStudio/lib/kritaplugins/brush.dll",
                    "RebuildStudio/share/krita/bundles/native.bundle",
                    "LEIA-ME.txt",
                })
                self.assertIsNone(zip_file.testzip())

    def test_reject_existing_runtime(self):
        with tempfile.TemporaryDirectory() as temp:
            with self.assertRaisesRegex(RuntimeError, "Refusing to reuse"):
                package.build_runtime(Path(temp), root, Path(temp))


if __name__ == "__main__":
    unittest.main()
