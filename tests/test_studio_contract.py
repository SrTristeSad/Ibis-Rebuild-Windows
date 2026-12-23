"""Static integration contract, not a GUI or engine test."""
# SPDX-License-Identifier: GPL-3.0-only
import hashlib
import re
import subprocess
import sys
from pathlib import Path
from xml.etree import ElementTree as ET

root = Path(sys.argv[1]).resolve()
path = "krita/krita5.xmlgui"
original = subprocess.check_output(["git", "-C", str(root), "show", f"HEAD:{path}"])
patched = (root / path).read_bytes()
namespace = {"k": "http://www.kde.org/standards/kxmlgui/1.0"}
old = ET.fromstring(original)
new = ET.fromstring(patched)

def names(element, kind="Action"):
    return {item.attrib["name"] for item in element.iter(f"{{{namespace['k']}}}{kind}")
            if "name" in item.attrib}

studio = new.find("k:MenuBar/k:Menu[@name='rebuildStudio']", namespace)
quick = new.find("k:ToolBar[@name='rebuildQuickTools']", namespace)
assert studio is not None and quick is not None, "missing studio interface"
assert names(old) <= names(new), "an existing action was lost"
for kind in ("Menu", "ToolBar"):
    assert names(old, kind) <= names(new, kind), f"an existing {kind} was lost"

registered = names(old)
for action_file in root.rglob("*.action"):
    registered.update(re.findall(r'<Action\s+name="([^"]+)"', action_file.read_text(encoding="utf-8")))
unknown = (names(studio) | names(quick)) - registered
assert not unknown, f"unmapped action IDs: {unknown}"

expected = {"KritaShape/KisToolBrush", "erase_action", "KritaFill/KisToolFill",
            "KritaSelected/KisToolColorSampler", "SvgTextTool", "KisToolSelectOutline",
            "KisToolTransform", "add_new_paint_layer", "filter_gallery"}
assert names(quick) == expected, "quick toolbar changed unexpectedly"
text = studio.find("k:Menu[@name='rebuildText']", namespace)
assert text is not None
assert {"SvgTextTool", "add_new_shape_layer", "InteractionTool"} <= names(text)
cmake = (root / "krita/CMakeLists.txt").read_text(encoding="utf-8")
digest = hashlib.md5(re.sub(rb"[ \t\r\n]+", b"", patched)).hexdigest()
assert f'set(krita5_xmlgui_hash_expected "{digest}")' in cmake
assert "set(KRITA5_XMLGUI_VERSION 545)" in cmake
print(f"OK: {len(names(quick))} quick controls, {len(names(studio))} studio actions, XML guard and original menus preserved.")
