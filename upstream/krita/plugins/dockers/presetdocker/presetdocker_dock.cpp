/*
 *  SPDX-FileCopyrightText: 2009 Cyrille Berger <cberger@cberger.net>
 *
 *  SPDX-License-Identifier: LGPL-2.0-or-later
 */

#include "presetdocker_dock.h"

#include <QAction>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QLabel>
#include <QToolButton>
#include <QSignalBlocker>
#include <QAbstractItemModel>
#include <kactioncollection.h>
#include <klocalizedstring.h>

#include <KoCanvasResourceProvider.h>
#include <KoCanvasBase.h>
#include <KoToolManager.h>
#include <KisTagModel.h>
#include <KisTagResourceModel.h>
#include <KisTagFilterResourceProxyModel.h>
#include <KisResourceItemChooser.h>
#include <kis_image_config.h>
#include <kis_node.h>
#include <kis_node_manager.h>
#include <kis_image.h>
#include <kis_slider_spin_box.h>
#include <KisSpinBoxI18nHelper.h>
#include <kis_canvas_resource_provider.h>
#include "kis_canvas2.h"
#include "KisViewManager.h"
#include "kis_paintop_box.h"
#include "kis_paintop_presets_chooser_popup.h"
#include <brushengine/kis_paintop_preset.h>
#include "KisMainWindow.h"
#include "KisDocument.h"

namespace {
const QString favoriteUrl = QStringLiteral("★ My Favorites");
const QString brushToolId = QStringLiteral("KritaShape/KisToolBrush");

QToolButton *quickButton(QWidget *parent, const QString &text)
{
    auto *button = new QToolButton(parent);
    button->setText(text);
    button->setToolButtonStyle(Qt::ToolButtonTextOnly);
    button->setCheckable(true);
    button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    return button;
}
}

