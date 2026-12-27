/*
 *  SPDX-FileCopyrightText: 2025 Wolthera van Hövell tot Westerflier <griffinvalley@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "TextPropertiesCanvasObserver.h"

#include <KLocalizedContext>

#include <KisViewManager.h>
#include <kis_canvas_resource_provider.h>
#include <kis_signal_compressor.h>

#include <KisResourceModel.h>
#include <KisResourceUserOperations.h>

#include <lager/state.hpp>
#include <QApplication>
#include <QAction>
#include <kactioncollection.h>
#include <kis_shape_layer.h>
#include <QColorDialog>
#include <QBrush>
#include <QInputDialog>
#include <KoColorBackground.h>
#include <KoShapeStroke.h>
#include <KoSelectedShapesProxy.h>
#include <KoSelection.h>
#include <KoSvgTextShape.h>
#include <KoToolManager.h>
#include <KisDocument.h>
#include <kis_node.h>
#include <kis_node_manager.h>
#include <kis_image.h>

#include "TextPropertyConfigDialog.h"
#include "CssStylePresetEditDialog.h"

struct TextPropertiesCanvasObserver::Private {

    Private(QObject *parent = nullptr)
        : textToProviderCompressor(KisSignalCompressor(100, KisSignalCompressor::FIRST_ACTIVE, parent))
        , characterToProviderCompressor(KisSignalCompressor(100, KisSignalCompressor::FIRST_ACTIVE, parent)){

    }

    KisSignalCompressor textToProviderCompressor;
    KisSignalCompressor characterToProviderCompressor;

    KoSvgTextPropertiesModel *textModel {new KoSvgTextPropertiesModel()};
    KoSvgTextPropertiesModel *characterModel {new KoSvgTextPropertiesModel()};
    KisCanvasResourceProvider *provider{nullptr};
    TextPropertyConfigModel *textPropertyConfigModel {nullptr};
    qreal currentDpi{72.0};
    QStringList locales;
    bool hasFocus {true};
    QMetaObject::Connection quickSelectionConnection;
    QMetaObject::Connection quickImageConnection;
    QMetaObject::Connection quickDocumentConnection;
};

TextPropertiesCanvasObserver::TextPropertiesCanvasObserver(QObject *parent)
    : QObject(parent)
    , d(new Private(this))
{
    d->textPropertyConfigModel = new TextPropertyConfigModel(this);
    QList<QLocale> locales;
    QStringList wellFormedBCPNames;
    Q_FOREACH (const QString langCode, KLocalizedString::languages()) {
        locales.append(QLocale(langCode));
        wellFormedBCPNames.append(langCode.split("_").join("-"));
    }
    d->locales = wellFormedBCPNames;

    connect(d->textModel, SIGNAL(textPropertyChanged()),
            &d->textToProviderCompressor, SLOT(start()));
    connect(d->characterModel, SIGNAL(textPropertyChanged()),
            &d->characterToProviderCompressor, SLOT(start()));
    connect(&d->textToProviderCompressor, SIGNAL(timeout()), this, SLOT(slotTextPropertiesChanged()));
    connect(&d->characterToProviderCompressor, SIGNAL(timeout()), this, SLOT(slotCharacterPropertiesChanged()));
    connect(d->textModel, SIGNAL(textPropertyChanged()),
            this, SIGNAL(textPropertiesChanged()));
    connect(d->characterModel, SIGNAL(textPropertyChanged()),
            this, SIGNAL(characterPropertiesChanged()));
    connect(this, &TextPropertiesCanvasObserver::textPropertiesChanged,
            this, &TextPropertiesCanvasObserver::quickFormatChanged);
    connect(this, &TextPropertiesCanvasObserver::characterPropertiesChanged,
            this, &TextPropertiesCanvasObserver::quickFormatChanged);
    connect(KoToolManager::instance(), &KoToolManager::changedTool,
            this, &TextPropertiesCanvasObserver::quickFormatChanged);
}

TextPropertiesCanvasObserver::~TextPropertiesCanvasObserver()
{

}

void TextPropertiesCanvasObserver::setViewManager(KisViewManager *kisview)
{
    d->provider = kisview->canvasResourceProvider();
    connect(kisview->nodeManager(), &KisNodeManager::sigNodeActivated,
            this, &TextPropertiesCanvasObserver::quickFormatChanged, Qt::UniqueConnection);
    if (d->provider) {
        connect(d->provider, SIGNAL(sigTextPropertiesChanged()),
                this, SLOT(slotCanvasTextPropertiesChanged()));
        connect(d->provider, SIGNAL(sigCharacterPropertiesChanged()),
                this, SLOT(slotCanvasCharacterPropertiesChanged()));

        // This initializes the docker to an empty entry;
        KoSvgTextPropertyData textData;
        textData.inheritedProperties = KoSvgTextProperties();
        textData.enabled = true;
        d->provider->setTextPropertyData(textData);
        textData.enabled = false;
        d->provider->setCharacterPropertyData(textData);
    }
}

void TextPropertiesCanvasObserver::setCanvas(KoCanvasBase *canvas)
{
    //setEnabled(true);

    if (m_canvas == canvas) {
        return;
    }

    if (m_canvas) {
        m_canvas->disconnectCanvasObserver(this);
    }

    KIS_ASSERT(canvas);

    disconnect(d->quickSelectionConnection);
    disconnect(d->quickImageConnection);
    disconnect(d->quickDocumentConnection);
    m_canvas = dynamic_cast<KisCanvas2*>(canvas);
    if (m_canvas && m_canvas->selectedShapesProxy()) {
        d->quickSelectionConnection = connect(m_canvas->selectedShapesProxy(), SIGNAL(selectionChanged()),
                                               this, SIGNAL(quickFormatChanged()));
    }
    if (m_canvas && m_canvas->currentImage()) {
        d->quickImageConnection = connect(m_canvas->currentImage().data(), &KisImage::sigNodeChanged,
                                          this, &TextPropertiesCanvasObserver::quickFormatChanged);
    }
    if (m_canvas && m_canvas->viewManager() && m_canvas->viewManager()->document()) {
        d->quickDocumentConnection = connect(m_canvas->viewManager()->document(), &KisDocument::sigReadWriteChanged,
                                             this, &TextPropertiesCanvasObserver::quickFormatChanged);
    }
    Q_EMIT quickFormatChanged();
    if (m_canvas && m_canvas->currentImage()) {
        d->currentDpi = m_canvas->currentImage()->xRes() * 72.0;
        Q_EMIT dpiChanged();
    }
}

void TextPropertiesCanvasObserver::unsetCanvas()
{
    disconnect(d->quickSelectionConnection);
    disconnect(d->quickImageConnection);
    disconnect(d->quickDocumentConnection);
    m_canvas = 0;
    Q_EMIT quickFormatChanged();
}

qreal TextPropertiesCanvasObserver::dpi() const
{
    return d->currentDpi;
}

QStringList TextPropertiesCanvasObserver::locales() const
{
    return d->locales;
}

KoSvgTextPropertiesModel *TextPropertiesCanvasObserver::textProperties() const
{
    return d->textModel;
}

KoSvgTextPropertiesModel *TextPropertiesCanvasObserver::characterProperties() const
{
    return d->characterModel;
}

TextPropertyConfigModel *TextPropertiesCanvasObserver::textPropertyConfig() const
{
    return d->textPropertyConfigModel;
}

bool TextPropertiesCanvasObserver::hasFocus() const
{
    return d->hasFocus;
}

void TextPropertiesCanvasObserver::setHasFocus(const bool focus)
{
    if (d->hasFocus == focus) return;
    d->hasFocus = focus;
    Q_EMIT hasFocusChanged();
}

void TextPropertiesCanvasObserver::slotCanvasTextPropertiesChanged()
{
    KoSvgTextPropertyData data = d->provider->textPropertyData();
    const bool shouldSet = d->hasFocus? !d->textToProviderCompressor.isActive(): true;
    if (d->textModel->textData.get() != data && shouldSet) {
        d->textModel->textData.set(data);
        Q_EMIT textPropertiesChanged();
    }
}

void TextPropertiesCanvasObserver::slotCanvasCharacterPropertiesChanged()
{
    KoSvgTextPropertyData data = d->provider->characterTextPropertyData();
    const bool shouldSet = d->hasFocus? !d->characterToProviderCompressor.isActive(): true;
    if (d->characterModel->textData.get() != data && shouldSet) {
        d->characterModel->textData.set(data);
        Q_EMIT characterPropertiesChanged();
    }
}

void TextPropertiesCanvasObserver::slotTextPropertiesChanged()
{
    KoSvgTextPropertyData textData = d->textModel->textData.get();
    debugFlake << Q_FUNC_INFO << textData;
    if (d->provider && d->provider->textPropertyData() != textData) {
        d->provider->setTextPropertyData(textData);
    }
}

void TextPropertiesCanvasObserver::slotCharacterPropertiesChanged()
{
    KoSvgTextPropertyData characterData = d->characterModel->textData.get();
    debugFlake << Q_FUNC_INFO << characterData;
    if (d->provider && d->provider->characterTextPropertyData() != characterData) {
        d->provider->setCharacterPropertyData(characterData);
    }
}

void TextPropertiesCanvasObserver::callModalTextPropertyConfigDialog()
{
    TextPropertyConfigDialog dialog(qApp->activeWindow());
    dialog.setTextPropertyConfigModel(d->textPropertyConfigModel);
    if (dialog.exec() == QDialog::Accepted) {
        dialog.model()->saveConfiguration();
        Q_EMIT textPropertyConfigChanged();
    }
}

void TextPropertiesCanvasObserver::applyPreset(KoResourceSP resource)
{
    KoCssStylePresetSP preset = resource.staticCast<KoCssStylePreset>();
    if (!preset) return;
    KoSvgTextPropertiesModel *model = d->characterModel->enabled() && d->characterModel->spanSelection()? d->characterModel: d->textModel;
    KoSvgTextPropertyData textData = model->textData.get();
    KoSvgTextProperties properties = preset->properties(d->currentDpi, true);
    Q_FOREACH(KoSvgTextProperties::PropertyId p, properties.properties()) {
        textData.commonProperties.setProperty(p, properties.property(p));
    }
    model->textData.set(textData);
}

bool TextPropertiesCanvasObserver::createNewPresetFromSettings()
{
    KoCssStylePresetSP preset(new KoCssStylePreset(QString()));
    KoSvgTextPropertiesModel *model = d->characterModel->enabled() && d->characterModel->spanSelection()? d->characterModel: d->textModel;
    KoSvgTextPropertyData textData = model->textData.get();
    preset->setProperties(textData.commonProperties);
    preset->setName(i18nc("@info:placeholder", "New Style Preset"));
    preset->setStyleType("character");
    preset->updateThumbnail();

    CssStylePresetEditDialog dialog(qApp->activeWindow());
    dialog.setDpi(d->currentDpi);
    dialog.setCurrentResource(preset);

    if (dialog.exec() == QDialog::Accepted) {
        return KisResourceUserOperations::addResourceWithUserInput(qApp->activeWindow(), dialog.currentResource());
    }

    return false;
}

void TextPropertiesCanvasObserver::editPreset(KoResourceSP resource)
{
    KoCssStylePresetSP preset = resource.staticCast<KoCssStylePreset>();
    if (!preset) return;

    CssStylePresetEditDialog dialog(qApp->activeWindow());
    dialog.setCurrentResource(preset);

    if (dialog.exec() == QDialog::Accepted) {
        KisResourceUserOperations::updateResourceWithUserInput(qApp->activeWindow(), dialog.currentResource());
    } else {
        KisResourceModel model = KisResourceModel(ResourceType::CssStyles, qApp->activeWindow());
        model.reloadResource(preset);
    }
}

void TextPropertiesCanvasObserver::cloneAndEditPreset(KoResourceSP resource)
{
    KoResourceSP newResource = resource->clone();
    KoCssStylePresetSP preset = newResource.staticCast<KoCssStylePreset>();
    if (!preset) return;

    CssStylePresetEditDialog dialog(qApp->activeWindow());
    dialog.setCurrentResource(preset);

    if (dialog.exec() == QDialog::Accepted) {
        preset = dialog.currentResource();
        preset->setFilename(preset->name().replace(' ', '_').replace('.', '_') + preset->defaultFileExtension());
        KisResourceUserOperations::addResourceWithUserInput(qApp->activeWindow(), preset);
    }
}

namespace {
QVariant quickValue(const KoSvgTextPropertyData &data, KoSvgTextProperties::PropertyId id)
{
    if (data.tristate.contains(id)) {
        return QVariant();
    }
    return data.commonProperties.property(id, data.inheritedProperties.propertyOrDefault(id));
}
}

KoSvgTextShape *TextPropertiesCanvasObserver::selectedQuickTextShape() const
{
    if (!m_canvas || !d->provider || !m_canvas->viewManager()) {
        return nullptr;
    }
    auto *view = m_canvas->viewManager();
    if (!view->document() || !view->document()->isReadWrite() ||
        !view->activeNode() || !view->activeNode()->isEditable(true) ||
        !m_canvas->selectedShapesProxy() || !m_canvas->selectedShapesProxy()->selection()) {
        return nullptr;
    }
    const auto shapes = m_canvas->selectedShapesProxy()->selection()->selectedEditableShapes();
    return shapes.size() == 1 ? dynamic_cast<KoSvgTextShape *>(shapes.first()) : nullptr;
}

KoSvgTextShape *TextPropertiesCanvasObserver::quickShape() const
{
    return KoToolManager::instance()->activeToolId() == QStringLiteral("SvgTextTool")
        ? selectedQuickTextShape() : nullptr;
}

bool TextPropertiesCanvasObserver::quickTextTransforming() const
{
    return KoToolManager::instance()->activeToolId() == QStringLiteral("InteractionTool")
        && selectedQuickTextShape();
}

bool TextPropertiesCanvasObserver::quickTextSwitchAvailable() const
{
    auto *shape = selectedQuickTextShape();
    if (!shape || (!quickShape() && !quickTextTransforming())) return false;
    auto *view = m_canvas->viewManager();
    auto node = view->activeNode();
    const auto selected = view->nodeManager()->selectedNodes();
    auto *layer = dynamic_cast<KisShapeLayer *>(node.data());
    return layer && selected.size() == 1 && selected.first() == node
        && layer->shapes().contains(shape);
}

void TextPropertiesCanvasObserver::switchQuickTextTool()
{
    if (!quickTextSwitchAvailable()) return;
    // The same guarded action is used by the layer panel and menus. Finish
    // pending native property edits before leaving the text tool.
    const bool transforming = quickTextTransforming();
    auto *action = m_canvas->viewManager()->actionCollection()->action(
        transforming ? "studio_text_edit" : "studio_text_transform");
    if (!action || !action->isEnabled()) return;
    const QPointer<QAction> guardedAction(action);
    const QPointer<TextPropertiesCanvasObserver> self(this);
    const QPointer<KisCanvas2> canvas(m_canvas);
    auto *shape = selectedQuickTextShape();
    if (!transforming) {
        if (d->textToProviderCompressor.isActive()) {
            d->textToProviderCompressor.stop();
            slotTextPropertiesChanged();
        }
        if (!self || !canvas || m_canvas != canvas || quickShape() != shape) return;
        if (d->characterToProviderCompressor.isActive()) {
            d->characterToProviderCompressor.stop();
            slotCharacterPropertiesChanged();
        }
    }
    if (!self || !canvas || m_canvas != canvas || selectedQuickTextShape() != shape
        || !quickTextSwitchAvailable() || quickTextTransforming() != transforming) return;
    if (guardedAction && guardedAction->isEnabled()) guardedAction->trigger();
}

bool TextPropertiesCanvasObserver::quickTextEditable() const
{
    return quickShape() && d->textModel->enabled();
}

KoSvgTextPropertiesModel *TextPropertiesCanvasObserver::quickModel() const
{
    if (!quickTextEditable()) return nullptr;
    // Same scope rule as the native CSS preset editor: a selected span or
    // the text object. Alignment continues to use the paragraph model.
    return d->characterModel->enabled() && d->characterModel->spanSelection()
        ? d->characterModel : d->textModel;
}

QColor TextPropertiesCanvasObserver::quickFill() const
{
    auto *model = quickModel();
    if (!model) return QColor();
    auto fill = quickValue(model->textData.get(), KoSvgTextProperties::FillId)
                    .value<KoSvgText::BackgroundProperty>().property;
    auto solid = qSharedPointerDynamicCast<KoColorBackground>(fill);
    return solid ? solid->color() : QColor();
}

QColor TextPropertiesCanvasObserver::quickOutline() const
{
    auto *model = quickModel();
    if (!model) return QColor();
    auto stroke = quickValue(model->textData.get(), KoSvgTextProperties::StrokeId)
                      .value<KoSvgText::StrokeProperty>().property;
    auto solid = qSharedPointerDynamicCast<KoShapeStroke>(stroke);
    return solid && !solid->lineBrush().gradient() && solid->isVisible() ? solid->color() : QColor();
}

qreal TextPropertiesCanvasObserver::quickOutlineWidth() const
{
    auto *model = quickModel();
    if (!model) return -1;
    const auto data = model->textData.get();
    if (data.tristate.contains(KoSvgTextProperties::StrokeId)) return -1;
    const auto value = quickValue(data, KoSvgTextProperties::StrokeId);
    // A missing SVG stroke property means no outline, not a mixed style.
    if (!value.isValid()) return 0;
    auto stroke = value.value<KoSvgText::StrokeProperty>().property;
    if (!stroke) return 0;
    auto solid = qSharedPointerDynamicCast<KoShapeStroke>(stroke);
    return solid ? solid->lineWidth() : -1;
}

void TextPropertiesCanvasObserver::setQuickProperty(KoSvgTextPropertiesModel *model,
    KoSvgTextProperties::PropertyId id, const QVariant &value)
{
    if (!model || model != quickModel()) return;
    KoSvgTextPropertyData data = model->textData.get();
    data.commonProperties.setProperty(id, value);
    data.tristate.remove(id);
    // Use the native property model, provider, and text undo commands.
    model->textData.set(data);
    // Flush the update now rather than leaving a pending quick edit after a
    // selection change. The normal compressor will subsequently see no diff.
    if (model == d->characterModel) slotCharacterPropertiesChanged();
    else slotTextPropertiesChanged();
}

void TextPropertiesCanvasObserver::chooseQuickFill()
{
    auto *model = quickModel();
    if (!model) return;
    const QPointer<TextPropertiesCanvasObserver> self(this);
    const QPointer<KisCanvas2> canvas(m_canvas);
    auto *shape = quickShape();
    const auto before = model->textData.get();
    const QColor previous = quickFill();
    const QColor color = QColorDialog::getColor(previous.isValid() ? previous : QColor(Qt::black),
        qApp->activeWindow(), i18n("Text Color"), QColorDialog::ShowAlphaChannel);
    if (!self || !color.isValid() || !canvas || m_canvas != canvas ||
        quickShape() != shape || quickModel() != model || model->textData.get() != before) return;
    QSharedPointer<KoColorBackground> fill(new KoColorBackground());
    fill->setColor(color);
    setQuickProperty(model, KoSvgTextProperties::FillId,
                     QVariant::fromValue(KoSvgText::BackgroundProperty(fill)));
}

void TextPropertiesCanvasObserver::chooseQuickOutline()
{
    auto *model = quickModel();
    if (!model) return;
    const QPointer<TextPropertiesCanvasObserver> self(this);
    const QPointer<KisCanvas2> canvas(m_canvas);
    auto *shape = quickShape();
    const auto before = model->textData.get();
    const QColor previous = quickOutline();
    const QColor color = QColorDialog::getColor(previous.isValid() ? previous : QColor(Qt::black),
        qApp->activeWindow(), i18n("Outline Color"), QColorDialog::ShowAlphaChannel);
    if (!self || !color.isValid() || !canvas || m_canvas != canvas ||
        quickShape() != shape || quickModel() != model || model->textData.get() != before) return;
    auto old = qSharedPointerDynamicCast<KoShapeStroke>(
        quickValue(before, KoSvgTextProperties::StrokeId).value<KoSvgText::StrokeProperty>().property);
    QSharedPointer<KoShapeStroke> stroke(old ? new KoShapeStroke(*old) : new KoShapeStroke(1.0));
    if (stroke->lineWidth() <= 0) stroke->setLineWidth(1.0);
    stroke->setLineBrush(QBrush());
    stroke->setColor(color);
    setQuickProperty(model, KoSvgTextProperties::StrokeId,
                     QVariant::fromValue(KoSvgText::StrokeProperty(stroke)));
}

void TextPropertiesCanvasObserver::chooseQuickOutlineWidth()
{
    auto *model = quickModel();
    if (!model) return;
    const QPointer<TextPropertiesCanvasObserver> self(this);
    const QPointer<KisCanvas2> canvas(m_canvas);
    auto *shape = quickShape();
    const auto before = model->textData.get();
    const qreal currentWidth = quickOutlineWidth();
    // Do not erase mixed/unsupported strokes to change their widths.
    if (currentWidth < 0) return;
    bool ok = false;
    const qreal width = QInputDialog::getDouble(qApp->activeWindow(), i18n("Outline Width"),
        i18n("Width (pt):"), currentWidth, 0.0, qMax(1000.0, double(currentWidth)), 2, &ok);
    if (!self || !ok || !canvas || m_canvas != canvas ||
        quickShape() != shape || quickModel() != model || model->textData.get() != before) return;
    if (width == 0) {
        removeQuickOutline();
        return;
    }
    auto old = qSharedPointerDynamicCast<KoShapeStroke>(
        quickValue(before, KoSvgTextProperties::StrokeId).value<KoSvgText::StrokeProperty>().property);
    QSharedPointer<KoShapeStroke> stroke(old ? new KoShapeStroke(*old) : new KoShapeStroke(width));
    stroke->setLineWidth(width);
    setQuickProperty(model, KoSvgTextProperties::StrokeId,
                     QVariant::fromValue(KoSvgText::StrokeProperty(stroke)));
}

void TextPropertiesCanvasObserver::removeQuickOutline()
{
    setQuickProperty(quickModel(), KoSvgTextProperties::StrokeId,
                     QVariant::fromValue(KoSvgText::StrokeProperty()));
}
