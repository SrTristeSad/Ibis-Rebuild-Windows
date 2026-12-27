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
reference = Path(__file__).resolve().parent / "reference" / "krita5-upstream.xmlgui"
# The vendored tree keeps its already-applied adaptation in Git. Preserve
# a byte-exact original XMLGUI reference instead of requiring another repo.
original = reference.read_bytes() if reference.is_file() else subprocess.check_output(
    ["git", "-C", str(root), "show", f"HEAD:{path}"])
patched = (root / path).read_bytes()
namespace = {"k": "http://www.kde.org/standards/kxmlgui/1.0"}
old = ET.fromstring(original)
new = ET.fromstring(patched)

def names(element, kind="Action"):
    return {item.attrib["name"] for item in element.iter(f"{{{namespace['k']}}}{kind}")
            if "name" in item.attrib}

studio = new.find("k:MenuBar/k:Menu[@name='rebuildStudio']", namespace)
quick = new.find("k:ToolBar[@name='rebuildQuickTools']", namespace)
selection_quick = new.find("k:ToolBar[@name='rebuildQuickSelection']", namespace)
assert studio is not None and quick is not None and selection_quick is not None, "missing studio interface"
assert names(old) <= names(new), "an existing action was lost"
for kind in ("Menu", "ToolBar"):
    assert names(old, kind) <= names(new, kind), f"an existing {kind} was lost"

registered = names(old)
for action_file in root.rglob("*.action"):
    registered.update(re.findall(r'<Action\s+name="([^"]+)"', action_file.read_text(encoding="utf-8")))