PresetDockerDock::PresetDockerDock()
    : QDockWidget(i18nc("@title:window Brush presets chooser docker", "Brush Presets"))
    , m_canvas(nullptr)
{
    auto *panel = new QWidget(this);
    auto *layout = new QVBoxLayout(panel);
    layout->setContentsMargins(3, 3, 3, 3);
    layout->setSpacing(3);

    auto *modes = new QHBoxLayout();
    m_brush = quickButton(panel, i18n("Brush"));
    m_eraser = quickButton(panel, i18n("Eraser"));
    modes->addWidget(m_brush);
    modes->addWidget(m_eraser);
    layout->addLayout(modes);

    m_size = new KisDoubleSliderSpinBox(panel);
    m_size->setRange(0.01, KisImageConfig(true).maxBrushSize(), 2);
    m_size->setSingleStep(1);
    m_size->setExponentRatio(3.0);
    m_size->setSuffix(i18n(" px"));
    m_size->setPrefix(i18n("Size: "));
    m_size->setBlockUpdateSignalOnDrag(true);
    layout->addWidget(m_size);

    m_opacity = new KisDoubleSliderSpinBox(panel);
    m_opacity->setRange(0, 100, 0);
    m_opacity->setSingleStep(5);
    KisSpinBoxI18nHelper::setText(m_opacity,
        i18nc("{n} is the number value, % is the percent sign", "Opacity: {n}%"));
    m_opacity->setBlockUpdateSignalOnDrag(true);
    layout->addWidget(m_opacity);

    auto *favorites = new QHBoxLayout();
    m_all = quickButton(panel, i18n("All"));
    m_favorites = quickButton(panel, i18n("Favorites"));
    m_favoriteCurrent = quickButton(panel, QStringLiteral("☆"));
    m_favoriteCurrent->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Preferred);
    m_favoriteCurrent->setAccessibleName(i18n("Toggle current brush favorite"));
    favorites->addWidget(m_all);
    favorites->addWidget(m_favorites);
    favorites->addWidget(m_favoriteCurrent);
    layout->addLayout(favorites);
    m_currentName = new QLabel(panel);
    m_currentName->setWordWrap(true);
    m_currentName->setTextFormat(Qt::PlainText);
    layout->addWidget(m_currentName);

    m_presetChooser = new KisPaintOpPresetsChooserPopup(panel);
    m_presetChooser->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    m_presetChooser->setResponsiveness(true);
    layout->addWidget(m_presetChooser, 1);
    setWidget(panel);

    // Both models use the shared resource database; no Studio favorites file.
    m_tagModel = new KisTagModel(ResourceType::PaintOpPresets, this);
    m_tagResourceModel = new KisTagResourceModel(ResourceType::PaintOpPresets, this);
    const auto observeModel = [this](QAbstractItemModel *model) {
        connect(model, &QAbstractItemModel::modelReset, this, &PresetDockerDock::updateFavoriteControls, Qt::QueuedConnection);
        connect(model, &QAbstractItemModel::rowsInserted, this, &PresetDockerDock::updateFavoriteControls, Qt::QueuedConnection);
        connect(model, &QAbstractItemModel::rowsRemoved, this, &PresetDockerDock::updateFavoriteControls, Qt::QueuedConnection);
        connect(model, &QAbstractItemModel::dataChanged, this, &PresetDockerDock::updateFavoriteControls, Qt::QueuedConnection);
    };
    observeModel(m_tagModel);
    observeModel(m_tagResourceModel);

    connect(m_presetChooser->itemChooser()->tagFilterModel(), &KisTagFilterResourceProxyModel::afterFilterChanged,
            this, &PresetDockerDock::updateFavoriteControls);
    connect(m_all, &QToolButton::clicked, this, [this] {
        m_presetChooser->itemChooser()->setCurrentTag(KisAllTagsModel::urlAll());
        updateFavoriteControls();
    });
    connect(m_favorites, &QToolButton::clicked, this, [this] {
        m_presetChooser->itemChooser()->setCurrentTag(favoriteUrl);
        updateFavoriteControls();
    });
    connect(m_favoriteCurrent, &QToolButton::clicked, this, &PresetDockerDock::toggleFavorite);
    connect(m_brush, &QToolButton::clicked, this, [this] { usePaintMode(false); });
    connect(m_eraser, &QToolButton::clicked, this, [this] { usePaintMode(true); });
    connect(m_size, QOverload<qreal>::of(&KisDoubleSliderSpinBox::valueChanged), this, [this](qreal value) {
        if (canUseBrush() && KoToolManager::instance()->activeToolId() == brushToolId)
            activeProvider()->setSize(value);
    });
    connect(m_opacity, QOverload<qreal>::of(&KisDoubleSliderSpinBox::valueChanged), this, [this](qreal percent) {
        if (canUseBrush() && KoToolManager::instance()->activeToolId() == brushToolId)
            activeProvider()->setOpacity(percent / 100.0);
    });
    connect(KoToolManager::instance(), &KoToolManager::changedTool,
            this, &PresetDockerDock::updateQuickControls);
    setEnabled(false);
    updateQuickControls();
    updateFavoriteControls();
}

KisCanvasResourceProvider *PresetDockerDock::activeProvider() const
{
    if (!m_canvas || !m_canvas->viewManager() || !m_canvas->resourceManager()) return nullptr;
    auto *view = m_canvas->viewManager();
    if (view->canvasBase() != m_canvas.data()) return nullptr;
    auto *provider = view->canvasResourceProvider();
    return provider && provider->resourceManager() == m_canvas->resourceManager() ? provider : nullptr;
}

bool PresetDockerDock::canUseBrush() const
{
    auto *provider = activeProvider();
    if (!provider || !provider->currentPreset()) return false;
    auto *view = m_canvas->viewManager();
    auto *brushAction = view->actionCollection()->action(brushToolId);
    auto *eraseAction = view->actionCollection()->action(QStringLiteral("erase_action"));
    return view->document() && view->document()->isReadWrite()
        && view->activeNode() && view->activeNode()->isEditable(true)
        && brushAction && brushAction->isEnabled() && eraseAction && eraseAction->isEnabled();
}

