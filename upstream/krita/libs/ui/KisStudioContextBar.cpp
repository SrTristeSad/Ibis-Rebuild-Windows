// SPDX-License-Identifier: GPL-3.0-only
#include "KisStudioContextBar.h"
#include "KisStudioCommandBinding.h"

#include <QAction>
#include <QDockWidget>
#include <QEvent>
#include <QHBoxLayout>
#include <QSignalBlocker>
#include <QTimer>
#include <QVariant>
#include <QWidgetAction>
#include <klocalizedstring.h>

#include <KoCanvasResourceProvider.h>
#include <KoToolManager.h>
#include <kactioncollection.h>
#include <KisSpinBoxI18nHelper.h>
#include <kis_icon.h>
#include <kis_image_config.h>
#include <kis_image.h>
#include <kis_node.h>
#include <kis_node_manager.h>
#include <kis_canvas_resource_provider.h>
#include <kis_slider_spin_box.h>
#include <brushengine/kis_paintop_preset.h>

#include "KisDocument.h"
#include "KisMainWindow.h"
#include "KisViewManager.h"
#include "canvas/kis_canvas2.h"

namespace Model = KisStudioContextModel;

KisStudioContextBar::KisStudioContextBar(KisKActionCollection *collection,
                                         KisViewManager *view, QObject *parent)
    : QObject(parent)
    , m_collection(collection)
    , m_view(view)
{
    const auto action = [collection](const char *id) { return collection->action(QString::fromLatin1(id)); };
    const auto docker = [view](const char *id) -> QAction * {
        if (view->mainWindow()) {
            if (auto *dock = view->mainWindow()->dockWidget(QString::fromLatin1(id)))
                return dock->toggleViewAction();
        }
        return nullptr;
    };

    // Tool Options is genuinely native in both configurations: docker or
    // toolbar popup. Never try to activate a nonexistent docker.
    QAction *options = docker("sharedtooldocker");
    if (!options) options = action("show_tool_options");
    add("studio_ctx_options", options, i18n("Tool Options"), Model::allTools);
    add("studio_ctx_layers", docker("KisLayerBox"), i18n("Layers"), Model::allTools);

    const unsigned color = Model::mask(ToolContext::Color);
    const unsigned brush = Model::mask(ToolContext::Brush);
    const unsigned selection = Model::mask(ToolContext::Selection);
    const unsigned transform = Model::mask(ToolContext::Transform);
    const unsigned move = Model::mask(ToolContext::Move);
    const unsigned text = Model::mask(ToolContext::Text) | Model::mask(ToolContext::Vector);
    const unsigned guides = Model::mask(ToolContext::Guides);

    add("studio_ctx_presets", action("studio_brush_panel"), i18n("Brushes"), Model::painting);
    add("studio_ctx_color", action("studio_color_panel"), i18n("Colors"), Model::painting | color);
    add("studio_ctx_eraser", action("studio_eraser"), i18n("Eraser"), Model::painting);
    add("studio_ctx_stabilizer", action("set_stabilizer_brush_smoothing"), i18n("Stabilizer"), brush);
    add("studio_ctx_sampler", action("studio_sampler"), i18n("Color Picker"), color);
    add("studio_ctx_selection_all", action("studio_select_all"), i18n("Select All"), selection);
    add("studio_ctx_selection_invert", action("studio_selection_invert"), i18n("Invert"), selection);
    add("studio_ctx_selection_clear", action("studio_deselect"), i18n("Deselect"), selection | transform | move);
    add("studio_ctx_selection_transform", action("studio_selection_transform"), i18n("Transform Selection"), selection);
    add("studio_ctx_transform_enter", action("studio_transform"), i18n("Transform"), move);
    add("studio_ctx_transform_free", action("KisToolTransformFree"), i18n("Free Transform"), transform);
    add("studio_ctx_transform_perspective", action("KisToolTransformPerspective"), i18n("Perspective"), transform);
    add("studio_ctx_text_properties", docker("TextProperties"), i18n("Text Properties"), text);
    add("studio_ctx_text_edit", action("studio_text_edit"), i18n("Edit Text"), text);
    add("studio_ctx_text_transform", action("studio_text_transform"), i18n("Transform Text"), text);
    add("studio_ctx_rulers", action("view_ruler"), i18n("Rulers"), guides);
    add("studio_ctx_guides", action("view_show_guides"), i18n("Guides"), guides);
    add("studio_ctx_assistants", action("view_toggle_painting_assistants"), i18n("Assistants"), guides);
    add("studio_ctx_assistant_preview", action("view_toggle_assistant_previews"), i18n("Preview"), guides);

    // Actual native spinboxes backed by the active canvas resource provider.
    // They are a separate presentation of brush parameters, not independent state.
    auto *panel = new QWidget;
    auto *layout = new QHBoxLayout(panel);
    layout->setContentsMargins(2, 0, 2, 0);
    layout->setSpacing(3);
    m_size = new KisDoubleSliderSpinBox(panel);
    m_size->setRange(0.01, KisImageConfig(true).maxBrushSize(), 2);
    m_size->setSingleStep(1);
    m_size->setExponentRatio(3.0);
    m_size->setPrefix(i18n("Size: "));
    m_size->setSuffix(i18n(" px"));
    m_size->setToolTip(i18n("Brush size"));
    m_size->setAccessibleName(i18n("Brush size"));
    m_size->setMinimumWidth(115);
    m_opacity = new KisDoubleSliderSpinBox(panel);
    m_opacity->setRange(0, 100, 0);
    m_opacity->setSingleStep(5);
    KisSpinBoxI18nHelper::setText(m_opacity.data(),
        i18nc("{n} is the number value, % is the percent sign", "Opacity: {n}%"));
    m_opacity->setToolTip(i18n("Brush opacity"));
    m_opacity->setAccessibleName(i18n("Brush opacity"));
    m_opacity->setMinimumWidth(105);
    layout->addWidget(m_size);
    layout->addWidget(m_opacity);
    m_brushAction = new QWidgetAction(this);
    m_brushAction->setText(i18n("Context Brush Controls"));
    m_brushAction->setDefaultWidget(panel);
    m_brushAction->setVisible(false);
    m_collection->addAction(QStringLiteral("studio_ctx_brush_controls"), m_brushAction);
    connect(m_size.data(), QOverload<qreal>::of(&KisDoubleSliderSpinBox::valueChanged), this, [this](qreal value) {
        setBrushValue(true, value);
    });
    connect(m_opacity.data(), QOverload<qreal>::of(&KisDoubleSliderSpinBox::valueChanged), this, [this](qreal value) {
        setBrushValue(false, value);
    });
    connect(m_size.data(), &KisDoubleSliderSpinBox::draggingFinished, this, &KisStudioContextBar::refreshBrush);
    connect(m_opacity.data(), &KisDoubleSliderSpinBox::draggingFinished, this, &KisStudioContextBar::refreshBrush);
    // Native spinboxes emit through their child line edit during dragging
    // and editing. A new input gesture is the only way to re-arm a control
    // after the active canvas, layer or tool changes.
    for (QWidget *slider : {static_cast<QWidget *>(m_size.data()), static_cast<QWidget *>(m_opacity.data())}) {
        slider->installEventFilter(this);
        const auto children = slider->findChildren<QWidget *>();
        for (QWidget *child : children) child->installEventFilter(this);
    }

    connect(view, &KisViewManager::viewChanged, this, &KisStudioContextBar::observeCanvas);
    connect(view->nodeManager(), &KisNodeManager::sigNodeActivated, this, &KisStudioContextBar::scheduleRefresh);
    connect(KoToolManager::instance(), &KoToolManager::changedTool, this, &KisStudioContextBar::scheduleRefresh);
    connect(KoToolManager::instance(), &KoToolManager::changedCanvas, this, &KisStudioContextBar::scheduleRefresh);
    observeCanvas();
}

