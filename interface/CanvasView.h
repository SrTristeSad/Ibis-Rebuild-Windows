// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QWidget>
#include <QImage>
#include <QElapsedTimer>
#include <rebuild/Document.h>
#include <functional>

class CanvasView final : public QWidget {
public:
    enum class Tool { Brush, Eraser, Bucket, Picker, Select, Move, Text, Pan };
    explicit CanvasView(QWidget *parent=nullptr);
    void setDocument(rebuild::Document *document);
    void reload(const QImage &preview={});
    void setTool(Tool tool);
    void setZoom(qreal zoom);
    void fitCanvas();
    qreal zoom() const { return scale; }
    QRectF canvasRect() const;
    QPointF toDocument(QPointF position) const;

    rebuild::Brush brush;
    QString preset;
    int stabilization=0;
    int threshold=0;
    bool sampleMerged=true;
    std::function<void()> changed;
    std::function<void(QColor)> picked;
    std::function<void(QPointF)> textRequested;
    std::function<void(QString)> rejected;
    std::function<void()> zoomChanged;
protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void tabletEvent(QTabletEvent *) override;
    void wheelEvent(QWheelEvent *) override;
private:
    void begin(QPointF pos,qreal pressure,bool pan=false);
    void move(QPointF pos,qreal pressure);
    void end(QPointF pos,qreal pressure);
    QPointF bounded(QPointF pos) const;
    void addSample(QPointF pos,qreal pressure);
    rebuild::Document *doc=nullptr;
    QImage rendered;
    Tool tool=Tool::Brush, gestureTool=Tool::Brush;
    rebuild::Brush gestureBrush;
    QString gesturePreset;
    int gestureStabilization=0, layer=-1;
    bool dragging=false, panning=false, fit=true;
    qreal scale=1;
    QPointF panOffset, start, last, lastScreen;
    QVector<rebuild::StrokeSample> samples;
    QElapsedTimer clock;
};