void PresetDockerDock::usePaintMode(bool erase)
{
    if (!canUseBrush()) {
        updateQuickControls();
        return;
    }
    const QPointer<PresetDockerDock> self(this);
    const QPointer<KisCanvas2> canvas(m_canvas);
    const auto node = m_canvas->viewManager()->activeNode();
    auto *collection = m_canvas->viewManager()->actionCollection();
    const QPointer<QAction> brush(collection->action(brushToolId));
    const QPointer<QAction> eraser(collection->action(QStringLiteral("erase_action")));

    if (brush && KoToolManager::instance()->activeToolId() != brushToolId) brush->trigger();
    if (!self || !canvas || m_canvas != canvas || !canUseBrush()
        || m_canvas->viewManager()->activeNode() != node
        || KoToolManager::instance()->activeToolId() != brushToolId) return;

    // The native E action preserves the configured independent eraser size
    // and opacity. Do not change the eraser flag or blend mode directly.
    if (eraser && eraser->isEnabled() && activeProvider()->eraserMode() != erase)
        eraser->trigger();
    if (self) updateQuickControls();
}

void PresetDockerDock::updateQuickControls()
{
    auto *provider = activeProvider();
    const bool available = canUseBrush();
    const bool painting = available && KoToolManager::instance()->activeToolId() == brushToolId;
    const QSignalBlocker sizeBlock(m_size);
    const QSignalBlocker opacityBlock(m_opacity);
    const QSignalBlocker brushBlock(m_brush);
    const QSignalBlocker eraserBlock(m_eraser);
    m_brush->setEnabled(available);
    m_eraser->setEnabled(available);
    m_brush->setChecked(painting && !provider->eraserMode());
    m_eraser->setChecked(painting && provider->eraserMode());
    m_size->setEnabled(painting);
    m_opacity->setEnabled(painting);
    if (provider && provider->currentPreset()) {
        if (!m_size->isDragging()) m_size->setValue(provider->size());
        if (!m_opacity->isDragging()) m_opacity->setValue(provider->opacity() * 100.0);
    }
}

void PresetDockerDock::updateFavoriteControls()
{
    const QSignalBlocker allBlock(m_all);
    const QSignalBlocker favoritesBlock(m_favorites);
    const QSignalBlocker currentBlock(m_favoriteCurrent);
    const auto tag = m_tagModel->tagForUrl(favoriteUrl);
    const bool tagValid = tag && tag->valid() && tag->active() && tag->id() >= 0;
    const auto currentTag = m_presetChooser->itemChooser()->tagFilterModel()->currentTagFilter();
    m_all->setChecked(!currentTag || currentTag->url() == KisAllTagsModel::urlAll());
    m_favorites->setChecked(currentTag && currentTag->url() == favoriteUrl);
    m_favorites->setEnabled(tagValid);
    auto *provider = activeProvider();
    const auto preset = provider ? provider->currentPreset() : KisPaintOpPresetSP();
    const bool canTag = tagValid && preset && preset->valid() && preset->resourceId() >= 0;
    const bool isFavorite = canTag && m_tagResourceModel->isResourceTagged(tag, preset->resourceId()) == 1;
    m_favoriteCurrent->setEnabled(canTag);
    m_favoriteCurrent->setChecked(isFavorite);
    m_favoriteCurrent->setText(isFavorite ? QStringLiteral("★") : QStringLiteral("☆"));
    m_favoriteCurrent->setToolTip(!tagValid ? i18n("Native Favorites tag is unavailable")
        : isFavorite ? i18n("Remove current brush from favorites") : i18n("Add current brush to favorites"));
    m_currentName->setText(preset ? preset->name() : i18n("No brush selected"));
}