KisStudioContextBar::~KisStudioContextBar() = default;

bool KisStudioContextBar::eventFilter(QObject *watched, QEvent *event)
{
    const auto type = event->type();
    if (type == QEvent::MouseButtonPress || type == QEvent::TabletPress
        || type == QEvent::TouchBegin || type == QEvent::Wheel || type == QEvent::KeyPress) {
        auto *widget = qobject_cast<QWidget *>(watched);
        if (widget && m_size && m_opacity) {
            if (!sliderTargetCurrent()) refreshBrush();
            if (sliderTargetCurrent() && canEditBrush()) {
                if (widget == m_size.data() || m_size->isAncestorOf(widget)) m_ignoreSizeInput = false;
                if (widget == m_opacity.data() || m_opacity->isAncestorOf(widget)) m_ignoreOpacityInput = false;
            }
        }
    }
    return QObject::eventFilter(watched, event);
}

void KisStudioContextBar::add(const char *id, QAction *source, const QString &label, unsigned contexts)
{
    auto *binding = new KisStudioCommandBinding(source, label, [this, contexts] {
        return Model::shows(contexts, currentContext());
    }, this);
    m_collection->addAction(QString::fromLatin1(id), binding->action());
    m_items.append({binding, contexts});
}

KisStudioContextBar::ToolContext KisStudioContextBar::currentContext() const
{
    auto *manager = KoToolManager::instance();
    auto *canvas = m_view ? m_view->canvasBase() : nullptr;
    const bool ownsCanvas = canvas && m_view->document()
        && canvas->canvasController() && canvas->canvasController() == manager->activeCanvasController();
    return Model::classify(ownsCanvas ? manager->activeToolId() : QString(), ownsCanvas);
}

