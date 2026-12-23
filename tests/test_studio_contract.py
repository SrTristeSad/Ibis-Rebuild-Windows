"""Static integration checks against the pinned upstream sources."""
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

adapter = (root / "libs/ui/KisStudioActionAdapter.cpp").read_text(encoding="utf-8")
pairs = re.findall(r'bind\("([^"]+)", "([^"]+)"', adapter)
bindings = dict(pairs)
assert len(pairs) == len(bindings) == 25
assert set(bindings.values()) <= registered, "native action not declared upstream"
assert not (set(bindings) & registered), "Studio ID collides with a native ID"
assert names(studio) | names(quick) == set(bindings) | {"paintop_options"}
expected = {"studio_brush", "studio_eraser", "studio_fill", "studio_sampler",
            "studio_text_insert", "studio_text_edit", "studio_text_transform", "studio_lasso", "studio_transform",
            "studio_layer_new", "studio_filters"}
assert names(quick) == expected, "quick toolbar changed unexpectedly"
text = studio.find("k:Menu[@name='rebuildText']", namespace)
assert text is not None
assert {"studio_text_insert", "studio_text_edit", "studio_text_transform", "studio_vector_layer", "studio_select_shapes"} == names(text)
assert bindings["studio_text_insert"] == bindings["studio_text_edit"] == "SvgTextTool"
assert bindings["studio_vector_layer"] == "add_new_shape_layer"
assert re.search(r'bind\("studio_text_edit"[^\n]+Context::EditableTextLayer,', adapter)
assert 'selected.size() != 1 || selected.first() != node || !node->isEditable(true)' in adapter
assert 'dynamic_cast<KoSvgTextShape *>(shape)' in adapter
assert 'text->isSelectable() && text->isVisible() && text->isShapeEditable()' in adapter
assert 'QInputDialog::getItem' in adapter
assert adapter.count('editableTextShapes().contains(target)') == 2
assert 'm_view->activeNode() != targetLayer' in adapter
assert 'canvas->shapeManager() != layer->shapeManager()' in adapter
assert 'selection->select(target)' in adapter
assert 'canvas->canvasWidget()->setFocus(Qt::OtherFocusReason)' in adapter
assert 'createNode(' not in adapter and 'add_new_shape_layer' in adapter
docker = (root / "plugins/dockers/layerdocker/LayerBox.cpp").read_text(encoding="utf-8")
ui = ET.parse(root / "plugins/dockers/layerdocker/WdgLayerBox.ui")
assert ui.find(".//widget[@name='bnStudioEditText']") is not None
assert 'bnStudioEditText->setDefaultAction(editText)' in docker
assert docker.count('bnStudioEditText->setDefaultAction(nullptr)') == 2
assert 'm_filteringModel->nodeFromIndex(index) == activeNode' in docker
assert 'menu.addAction(editText)' in docker
main = (root / "libs/ui/KisMainWindow.cpp").read_text(encoding="utf-8")
assert main.index("new KisStudioActionAdapter(") < main.index("guiFactory()->addClient(this)")
assert main.index("notifyMainWindowIsBeingCreated(this)") < main.index("new KisStudioActionAdapter(")
assert "KisStudioActionAdapter.cpp" in (root / "libs/ui/CMakeLists.txt").read_text()
cmake = (root / "krita/CMakeLists.txt").read_text(encoding="utf-8")
digest = hashlib.md5(re.sub(rb"[ \t\r\n]+", b"", patched)).hexdigest()
assert f'set(krita5_xmlgui_hash_expected "{digest}")' in cmake
assert "set(KRITA5_XMLGUI_VERSION 547)" in cmake
print("OK: 25 bindings, 11 quick controls, native targets, layer text button and original menus preserved.")

text_root = root / "plugins/dockers/textproperties"
qml = (text_root / "qml/TextProperties.qml").read_text(encoding="utf-8")
observer = (text_root / "TextPropertiesCanvasObserver.cpp").read_text(encoding="utf-8")
header = (text_root / "TextPropertiesCanvasObserver.h").read_text(encoding="utf-8")
assert "property bool advancedFormatting: false" in qml
assert "visible: !root.advancedFormatting" in qml
assert "visible: root.advancedFormatting" in qml
for control in ("FontFamily", "FontSize", "TextAlign"):
    assert control + " {" in qml
for native_tab in ("Paragraph", "Character", "Preset"):
    assert f'"{native_tab}"' in qml
for command in ("chooseQuickFill", "chooseQuickOutline", "chooseQuickOutlineWidth", "removeQuickOutline"):
    assert command + "()" in qml and command + "()" in header and command + "()" in observer
assert "enabled: canvasObserver.quickTextEditable" in qml
assert "characterProperties.spanSelection" in qml
assert "selectedEditableShapes()" in observer and "isReadWrite()" in observer
assert "activeNode()->isEditable(true)" in observer
assert "KoSvgTextProperties::FillId" in observer and "KoSvgTextProperties::StrokeId" in observer
assert "KoSvgText::BackgroundProperty(fill)" in observer
assert "KoSvgText::StrokeProperty(stroke)" in observer
assert "new KoShapeStroke(*old)" in observer
assert "data.tristate.remove(id)" in observer
assert "model->textData.set(data)" in observer and "slotCharacterPropertiesChanged();" in observer
assert observer.count("model->textData.get() != before") == 3
assert "fontFamilies = fontFamilies.slice();" in (text_root / "qml/FontFamily.qml").read_text()
assert "onToggled: setAlignmentFromButtons" not in (text_root / "qml/TextAlign.qml").read_text()
print("OK: quick text controls, native models, editable selection guards and advanced tabs preserved (static checks).")

