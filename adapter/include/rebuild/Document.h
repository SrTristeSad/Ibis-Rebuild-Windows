// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QColor>
#include <QImage>
#include <QPointF>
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
    bool renameLayer(int index, const QString &name);
    bool setLayerVisible(int index, bool visible);
    bool setLayerOpacity(int index, int percent);
    bool setLayerBlend(int index, const QString &id);
    bool setLayerAlphaLocked(int index, bool locked);
    QStringList blendModes() const;
    bool stroke(const QVector<QPointF> &points, const Brush &brush);
    QImage projection() const;
    bool exportPng(const QString &path) const;
private:
    struct Impl;
    std::unique_ptr<Impl> d;
};
}