KisCanvasResourceProvider *KisStudioContextBar::activeProvider() const
{
    if (currentContext() == ToolContext::None) return nullptr;
    auto *canvas = m_view->canvasBase();
    auto *provider = m_view->canvasResourceProvider();
    return provider && canvas->resourceManager() && provider->resourceManager() == canvas->resourceManager()
        ? provider : nullptr;
}

bool KisStudioContextBar::canEditBrush() const
{
    auto *provider = activeProvider();
    if (!provider || !provider->currentPreset() || currentContext() != ToolContext::Brush) return false;
    auto *document = m_view->document();
    KisNodeSP node = m_view->activeNode();
    return document && document->isReadWrite() && node && node->isEditable(true)
        && node->hasEditablePaintDevice();
}

bool KisStudioContextBar::sliderTargetCurrent() const
{
    return currentContext() != ToolContext::None && m_view && m_sliderCanvas && m_view->canvasBase() == m_sliderCanvas.data()
        && m_view->activeNode() == m_sliderNode
        && KoToolManager::instance()->activeToolId() == m_sliderTool;
}

void KisStudioContextBar::observeCanvas()
{
    for (const auto &connection : m_canvasConnections) QObject::disconnect(connection);
    m_canvasConnections.clear();
    if (m_view && m_view->canvasBase() && m_view->document()) {
        auto *canvas = m_view->canvasBase();
        if (canvas->resourceManager()) {
            m_canvasConnections.append(connect(canvas->resourceManager(), &KoCanvasResourceProvider::canvasResourceChanged,
                this, [this](int key, const QVariant &) {
                    if (key == KoCanvasResource::CurrentPaintOpPreset || key == KoCanvasResource::Size
                        || key == KoCanvasResource::Opacity || key == KoCanvasResource::EraserMode)
                        scheduleRefresh();
                }));
        }
        auto *document = m_view->document();
        m_canvasConnections.append(connect(document, &KisDocument::sigReadWriteChanged,
            this, &KisStudioContextBar::scheduleRefresh));
        if (document->image()) {
            m_canvasConnections.append(connect(document->image().data(), &KisImage::sigNodeChanged,
                this, &KisStudioContextBar::scheduleRefresh));
        }
    }
    refresh();
    scheduleRefresh();
}

void KisStudioContextBar::scheduleRefresh()
{
    if (m_pending) return;
    m_pending = true;
    QTimer::singleShot(0, this, [this] {
        m_pending = false;
        refresh();
    });
}

void KisStudioContextBar::refresh()
{
    const ToolContext context = currentContext();
    for (const Item &item : m_items) {
        item.binding->action()->setVisible(Model::shows(item.contexts, context));
        item.binding->refresh();
    }
    m_brushAction->setVisible(context == ToolContext::Brush);
    refreshBrush();
}

void KisStudioContextBar::refreshBrush()
{
    if (!m_size || !m_opacity) return;
    // A queued value or release from a previous canvas/layer/tool must not
    // change the new one. Rearm only on a fresh user input (eventFilter).
    if (!sliderTargetCurrent()) {
        m_ignoreSizeInput = true;
        m_ignoreOpacityInput = true;
        const bool ownsCanvas = currentContext() != ToolContext::None;
        m_sliderCanvas = ownsCanvas ? m_view->canvasBase() : nullptr;
        m_sliderNode = ownsCanvas ? m_view->activeNode() : KisNodeSP();
        m_sliderTool = ownsCanvas ? KoToolManager::instance()->activeToolId() : QString();
    }
    const bool editable = canEditBrush();
    m_size->setEnabled(editable);
    m_opacity->setEnabled(editable);
    auto *provider = activeProvider();
    if (!provider || !provider->currentPreset()) return;
    const QSignalBlocker sizeBlock(m_size.data());
    const QSignalBlocker opacityBlock(m_opacity.data());
    if (!m_size->isDragging()) m_size->setValue(provider->size());
    if (!m_opacity->isDragging()) m_opacity->setValue(provider->opacity() * 100.0);
}

void KisStudioContextBar::setBrushValue(bool size, qreal value)
{
    if (!sliderTargetCurrent() || !canEditBrush()
        || (size ? m_ignoreSizeInput : m_ignoreOpacityInput)) {
        scheduleRefresh();
        return;
    }
    auto *provider = activeProvider();
    if (!provider) return;
    if (size) provider->setSize(value);
    else provider->setOpacity(value / 100.0);
}