# The selected text is retained across both modes, and the vector engine
# performs real interactions and records its own undo commands.
assert bindings["studio_text_transform"] == bindings["studio_select_shapes"] == "InteractionTool"
assert re.search(r'bind\("studio_text_transform"[^\n]+Context::EditableTextLayer,', adapter)
assert 'activateTextTool(nativeAction, QStringLiteral("InteractionTool")' in adapter
assert 'activateTextTool(nativeAction, QStringLiteral("SvgTextTool")' in adapter
assert "candidates.contains(selectedText)" in adapter and "target = selectedText;" in adapter
assert "if (!target && candidates.size() == 1)" in adapter
assert "if (!target) {" in adapter
assert "activeToolId() != toolId" in adapter
assert ui.find(".//widget[@name='bnStudioTransformText']") is not None
assert 'bnStudioTransformText->setDefaultAction(transformText)' in docker
assert docker.count('bnStudioTransformText->setDefaultAction(nullptr)') == 2
assert 'menu.addAction(transformText)' in docker
assert "canvasObserver.switchQuickTextTool()" in qml
assert "canvasObserver.quickTextSwitchAvailable" in qml
assert "canvasObserver.quickTextTransforming" in qml
assert 'transforming ? "studio_text_edit" : "studio_text_transform"' in observer
assert "selectedQuickTextShape() != shape" in observer
native = root / "plugins/tools/defaulttool/defaulttool"
default_tool = (native / "DefaultTool.cpp").read_text(encoding="utf-8")
for strategy, command in (("Move", "KoShapeMoveCommand"), ("Rotate", "KoShapeTransformCommand"), ("Resize", "KoShapeResizeCommand")):
    assert "new Shape" + strategy + "Strategy" in default_tool
    impl = (native / f"Shape{strategy}Strategy.cpp").read_text(encoding="utf-8")
    assert "selectedEditableShapes()" in impl
    assert "new " + command in impl and "createCommand()" in impl
assert 'KoInteractionTool_ID' in (native / "DefaultToolFactory.cpp").read_text(encoding="utf-8")
assert "Qt::ShiftModifier" in (native / "ShapeResizeStrategy.cpp").read_text(encoding="utf-8")
assert "Qt::AltModifier | Qt::ControlModifier" in (native / "ShapeRotateStrategy.cpp").read_text(encoding="utf-8")
print("OK: selected text retained; transformation delegates to native vector move, rotate, resize and undo strategies (static checks).")

# Classification depends on native shape objects, not names or a fabricated
# thumbnail. The existing thumbnail role and native node actions are retained.
model_path = root / "libs/ui/kis_node_model.cpp"
model = model_path.read_text(encoding="utf-8")
model_header = (root / "libs/ui/kis_node_model.h").read_text(encoding="utf-8")
delegate = (root / "plugins/dockers/layerdocker/NodeDelegate.cpp").read_text(encoding="utf-8")
tooltip = (root / "plugins/dockers/layerdocker/NodeToolTip.cpp").read_text(encoding="utf-8")
assert model_header.index("StudioTextLayerInfoRole") < model_header.index("ReservedRole")
assert model_header.index("StudioTextPreviewRole") < model_header.index("ReservedRole")
assert "dynamic_cast<KoSvgTextShape *>(shape)" in model
assert "dynamic_cast<KoShapeGroup *>(shape)" in model
assert "summarizeStudioShapes(group->shapes(), false" in model
assert "summarizeStudioShapes(layer->shapes(), true" in model
assert "case Qt::DisplayRole: return node->name();" in model
assert "m_d->thumbnalCache.thumbnail(node)" in model
assert "KoShapeManager::shapeStructureChanged" in model and adapter
assert "m_d->studioShapeConnections.clear()" in model
shape_manager = (root / "libs/flake/KoShapeManager.cpp").read_text(encoding="utf-8")
assert shape_manager.count("Q_EMIT shapeStructureChanged();") == 3
assert "QStringLiteral(\"T+\") : QStringLiteral(\"T\")" in delegate
assert "p->drawImage(offset, img)" in delegate
assert "KisNodeModel::BeginThumbnailRole" in delegate and tooltip
assert "preview.toHtmlEscaped()" in tooltip
assert ui.find(".//widget[@name='studioTextRow']") is not None
assert ui.find(".//widget[@name='studioTextRow']//widget[@name='bnStudioEditText']") is not None
assert "studioTextRow->setVisible(textCount > 0)" in docker
assert docker.count("studioTextRow->hide()") >= 3
assert "thumbnailSizeSlider->setValue(size)" in docker
assert "dockWidget(QStringLiteral(\"TextProperties\"))" in adapter
assert "properties->show();" in adapter
print("OK: automatic text classification, real native thumbnails, preview and contextual property access (static checks).")
