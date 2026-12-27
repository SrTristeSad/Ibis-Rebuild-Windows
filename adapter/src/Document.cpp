// SPDX-License-Identifier: GPL-3.0-only
#include <rebuild/Document.h>
#include <KoColor.h>
#include <KoColorSpace.h>
#include <KoColorSpaceRegistry.h>
#include <KoCompositeOpRegistry.h>
#include <kis_image.h>
#include <kis_group_layer.h>
#include <kis_paint_layer.h>
#include <kis_paint_device.h>
#include <kis_painter.h>
#include <kis_undo_stores.h>
#include <kis_selection.h>
#include <kis_pixel_selection.h>
#include <kis_default_bounds.h>
#include <KisImageResolutionProxy.h>
#include <kis_pointer_utils.h>
#include <QPainterPath>
#include <QPainterPathStroker>
#include <QtMath>
#include <stdexcept>

namespace rebuild {
struct Document::Impl {
    KisImageSP image;
    QVector<KisPaintLayerSP> layers;
    int active = -1;
    KisSelectionSP selection;
    KisSelectionSP newSelection() const {
        return new KisSelection(new KisDefaultBounds(image), toQShared(new KisImageResolutionProxy(image)));
    }
    explicit Impl(int width, int height) {
        if (width < 1 || height < 1 || width > 8192 || height > 8192)
            throw std::invalid_argument("Invalid canvas dimensions");
        const auto *cs = KoColorSpaceRegistry::instance()->rgb8();
        if (!cs) throw std::runtime_error("Krita RGB color space unavailable");
        image = new KisImage(new KisDumbUndoStore(), width, height, cs, QStringLiteral("Drawing"));
    }
    ~Impl() { image->waitForDone(); layers.clear(); }
    bool valid(int index) const { return index >= 0 && index < layers.size(); }
    void refresh() {
        image->refreshGraphAsync();
        image->waitForDone();
    }
};

Document::Document(int width, int height) : d(std::make_unique<Impl>(width, height)) {
    if (!addLayer(QStringLiteral("Paint layer 1"))) throw std::runtime_error("Cannot create paint layer");
}
Document::~Document() = default;
QSize Document::size() const { return d->image->bounds().size(); }
QVector<Layer> Document::layers() const {
    QVector<Layer> result;
    for (const auto &node : d->layers) {
        result.append(Layer{node->name(), node->visible(), qRound(node->opacity() * 100.0 / 255),
                           node->compositeOpId(), node->alphaLocked()});
    }
    return result;
}
int Document::activeLayer() const { return d->active; }
bool Document::selectLayer(int index) {
    if (!d->valid(index)) return false;
    d->active = index;
    return true;
}
bool Document::addLayer(const QString &name) {
    if (name.trimmed().isEmpty()) return false;
    d->image->waitForDone();
    KisPaintLayerSP layer = new KisPaintLayer(d->image, name, OPACITY_OPAQUE_U8);
    bool ok = d->layers.isEmpty() ? d->image->addNode(layer, d->image->rootLayer())
        : d->image->addNode(layer, d->image->rootLayer(), d->layers.last());
    if (!ok) return false;
    d->layers.append(layer);
    d->active = d->layers.size() - 1;
    d->refresh();
    return true;
}
bool Document::removeLayer(int index) {
    if (!d->valid(index) || d->layers.size() <= 1) return false;
    d->image->waitForDone();
    if (!d->image->removeNode(d->layers[index])) return false;
    d->layers.removeAt(index);
    if (d->active > index) --d->active;
    else if (d->active == index) d->active = qMin(index, int(d->layers.size()) - 1);
    d->refresh();
    return true;
}
bool Document::moveLayer(int from, int to) {
    if (!d->valid(from) || !d->valid(to)) return false;
    if (from == to) return true;
    d->image->waitForDone();
    const auto activeNode = d->layers[d->active];
    KisNodeSP below;
    if (to > 0) below = d->layers[to > from ? to : to - 1];
    if (!d->image->moveNode(d->layers[from], d->image->rootLayer(), below)) return false;
    d->layers.move(from, to);
    d->active = int(d->layers.indexOf(activeNode));
    d->refresh();
    return true;
}
QImage Document::layerThumbnail(int index, QSize maximum) const {
    if (!d->valid(index) || maximum.width() < 1 || maximum.height() < 1
        || maximum.width() > 1024 || maximum.height() > 1024) return {};
    d->image->waitForDone();
    return d->layers[index]->paintDevice()->createThumbnail(maximum.width(), maximum.height(), Qt::KeepAspectRatio);
}
bool Document::renameLayer(int index, const QString &name) {
    if (!d->valid(index) || name.trimmed().isEmpty()) return false;
    d->image->waitForDone();
    d->layers[index]->setName(name);
    return true;
}
bool Document::setLayerVisible(int index, bool visible) {
    if (!d->valid(index)) return false;
    d->image->waitForDone();
    d->layers[index]->setVisible(visible);
    d->refresh();
    return true;
}
bool Document::setLayerOpacity(int index, int percent) {
    if (!d->valid(index) || percent < 0 || percent > 100) return false;
    d->image->waitForDone();
    d->layers[index]->setOpacity(qRound(percent * 255.0 / 100));
    d->refresh();
    return true;
}
QStringList Document::blendModes() const {
    QStringList modes;
    for (const auto &id : {COMPOSITE_OVER, COMPOSITE_MULT, COMPOSITE_SCREEN, COMPOSITE_OVERLAY, COMPOSITE_DARKEN, COMPOSITE_LIGHTEN})
        if (d->image->colorSpace()->compositeOp(id)) modes.append(id);
    return modes;
}
bool Document::setLayerBlend(int index, const QString &id) {
    if (!d->valid(index) || !blendModes().contains(id)) return false;
    d->image->waitForDone();
    d->layers[index]->setCompositeOpId(id);
    d->refresh();
    return true;
}
bool Document::setLayerAlphaLocked(int index, bool locked) {
    if (!d->valid(index)) return false;
    d->image->waitForDone();
    d->layers[index]->setAlphaLocked(locked);
    return true;
}
bool Document::hasSelection() const { return bool(d->selection); }
bool Document::selectRectangle(const QRect &rect) {
    if (!rect.isValid()) return false;
    const QRect bounded = rect.intersected(d->image->bounds());
    if (bounded.isEmpty()) return false;
    d->image->waitForDone();
    d->selection = d->newSelection();
    d->selection->pixelSelection()->select(bounded);
    d->selection->updateProjection();
    return true;
}
void Document::selectAll() { selectRectangle(d->image->bounds()); }
void Document::clearSelection() { d->selection = KisSelectionSP(); }
bool Document::invertSelection() {
    if (!d->selection) return false;
    d->image->waitForDone();
    d->selection->pixelSelection()->invert();
    d->selection->updateProjection();
    return true;
}
QRect Document::selectionBounds() const {
    return d->selection ? d->selection->selectedExactRect().intersected(d->image->bounds()) : QRect();
}
int Document::selectionCoverage(const QPoint &point) const {
    if (!d->image->bounds().contains(point)) return 0;
    return d->selection ? int(d->selection->selected(point.x(), point.y())) : 255;
}
QColor Document::sampleColor(const QPoint &point, bool merged) const {
    if (!d->image->bounds().contains(point)) return {};
    d->image->waitForDone();
    QColor color;
    const auto device = merged ? d->image->projection() : d->layers[d->active]->paintDevice();
    return device->pixel(point.x(), point.y(), &color) ? color : QColor();
}
bool Document::stroke(const QVector<QPointF> &points, const Brush &brush) {
    if (!d->valid(d->active) || points.isEmpty() || !brush.color.isValid()
        || !qIsFinite(brush.size) || brush.size < 1 || brush.size > 512
        || brush.opacity < 0 || brush.opacity > 100) return false;
    auto node = d->layers[d->active];
    if (!node->visible() || !node->isEditable(true)) return false;
    for (const auto &p : points)
        if (!qIsFinite(p.x()) || !qIsFinite(p.y()) || !QRectF(d->image->bounds()).contains(p)) return false;
    // Geometry only: rasterization, antialiasing, opacity and compositing use KisPainter.
    QPainterPath center;
    center.moveTo(points.first());
    for (const auto &p : points) center.lineTo(p);
    QPainterPathStroker stroker;
    stroker.setWidth(brush.size);
    stroker.setCapStyle(Qt::RoundCap);
    stroker.setJoinStyle(Qt::RoundJoin);
    QPainterPath area = stroker.createStroke(center);
    if (area.isEmpty()) area.addEllipse(points.first(), brush.size / 2, brush.size / 2);
    d->image->waitForDone();
    KisPainter painter(node->paintDevice(), d->selection);
    painter.setPaintColor(KoColor(brush.color, node->paintDevice()->colorSpace()));
    painter.setCompositeOpId(brush.eraser ? COMPOSITE_ERASE : COMPOSITE_OVER);
    painter.setOpacityF(brush.opacity / 100.0);
    painter.setChannelFlags(node->channelLockFlags());
    painter.setFillStyle(KisPainter::FillStyleForegroundColor);
    const QRect dirty = area.boundingRect().toAlignedRect().adjusted(-2,-2,2,2).intersected(d->image->bounds());
    if (dirty.isValid()) painter.fillPainterPath(area, dirty);
    painter.end();
    node->setDirty(dirty);
    d->image->waitForDone();
    return true;
}
QImage Document::projection() const {
    d->image->waitForDone();
    return d->image->projection()->convertToQImage(nullptr, d->image->bounds());
}
bool Document::exportPng(const QString &path) const { return projection().save(path, "PNG"); }
}
