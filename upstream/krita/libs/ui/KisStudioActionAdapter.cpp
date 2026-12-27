// SPDX-License-Identifier: GPL-3.0-only

#include "KisStudioActionAdapter.h"
#include "KisStudioCommandBinding.h"
#include "KisStudioContextBar.h"

#include <QDebug>
#include <QDockWidget>
#include <QTimer>
#include "KisMainWindow.h"
#include <QInputDialog>
#include <QStringList>
#include <QWidget>
#include <KoShapeManager.h>
#include <KoSelection.h>
#include <KoSvgTextShape.h>
#include <KoToolManager.h>
#include <kactioncollection.h>
#include <klocalizedstring.h>
#include <kis_icon.h>

#include "KisDocument.h"
#include "KisViewManager.h"
#include "kis_image.h"
#include "canvas/kis_canvas2.h"
#include "kis_shape_layer.h"
#include "kis_node.h"
#include "kis_node_manager.h"
#include "kis_selection_manager.h"
#include "kis_filter_manager.h"
#include "kis_paint_layer.h"
#include "kis_group_layer.h"

KisStudioActionAdapter::KisStudioActionAdapter(KisKActionCollection *collection,
                                               KisViewManager *view, QObject *parent)
    : QObject(parent)
    , m_collection(collection)
    , m_view(view)
{
    const Context write = Context::WritableDocument;
    const Context document = Context::Document;

    bind("studio_brush", "KritaShape/KisToolBrush", i18n("Brush"), write);
    bind("studio_eraser", "erase_action", i18n("Eraser Mode"), write);
    // The existing dock's visibility action owns the panel. No new selector.
    QAction *brushPanelAction = nullptr;
    if (view->mainWindow()) {
        if (auto *panel = view->mainWindow()->dockWidget(QStringLiteral("PresetDocker"))) {
            brushPanelAction = panel->toggleViewAction();
            if (brushPanelAction->icon().isNull())
                brushPanelAction->setIcon(KisIconUtils::loadIcon("paintop_settings_01"));
        }
    }
    auto *brushPanelBinding = new KisStudioCommandBinding(brushPanelAction, i18n("Brush Panel"),
        [this] { return allows(Context::Document); }, this);
    m_collection->addAction(QStringLiteral("studio_brush_panel"), brushPanelBinding->action());
    m_bindings.append(brushPanelBinding);
    QAction *colorPanelAction = nullptr;
    if (view->mainWindow()) {
        if (auto *panel = view->mainWindow()->dockWidget(QStringLiteral("ColorSelectorNg"))) {
            colorPanelAction = panel->toggleViewAction();
            if (colorPanelAction->icon().isNull())
                colorPanelAction->setIcon(KisIconUtils::loadIcon("palette-library"));
        }
    }
    auto *colorPanelBinding = new KisStudioCommandBinding(colorPanelAction, i18n("Color Panel"),
        [this] { return allows(Context::Document); }, this);
    m_collection->addAction(QStringLiteral("studio_color_panel"), colorPanelBinding->action());
    m_bindings.append(colorPanelBinding);
    bind("studio_fill", "KritaFill/KisToolFill", i18n("Fill"), write);
    bind("studio_sampler", "KritaSelected/KisToolColorSampler", i18n("Color Picker"), document);
    bind("studio_gradient", "KritaFill/KisToolGradient", i18n("Gradient"), write);
    bind("studio_select_rectangle", "KisToolSelectRectangular", i18n("Rectangle"), document);
    bind("studio_select_ellipse", "KisToolSelectElliptical", i18n("Ellipse"), document);
    bind("studio_select_polygon", "KisToolSelectPolygonal", i18n("Polygon"), document);
    bind("studio_select_similar", "KisToolSelectSimilar", i18n("Similar Color"), document);
    bind("studio_lasso", "KisToolSelectOutline", i18n("Lasso"), document);
    bind("studio_wand", "KisToolSelectContiguous", i18n("Magic Wand"), document);
    bind("studio_select_all", "select_all", i18n("Select All"), document);
    bind("studio_deselect", "deselect", i18n("Deselect"), document);
    bind("studio_reselect", "reselect", i18n("Reselect"), document);
    bind("studio_selection_invert", "invert_selection", i18n("Invert Selection"), document);
    bind("studio_selection_grow", "growselection", i18n("Grow Selection"), document);
    bind("studio_selection_shrink", "shrinkselection", i18n("Shrink Selection"), document);
    bind("studio_selection_feather", "featherselection", i18n("Feather Selection"), document);
    bind("studio_selection_display", "toggle_display_selection", i18n("Show Selection"), document);
    bind("studio_selection_bar", "enable_sap", i18n("Selection Actions Bar"), document);

    // The native tool options docker exposes raster/vector selection,
    // replace/add/subtract/intersect and each tool's own parameters.
    QAction *selectionOptionsAction = nullptr;
    if (view->mainWindow()) {
        if (auto *panel = view->mainWindow()->dockWidget(QStringLiteral("sharedtooldocker"))) {
            selectionOptionsAction = panel->toggleViewAction();
            if (selectionOptionsAction->icon().isNull())
                selectionOptionsAction->setIcon(KisIconUtils::loadIcon("configure"));
        }
    }
    auto *selectionOptionsBinding = new KisStudioCommandBinding(selectionOptionsAction, i18n("Tool Options"),
        [this] { return allows(Context::Document); }, this);
    m_collection->addAction(QStringLiteral("studio_selection_options"), selectionOptionsBinding->action());
    m_bindings.append(selectionOptionsBinding);
    // Unlike the general transform command, this shortcut requires real
    // selected pixels and one editable painting layer.
    bind("studio_selection_transform", "KisToolTransform", i18n("Transform Selection"), Context::PixelSelectionTransform);
    bind("studio_transform", "KisToolTransform", i18n("Transform"), write);
    bind("studio_move", "KritaTransform/KisToolMove", i18n("Move"), write);

    bind("studio_layer_new", "add_new_paint_layer", i18n("New Paint Layer"), write);
    bind("studio_layer_group", "add_new_group_layer", i18n("New Group"), write);
    bind("studio_layer_duplicate", "duplicatelayer", i18n("Duplicate Layer"), write);
    bind("studio_layer_properties", "layer_properties", i18n("Layer Properties"), write);
    bind("studio_alpha_lock", "toggle_layer_alpha_lock", i18n("Alpha Lock"), Context::EditableAlphaLockLayer);
    bind("studio_alpha_inherit", "toggle_layer_inherit_alpha", i18n("Inherit Alpha"), Context::EditableClipLayer);
    bind("studio_clipping_group", "create_quick_clipping_group", i18n("Create Clipping Group"), Context::EditableClipGroup);

    // Text insertion delegates placement and automatic vector-layer creation
    // to SvgTextTool. Editing intentionally never issues a layer-add command.
    bind("studio_text_insert", "SvgTextTool", i18n("Text"), write);
    bind("studio_text_edit", "SvgTextTool", i18n("Edit Text and Properties"), Context::EditableTextLayer,
         [this](QAction *nativeAction) {
             activateTextTool(nativeAction, QStringLiteral("SvgTextTool"), i18n("Edit Existing Text"));
         });
    // Transform the vector text object, not the contents of the layer.
    // InteractionTool owns its canvas handles, snapping and undo commands.
    bind("studio_text_transform", "InteractionTool", i18n("Transform Text"), Context::EditableTextLayer,
         [this](QAction *nativeAction) {
             activateTextTool(nativeAction, QStringLiteral("InteractionTool"), i18n("Transform Text"));
         });
    bind("studio_vector_layer", "add_new_shape_layer", i18n("New Vector Layer"), write);
    bind("studio_select_shapes", "InteractionTool", i18n("Select Shapes"), document);
    bind("studio_filters", "filter_gallery", i18n("Filters"), Context::EditableFilterLayer);
    bind("studio_filter_blur", "krita_filter_gaussian blur", i18n("Gaussian Blur"), Context::EditableFilterLayer,
         [this](QAction *) { m_view->filterManager()->showStudioFilterDialog(QStringLiteral("gaussian blur")); });
    bind("studio_filter_sharpen", "krita_filter_sharpen", i18n("Sharpen"), Context::EditableFilterLayer,
         [this](QAction *) { m_view->filterManager()->showStudioFilterDialog(QStringLiteral("sharpen")); });
    bind("studio_filter_hsv", "krita_filter_hsvadjustment", i18n("Hue, Saturation, Value"), Context::EditableFilterLayer,
         [this](QAction *) { m_view->filterManager()->showStudioFilterDialog(QStringLiteral("hsvadjustment")); });
    bind("studio_filter_balance", "krita_filter_colorbalance", i18n("Color Balance"), Context::EditableFilterLayer,
         [this](QAction *) { m_view->filterManager()->showStudioFilterDialog(QStringLiteral("colorbalance")); });
    bind("studio_filter_gray", "krita_filter_desaturate", i18n("Desaturate"), Context::EditableFilterLayer,
         [this](QAction *) { m_view->filterManager()->showStudioFilterDialog(QStringLiteral("desaturate")); });
    bind("studio_filter_invert", "krita_filter_invert", i18n("Invert Colors"), Context::EditableFilterLayer,
         [this](QAction *) { m_view->filterManager()->showStudioFilterDialog(QStringLiteral("invert")); });
    bind("studio_filter_repeat", "filter_apply_again", i18n("Repeat Last Filter"), Context::EditableFilterLayer);
    bind("studio_filter_reopen", "filter_apply_reprompt", i18n("Adjust Last Filter"), Context::EditableFilterLayer);
    bind("studio_export", "file_export_file", i18n("Export"), document);

    connect(view, &KisViewManager::viewChanged, this, &KisStudioActionAdapter::observeDocument);
    if (view->selectionManager()) {
        connect(view->selectionManager(), &KisSelectionManager::currentSelectionChanged,
                this, &KisStudioActionAdapter::scheduleRefresh);
    }
    connect(view->nodeManager(), &KisNodeManager::sigNodeActivated, this, &KisStudioActionAdapter::observeActiveLayer);
    connect(view->nodeManager(), &KisNodeManager::sigUiNeedChangeSelectedNodes, this, &KisStudioActionAdapter::refresh);
    observeDocument();
    new KisStudioContextBar(m_collection, view, this);
}

