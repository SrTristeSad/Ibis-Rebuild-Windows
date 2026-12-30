// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QWidget>
#include <QImage>
#include <QHash>
#include <QElapsedTimer>
#include <QTransform>
#include <QTimer>
#include <rebuild/Document.h>
#include <functional>

class QPainter;

class CanvasView final : public QWidget {
public:
    enum class Tool { Brush, Eraser, Bucket, Picker, Select, Move, Text, Pan, Shape, Smudge, Blur, Special, Gradient, Clone, ComicPanel, VectorNodes, Bezier };
    static bool usesBrush(Tool tool) {return tool==Tool::Brush||tool==Tool::Eraser||tool==Tool::Smudge||tool==Tool::Blur||tool==Tool::Special||tool==Tool::Clone;}
    enum class SelectionShape { Rectangle, Ellipse, Lasso, MagicWand, SimilarColor, Polygon };
    void setSelectionShape(SelectionShape shape);
    enum class MoveMode { Free, Perspective, Mesh };
    void setMoveMode(MoveMode mode);
    void applyDeformation();
    bool keepProportions=true;
    rebuild::DrawingShape drawingShape=rebuild::DrawingShape::Line;
    bool filledShape=false;
    bool vectorShape=false;
    int panelRows=2,panelColumns=2,panelGutter=20,panelWidth=3;
    bool panelWhiteFill=false,panelSplit=false;
    bool curveClosed=false,curveFilled=false,nodeTangents=false,nodeSymmetric=true;
    int curveWidth=3;
    void applyBezier();
    void removeBezierNode();
    rebuild::GradientSettings gradient;
    bool hasTransformPreview() const { return !transformPreview.isNull(); }
    bool hasStrokePreview() const { return !strokeTiles.isEmpty(); }
    explicit CanvasView(QWidget *parent=nullptr);
    void setDocument(rebuild::Document *document);
    void reload(const QImage &preview={});
    void setTool(Tool tool);
    void setZoom(qreal zoom);
    void fitCanvas();
    qreal zoom() const { return scale; }
    QRectF canvasRect() const;
    QPointF toDocument(QPointF position) const;
    // Bounds of the selected editable object in document coordinates.
    QRectF transformBounds() const;
    QPointF rotationHandle() const;
    void cancelGesture();
    void armCloneSource();

    rebuild::Brush brush;
    QString preset;
    int stabilization=0;
    int threshold=0, bucketGap=0;
    bool sampleMerged=true;
    bool cloneSampleMerged=false;
    rebuild::SelectionOptions selectionSettings;
    int selectionTolerance=0, wandGap=0;
    bool selectionSampleMerged=true;
    std::function<void()> changed;
    std::function<void(QColor)> picked;
    std::function<void(QPointF)> textRequested;
    std::function<void()> textPlacementCancelled;
    std::function<void()> textSelectionChanged;
    std::function<void(QString)> rejected;
    std::function<void()> zoomChanged;
protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseDoubleClickEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void tabletEvent(QTabletEvent *) override;
    void wheelEvent(QWheelEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    void keyReleaseEvent(QKeyEvent *) override;
    void focusOutEvent(QFocusEvent *) override;
    void leaveEvent(QEvent *) override;
private:
    void begin(QPointF pos,qreal pressure,bool pan=false);
    void move(QPointF pos,qreal pressure);
    void end(QPointF pos,qreal pressure);
    QPointF bounded(QPointF pos) const;
    void addSample(QPointF pos,qreal pressure);
    bool chooseCloneSource(QPointF pos,Qt::KeyboardModifiers modifiers);
    bool cloneSourceArmed=false;
    void updateStrokePreview();
    enum class Transform { None, Translate, Scale, ScaleX, ScaleY, Rotate };
    void addPolygonPoint(QPointF screen);
    void finishPolygon();
    Transform hitTransform(QPointF screen) const;
    QTransform pendingTransform() const;
    void drawTransform(QPainter &painter);
    rebuild::SelectionDeformation deformationMode() const;
    QVector<QPointF> deformationPoints() const;
    int hitDeformationPoint(QPointF screen) const;
    void drawDeformation(QPainter &painter);
    void updateDeformationPreview();
    void updateCursor(QPointF pos);
    rebuild::Document *doc=nullptr;
    QImage rendered, transformPreview;
    QHash<QPoint,rebuild::StrokePreviewTile> strokeTiles;
    qreal xTilt=0,yTilt=0,stylusRotation=0,tangentialPressure=0;
    QTimer strokeTimer;
    int strokeSampleCount=0;
    rebuild::StrokeSample lastStrokeSample;
    QPainterPath selectionOutline;
    QTimer previewTimer;
    SelectionShape selectionShape=SelectionShape::Rectangle, gestureShape=SelectionShape::Rectangle;
    QVector<QPointF> lasso, polygonPoints;
    rebuild::SelectionOptions polygonSettings;
    int polygonLayer=-1;
    rebuild::SelectionOptions gestureSelectionSettings;
    int gestureSelectionTolerance=0, gestureWandGap=0;
    bool gestureSelectionSampleMerged=true;
    Tool tool=Tool::Brush, gestureTool=Tool::Brush;
    rebuild::Brush gestureBrush;
    rebuild::GradientSettings gestureGradient;
    QVector<rebuild::GeometrySettings> gestureGeometry() const;
    int gestureObject=-1,geometryVertex=-1,geometryHandle=-1;
    QVector<rebuild::CurveNode> curveDraft;
    int curveLayer=-1;
    rebuild::GeometrySettings draftCurve() const;
    QPointF geometryVertexOrigin;
    std::optional<rebuild::GeometrySettings> pendingGeometry() const;
    QString gesturePreset;
    int gestureStabilization=0, layer=-1;
    bool dragging=false, panning=false, fit=true, spacePan=false;
    Transform transform=Transform::None;
    MoveMode moveMode=MoveMode::Free;
    QVector<QPointF> deformationTargets;
    QRectF deformationSource;
    int deformationLayer=-1, deformationHandle=-1;
    QPointF deformationAnchor;
    QRectF frame;
    QPointF delta;
    qreal factorX=1, factorY=1, angle=0, minFactor=0.05, maxFactor=4;
    bool gestureKeepProportions=true;
    qreal scale=1;
    QPointF panOffset, start, last, lastScreen, hover;
    bool hoverValid=false;
    QElapsedTimer clock;
};