void PresetDockerDock::toggleFavorite()
{
    auto *provider = activeProvider();
    const auto preset = provider ? provider->currentPreset() : KisPaintOpPresetSP();
    const auto tag = m_tagModel->tagForUrl(favoriteUrl);
    if (preset && preset->valid() && preset->resourceId() >= 0
        && tag && tag->valid() && tag->active() && tag->id() >= 0) {
        const int id = preset->resourceId();
        if (m_tagResourceModel->isResourceTagged(tag, id) == 1)
            m_tagResourceModel->untagResources(tag, {id});
        else
            m_tagResourceModel->tagResources(tag, {id});
    }
    updateFavoriteControls();
}

void PresetDockerDock::clearCanvasConnections()
{
    for (const auto &connection : m_canvasConnections) disconnect(connection);
    m_canvasConnections.clear();
    if (m_canvas) m_canvas->disconnectCanvasObserver(this);
    m_canvas = nullptr;
}

void PresetDockerDock::setCanvas(KoCanvasBase *canvas)
{
    clearCanvasConnections();
    m_canvas = dynamic_cast<KisCanvas2*>(canvas);
    setEnabled(m_canvas != nullptr);
    if (!m_canvas || !m_canvas->viewManager() || !m_canvas->resourceManager()) {
        updateQuickControls();
        updateFavoriteControls();
        return;
    }

    auto *view = m_canvas->viewManager();
    const QPointer<KisPaintopBox> paintBox(view->paintOpBox());
    // Use the original preset activation path, only for the current canvas.
    const auto selectPreset = [this, paintBox](KoResourceSP resource) {
        if (activeProvider() && paintBox && resource && resource->valid())
            paintBox->resourceSelected(resource);
    };
    m_canvasConnections << connect(m_presetChooser, &KisPaintOpPresetsChooserPopup::resourceSelected,
                                  this, selectPreset);
    m_canvasConnections << connect(m_presetChooser, &KisPaintOpPresetsChooserPopup::resourceClicked,
                                  this, selectPreset);
    m_canvasConnections << connect(m_canvas->resourceManager(), &KoCanvasResourceProvider::canvasResourceChanged,
                                  this, &PresetDockerDock::canvasResourceChanged);
    m_canvasConnections << connect(view->mainWindow(), &KisMainWindow::themeChanged,
                                  m_presetChooser, &KisPaintOpPresetsChooserPopup::slotThemeChanged);
    m_canvasConnections << connect(view, &KisViewManager::viewChanged, this, [this] {
        canvasResourceChanged(KoCanvasResource::CurrentPaintOpPreset);
    });
    m_canvasConnections << connect(view->nodeManager(), &KisNodeManager::sigNodeActivated,
                                  this, &PresetDockerDock::updateQuickControls);
    if (view->document()) {
        m_canvasConnections << connect(view->document(), &KisDocument::sigReadWriteChanged,
                                      this, &PresetDockerDock::updateQuickControls);
        if (view->document()->image()) {
            m_canvasConnections << connect(view->document()->image().data(), &KisImage::sigNodeChanged,
                                          this, &PresetDockerDock::updateQuickControls);
        }
    }
    for (const auto &id : {brushToolId, QStringLiteral("erase_action")}) {
        if (auto *action = view->actionCollection()->action(id))
            m_canvasConnections << connect(action, &QAction::changed, this, &PresetDockerDock::updateQuickControls);
    }
    m_presetChooser->slotThemeChanged();
    canvasResourceChanged(KoCanvasResource::CurrentPaintOpPreset);
}

void PresetDockerDock::unsetCanvas()
{
    clearCanvasConnections();
    setEnabled(false);
    updateQuickControls();
    updateFavoriteControls();
}

void PresetDockerDock::canvasResourceChanged(int key, const QVariant&)
{
    auto *provider = activeProvider();
    if (key == KoCanvasResource::CurrentPaintOpPreset) {
        if (provider && provider->currentPreset()) {
            m_presetChooser->canvasResourceChanged(provider->currentPreset());
        }
        updateFavoriteControls();
    }
    if (key == KoCanvasResource::CurrentPaintOpPreset || key == KoCanvasResource::Size
        || key == KoCanvasResource::Opacity || key == KoCanvasResource::EraserMode)
        updateQuickControls();
}