bool KisStudioActionAdapter::allows(Context context) const
{
    KisDocument *document = m_view ? m_view->document() : nullptr;
    if (!document) {
        return false;
    }
    if (context == Context::Document) {
        return true;
    }
    if (!document->isReadWrite()) {
        return false;
    }
    if (context == Context::WritableDocument) {
        return true;
    }
    if (context == Context::EditableAlphaLockLayer || context == Context::EditableClipLayer
        || context == Context::EditableClipGroup) {
        KisNodeSP node = m_view->activeNode();
        const KisNodeList selected = m_view->nodeManager()->selectedNodes();
        if (!m_view->canvasBase() || !node || !node->parent() || !node->isEditable(false)
            || !selected.contains(node)) return false;
        KisNodeSP root = node;
        while (root->parent()) root = root->parent();
        if (!m_view->image() || root != m_view->image()->root()) return false;
        if (context == Context::EditableClipGroup) {
            for (const KisNodeSP &item : selected) {
                if (!item || !item->isEditable(false) || item->parent() != node->parent()
                    || !qobject_cast<const KisLayer *>(item.data())) return false;
            }
            return true;
        }
        if (selected.size() != 1) return false;
        if (context == Context::EditableAlphaLockLayer) {
            return qobject_cast<const KisPaintLayer *>(node.data()) != nullptr;
        }
        const auto *group = qobject_cast<const KisGroupLayer *>(node.data());
        return qobject_cast<const KisLayer *>(node.data()) && !(group && group->passThroughMode());
    }
    if (context == Context::EditableFilterLayer) {
        KisNodeSP node = m_view->activeNode();
        return m_view->canvasBase() && node && node->isEditable()
            && node->hasEditablePaintDevice() && m_view->filterManager();
    }
    if (context == Context::PixelSelectionTransform) {
        KisNodeSP node = m_view->activeNode();
        const KisNodeList selected = m_view->nodeManager()->selectedNodes();
        return m_view->canvasBase() && node && node->isEditable(true)
            && dynamic_cast<const KisPaintLayer *>(node.data())
            && selected.size() == 1 && selected.first() == node
            && m_view->selectionManager() && m_view->selectionManager()->haveAnySelectionWithPixels();
    }
    return !editableTextShapes().isEmpty();
}

