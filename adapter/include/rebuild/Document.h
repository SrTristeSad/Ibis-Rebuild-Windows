// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QColor>
#include <QImage>
#include <QLineF>
#include <QMap>
#include <QPointF>
#include <QPainterPath>
#include <QRect>
#include <QString>
#include <QStringList>
#include <QVector>
#include <QTransform>
#include <variant>
#include <memory>
#include <optional>

namespace rebuild {
struct StrokeSymmetry;
struct Layer {
    QString name;
    bool visible;
    int opacity;
    QString blend;
    bool alphaLocked;
    bool alphaInherited; // Native clipping to the composite alpha of lower layers.
    bool text = false; // Editable text, not a paintable raster layer.
};
enum class TextAlignment { Left, Center, Right };
enum class TextWritingMode { Horizontal, VerticalRightToLeft, VerticalLeftToRight };
// Explicit overrides on disjoint ranges of UTF-16 source text. Zero weight,
// -1 italic and an invalid color inherit the object's base style.
struct TextSpan {
    int start=0, length=0;
    int weight=0, italic=-1;
    QColor color;
    QString fontFamily;
    int fontSize=0; // pixels, 0 inherits
    int outlineWidth=-1; // -1 inherits, 0 explicitly disables
    QColor outlineColor;
    bool extended()const{
        return !fontFamily.isEmpty()||fontSize||outlineWidth>=0||outlineColor.isValid();
    }
    bool hasStyle()const{return weight||italic>=0||color.isValid()||extended();}
    bool validStyle()const{
        return hasStyle()&&(!weight||(weight>=100&&weight<=900))&&italic>=-1&&italic<=1&&
            fontSize>=0&&fontSize<=512&&outlineWidth>=-1&&outlineWidth<=64&&
            fontFamily.size()<=256&&(fontFamily.isEmpty()||!fontFamily.trimmed().isEmpty())&&
            !fontFamily.contains(QChar::Null)&&!fontFamily.contains('\n')&&!fontFamily.contains('\r');
    }
    bool sameStyle(const TextSpan &other)const{
        return weight==other.weight&&italic==other.italic&&color==other.color&&
            fontFamily==other.fontFamily&&fontSize==other.fontSize&&
            outlineWidth==other.outlineWidth&&outlineColor==other.outlineColor;
    }
    bool operator==(const TextSpan &other)const{
        return start==other.start&&length==other.length&&sameStyle(other);
    }
};
// Selection options belong to each operation, not global document state.
enum class SelectionCombine { Replace, Add, Subtract, Intersect };
enum class RegionPaintMode { Fill, Erase, Behind };
// Destination control points are ordered left-to-right, top-to-bottom.
enum class LiquifyMode { Drag, Shrink, Expand, Smooth, Restore };
struct LiquifyGrid;
using LiquifyState=std::shared_ptr<const LiquifyGrid>;
enum class SelectionDeformation { Perspective, BezierMesh };
struct SelectionOptions {
    SelectionCombine combine = SelectionCombine::Replace;
    bool antialias = true;
    int featherPixels = 0; // 0 = disabled; 1–64 = native Gaussian feather.
};
// Editable text object. Size and outline are in canvas pixels;
// position anchors the first baseline, rotation is clockwise.
struct TextSettings {
    QString content;
    QString fontFamily = QStringLiteral("sans-serif");
    qreal fontSize = 24;
    QColor color = Qt::black;
    QColor outlineColor = Qt::black;
    qreal outlineWidth = 0;
    int fontWeight = 400;
    bool italic = false;
    TextAlignment alignment = TextAlignment::Left;
    qreal letterSpacing = 0;
    qreal lineSpacing = 1.2;
    QPointF position = QPointF(16,40);
    qreal rotation = 0;
    qreal scaleX = 1;
    qreal scaleY = 1;
    // Local affine components; keep editable text through canvas-axis stretches.
    qreal shearX = 0;
    bool mirrorX = false;
    bool mirrorY = false;
    // Optional native rectangle behind the glyphs. Margins are local pixels;
    // they transform with the text and do not affect line spacing.
    QColor backgroundColor = Qt::transparent;
    qreal marginX = 0;
    qreal marginY = 0;
    TextWritingMode writingMode = TextWritingMode::Horizontal;
    QVector<TextSpan> spans;
    bool validTypography() const;
};
struct Brush {
    QColor color = Qt::black;
    qreal size = 12;
    int opacity = 100;
    bool eraser = false;
};

enum class DrawingShape { Line, Rectangle, Ellipse, Triangle, Diamond, Star, RoundedRectangle, Polygon, Bezier };
// Vector paths share a native layer with editable text. Original endpoints and
// an affine matrix are retained; the pixel projection is only a cache.
struct CurveNode {
    QPointF anchor, incoming, outgoing; // Absolute local coordinates.
};
struct GeometrySettings {
    DrawingShape shape=DrawingShape::Rectangle;
    QPointF start,end;
    QColor fill=Qt::transparent, stroke=Qt::black;
    qreal strokeWidth=2;
    QTransform transform;
    QVector<QPointF> vertices; // Local vertices for custom polygons.
    QVector<CurveNode> curveNodes;
    bool curveClosed=false;
    // Paint projection metadata. -1 inherits the nib, 0 tapers, 1 rounds.
    bool flatNib=false;
    int startCap=-1,endCap=-1;
};
using VectorObjectSettings=std::variant<TextSettings,GeometrySettings>;
enum class GradientShape { Linear, Radial, Square, Conical, Bilinear };
enum class GradientRepeat { None, Repeat, Reflect };
struct GradientSettings {
    QColor first=Qt::black, last=Qt::transparent;
    GradientShape shape=GradientShape::Linear;
    GradientRepeat repeat=GradientRepeat::None;
    int opacity=100;
    bool reverse=false;
};

struct StrokeSample {
    QPointF position;
    qreal pressure = 1;
    qreal timeMs = 0;
    qreal xTilt = 0, yTilt = 0, rotation = 0, tangentialPressure = 0;
};
struct NativeBrushPreset {
    QString id;
    QString name;
    QString engine;
    QImage thumbnail;
    bool favorite;
    bool eraserCompatible=true;
    bool secondaryMask=false;
};
struct BrushPresetOptions {
    bool tipAvailable=false, automaticTip=false, pixelDynamics=false;
    qreal flow=1, angle=0, spacing=0.25, autoSpacingCoeff=1;
    bool autoSpacing=false;
    int shape=0; // 0 circle, 1 rectangle
    qreal ratio=1, hardness=1, density=1;
    bool sizeDynamics=true, opacityDynamics=true;
    // Empty retains the original native sensor configuration. Non-empty
    // replaces it with a single pressure sensor using normalized control points.
    QVector<QPointF> sizePressureCurve, opacityPressureCurve;
    QString pngTipId; // Native resource MD5; empty keeps original tip.
    bool secondaryMaskAvailable=false, secondaryMaskEnabled=false;
    bool textureEnabled=false;
    QString textureId;
    qreal textureScale=1;
};
struct BrushTexture { QString id,name; QImage thumbnail; };
struct BrushTip { QString id,name; QImage thumbnail; };
struct StrokePreviewTile { QRect region; QImage pixels; };


// Coordinates are in document pixels. Perspective points may be outside
// the canvas. Visibility controls overlays, not snapping.
enum class GuideType { None, Straight, Infinite, Parallel, Perspective };
struct GuideSettings {
    GuideType type = GuideType::None;
    QVector<QPointF> handles;
    bool visible = true;
    bool snap = true;
};
struct SymmetrySettings {
    QPointF center;
    bool mirrorX = false; // Reflect across the vertical axis.
    bool mirrorY = false; // Reflect across the horizontal axis.
    bool visible = true;
};

enum class ImageFormat { Png, Jpeg, WebP, Psd };
struct ImageImportOptions {
    bool mergedPsd = false; // Explicitly import the flattened PSD composite.
};
struct ImageExportOptions {
    ImageFormat format = ImageFormat::Png;
    int quality = 90; // JPEG and lossy WebP, 0–100.
    bool losslessWebP = true;
    QColor jpegBackground = Qt::white;
};

struct HistoryEntry {
    QString label;
    bool applied; // False for entries available for redo.
};

struct FilterParameter {
    QString key;
    double minimum;
    double maximum;
    double defaultValue;
    bool integer;
};
struct FilterInfo {
    QString id;
    QString name;
    QVector<FilterParameter> parameters;
};
struct FilterRequest {
    QString id;
    int intensity = 100;
    QMap<QString, double> parameters;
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
    // Document-local native undo stack; index 0 is the retained baseline.
    bool canUndo() const;
    bool canRedo() const;
    bool undo();
    bool redo();
    QVector<HistoryEntry> history() const;
    int historyIndex() const;
    int historyLimit() const;
    bool goToHistory(int index);
    void clearHistory(); // Keeps the current document as the new baseline.
    QVector<Layer> layers() const; // bottom to top
    int activeLayer() const;
    bool selectLayer(int index);
    bool addLayer(const QString &name);
    bool duplicateLayer(int index);
    bool clearLayerPixels(int index); // Honors selection; rejects vector or alpha-locked layers.
    // Native vector text with a raster projection for the independent layer
    // stack. All edits regenerate the projection from the editable source.
    QStringList fontFamilies() const;
    // Vector layers contain independently editable objects; their projection
    // is a cache, never the source of text geometry or properties.
    bool addVectorLayer(const QString &name);
    // Atomic import from a center-anchored editor. Text positions are visual
    // centers on input and remain SVG baseline origins in the stored objects.
    bool replaceCenteredObjects(int layer,const QVector<VectorObjectSettings> &objects);
    // Legacy-named accessors address all objects in their stacking order.
    // textObject returns null for a path; geometryObject returns null for text.
    int textObjectCount(int layer) const;
    int selectedTextObject(int layer) const;
    int textObjectAt(int layer, QPointF position, qreal tolerance=0) const;
    bool selectTextObject(int layer, int object);
    // Final stacking index (bottom to top); preserves the selected object.
    // One undoable transaction for either text or a vector path.
    bool moveVectorObject(int layer, int from, int to);
    std::optional<TextSettings> textObject(int layer, int object) const;
    bool addTextObject(int layer, const TextSettings &text);
    std::optional<GeometrySettings> geometryObject(int layer,int object) const;
    bool setGeometryObject(int layer,int object,const GeometrySettings &geometry);
    // Insert one or several paths atomically; create a vector layer when the
    // active layer is raster. Existing vector objects are not replaced.
    bool addGeometryObjects(int layer,const QVector<GeometrySettings> &objects,const QString &name);
    static QPainterPath geometryPath(DrawingShape shape,QPointF start,QPointF end);
    static QPainterPath geometryPath(const GeometrySettings &geometry);
    static QVector<QPointF> geometryVertices(const GeometrySettings &geometry);
    static std::optional<GeometrySettings> moveGeometryVertex(const GeometrySettings &geometry,int vertex,QPointF documentPosition);
    static std::optional<GeometrySettings> moveGeometryTangent(const GeometrySettings &geometry,int node,
        bool outgoing,QPointF documentPosition,bool symmetric);
    static bool geometryClosed(const GeometrySettings &geometry);
    static QVector<GeometrySettings> splitGeometry(const GeometrySettings &geometry,QPointF start,QPointF end,qreal gap);
    bool splitGeometryObject(int layer,int object,QPointF start,QPointF end,qreal gap);
    QImage previewGeometryObject(int layer,int object,const GeometrySettings &geometry) const;
    bool selectGeometryInterior(int layer,int object,const SelectionOptions &options={});
    static QVector<GeometrySettings> comicPanels(QRectF area,int rows,int columns,qreal gutter,
                                                 const QColor &fill,const QColor &stroke,qreal width);
    QImage previewTextObject(int layer,int object,const TextSettings &text) const;
    bool removeTextObject(int layer, int object);
    bool addTextLayer(const QString &name, const TextSettings &text);
    bool isTextLayer(int index) const;
    std::optional<TextSettings> textLayer(int index) const;
    QRectF textBounds(int index) const;
    bool setTextLayer(int index, const TextSettings &text);
    // Apply canvas-axis scaling/rotation about the text bounds center.
    // Negative scales reflect horizontally/vertically; no rasterization.
    bool transformTextLayer(int index, QPointF translation, qreal scaleX=1,
                            qreal scaleY=1, qreal clockwiseDegrees=0);
    QImage previewTextTransform(int index, QPointF translation, qreal scaleX=1,
                                qreal scaleY=1, qreal clockwiseDegrees=0) const;
    bool rasterizeTextLayer(int index); // Explicit conversion; loses editability.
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
    // Replace with canvas-sized, 8-bit alpha coverage (0–255). A null image
    // deselects; a non-null all-zero mask remains active. Undoable, no resampling.
    bool setSelectionMask(const QImage &coverage);
    QImage selectionMask() const; // Canvas-sized Alpha8; null if deselected.
    // Subtract/intersect require an existing mask. Adding without one starts a new mask.
    bool selectRectangle(const QRect &rect, const SelectionOptions &options = {});
    bool selectEllipse(const QRectF &rect, const SelectionOptions &options = {});
    bool selectPolygon(const QVector<QPointF> &points, const SelectionOptions &options = {});
    // Contiguous (magic wand) or all similar colors, using native color-difference policies.
    // Native gap radius in reference pixels, 0 disables closing (maximum 32).
    bool selectContiguous(const QPoint &seed, int tolerance, bool sampleMerged,
                          const SelectionOptions &options = {}, int closeGapPixels = 0);
    bool selectSimilarColor(const QPoint &seed, int tolerance, bool sampleMerged,
                            const SelectionOptions &options = {});
    // Smooth the existing mask in place as a separate, undoable operation.
    bool featherSelection(int radius);
    QPainterPath selectionOutline() const;
    void selectAll();
    void clearSelection();
    bool invertSelection();
    QRect selectionBounds() const;
    int selectionCoverage(const QPoint &point) const; // 0-255, outside canvas = 0.
    QColor sampleColor(const QPoint &point, bool merged = true) const;
    // Solid fill respects the current selection; bucket fills a contiguous region.
    bool fill(const QColor &color, int opacity = 100);
    // Native compositing through the active selection. Behind preserves existing
    // linework; alpha-locked layers reject erase/behind.
    bool paintRegion(const QColor &color,int opacity,RegionPaintMode mode);
    bool floodFill(const QPoint &seed, const QColor &color, int threshold = 0,
                   bool sampleMerged = false, int opacity = 100, int closeGapPixels = 0);
    // Transform selected pixels and their mask around the selection center.
    // Positive rotation is clockwise; negative scales reflect across the center.
    bool transformSelection(QPointF translation, qreal scaleX = 1, qreal scaleY = 1,
                            qreal clockwiseDegrees = 0);
    // Native merged preview, without changing layer pixels, mask or history.
    QImage previewSelectionTransform(QPointF translation, qreal scaleX = 1, qreal scaleY = 1,
                                     qreal clockwiseDegrees = 0);
    // If no explicit selection exists, transform the visible canvas pixels
    // of the active paint layer as one object, without creating a selection.
    QRect activePixelBounds() const;
    bool transformActivePixels(QPointF translation,qreal scaleX=1,qreal scaleY=1,qreal clockwiseDegrees=0);
    QImage previewActivePixels(QPointF translation,qreal scaleX=1,qreal scaleY=1,qreal clockwiseDegrees=0);
    // Four perspective corners or nine native Bézier mesh nodes (3×3).
    static QVector<QPointF> deformationPoints(const QRectF &bounds, SelectionDeformation mode);
    // Paint uses 2–12 divisions per axis. Nodes are row-major, including both ends.
    bool deformMesh(const QVector<QPointF> &targets,QSize nodes);
    bool transformRasterSelection(QPointF translation,qreal scale,qreal degrees,bool smooth);
    bool deformSelection(SelectionDeformation mode, const QVector<QPointF> &targets);
    QImage previewSelectionDeformation(SelectionDeformation mode, const QVector<QPointF> &targets);
    // Load installed brush resources into the independent application's
    // native resource catalog; no UI or Krita window is required.
    bool initializeBrushPresets();
    QVector<NativeBrushPreset> brushPresets(bool favoritesOnly = false) const;
    QString brushPresetEngine(const QString &id) const;
    // Capture a source on the selected layer, or on the merged projection.
    // Layer identity is retained across layer selection and reordering.
    bool setCloneSource(QPointF point,bool merged=false);
    std::optional<QPointF> cloneSource() const;
    int cloneSourceLayer() const; // -1 for merged or unavailable
    bool cloneSourceMerged() const;
    bool setBrushFavorite(const QString &id, bool favorite);
    QVector<NativeBrushPreset> recentBrushPresets() const;
    bool rememberBrushPreset(const QString &id);
    std::optional<BrushPresetOptions> brushPresetOptions(const QString &id) const;
    QVector<BrushTexture> brushTextures() const;
    QVector<BrushTip> brushTips() const;
    QString importBrushTip(const QString &pngPath, bool alphaOnly=false);
    // Native cubic interpolation for displaying exactly the curve used in dabs.
    static QVector<qreal> pressureCurveSamples(const QVector<QPointF> &points);
    QString createBrushVariant(const QString &id,const QString &name,const BrushPresetOptions &options);
    QImage previewBrushVariant(const QString &id,const BrushPresetOptions &options,const Brush &brush) const;
    QString importBrushPreset(const QString &path);
    bool exportBrushPreset(const QString &id,const QString &path) const;
    // One isolated native painting session, with incremental preset dabs.
    // Empty id selects the basic round brush. A preview can return just its
    // affected composite rectangle; the original document stays unchanged.
    bool beginStroke(const QString &id, const Brush &brush, int stabilization = 0);
    bool appendStrokeSample(const StrokeSample &sample);
    QImage previewStroke(QRect *affected = nullptr);
    // Changed 256px composite tiles since the last tiled preview.
    QVector<StrokePreviewTile> previewStrokeTiles();
    bool finishStroke();
    void cancelStroke();
    static QVector<StrokeSample> stabilizeStroke(const QVector<StrokeSample> &samples,
                                                 int strength);
    bool strokePreset(const QString &id, const QVector<StrokeSample> &samples,
                      const Brush &brush, int stabilization = 0);
    // Document-local drawing aids, independent of the eventual interface.
    // Invalid configurations are rejected without changing the current state.
    bool setGuide(const GuideSettings &guide);
    GuideSettings guide() const;
    bool setSymmetry(const SymmetrySettings &symmetry);
    SymmetrySettings symmetry() const;
    QVector<QLineF> guideLines() const; // Clipped overlay geometry, never painted.
    QVector<QLineF> symmetryAxes() const;
    QVector<QPointF> snapStroke(const QVector<QPointF> &points) const;
    // Apply the accumulated deformation to an unmodified source layer.
    bool liquify(const QVector<QPointF> &points,LiquifyMode mode,double diameter,
                 double amount,LiquifyState &state);
    bool smudgeSymmetric(const QVector<QPointF> &points,const Brush &brush,const StrokeSymmetry &guide);
    bool smudge(const QVector<QPointF> &points,const Brush &brush);
    bool stroke(const QVector<QPointF> &points, const Brush &brush);
    bool drawShape(DrawingShape shape,QPointF start,QPointF end,const Brush &brush,bool filled=false);
    bool paintGradient(QPointF start,QPointF end,const GradientSettings &settings);
    QImage previewGradient(QPointF start,QPointF end,const GradientSettings &settings) const;
    // Native masked pixel copy; placement is the original bounds' top-left.
    // Pasting creates a separate raster layer; vector source is not flattened.
    QImage copyPixels(bool merged=false,QPoint *placement=nullptr) const;
    bool pastePixels(const QImage &pixels,QPoint placement,const QString &name);
    // Composite a raster into the existing active layer, without creating a
    // new layer or changing its metadata. Honors selection and alpha lock.
    // Replace, including transparent pixels, through the native selection and channel locks.
    bool replaceFilteredPixels(const QImage &pixels);
    bool compositePixels(const QImage &pixels,QPoint placement={},int opacity=100);
    // Synchronous native filter execution. Preview returns the merged image
    // without mutating the document. Null image/false means invalid request.
    QVector<FilterInfo> filters() const;
    QImage previewFilter(const FilterRequest &request) const;
    bool applyFilter(const FilterRequest &request);
    QImage projection() const;
    bool exportPng(const QString &path) const;
    static std::unique_ptr<Document> openImage(const QString &path,
        const ImageImportOptions &options = {}, QString *error = nullptr,
        QStringList *warnings = nullptr);
    bool importImageLayer(const QString &path, QPoint position = {},
        QString *error = nullptr, QStringList *warnings = nullptr);
    bool exportImage(const QString &path, const ImageExportOptions &options,
        QString *error = nullptr, QStringList *warnings = nullptr) const;
    // Versioned, independent project format; atomic replacement on save.
    // Opening constructs a new document; failure never alters an existing one.
    bool saveProject(const QString &path, QString *error = nullptr) const;
    static std::unique_ptr<Document> openProject(const QString &path, QString *error = nullptr);
    // Explicit recovery snapshots use a sidecar instead of overwriting the
    // main file. The interface can schedule these calls later.
    static QString recoveryPath(const QString &projectPath);
    bool saveRecovery(const QString &projectPath, QString *error = nullptr) const;
    static std::unique_ptr<Document> openRecovery(const QString &projectPath, QString *error = nullptr);
    static bool hasRecovery(const QString &projectPath);
    static bool discardRecovery(const QString &projectPath, QString *error = nullptr);
private:
    bool transferPixels(const QImage &pixels,QPoint placement,int opacity,bool replace);
    bool selectPath(const QPainterPath &path, const QString &label, const SelectionOptions &options);
    bool selectColorInternal(const QPoint &seed, int tolerance, bool sampleMerged,
                             const SelectionOptions &options, bool contiguous, int closeGapPixels);
    std::optional<TextSettings> transformedTextSettings(int index, QPointF translation,
        qreal scaleX, qreal scaleY, qreal clockwiseDegrees) const;
    bool transformSelectionInternal(QPointF translation, qreal scaleX, qreal scaleY,
                                    qreal clockwiseDegrees, QImage *preview,bool implicitWholeLayer=false,bool smooth=false);
    QImage previewVectorObject(int index,int object,const VectorObjectSettings &settings) const;
    bool deformSelectionInternal(SelectionDeformation mode, const QVector<QPointF> &targets,
                                 QImage *preview,QSize nodes=QSize(3,3));
    bool renderPendingStroke(bool final);
    struct SelectionMapping;
    bool transformActivePixelsInternal(QPointF translation,qreal scaleX,qreal scaleY,qreal clockwiseDegrees,QImage *preview);
    bool applySelectionMapping(const SelectionMapping &mapping, QImage *preview);
    struct Impl;
    std::unique_ptr<Impl> d;
};
}
