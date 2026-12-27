// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QColor>
#include <QImage>
#include <QPointF>
#include <QRect>
#include <QString>
#include <QStringList>
#include <QVector>
#include <memory>

namespace rebuild {
struct Layer {
    QString name;
    bool visible;
    int opacity;
    QString blend;
    bool alphaLocked;
    bool alphaInherited; // Native clipping to the composite alpha of lower layers.
};
struct Brush {
    QColor color = Qt::black;
    qreal size = 12;
    int opacity = 100;
    bool eraser = false;
};

// GUI-independent API. All operations run on the owning application thread.
// Native types and implementation details remain private to the adapter.
class Document final {
public:
    Document(int width, int height);
    ~Document();
    Document(const Document &) = delete;
    Document &operator=(const Document &) = delete;

    QSize size() const;
    QVector<Layer> layers() const; // bottom to top
    int activeLayer() const;
    bool selectLayer(int index);
    bool addLayer(const QString &name);
    bool removeLayer(int index); // Keep at least one paint layer.
    bool moveLayer(int from, int to); // Final index, bottom to top.
    QImage layerThumbnail(int index, QSize maximum = QSize(64, 64)) const;
    bool renameLayer(int index, const QString &name);
    bool setLayerVisible(int index, bool visible);
    bool setLayerOpacity(int index, int percent);
    bool setLayerBlend(int index, const QString &id);
    bool setLayerAlphaLocked(int index, bool locked);
    bool setLayerClipping(int index, bool enabled);
    QStringList blendModes() const;
    // No selection means unrestricted painting; an empty mask means no pixels.
    bool hasSelection() const;
    bool selectRectangle(const QRect &rect);
    void selectAll();
    void clearSelection();
    bool invertSelection();
    QRect selectionBounds() const;
    int selectionCoverage(const QPoint &point) const; // 0-255, outside canvas = 0.
    QColor sampleColor(const QPoint &point, bool merged = true) const;
    // Solid fill respects the current selection; bucket fills a contiguous region.
    bool fill(const QColor &color, int opacity = 100);
    bool floodFill(const QPoint &seed, const QColor &color, int threshold = 0,
                   bool sampleMerged = false, int opacity = 100);
    // Transform selected pixels and their mask around the selection center.
    // Positive rotation is clockwise in canvas coordinates.
    bool transformSelection(QPointF translation, qreal scaleX = 1, qreal scaleY = 1,
                            qreal clockwiseDegrees = 0);
    bool stroke(const QVector<QPointF> &points, const Brush &brush);
    QImage projection() const;
    bool exportPng(const QString &path) const;
private:
    struct Impl;
    std::unique_ptr<Impl> d;
};
}