void KisStudioActionAdapter::bind(const char *id, const char *nativeId,
                                  const QString &label, Context context, std::function<void(QAction *)> dispatch)
{
    QAction *source = m_collection->action(QString::fromLatin1(nativeId));
    if (!source) {
        qWarning() << "Studio native action unavailable:" << nativeId;
    }
    auto *binding = new KisStudioCommandBinding(source, label, [this, context] {
        return allows(context);
    }, this, std::move(dispatch));
    m_collection->addAction(QString::fromLatin1(id), binding->action());
    m_bindings.append(binding);
}

void KisStudioActionAdapter::observeDocument()
{
    disconnect(m_readWriteConnection);
    disconnect(m_nodeChangeConnection);
    KisDocument *document = m_view ? m_view->document() : nullptr;
    if (document) {
        m_readWriteConnection = connect(document, &KisDocument::sigReadWriteChanged,
                                        this, &KisStudioActionAdapter::refresh);
        if (document->image()) {
            m_nodeChangeConnection = connect(document->image().data(), &KisImage::sigNodeChanged,
                                             this, &KisStudioActionAdapter::refresh);
        }
    }
    observeActiveLayer();
}

void KisStudioActionAdapter::observeActiveLayer()
{
    disconnect(m_shapeChangeConnection);
    disconnect(m_shapeStructureConnection);
    disconnect(m_shapeSelectionConnection);
    if (m_view && m_view->document()) {
        KisNodeSP node = m_view->activeNode();
        auto *layer = dynamic_cast<KisShapeLayer *>(node.data());
        if (layer) {
            KoShapeManager *manager = layer->shapeManager();
            m_shapeChangeConnection = connect(manager, &KoShapeManager::contentChanged,
                                              this, &KisStudioActionAdapter::refresh);
            m_shapeStructureConnection = connect(manager, &KoShapeManager::shapeStructureChanged,
                                                 this, &KisStudioActionAdapter::scheduleRefresh, Qt::QueuedConnection);
            m_shapeSelectionConnection = connect(manager, &KoShapeManager::selectionChanged,
                                                 this, &KisStudioActionAdapter::refresh);
        }
    }
    refresh();
}