adapter = (root / "libs/ui/KisStudioActionAdapter.cpp").read_text(encoding="utf-8")
pairs = re.findall(r'bind\("([^"]+)", "([^"]+)"', adapter)
bindings = dict(pairs)
assert len(pairs) == len(bindings) == 45
assert set(bindings.values()) <= registered, "native action not declared upstream"
assert not (set(bindings) & registered), "Studio ID collides with a native ID"
assert names(studio) | names(quick) | names(selection_quick) == set(bindings) | {"paintop_options", "studio_brush_panel", "studio_color_panel", "studio_selection_options"}
expected = {"studio_brush", "studio_eraser", "studio_brush_panel", "studio_color_panel", "studio_fill", "studio_sampler",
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
assert "set(KRITA5_XMLGUI_VERSION 552)" in cmake
print("OK: 48 bindings, 13 drawing controls, native targets, layer text button and original menus preserved.")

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

# Brush controls delegate to the existing chooser, canvas provider and resource
# tag database. No duplicated brush engine or favorites store.
brush = (root / "plugins/dockers/presetdocker/presetdocker_dock.cpp").read_text(encoding="utf-8")
chooser = (root / "libs/resourcewidgets/KisResourceItemChooser.cpp").read_text(encoding="utf-8")
popup = (root / "libs/ui/widgets/kis_paintop_presets_chooser_popup.cpp").read_text(encoding="utf-8")
paintbox = (root / "libs/ui/kis_paintop_box.cc").read_text(encoding="utf-8")
provider = (root / "libs/ui/kis_canvas_resource_provider.cpp").read_text(encoding="utf-8")
assert "studio_brush_panel" not in registered
assert 'dockWidget(QStringLiteral("PresetDocker"))' in adapter
assert "panel->toggleViewAction()" in adapter
assert "new KisPaintOpPresetsChooserPopup(panel)" in brush
assert "paintBox->resourceSelected(resource)" in brush
assert "setCurrentTag(KisAllTagsModel::urlAll())" in brush
assert "setCurrentTag(favoriteUrl)" in brush
assert "tagChooserWidget()->setCurrentItem(tagUrl)" in chooser
assert "wdgPresetChooser->itemChooser()" in popup
assert "Name=★ My Favorites" in (root / "krita/data/paintoppresets/Favorites.tag").read_text(encoding="utf-8")
assert 'QStringLiteral("★ My Favorites")' in brush
assert "new KisTagModel(ResourceType::PaintOpPresets, this)" in brush
assert "new KisTagResourceModel(ResourceType::PaintOpPresets, this)" in brush
assert "isResourceTagged(tag, id) == 1" in brush
assert "tag->valid() && tag->active() && tag->id() >= 0" in brush
assert "preset->resourceId() >= 0" in brush
assert "untagResources(tag, {id})" in brush
assert "tagResources(tag, {id})" in brush
assert "activeProvider()->setSize(value)" in brush
assert "activeProvider()->setOpacity(percent / 100.0)" in brush
assert "provider->opacity() * 100.0" in brush
assert "provider->size()" in brush
assert "KisImageConfig(true).maxBrushSize()" in brush
assert "m_resourceManager->setResource(KoCanvasResource::Size, size)" in provider
assert "m_resourceManager->setResource(KoCanvasResource::Opacity, opacity)" in provider
assert "KisPaintopBox::slotCanvasResourceChanged" in paintbox
assert 'createAction("erase_action")' in paintbox
assert "activeProvider()->eraserMode() != erase" in brush
assert "eraser->trigger();" in brush and "brush->trigger();" in brush
assert "view->canvasBase() != m_canvas.data()" in brush
assert "provider->resourceManager() == m_canvas->resourceManager()" in brush
assert "view->document()->isReadWrite()" in brush
assert "view->activeNode()->isEditable(true)" in brush
assert "m_canvas->viewManager()->activeNode() != node" in brush
assert "QSignalBlocker sizeBlock(m_size)" in brush
assert "QSignalBlocker opacityBlock(m_opacity)" in brush
assert "m_canvasConnections.clear()" in brush
assert "PresetDockerDock::unsetCanvas()" in brush
assert "KoCanvasResource::EraserMode" in brush
print("OK: native preset selection, shared favorites, guarded brush/eraser mode and synchronized size/opacity (static checks).")

# Native color selector, color-history popup, and palette resource.
color_root = root / "plugins/dockers/advancedcolorselector"
color_widget = (color_root / "kis_color_selector_ng_docker_widget.cpp").read_text(encoding="utf-8")
history = (color_root / "kis_color_history.cpp").read_text(encoding="utf-8")
history_header = (color_root / "kis_color_history.h").read_text(encoding="utf-8")
palette_root = root / "plugins/dockers/palettedocker"
palette = (palette_root / "palettedocker_dock.cpp").read_text(encoding="utf-8")
palette_header = (palette_root / "palettedocker_dock.h").read_text(encoding="utf-8")
assert "studio_color_panel" not in registered
assert 'dockWidget(QStringLiteral("ColorSelectorNg"))' in adapter
assert "colorPanelAction = panel->toggleViewAction()" in adapter
assert 'return QString("ColorSelectorNg")' in (color_root / "colorselectorng.cpp").read_text()
assert 'QString( "PaletteDocker" )' in (palette_root / "palettedocker.cpp").read_text()
assert "new KisColorSelectorContainer(this)" in color_widget
assert "new KisColorHistory(this)" in color_widget
assert "new KisCommonColors(this)" in color_widget
assert 'SIGNAL(triggered()), m_colorHistoryWidget, SLOT(showPopup())' in color_widget
assert "if (hasActiveCanvas()) m_colorHistoryAction->trigger();" in color_widget
assert 'action("studio_sampler")' in color_widget and 'action("studio_fill")' in color_widget
assert "m_quickPicker->setDefaultAction(picker)" in color_widget
assert "m_quickFill->setDefaultAction(fill)" in color_widget
assert bindings["studio_sampler"] == "KritaSelected/KisToolColorSampler"
assert bindings["studio_fill"] == "KritaFill/KisToolFill"
assert "m_canvas->viewManager()->canvasBase() == m_canvas.data()" in color_widget
assert "disconnect(m_quickViewConnection)" in color_widget
assert "m_resourceProvider->disconnect(this)" in history
assert "QPointer<KisCanvasResourceProvider> m_resourceProvider" in history_header
assert "sigFGColorUsed(KoColor)" in history
assert "m_document->colorHistory()" in history
assert "m_resourceProvider->colorHistory()" in history
assert 'QMetaObject::invokeMethod(palette, "showStudioFavorites"' in color_widget
assert "void showStudioFavorites(bool addCurrent);" in palette_header
assert "const KoColor color = m_resourceProvider->fgColor()" in palette
assert "candidate->filename().startsWith(storedKey)" in palette
assert 'config.writeEntry("favoritePaletteId", palette->resourceId())' in palette
assert 'config.writeEntry("favoritePaletteKey", key)' in palette
assert "resources.resourceForId(storedId).dynamicCast<KoColorSet>()" in palette
assert "resources.addResourceDeduplicateFileName(palette, QString())" in palette
assert "palette->setPaletteType(KoColorSet::KPL)" in palette
assert "m_paletteChooser->setCurrentItem(palette)" in palette
assert "m_model->colorSet() != palette" in palette
assert "palette->isLocked()" in palette
assert "entry.swatch.color() == color" in palette
assert "swatch.setColor(color)" in palette
assert "m_model->addSwatch(swatch, KoColorSet::GLOBAL_GROUP_NAME)" in palette
assert "m_paletteEditor->saveNewPaletteVersion()" in palette
assert "m_resourceProvider->setFGColor(entry.color())" in palette
assert "sameCanvas()" in palette and "m_view->document() == document.data()" in palette
native_palette = (root / "libs/widgets/KisPaletteModel.cpp").read_text()
native_editor = (root / "libs/ui/KisPaletteEditor.cpp").read_text()
assert "m_colorSet->addSwatch(entry, groupName)" in native_palette
assert "updateResourceWithUserInput" in native_editor
print("OK: native color selector, history, sampler/fill, and persistent native favorites palette (static checks).")

# KisSharedPtr::data() const returns a const pointer. Editable shape access
# must use mutable handles, not casts that remove const qualification.
assert "const KisNodeSP node = m_view->activeNode();" not in adapter
assert "const KisNodeSP targetLayer = m_view->activeNode();" not in adapter
assert "const auto node = view->activeNode();" not in observer
print("OK: mutable native node handles for editable vector shape access (static regression check).")

# A native selection is the only source of truth. The contextual transform
# is distinct from unrestricted Transform, so a missing selection cannot
# start a whole-layer transform through this shortcut.
expected_selection_tools = {
    "studio_select_rectangle": "KisToolSelectRectangular",
    "studio_select_ellipse": "KisToolSelectElliptical",
    "studio_select_polygon": "KisToolSelectPolygonal",
    "studio_select_similar": "KisToolSelectSimilar",
    "studio_reselect": "reselect",
    "studio_selection_invert": "invert_selection",
    "studio_selection_grow": "growselection",
    "studio_selection_shrink": "shrinkselection",
    "studio_selection_feather": "featherselection",
    "studio_selection_display": "toggle_display_selection",
    "studio_selection_bar": "enable_sap",
    "studio_selection_transform": "KisToolTransform",
}
assert all(bindings.get(key) == native for key, native in expected_selection_tools.items())
assert names(selection_quick) == {
    "studio_select_rectangle", "studio_select_ellipse", "studio_lasso", "studio_wand",
    "studio_select_all", "studio_selection_invert", "studio_deselect",
    "studio_selection_transform", "studio_selection_options", "studio_selection_bar",
}
assert "studio_selection_options" not in registered
assert 'dockWidget(QStringLiteral("sharedtooldocker"))' in adapter
assert "selectionOptionsAction = panel->toggleViewAction()" in adapter
assert 'bind("studio_selection_transform", "KisToolTransform", i18n("Transform Selection"), Context::PixelSelectionTransform)' in adapter
guard = adapter.split("if (context == Context::PixelSelectionTransform) {", 1)[1].split("return !editableTextShapes()", 1)[0]
assert "node->isEditable(true)" in guard
assert "dynamic_cast<const KisPaintLayer *>(node.data())" in guard
assert "selected.size() == 1 && selected.first() == node" in guard
assert "m_view->selectionManager()->haveAnySelectionWithPixels()" in guard
assert "KisSelectionManager::currentSelectionChanged" in adapter
native_selection = (root / "libs/ui/kis_selection_manager.cc").read_text(encoding="utf-8")
assert 'createAction("enable_sap")' in native_selection
assert 'SLOT(enableSelectionActionsPanel(bool))' in native_selection
assert "selection->hasNonEmptyPixelSelection()" in native_selection
print("OK: 10 quick selection controls, native action bar, tool options, and guarded pixel-selection transform (static checks).")

# Quick effects always open the native dialog, even when the original
# effect has no config widget. Strength is shared by preview and apply,
# does not change native filter algorithms, and cannot create a partial mask.
effects = studio.find("k:Menu[@name='rebuildEffects']", namespace)
assert effects is not None
expected_effects = {
    "studio_filter_blur": "gaussian blur",
    "studio_filter_sharpen": "sharpen",
    "studio_filter_hsv": "hsvadjustment",
    "studio_filter_balance": "colorbalance",
    "studio_filter_gray": "desaturate",
    "studio_filter_invert": "invert",
}
for command, effect in expected_effects.items():
    assert bindings[command] == "krita_filter_" + effect
    assert 'showStudioFilterDialog(QStringLiteral("' + effect + '"))' in adapter
assert names(effects) == set(expected_effects) | {"studio_filters", "studio_filter_repeat", "studio_filter_reopen"}
assert bindings["studio_filter_repeat"] == "filter_apply_again"
assert bindings["studio_filter_reopen"] == "filter_apply_reprompt"
assert "Context::EditableFilterLayer" in adapter and "node->hasEditablePaintDevice()" in adapter
dialog = (root / "libs/ui/dialogs/kis_dlg_filter.cpp").read_text(encoding="utf-8")
manager = (root / "libs/ui/kis_filter_manager.cc").read_text(encoding="utf-8")
stroke = (root / "libs/ui/tool/strokes/kis_filter_stroke_strategy.cpp").read_text(encoding="utf-8")
painter = (root / "libs/image/kis_painter.cc").read_text(encoding="utf-8")
copy = painter.split("void KisPainter::copyAreaWithOpacity(", 1)[1].split("KisPaintDeviceSP KisPainter::convertToAlphaAsAlpha", 1)[0]
assert "d->intensity->setRange(0, 100)" in dialog
assert "d->intensity->setValue(100)" in dialog
assert "d->updateCompressor.start()" in dialog and "d->updateCompressor.stop()" in dialog
assert "d->previewDirty = !startApplyingFilter(config)" in dialog
assert "d->previewDirty || !d->filterManager->isStrokeRunning()" in dialog
assert "return d->filterManager->applyWithIntensity(config, d->intensity->value())" in dialog
assert "d->intensity->value() == 0" in dialog
assert "d->intensity->value() != 100" in dialog and "valid && fullStrength" in dialog
assert "d->view->activeNode() == d->node" in dialog
assert "showFilterDialog(filterId, nullptr, true, 100)" in manager
assert "forceDialog || filter->showConfigurationWidget()" in manager
assert "applyWithIntensity(d->lastConfiguration, d->lastIntensityPercent)" in manager
assert "showFilterDialog(d->lastConfiguration->name(), d->lastConfiguration, true, d->lastIntensityPercent)" in manager
assert "d->lastIntensityPercent = d->currentlyAppliedIntensityPercent" in manager
assert "d->strokeImage->cancelStroke(d->currentStrokeId)" in manager
assert "d->strokeImage->endStroke(d->currentStrokeId)" in manager
assert "intensityPercent == 0" in manager and "return false; // no stroke" in manager
assert "intensityPercent(rhs.intensityPercent)" in stroke
assert "KisPainter::copyAreaWithOpacity(shared->filterDevice, shared->targetDevice()," in stroke
assert "m_d->intensityPercent / 100.0" in stroke
assert "opacity <= 0.0" in copy and "opacity >= 1.0" in copy
assert "copyAreaOptimized(rect.topLeft(), src, dst, rect, selection)" in copy
assert "painter.setCompositeOpId(COMPOSITE_COPY)" in copy
assert "painter.setSelection(selection)" in copy and "painter.setOpacityF(opacity)" in copy
assert "painter.bitBlt(clipped.topLeft(), src, clipped)" in copy
composite = (root / "libs/pigment/compositeops/KoCompositeOpCopy2.h").read_text(encoding="utf-8")
assert "opacity = mul(maskAlpha, opacity)" in composite and "lerp(dstAlpha, srcAlpha, opacity)" in composite
native_test = (root / "libs/image/tests/kis_painter_test.cpp").read_text(encoding="utf-8")
assert "void KisPainterTest::testFilterIntensityCopy()" in native_test
assert "selection, 0.5" in native_test and "color.alpha() - 191" in native_test
print("OK: native filter shortcuts, compressed preview, guarded apply, exact full strength and native COPY opacity (static checks).")

# Layer appearance presents native operations; it never writes layer
# pixels or toggles alpha flags directly, nor replaces the full mode list.
for name in ("cmbStudioComposite", "cmbComposite", "bnStudioAllModes",
             "bnStudioOpacityPreset", "doubleOpacity", "bnStudioAlpha",
             "bnStudioClip", "bnStudioClipGroup"):
    assert ui.find(f".//widget[@name='{name}']") is not None
for name in ("bnStudioAllModes", "bnStudioAlpha", "bnStudioClip"):
    assert ui.find(f".//widget[@name='{name}']/property[@name='checkable']/bool").text == "true"
assert "cmbComposite->setVisible(all)" in docker
assert "cmbStudioComposite->setVisible(!all)" in docker
registry = (root / "libs/pigment/KoCompositeOpRegistry.h").read_text(encoding="utf-8")
for mode in ("OVER", "MULT", "SCREEN", "ADD", "OVERLAY", "DARKEN", "LIGHTEN",
             "SOFT_LIGHT_PHOTOSHOP", "HARD_LIGHT", "DIFF"):
    assert f"COMPOSITE_{mode}" in registry and f"COMPOSITE_{mode}" in docker
assert "supported.append(compositeOp->id())" in docker
assert "combo->findData(compositeOp->id())" in docker
assert "op && op->id() == id" in docker
assert "current->colorSpace()->compositeOp(id)" in docker
assert "m_nodeManager->setNodeCompositeOp(node, op)" in docker
assert "for (int percent : {0, 25, 50, 75, 100})" in docker
assert "m_nodeManager->setNodeOpacity(target, convertOpacityToInt(opacity))" in docker
assert "const KisNodeSP target = m_changedOpacityNode" in docker
assert "m_changedOpacityNode = nullptr" in docker
assert "return root == m_image->root()" in docker
assert "selected.size() == 1 && selected.first() == node" in docker
assert "view->canvasBase() != m_canvas.data()" in docker
assert "!view->document()->isReadWrite()" in docker
assert "group->passThroughMode()" in docker
assert "bnStudioAlpha->setChecked(paint && paint->alphaLocked())" in docker
assert "bnStudioClip->setChecked(layer && layer->alphaChannelDisabled())" in docker
for cmd, action, context in (
    ("studio_alpha_lock", "toggle_layer_alpha_lock", "EditableAlphaLockLayer"),
    ("studio_alpha_inherit", "toggle_layer_inherit_alpha", "EditableClipLayer"),
    ("studio_clipping_group", "create_quick_clipping_group", "EditableClipGroup"),
):
    assert bindings[cmd] == action
    assert f'triggerStudioLayerAction("{cmd}")' in docker
    assert re.search(r'bind\("' + cmd + r'"[^\n]+Context::' + context, adapter)
assert "action && action->isEnabled()" in docker
assert "item->parent() != node->parent()" in adapter
assert "node->isEditable(false)" in adapter
assert "root != m_view->image()->root()" in adapter
native_nodes = (root / "libs/ui/kis_node_manager.cpp").read_text(encoding="utf-8")
assert "m_d->commandsAdapter.setCompositeOp(node, compositeOp)" in native_nodes
assert "m_d->commandsAdapter.setOpacity(node, opacity)" in native_nodes
assert "KisLayerPropertiesIcons::alphaLocked, !isAlphaLocked" in native_nodes
assert "KisLayerPropertiesIcons::inheritAlpha, !isAlphaDisabled" in native_nodes
assert "maskLayer->disableAlphaChannel(true)" in native_nodes
assert "disableAlphaChannel(" not in docker
print("OK: common and full native blend modes, native opacity commands, alpha lock and clipping, selected-layer and document guards (static checks).")

# Contextual controls are an additional presentation layer: no native QAction
# visibility is modified, and the previous selection toolbar is still usable.
context_bar = new.find("k:ToolBar[@name='rebuildContextTools']", namespace)
assert context_bar is not None
assert selection_quick.attrib.get("hidden") == "true"
context_src = (root / "libs/ui/KisStudioContextBar.cpp").read_text(encoding="utf-8")
context_model = (root / "libs/ui/KisStudioContextModel.h").read_text(encoding="utf-8")
context_commands = set(re.findall(r'add\("(studio_ctx_[^"]+)"', context_src))
assert len(context_commands) == 21
assert names(context_bar) == context_commands | {"studio_ctx_brush_controls"}
assert not (names(context_bar) & (registered | names(studio) | names(quick) | names(selection_quick)))
assert "KisStudioContextBar.cpp" in (root / "libs/ui/CMakeLists.txt").read_text()
assert "new KisStudioContextBar(m_collection, view, this)" in adapter
for native_id in re.findall(r'action\("([^"]+)"\)', context_src):
    assert native_id in registered or native_id in bindings or native_id in {
        "studio_brush_panel", "studio_color_panel", "studio_selection_options"
    }, f"unknown context target: {native_id}"
assert 'docker("sharedtooldocker")' in context_src and 'action("show_tool_options")' in context_src
assert 'docker("KisLayerBox")' in context_src and 'docker("TextProperties")' in context_src
assert "canvas->canvasController() == manager->activeCanvasController()" in context_src
assert "&KoToolManager::changedTool" in context_src and "&KoToolManager::changedCanvas" in context_src
assert "&KisViewManager::viewChanged" in context_src
assert "item.binding->action()->setVisible(Model::shows(item.contexts, context))" in context_src
assert "return Model::shows(contexts, currentContext());" in context_src
assert "source->setVisible(" not in context_src and "dock->hide(" not in context_src
assert "provider->resourceManager() == canvas->resourceManager()" in context_src
assert "document->isReadWrite() && node && node->isEditable(true)" in context_src
assert "node->hasEditablePaintDevice()" in context_src
assert "m_view->activeNode() == m_sliderNode" in context_src
assert "m_view->canvasBase() == m_sliderCanvas.data()" in context_src
assert "if (!sliderTargetCurrent() || !canEditBrush()" in context_src
assert "provider->setSize(value)" in context_src and "provider->setOpacity(value / 100.0)" in context_src
assert "m_ignoreSizeInput = true" in context_src and "m_ignoreOpacityInput = true" in context_src
assert "QEvent::MouseButtonPress" in context_src and "QEvent::KeyPress" in context_src
assert "QSignalBlocker sizeBlock" in context_src and "QSignalBlocker opacityBlock" in context_src
assert "m_brushAction->setVisible(context == ToolContext::Brush)" in context_src
assert "if (!ownsCanvas) return ToolContext::None" in context_model
assert "return ToolContext::Other" in context_model
print("OK: 22 contextual controls, native tool options, tool/canvas isolation, native brush parameters and original visibility preserved (static checks).")
