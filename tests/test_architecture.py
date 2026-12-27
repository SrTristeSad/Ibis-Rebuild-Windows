#!/usr/bin/env python3
"""Source boundary checks; runtime behavior is exercised by engine_smoke.cpp."""
from pathlib import Path
import subprocess

root = Path(__file__).resolve().parents[1]
lock = dict(line.split("=", 1) for line in (root / "UPSTREAM.lock").read_text().splitlines())
staged_tree = subprocess.check_output(["git", "write-tree"], cwd=root, text=True).strip()
tree = subprocess.check_output(["git", "rev-parse", f"{staged_tree}:upstream/krita"], cwd=root, text=True).strip()
assert tree == lock["tree"], "Modified upstream tree"
assert not list((root / "upstream/krita").rglob("KisStudio*"))
for directory in ("adapter/include", "interface", "app"):
    for p in (root / directory).rglob("*"):
        if p.suffix in (".cpp", ".h"):
            text = p.read_text()
            for name in ("KisMainWindow", "KisViewManager", "KisPart", "KisStudio", "krita5.xmlgui"):
                assert name not in text, f"{p}: native UI dependency {name}"
            assert '#include <kis_' not in text and '#include <KoColor' not in text, f"{p}: leaking native implementation"
native = (root / "adapter/src/Document.cpp").read_text()
for token in ("new KisImage(", "new KisPaintLayer(", "KisPainter painter(", "image->projection()", "setCompositeOpId(", "setAlphaLocked("):
    assert token in native, f"Missing native call: {token}"
assert "PRIVATE kritaimage kritapigment" in (root / "adapter/CMakeLists.txt").read_text()
adapter_build = (root / "adapter/CMakeLists.txt").read_text()
assert "kritaui" not in adapter_build
assert "KisMaskingBrushRenderer.cpp" in adapter_build
assert "KisMaskingBrushCompositeOpFactory.cpp" in adapter_build
assert "rebuild_adapter" in (root / "interface/CMakeLists.txt").read_text()
assert "rebuild_interface" in (root / "app/CMakeLists.txt").read_text()
assert "CMAKE_PROJECT_krita_INCLUDE" in (root / "CMakeLists.txt").read_text()
print("OK: exact pinned tree; separate C++ app, UI and native engine adapter; no Krita UI coupling.")