QList<KoSvgTextShape *> KisStudioActionAdapter::editableTextShapes() const
{
    QList<KoSvgTextShape *> result;
    if (!m_view || !m_view->document() || !m_view->document()->isReadWrite()) {
        return result;
    }
    KisNodeSP node = m_view->activeNode();
    const KisNodeList selected = m_view->nodeManager()->selectedNodes();
    auto *layer = dynamic_cast<KisShapeLayer *>(node.data());
    if (!layer || selected.size() != 1 || selected.first() != node || !node->isEditable(true)) {
        return result;
    }

    // Only direct children: KoSelection promotes a nested text shape to its
    // outer group. Never select a different object or a neighboring layer.
    for (KoShape *shape : layer->shapes()) {
        auto *text = dynamic_cast<KoSvgTextShape *>(shape);
        if (text && text->isSelectable() && text->isVisible() && text->isShapeEditable()) {
            result.append(text);
        }
    }
    return result;
}

void KisStudioActionAdapter::activateTextTool(QAction *nativeAction, const QString &toolId,
                                               const QString &dialogTitle)
{
    if (!allows(Context::EditableTextLayer) || !nativeAction || !nativeAction->isEnabled()) {
        return;
    }
    KisNodeSP targetLayer = m_view->activeNode();
    const QPointer<KisDocument> document(m_view->document());
    const QPointer<QAction> native(nativeAction);
    const QPointer<KisStudioActionAdapter> self(this);
    const QList<KoSvgTextShape *> candidates = editableTextShapes();
    if (candidates.isEmpty()) {
        return;
    }

    // Switching between editing and transformation must keep the exact
    // selected text, even on a layer containing multiple text objects.
    KoSvgTextShape *target = nullptr;
    KisCanvas2 *initialCanvas = m_view->canvasBase();
    auto *initialLayer = dynamic_cast<KisShapeLayer *>(targetLayer.data());
    if (initialCanvas && initialLayer && initialCanvas->shapeManager() == initialLayer->shapeManager()
        && initialCanvas->shapeManager()->selection()) {
        const auto selection = initialCanvas->shapeManager()->selection()->selectedShapes();
        if (selection.size() == 1) {
            auto *selectedText = dynamic_cast<KoSvgTextShape *>(selection.first());
            if (candidates.contains(selectedText)) {
                target = selectedText;
            }
        }
    }
    if (!target && candidates.size() == 1) {
        target = candidates.first();
    }
    if (!target) {
        QStringList labels;
        for (int i = 0; i < candidates.size(); ++i) {
            QString preview = candidates.at(i)->plainText().simplified();
            if (preview.isEmpty()) {
                preview = i18n("Empty text");
            }
            if (preview.size() > 64) {
                preview = preview.left(64) + QStringLiteral("…");
            }
            labels << i18n("%1. %2", i + 1, preview);
        }
        bool accepted = false;
        const QString choice = QInputDialog::getItem(m_view->mainWindowAsQWidget(),
            dialogTitle, i18n("Select the text object:"), labels, 0, false, &accepted);
        const int chosen = labels.indexOf(choice);
        if (!self || !accepted || chosen < 0) {
            return;
        }
        target = candidates.at(chosen);
    }

    // Modal choice may have processed document or layer changes. Revalidate
    // pointer membership without dereferencing a potentially deleted shape.
    if (!self || !document || !native || !native->isEnabled() || !m_view
        || m_view->document() != document.data() || m_view->activeNode() != targetLayer
        || !editableTextShapes().contains(target)) {
        return;
    }

    if (KoToolManager::instance()->activeToolId() != toolId) {
        native->trigger();
    }
    if (!self || !m_view || !document || m_view->document() != document.data()
        || m_view->activeNode() != targetLayer || !editableTextShapes().contains(target)
        || KoToolManager::instance()->activeToolId() != toolId) {
        return;
    }
    KisCanvas2 *canvas = m_view->canvasBase();
    auto *layer = dynamic_cast<KisShapeLayer *>(targetLayer.data());
    if (!canvas || !layer) {
        return;
    }
    canvas->setCurrentShapeManagerOwnerShape(nullptr);
    if (canvas->shapeManager() != layer->shapeManager()) {
        return;
    }

    KoSelection *selection = canvas->shapeManager()->selection();
    if (!selection) {
        return;
    }
    if (selection->selectedShapes() != QList<KoShape *>{target}) {
        selection->deselectAll();
        selection->select(target);
    }
    // Open the real text properties docker on edit, even if the workspace
    // had it hidden. Transformation leaves the current workspace unchanged.
    if (toolId == QStringLiteral("SvgTextTool") && m_view->mainWindow()) {
        if (QDockWidget *properties = m_view->mainWindow()->dockWidget(QStringLiteral("TextProperties"))) {
            properties->show();
            properties->raise();
        }
    }
    // Both native tools observe selection changes. SvgTextTool edits the
    // characters; InteractionTool displays the vector transformation handles.
    // No new layer, direct pixel edits, or custom undo commands are needed.
    if (canvas->canvasWidget()) {
        canvas->canvasWidget()->setFocus(Qt::OtherFocusReason);
    }
}

void KisStudioActionAdapter::scheduleRefresh()
{
    if (m_refreshPending) return;
    m_refreshPending = true;
    QTimer::singleShot(0, this, [this] {
        m_refreshPending = false;
        refresh();
    });
}

void KisStudioActionAdapter::refresh()
{
    for (KisStudioCommandBinding *binding : m_bindings) {
        binding->refresh();
    }
}
