// SPDX-License-Identifier: GPL-3.0-only
#include <rebuild/RasterResolution.h>
#include <rebuild/Document.h>
#include <rebuild/StrokeSymmetry.h>
#include <rebuild/VectorTools.h>
#include "ProjectFormat.h"
#include "ImageFormat.h"
#include <QSaveFile>
#include <QBuffer>
#include <QImageReader>
#include <kis_cubic_curve.h>
#include <QDomDocument>
#include <QRegion>
#include <QUuid>
#include <QFile>
#include <QFileInfo>
#include <KoColor.h>
#include <KoColorSpace.h>
#include <KoColorSpaceRegistry.h>
#include <KoCompositeOpRegistry.h>
#include <KoCompositeOp.h>
#include <kis_image.h>
#include <kis_group_layer.h>
#include <kis_paint_layer.h>
#include <kis_paint_device.h>
#include <kis_painter.h>
#include <kis_fill_painter.h>
#include <kis_gradient_painter.h>
#include <kis_transform_worker.h>
#include <kis_liquify_transform_worker.h>
#include <kis_perspectivetransform_worker.h>
#include <KisBezierTransformMesh.h>
#include <kis_filter_strategy.h>
#include <filter/kis_filter.h>
#include <filter/kis_filter_registry.h>
#include <filter/kis_filter_configuration.h>
#include <KisGlobalResourcesInterface.h>
#include <QBitArray>
#include <QTransform>
#include <kis_undo_stores.h>
#include <kis_transaction.h>
#include <kundo2stack.h>
#include <functional>
#include <kis_selection.h>
#include <kis_pixel_selection.h>
#include <kis_selection_filters.h>
#include <kis_default_bounds.h>
#include <KisImageResolutionProxy.h>
#include <kis_pointer_utils.h>
#include <QPainterPath>
#include <QPolygonF>
#include <QPainterPathStroker>
#include <QtMath>
#include <stdexcept>
#include <cmath>
#include <algorithm>
#include <limits>
#include <QVariant>
#include <QDir>
#include <QSettings>
#include <QCoreApplication>
#include <QSet>
#include <QPainter>
#include <QXmlStreamWriter>
#include <QSharedPointer>
#include <QScopedValueRollback>
#include <KoSvgTextShape.h>
#include <KoSvgTextShapeMarkupConverter.h>
#include <KoShapeManager.h>
#include <KoPathShape.h>
#include <KoShapeStroke.h>
#include <KoColorBackground.h>
#include <KoFontRegistry.h>
#include <KoResourcePaths.h>
#include <KisResourceLoaderRegistry.h>
#include <KisResourceLoader.h>
#include "KisMaskingBrushRenderer.h"
#include "KisMaskingBrushCompositeOpFactory.h"
#include <KisResourceCacheDb.h>
#include <KisResourceLocator.h>
#include <KisResourceModel.h>
#include <kis_gbr_brush.h>
#include <kis_imagepipe_brush.h>
#include <kis_png_brush.h>
#include <kis_svg_brush.h>
#include <KoPattern.h>
#include <KoSegmentGradient.h>
#include <KoStopGradient.h>
#include <brushengine/kis_paintop_preset.h>
#include <brushengine/kis_paintop_registry.h>
#include <brushengine/kis_paintop_settings.h>
#include <brushengine/kis_paintop.h>
#include <brushengine/kis_paint_information.h>
#include <brushengine/kis_stroke_random_source.h>
#include <kis_distance_information.h>
#include <KisFakeRunnableStrokeJobsExecutor.h>
#include <KisRunnableStrokeJobData.h>

namespace rebuild {
bool TextSettings::validTypography() const {
    if(int(writingMode)<0||int(writingMode)>int(TextWritingMode::VerticalLeftToRight)
       ||spans.size()>4096||(!spans.isEmpty()&&content.contains('\r')))return false;
    const auto splitsSurrogate=[&](int i){
        return i>0&&i<content.size()&&content.at(i-1).isHighSurrogate()&&content.at(i).isLowSurrogate();
    };
    int end=0;
    for(const auto &span:spans){
        if(span.start<end||span.start>content.size()||span.length<=0||span.length>content.size()-span.start||
           !span.validStyle()||
           splitsSurrogate(span.start)||splitsSurrogate(span.start+span.length))return false;
        end=span.start+span.length;
    }
    return true;
}
namespace {
bool validLayerName(const QString &name) {
    return !name.trimmed().isEmpty() && name.size() <= project::MaxLayerName;
}
bool finitePoint(const QPointF &p) {
    return qIsFinite(p.x()) && qIsFinite(p.y());
}
qreal dot(const QPointF &a, const QPointF &b) {
    return QPointF::dotProduct(a,b);
}
bool distinct(const QPointF &a, const QPointF &b) {
    return QLineF(a,b).length() > 1e-6;
}
// Clip the parametric line p+t*d to canvas bounds, optionally to a segment.
bool clipLine(const QPointF &p, const QPointF &d, const QRectF &bounds,
              bool segment, qreal &lo, qreal &hi) {
    lo = segment ? 0 : -std::numeric_limits<qreal>::infinity();
    hi = segment ? 1 : std::numeric_limits<qreal>::infinity();
    const auto clipAxis = [&](qreal start, qreal delta, qreal minimum, qreal maximum) {
        if (qAbs(delta) < 1e-9) return start >= minimum && start <= maximum;
        qreal a = (minimum-start)/delta, b = (maximum-start)/delta;
        if (a>b) std::swap(a,b);
        lo = qMax(lo,a);
        hi = qMin(hi,b);
        return lo <= hi;
    };
    return clipAxis(p.x(),d.x(),bounds.left(),bounds.right())
        && clipAxis(p.y(),d.y(),bounds.top(),bounds.bottom())
        && qIsFinite(lo) && qIsFinite(hi);
}
// Native SVG text is owned by the adapter; the associated paint layer is
// only its projection cache, so it participates in ordinary compositing
// without loading the Krita window or vector-layer UI.
struct TextEntry {
    VectorObjectSettings settings;
    QSharedPointer<KoShape> shape;
    QSharedPointer<KoShape> background;
    QRectF bounds;
};
struct VectorEntry {
    QVector<TextEntry> objects;
    int selected=-1;
};
struct PreparedText {
    TextEntry entry;
    QImage pixels;
    QRect area;
};
bool validText(const TextSettings &t) {
    if (t.content.size()>4096 || t.fontFamily.trimmed().isEmpty() ||
        t.fontFamily.size()>256 || !finitePoint(t.position) ||
        qAbs(t.position.x())>65536 || qAbs(t.position.y())>65536 ||
        !t.color.isValid() || !t.outlineColor.isValid() || !t.backgroundColor.isValid() ||
        t.fontWeight<100 || t.fontWeight>900 || !t.validTypography()) return false;
    const auto within=[](qreal v,qreal lo,qreal hi) {
        return qIsFinite(v) && v>=lo && v<=hi;
    };
    if (!within(t.fontSize,1,512) || !within(t.outlineWidth,0,64) ||
        !within(t.letterSpacing,-128,128) || !within(t.lineSpacing,0.5,4) ||
        !within(t.scaleX,0.05,8) || !within(t.scaleY,0.05,8) ||
        !within(t.shearX,-16,16) || !within(t.rotation,-36000,36000) ||
        !within(t.marginX,0,512) || !within(t.marginY,0,512)) return false;
    switch (t.alignment) {
    case TextAlignment::Left: case TextAlignment::Center: case TextAlignment::Right: break;
    default: return false;
    }
    for (const QChar c:t.content)
        if (c.unicode()<32 && c!='\n' && c!='\r' && c!='\t') return false;
    return true;
}
QTransform textMatrix(const TextSettings &t) {
    QTransform transform;
    transform.translate(t.position.x(),t.position.y());
    transform.rotate(t.rotation);
    transform.scale(t.mirrorX?-t.scaleX:t.scaleX,t.mirrorY?-t.scaleY:t.scaleY);
    transform.shear(t.shearX,0);
    return transform;
}
bool validTransform(QPointF translation, qreal sx, qreal sy, qreal degrees, qreal minimum=0.05, qreal maximum=4) {
    return finitePoint(translation) && qIsFinite(sx) && qIsFinite(sy) && qIsFinite(degrees)
        && qAbs(sx)>=minimum && qAbs(sx)<=maximum && qAbs(sy)>=minimum && qAbs(sy)<=maximum
        && qAbs(translation.x())<=RasterResolution::MaxSide && qAbs(translation.y())<=RasterResolution::MaxSide;
}
QTransform canvasMatrix(QPointF pivot,QPointF translation,qreal sx,qreal sy,qreal degrees) {
    QTransform t;
    t.translate(pivot.x()+translation.x(),pivot.y()+translation.y());
    t.rotate(std::fmod(degrees,360.0));
    t.scale(sx,sy);
    t.translate(-pivot.x(),-pivot.y());
    return t;
}
qreal maximumOutline(const TextSettings &t){
    qreal width=t.outlineWidth;
    for(const auto &s:t.spans)width=qMax(width,qreal(s.outlineWidth));
    return width;
}
std::optional<PreparedText> prepareText(const TextSettings &t, const QRect &canvas) {
    if (!validText(t)) return std::nullopt;
    QString svg;
    QXmlStreamWriter xml(&svg);
    const auto number=[](qreal v){ return QString::number(v,'g',15); };
    xml.writeStartElement("text");
    xml.writeAttribute("xml:space","preserve");
    xml.writeAttribute("font-family",t.fontFamily);
    xml.writeAttribute("font-size",number(t.fontSize));
    xml.writeAttribute("font-weight",QString::number(t.fontWeight));
    xml.writeAttribute("font-style",t.italic ? "italic" : "normal");
    xml.writeAttribute("text-anchor",t.alignment==TextAlignment::Center ? "middle" :
        t.alignment==TextAlignment::Right ? "end" : "start");
    const bool vertical=t.writingMode!=TextWritingMode::Horizontal;
    if(vertical){
        xml.writeAttribute("writing-mode",t.writingMode==TextWritingMode::VerticalRightToLeft?"vertical-rl":"vertical-lr");
        xml.writeAttribute("text-orientation","upright");
    }
    xml.writeAttribute("letter-spacing",number(t.letterSpacing));
    xml.writeAttribute("fill",t.color.name(QColor::HexRgb));
    xml.writeAttribute("fill-opacity",number(t.color.alphaF()));
    xml.writeAttribute("stroke",t.outlineWidth>0 ? t.outlineColor.name(QColor::HexRgb) : "none");
    xml.writeAttribute("stroke-width",number(t.outlineWidth));
    xml.writeAttribute("stroke-opacity",number(t.outlineColor.alphaF()));
    xml.writeAttribute("stroke-linejoin","round");
    // Explicit SVG baseline positions preserve empty lines and alignment.
    QString normalized=t.content;
    normalized.replace("\r\n","\n").replace('\r','\n');
    const auto lines=normalized.split('\n');
    if (lines.size()>256) return std::nullopt;
    int offset=0;
    qreal advance=0,previous=t.fontSize;
    for (int i=0;i<lines.size();++i) {
        const int begin=offset,end=offset+int(lines[i].size());
        offset=end+1;
        qreal largest=t.fontSize;
        for(const auto &s:t.spans){
            if(s.start>=end)break;
            if(s.start+s.length>begin)largest=qMax(largest,qreal(s.fontSize));
        }
        if(i)advance+=qMax(previous,largest)*t.lineSpacing;
        previous=largest;
        if (begin==end) continue;
        xml.writeStartElement("tspan");
        xml.writeAttribute("x",vertical?number(t.writingMode==TextWritingMode::VerticalRightToLeft?-advance:advance):QStringLiteral("0"));
        xml.writeAttribute("y",vertical?QStringLiteral("0"):number(advance));
        int pos=begin;
        for(const auto &span:t.spans){
            const int start=qMax(begin,span.start),stop=qMin(end,span.start+span.length);
            if(start>=stop)continue;
            if(pos<start)xml.writeCharacters(normalized.mid(pos,start-pos));
            xml.writeStartElement("tspan");
            if(!span.fontFamily.isEmpty())xml.writeAttribute("font-family",span.fontFamily);
            if(span.fontSize)xml.writeAttribute("font-size",number(span.fontSize));
            if(span.outlineWidth>=0||span.outlineColor.isValid()){
                const qreal width=span.outlineWidth<0?t.outlineWidth:span.outlineWidth;
                const QColor color=span.outlineColor.isValid()?span.outlineColor:t.outlineColor;
                xml.writeAttribute("stroke",width>0?color.name(QColor::HexRgb):QStringLiteral("none"));
                xml.writeAttribute("stroke-width",number(width));
                xml.writeAttribute("stroke-opacity",number(color.alphaF()));
                xml.writeAttribute("stroke-linejoin","round");
            }
            if(span.weight)xml.writeAttribute("font-weight",QString::number(span.weight));
            if(span.italic>=0)xml.writeAttribute("font-style",span.italic?"italic":"normal");
            if(span.color.isValid()){
                xml.writeAttribute("fill",span.color.name(QColor::HexRgb));
                xml.writeAttribute("fill-opacity",number(span.color.alphaF()));
            }
            xml.writeCharacters(normalized.mid(start,stop-start));
            xml.writeEndElement();
            pos=stop;
        }
        if(pos<end)xml.writeCharacters(normalized.mid(pos,end-pos));
        xml.writeEndElement();
    }
    xml.writeEndElement();
    if (xml.hasError()) return std::nullopt;
    PreparedText prepared;
    prepared.entry.settings=t;
    auto shape=QSharedPointer<KoSvgTextShape>::create();
    if (!t.content.trimmed().isEmpty()) {
        KoSvgTextShapeMarkupConverter converter(shape.data());
        if (!converter.convertFromSvg(svg,QString(),QRectF(canvas),72.0)) return std::nullopt;
    }
    shape->setTransformation(textMatrix(t));
    prepared.entry.shape=shape;
    if (t.content.trimmed().isEmpty()) return prepared;
    shape->relayout();
    prepared.entry.bounds=shape->boundingRect();
    if(t.backgroundColor.alpha()>0) {
        // outlineRect is in local text coordinates; the color rectangle
        // must undergo precisely the same affine transformation as the text.
        const auto local=shape->outlineRect();
        if(!local.isEmpty()){
            const qreal pad=maximumOutline(t)/2,mx=t.marginX+pad,my=t.marginY+pad;
            const auto rectangle=local.adjusted(-mx,-my,mx,my);
            QPainterPath path;path.addRect(rectangle);
            QSharedPointer<KoPathShape> background(KoPathShape::createShapeFromPainterPath(path));
            background->setBackground(QSharedPointer<KoColorBackground>::create(t.backgroundColor));
            background->setTransformation(textMatrix(t));
            prepared.entry.background=background;
            prepared.entry.bounds=prepared.entry.bounds.united(background->boundingRect());
        }
    }
    const QRectF bounds=prepared.entry.bounds;
    if (!finitePoint(bounds.topLeft()) || !finitePoint(bounds.bottomRight())) return std::nullopt;
    return prepared;
}
bool validGeometry(const GeometrySettings &g) {
    const auto &t=g.transform;
    const auto bounded=[](qreal value){return qIsFinite(value)&&qAbs(value)<=65536;};
    return int(g.shape)>=0&&int(g.shape)<=int(DrawingShape::Bezier)
        && bounded(g.start.x())&&bounded(g.start.y())&&bounded(g.end.x())&&bounded(g.end.y())
        && g.fill.isValid()&&g.stroke.isValid()&&qIsFinite(g.strokeWidth)&&g.strokeWidth>=0&&g.strokeWidth<=512
        && t.isAffine()&&t.isInvertible()&&bounded(t.m11())&&bounded(t.m12())&&bounded(t.m21())
        && bounded(t.m22())&&bounded(t.dx())&&bounded(t.dy());
}
std::optional<PreparedText> prepareGeometry(const GeometrySettings &g) {
    if (!validGeometry(g)) return std::nullopt;
    const auto path=Document::geometryPath(g);
    if(path.isEmpty() || ((!Document::geometryClosed(g)||!g.fill.alpha())&&(!g.stroke.alpha()||g.strokeWidth<=0)))return std::nullopt;
    PreparedText result;
    result.entry.settings=g;
    QSharedPointer<KoPathShape> shape(KoPathShape::createShapeFromPainterPath(path));
    if(g.shape==DrawingShape::Bezier&&g.curveClosed)shape->closeMerge();
    if(g.fill.alpha()&&Document::geometryClosed(g))
        shape->setBackground(QSharedPointer<KoColorBackground>::create(g.fill));
    if(!Document::geometryClosed(g)&&(g.startCap>=0||g.endCap>=0)){
        shape.reset(KoPathShape::createShapeFromPainterPath(vectorTools::outline(g)));
        shape->setBackground(QSharedPointer<KoColorBackground>::create(g.stroke));
    }else if(g.stroke.alpha()&&g.strokeWidth>0) {
        auto stroke=QSharedPointer<KoShapeStroke>::create(g.strokeWidth,g.stroke);
        stroke->setCapStyle(g.flatNib?Qt::FlatCap:Qt::RoundCap);stroke->setJoinStyle(g.flatNib?Qt::MiterJoin:Qt::RoundJoin);
        shape->setStroke(stroke);
    }
    shape->setTransformation(g.transform);
    result.entry.shape=shape;
    result.entry.bounds=shape->boundingRect();
    if(!finitePoint(result.entry.bounds.topLeft())||!finitePoint(result.entry.bounds.bottomRight()))return std::nullopt;
    return result;
}
std::optional<PreparedText> prepareObject(const VectorObjectSettings &settings,const QRect &canvas) {
    if(const auto *text=std::get_if<TextSettings>(&settings))return prepareText(*text,canvas);
    return prepareGeometry(std::get<GeometrySettings>(settings));
}
// Rasterize all native shapes together in stacking order, within the canvas.
// The editable collection remains authoritative, including off-canvas objects.
std::optional<PreparedText> prepareVector(const VectorEntry &vector,const QRect &canvas) {
    PreparedText prepared;
    for (const auto &object:vector.objects) {
        if (object.bounds.isEmpty()) continue;
        qreal margin=2;
        if(const auto *t=std::get_if<TextSettings>(&object.settings))
            margin+=maximumOutline(*t)*qMax(t->scaleX*(1+qAbs(t->shearX)),t->scaleY);
        const QRect area=object.bounds.adjusted(-margin,-margin,margin,margin)
            .intersected(QRectF(canvas)).toAlignedRect().intersected(canvas);
        prepared.area=prepared.area.united(area);
    }
    if (prepared.area.isEmpty()) return prepared;
    prepared.pixels=QImage(prepared.area.size(),QImage::Format_ARGB32);
    if (prepared.pixels.isNull()) return std::nullopt;
    prepared.pixels.fill(Qt::transparent);
    QPainter painter(&prepared.pixels);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::TextAntialiasing);
    painter.translate(-prepared.area.topLeft());
    painter.setClipRect(prepared.area);
    for (const auto &object:vector.objects) {
        if (object.bounds.isEmpty()) continue;
        if(object.background){
            painter.save();
            KoShapeManager::renderSingleShape(object.background.data(),painter);
            painter.restore();
        }
        painter.save();
        KoShapeManager::renderSingleShape(object.shape.data(),painter);
        painter.restore();
    }
    painter.end();
    return prepared;
}
QRect replaceTextPixels(KisPaintDeviceSP device,const PreparedText &prepared,const QRect &canvas) {
    const QRect previous=device->exactBounds().intersected(canvas);
    device->clear();
    if (!prepared.area.isEmpty())
        device->convertFromQImage(prepared.pixels,nullptr,prepared.area.x(),prepared.area.y());
    return previous.united(prepared.area);
}
// Register the native resource types needed by the initial pixel-paintop
// adapter. All resources stay in the independent application's data path.
bool initializeNativeBrushResources() {
    static bool ready = false;
    if (ready) return true;
    auto *registry = KisResourceLoaderRegistry::instance();
    const auto registerLoader = [registry](KisResourceLoaderBase *loader) {
        if (registry->contains(loader->id())) delete loader;
        else registry->add(loader);
    };
    registerLoader(new KisResourceLoader<KisPaintOpPreset>(ResourceSubType::KritaPaintOpPresets,
        ResourceType::PaintOpPresets, "Brush presets", {"application/x-krita-paintoppreset"}));
    registerLoader(new KisResourceLoader<KisGbrBrush>(ResourceSubType::GbrBrushes,
        ResourceType::Brushes, "Brush tips", {"image/x-gimp-brush"}));
    registerLoader(new KisResourceLoader<KisImagePipeBrush>(ResourceSubType::GihBrushes,
        ResourceType::Brushes, "Brush tips", {"image/x-gimp-brush-animated"}));
    registerLoader(new KisResourceLoader<KisPngBrush>(ResourceSubType::PngBrushes,
        ResourceType::Brushes, "Brush tips", {"image/png"}));
    registerLoader(new KisResourceLoader<KisSvgBrush>(ResourceSubType::SvgBrushes,
        ResourceType::Brushes, "Brush tips", {"image/svg+xml"}));
    registerLoader(new KisResourceLoader<KoPattern>(ResourceType::Patterns,
        ResourceType::Patterns, "Patterns", {"application/x-gimp-pattern","image/x-gimp-pat","image/png"}));
    registerLoader(new KisResourceLoader<KoSegmentGradient>(ResourceSubType::SegmentedGradients,
        ResourceType::Gradients, "Gradients", {"application/x-gimp-gradient"}));
    registerLoader(new KisResourceLoader<KoStopGradient>(ResourceSubType::StopGradients,
        ResourceType::Gradients, "Gradients", {"image/svg+xml"}));
    const QString location = KoResourcePaths::getAppDataLocation();
    if (!QDir().mkpath(location) || !KisResourceCacheDb::initialize(location)) return false;
    KisPaintOpRegistry::instance();
    ready = KisResourceLocator::instance()->initialize(
        KoResourcePaths::getApplicationRoot() + "/share/krita") == KisResourceLocator::LocatorError::Ok;
    return ready;
}

bool eraserEngine(const QString &engine) {
    // These engines apply the supplied painter's composite mode. Smudge
    // and deform intentionally read/replace pixels instead of erasing.
    return engine=="paintbrush" || engine=="curvebrush" || engine=="gridbrush" ||
           engine=="hairybrush" || engine=="hatchingbrush" || engine=="sketchbrush" ||
           engine=="spraybrush" || engine=="particlebrush" || engine=="roundmarker";
}
bool supportedPreset(const KisPaintOpPresetSP &preset) {
    if (!preset || !preset->valid() || !preset->settings()) return false;
    const auto engine=preset->paintOp().id();
    if (!KisPaintOpRegistry::instance()->contains(engine) ||
        !preset->requiredCanvasResources().isEmpty()) return false;
    if(preset->hasMaskingPreset()) {
        // The native secondary brush is a pixel brush. Its two paintops
        // render indirectly, independently of the document's final blend.
        if(engine!="paintbrush")return false;
        const auto mask=preset->createMaskingPreset();
        if(!mask||!mask->valid()||!mask->requiredCanvasResources().isEmpty()||
           !KisMaskingBrushCompositeOpFactory::supportedCompositeOpIds().contains(
               preset->settings()->maskingBrushCompositeOp()))return false;
    }
    // Pattern-filled shape presets need canvas pattern resources not supplied
    // by this adapter. A filter brush needs a registered paint-capable filter.
    if (engine=="experimentbrush") return preset->settings()->getInt("Experiment/fillType",0)==0;
    if (engine=="filter") {
        const auto filter=KisFilterRegistry::instance()->value(preset->settings()->getString("Filter/id"));
        return filter && filter->supportsPainting();
    }
    return eraserEngine(engine)||engine=="colorsmudge"||engine=="deformbrush"||
           engine=="duplicate"||engine=="tangentnormal"||engine=="mypaintbrush";
}
QDomDocument brushDefinition(const KisPaintOpSettingsSP &settings) {
    QDomDocument doc;
    doc.setContent(settings->getString("brush_definition"));
    return doc;
}
bool validPressureCurve(const QVector<QPointF> &points) {
    if(points.size()<2||points.size()>16||points.first().x()!=0||points.last().x()!=1)return false;
    qreal last=-1;
    for(const auto &p:points) {
        if(!qIsFinite(p.x())||!qIsFinite(p.y())||p.x()<0||p.x()>1||p.y()<0||p.y()>1||
           p.x()-last<0.009999)return false;
        last=p.x();
    }
    return true;
}
QVector<QPointF> readPressureCurve(const KisPaintOpSettingsSP &settings,const QString &key) {
    const QString definition=settings->getString(key+"Sensor");
    QDomDocument doc;
    if(!definition.isEmpty()&&(!doc.setContent(definition)||doc.documentElement().attribute("id")!="pressure"))return {};
    QString serialized=doc.documentElement().firstChildElement("curve").text();
    if(serialized.isEmpty()&&settings->getBool("Custom"+key,false))
        serialized=settings->getString("Curve"+key);
    if(settings->getBool(key+"UseSameCurve",true))
        serialized=settings->getString(key+"commonCurve",serialized);
    if(serialized.isEmpty())serialized="0,0;1,1;";
    QVector<QPointF> points;
    // Preserve native corner and multi-sensor curves unless explicitly replaced.
    for(const auto &pair:serialized.split(';',Qt::SkipEmptyParts)) {
        const auto values=pair.split(',');
        if(values.size()!=2)return {};
        bool okX=false,okY=false;
        const qreal x=values[0].toDouble(&okX),y=values[1].toDouble(&okY);
        if(!okX||!okY)return {};
        points.append({x,y});
    }
    return validPressureCurve(points)?points:QVector<QPointF>{};
}
void writePressureCurve(KisPaintOpSettingsSP settings,const QString &key,const QVector<QPointF> &points) {
    const QString serialized=KisCubicCurve(points).toString();
    QDomDocument doc("params");
    auto root=doc.createElement("params");root.setAttribute("id","pressure");doc.appendChild(root);
    auto curve=doc.createElement("curve");curve.appendChild(doc.createTextNode(serialized));root.appendChild(curve);
    settings->setProperty(key+"Sensor",doc.toString());
    settings->setProperty(key+"commonCurve",serialized);
    settings->setProperty(key+"UseSameCurve",true);
    settings->setProperty(key+"curveMode",0);
    settings->removeProperty("Custom"+key);
    settings->removeProperty("Curve"+key);
}
BrushPresetOptions readBrushOptions(const KisPaintOpPresetSP &preset) {
    auto settings=preset->settings();
    const auto doc=brushDefinition(settings);
    const auto tip=doc.firstChildElement("Brush");
    const auto generator=tip.firstChildElement("MaskGenerator");
    BrushPresetOptions options;
    options.pixelDynamics=preset->paintOp().id()=="paintbrush";
    options.secondaryMaskEnabled=preset->hasMaskingPreset();
    options.secondaryMaskAvailable=options.pixelDynamics&&
        (options.secondaryMaskEnabled||settings->hasProperty("MaskingBrush/Preset/paintop"));
    options.tipAvailable=!tip.isNull();
    options.automaticTip=options.tipAvailable&&!generator.isNull();
    options.flow=settings->paintOpFlow();
    // Native presets persist angles in radians with decimal rounding (e.g.
    // 6.28319), so a complete revolution can be slightly above 360 degrees.
    // Normalize the displayed value before validation; do not reject a valid
    // installed preset because of serialization precision.
    options.angle=options.tipAvailable?std::fmod(settings->paintOpAngle(),360.0):0;
    options.spacing=tip.attribute("spacing","0.25").toDouble();
    options.autoSpacing=tip.attribute("useAutoSpacing","0").toInt()!=0;
    options.autoSpacingCoeff=tip.attribute("autoSpacingCoeff","1").toDouble();
    options.shape=generator.attribute("type","circle")=="circle"?0:1;
    options.ratio=generator.attribute("ratio","1").toDouble();
    options.hardness=qMax(generator.attribute("hfade","1").toDouble(),generator.attribute("vfade","1").toDouble());
    options.density=tip.attribute("density","1").toDouble();
    options.sizeDynamics=settings->getBool("PressureSize",false)&&settings->getBool("SizeUseCurve",true);
    options.opacityDynamics=settings->getBool("OpacityUseCurve",true);
    if(options.pixelDynamics) {
        options.sizePressureCurve=readPressureCurve(settings,"Size");
        options.opacityPressureCurve=readPressureCurve(settings,"Opacity");
        if(tip.attribute("type")=="png_brush")options.pngTipId=tip.attribute("md5sum");
    }
    options.textureEnabled=settings->getBool("Texture/Pattern/Enabled");
    options.textureScale=settings->getDouble("Texture/Pattern/Scale",1);
    options.textureId=settings->getString("Texture/Pattern/PatternMD5Sum");
    if(options.textureId.isEmpty())
        options.textureId=QString::fromLatin1(QByteArray::fromBase64(settings->getString("Texture/Pattern/PatternMD5").toLatin1()).toHex());
    return options;
}
bool within(qreal value,qreal lo,qreal hi) {return qIsFinite(value)&&value>=lo&&value<=hi;}
KisPaintOpPresetSP editedPreset(const KisPaintOpPresetSP &base,const BrushPresetOptions &options) {
    if (!supportedPreset(base)) return {};
    const auto previous=readBrushOptions(base);
    if (!within(options.flow,0,1) || (previous.tipAvailable&&
        (!within(options.angle,-360,360)||!within(options.spacing,0.01,5)||
         !within(options.autoSpacingCoeff,0.1,10))) ||
        (previous.automaticTip&&(!within(options.ratio,0.05,1)||!within(options.hardness,0,1)||
         !within(options.density,0.01,1)||(options.shape!=0&&options.shape!=1))) ||
        (previous.pixelDynamics&&!within(options.textureScale,0.05,10))) return {};
    if(previous.pixelDynamics&&
       ((!options.sizePressureCurve.isEmpty()&&!validPressureCurve(options.sizePressureCurve))||
        (!options.opacityPressureCurve.isEmpty()&&!validPressureCurve(options.opacityPressureCurve))))return {};
    const bool replaceTip=previous.pixelDynamics&&!options.pngTipId.isEmpty()&&options.pngTipId!=previous.pngTipId;
    if(!previous.pixelDynamics&&!options.pngTipId.isEmpty())return {};
    QSharedPointer<KisPngBrush> replacement;
    if(replaceTip) {
        auto tip=KisGlobalResourcesInterface::instance()->source<KisBrush>(ResourceType::Brushes)
            .bestMatch(options.pngTipId,QString(),QString()).dynamicCast<KisPngBrush>();
        if(!tip||tip->md5Sum()!=options.pngTipId||!tip->valid())return {};
        replacement=tip;
    }
    auto preset=base->clone().dynamicCast<KisPaintOpPreset>();
    if (!preset) return {};
    auto settings=preset->settings();
    settings->setPaintOpFlow(options.flow);
    if (previous.tipAvailable||replacement) {
        auto doc=brushDefinition(settings);
        if(replacement) {
            doc=QDomDocument();
            auto element=doc.createElement("Brush");doc.appendChild(element);
            replacement->toXML(doc,element);
            element.setAttribute("brushApplication",int(ALPHAMASK));
            element.setAttribute("ColorAsMask",1);
            element.setAttribute("angle",QString::number(qDegreesToRadians(options.angle)));
        }
        auto tip=doc.firstChildElement("Brush");
        tip.setAttribute("spacing",QString::number(options.spacing));
        tip.setAttribute("useAutoSpacing",options.autoSpacing?1:0);
        tip.setAttribute("autoSpacingCoeff",QString::number(options.autoSpacingCoeff));
        if (previous.automaticTip&&!replacement) {
            auto generator=tip.firstChildElement("MaskGenerator");
            if(options.shape!=previous.shape)generator.setAttribute("type",options.shape==0?"circle":"rct");
            if(options.ratio!=previous.ratio)generator.setAttribute("ratio",QString::number(options.ratio));
            if(options.hardness!=previous.hardness) {
                generator.setAttribute("hfade",QString::number(options.hardness));
                generator.setAttribute("vfade",QString::number(options.hardness));
            }
            tip.setAttribute("density",QString::number(options.density));
        }
        settings->setProperty("brush_definition",doc.toString());
        if(!replacement&&options.angle!=previous.angle)settings->setPaintOpAngle(options.angle);
    }
    if(options.secondaryMaskEnabled!=previous.secondaryMaskEnabled) {
        if(!previous.secondaryMaskAvailable)return {};
        settings->setProperty("MaskingBrush/Enabled",options.secondaryMaskEnabled);
    }
    if (previous.pixelDynamics) {
        if(!options.sizePressureCurve.isEmpty()&&options.sizePressureCurve!=previous.sizePressureCurve)
            writePressureCurve(settings,"Size",options.sizePressureCurve);
        if(!options.opacityPressureCurve.isEmpty()&&options.opacityPressureCurve!=previous.opacityPressureCurve)
            writePressureCurve(settings,"Opacity",options.opacityPressureCurve);
        if(options.sizeDynamics!=previous.sizeDynamics) {
            settings->setProperty("PressureSize",options.sizeDynamics);
            settings->setProperty("SizeUseCurve",options.sizeDynamics);
        }
        if(options.opacityDynamics!=previous.opacityDynamics) {
            settings->setProperty("PressureOpacity",options.opacityDynamics);
            settings->setProperty("OpacityUseCurve",options.opacityDynamics);
        }
        if(options.textureEnabled && (options.textureId!=previous.textureId || !previous.textureEnabled)) {
            auto pattern=KisGlobalResourcesInterface::instance()->source<KoPattern>(ResourceType::Patterns)
                .bestMatch(options.textureId,QString(),QString());
            if(!pattern || pattern->md5Sum()!=options.textureId) return {};
            settings->setProperty("Texture/Pattern/PatternMD5",QString::fromLatin1(QByteArray::fromHex(options.textureId.toLatin1()).toBase64()));
            settings->setProperty("Texture/Pattern/PatternMD5Sum",options.textureId);
            settings->setProperty("Texture/Pattern/PatternFileName",pattern->filename());
            settings->setProperty("Texture/Pattern/Name",pattern->name());
            settings->removeProperty("Texture/Pattern/Pattern");
        }
        settings->setProperty("Texture/Pattern/Enabled",options.textureEnabled);
        settings->setProperty("Texture/Pattern/Scale",options.textureScale);
    }
    return supportedPreset(preset)?preset:KisPaintOpPresetSP{};
}


// The standalone adapter must also work before any editor UI is created.
// A default QSettings object cannot persist preferences on Windows when
// QCoreApplication has no organization name. Preserve the host namespace
// when supplied, and provide stable defaults otherwise.
QSettings favoriteSettings() {
    const QString organization=QCoreApplication::organizationName();
    const QString application=QCoreApplication::applicationName();
    return QSettings(organization.isEmpty() ? QStringLiteral("RebuildStudio") : organization,
                     application.isEmpty() ? QStringLiteral("RebuildStudio") : application);
}

QStringList savedFavorites() {
    auto settings=favoriteSettings();
    return settings.value("brushes/favorites").toStringList();
}

// Curated, resource-independent native filters. Keys and defaults match
// the pinned upstream implementations. Bounds keep kernel allocations sane.
QVector<FilterInfo> supportedFilters() {
    return {
        {"invert", {}, {}},
        {"desaturate", {}, {{"type",0,5,0,true}}},
        {"gaussian blur", {}, {{"horizRadius",0.1,100,5,false},
                               {"vertRadius",0.1,100,5,false}}},
        {"sharpen", {}, {}},
        {"unsharp", {}, {{"halfSize",0.1,50,1,false},
                          {"amount",0,5,0.5,false},
                          {"threshold",0,255,0,true},
                          {"lightnessOnly",0,1,1,true}}},
        {"pixelize", {}, {{"pixelWidth",1,256,10,true},
                           {"pixelHeight",1,256,10,true}}},
        {"posterize", {}, {{"steps",2,128,16,true}}},
        {"threshold", {}, {{"threshold",0,255,128,true}}}
    };
}

struct PreparedFilter {
    KisFilterSP filter;
    KisFilterConfigurationSP config;
};

PreparedFilter prepareFilter(const FilterRequest &request, const KisPaintDeviceSP &device,
                             const QBitArray &channelFlags) {
    if (request.intensity < 0 || request.intensity > 100) return {};
    const auto supported = supportedFilters();
    const auto entry = std::find_if(supported.cbegin(), supported.cend(),
        [&request](const FilterInfo &info) { return info.id == request.id; });
    if (entry == supported.cend()) return {};
    for (auto it = request.parameters.cbegin(); it != request.parameters.cend(); ++it) {
        const auto parameter = std::find_if(entry->parameters.cbegin(), entry->parameters.cend(),
            [&it](const FilterParameter &p) { return p.key == it.key(); });
        if (parameter == entry->parameters.cend() || !qIsFinite(it.value())
            || it.value() < parameter->minimum || it.value() > parameter->maximum
            || (parameter->integer && std::floor(it.value()) != it.value())) return {};
    }
    auto filter = KisFilterRegistry::instance()->value(request.id);
    if (!filter) return {};
    auto resources = KisGlobalResourcesInterface::instance();
    auto config = filter->defaultConfiguration(resources);
    if (!config) return {};
    for (const auto &p : entry->parameters) {
        const double value = request.parameters.value(p.key, p.defaultValue);
        config->setProperty(p.key, p.integer ? QVariant(int(value)) : QVariant(value));
    }
    if (!config->isCompatible(device)) return {};
    config->setChannelFlags(channelFlags);
    config = config->cloneWithResourcesSnapshot(resources);
    return {filter, config};
}

// Filter a temporary native paint device with the original neighborhood
// pixels intact, then mix it back with native COPY (including alpha).
KisPaintDeviceSP filteredPixels(const KisPaintDeviceSP &source,
                               const KisSelectionSP &selection,
                               const QRect &area, const QBitArray &channelFlags,
                               const FilterRequest &request) {
    auto prepared = prepareFilter(request, source, channelFlags);
    if (!prepared.filter || !prepared.config) return {};
    KisPaintDeviceSP result = new KisPaintDevice(*source);
    if (request.intensity == 0 || area.isEmpty()) return result;
    KisPaintDeviceSP filtered = new KisPaintDevice(*source);
    prepared.filter->process(filtered, area, prepared.config);
    KisSelectionSP blendMask = selection;
    // Native fast COPY at 100% skips the composite channel flags when
    // there is no selection. Force the masked path for locked channels.
    if (!blendMask && !channelFlags.isEmpty() && channelFlags.count(true) != channelFlags.size()) {
        blendMask = new KisSelection();
        blendMask->pixelSelection()->select(area);
        blendMask->updateProjection();
    }
    KisPainter blend(result, blendMask);
    blend.setCompositeOpId(COMPOSITE_COPY);
    blend.setOpacityF(request.intensity / 100.0);
    blend.setChannelFlags(channelFlags);
    blend.bitBlt(area.topLeft(), filtered, area);
    blend.end();
    return result;
}
}
namespace {
// All edits are executed before being recorded. KUndo2 invokes redo on
// push, so the first call primes the native transaction without replaying
// the already-applied metadata operation.
class RecordedEdit final : public KUndo2Command {
public:
    RecordedEdit(const QString &label, std::function<void()> undoState,
                 std::function<void()> redoState, KUndo2Command *pixels)
        : KUndo2Command(kundo2_noi18n(label)), m_undo(std::move(undoState)),
          m_redo(std::move(redoState)), m_pixels(pixels) {}
    void undo() override {
        if (m_pixels) m_pixels->undo();
        if (m_undo) m_undo();
    }
    void redo() override {
        if (m_pixels) m_pixels->redo();
        if (m_first) { m_first=false; return; }
        if (m_redo) m_redo();
    }
private:
    std::function<void()> m_undo, m_redo;
    std::unique_ptr<KUndo2Command> m_pixels;
    bool m_first=true;
};
}
namespace {
struct PendingStroke {
    QString presetId;
    Brush brush;
    int stabilization=0;
    int processed=0;
    QVector<StrokeSample> samples;
    KisImageSP image;
    KisNodeSP node;
    KisPaintDeviceSP work, isolatedDabs;
    std::unique_ptr<KisMaskingBrushRenderer> maskRenderer;
    KisNodeSP cloneNode;
    bool clone=false;
    QRect dirty;
    QRegion changedTiles,dirtyRegion;
    bool noInk=false;
    KisFakeRunnableStrokeJobsExecutor runner{KisFakeRunnableStrokeJobsExecutor::AllowBarrierJobs};
    KisStrokeRandomSource random;
    KisDistanceInformation distance, maskDistance;
    std::optional<KisPaintInformation> previous;
    std::unique_ptr<KisPainter> painter, maskPainter;
    ~PendingStroke() {
        if (painter) {
            if (clone && painter->preset()) painter->preset()->settings()->mouseReleaseEvent();
            painter->end();
        }
        painter.reset();
        if(maskPainter)maskPainter->end();
        maskPainter.reset();
        if (image) image->waitForDone();
    }
};
bool validBrush(const Brush &brush) {
    return brush.color.isValid() && qIsFinite(brush.size) && brush.size>=1 &&
        brush.size<=512 && brush.opacity>=0 && brush.opacity<=100;
}
QRect paintArea(KisPaintDeviceSP work,KisSelectionSP selection,const QPainterPath &area,
                const Brush &brush,const SymmetrySettings &symmetry,const QBitArray &channels,
                const QRect &bounds) {
    if (area.isEmpty()) return {};
    KisPainter painter(work,selection);
    painter.setMirrorInformation(symmetry.center,symmetry.mirrorX,symmetry.mirrorY);
    painter.setPaintColor(KoColor(brush.color,work->colorSpace()));
    painter.setCompositeOpId(brush.eraser?COMPOSITE_ERASE:COMPOSITE_OVER);
    painter.setOpacityF(brush.opacity/100.0);
    painter.setChannelFlags(channels);
    painter.setFillStyle(KisPainter::FillStyleForegroundColor);
    const QRect requested=area.boundingRect().toAlignedRect().adjusted(-2,-2,2,2);
    QRect dirty=requested.intersected(bounds);
    if (symmetry.mirrorX || symmetry.mirrorY) {
        for (const QRect &rect:painter.calculateAllMirroredRects(requested))
            dirty |= rect.intersected(bounds);
        painter.fillPainterPath(area,requested);
        for (const QRect &rect:painter.takeDirtyRegion()) dirty |= rect.intersected(bounds);
    } else if (dirty.isValid()) painter.fillPainterPath(area,dirty);
    painter.end();
    return dirty;
}
QRect paintBasicPath(KisPaintDeviceSP work, KisSelectionSP selection,
                     const QVector<QPointF> &snapped, const Brush &brush,
                     const SymmetrySettings &symmetry, const QBitArray &channels,
                     const QRect &bounds) {
    if (snapped.isEmpty()) return {};
    QPainterPath center;
    center.moveTo(snapped.first());
    for (const auto &p:snapped) center.lineTo(p);
    QPainterPathStroker stroker;
    stroker.setWidth(brush.size);
    stroker.setCapStyle(Qt::RoundCap);
    stroker.setJoinStyle(Qt::RoundJoin);
    QPainterPath area=stroker.createStroke(center);
    if (area.isEmpty()) area.addEllipse(snapped.first(),brush.size/2,brush.size/2);
    return paintArea(work,selection,area,brush,symmetry,channels,bounds);
}
bool drainPreset(PendingStroke &stroke,KisPainter &painter) {
    bool pending=true;
    for (int i=0;pending && i<4096;++i) {
        QVector<KisRunnableStrokeJobData*> jobs;
        pending=painter.paintOp()->doAsynchronousUpdate(jobs).second;
        QVector<KisRunnableStrokeJobDataBase*> runnable;
        for (auto *job:jobs) runnable.append(job);
        stroke.runner.addRunnableJobs(runnable);
    }
    return !pending;
}
}
struct Document::Impl {
    KisImageSP image;
    QVector<KisPaintLayerSP> layers;
    int active = -1;
    KisSelectionSP selection;
    QMap<QString, KisPaintOpPresetSP> presets;
    std::optional<QPointF> cloneAnchor;
    KisNodeWSP cloneLayer;
    bool cloneMerged=false;
    QMap<const KisPaintLayer*,VectorEntry> texts;
    KUndo2Stack history;
    std::unique_ptr<PendingStroke> pendingStroke;
    struct Structure {
        QVector<KisPaintLayerSP> layers;
        int active;
        QMap<const KisPaintLayer*,VectorEntry> texts;
    };
    Structure structure() const { return {layers,active,texts}; }
    void restoreStructure(const Structure &state) {
        image->waitForDone();
        // Preserve native node/device identity: pixel mementos in older
        // commands must still refer to the exact same paint device.
        for (int i=layers.size()-1;i>=0;--i) {
            if (!state.layers.contains(layers[i])) {
                if (!image->removeNode(layers[i])) throw std::logic_error("Undo layer removal failed");
                layers.removeAt(i);
            }
        }
        for (int i=0;i<state.layers.size();++i) {
            const auto node=state.layers[i];
            const int old=layers.indexOf(node);
            KisNodeSP below;
            if (i>0) below=layers[i-1];
            if (old<0) {
                if (!image->addNode(node,image->rootLayer(),below))
                    throw std::logic_error("Undo layer insertion failed");
                layers.insert(i,node);
            } else if (old!=i) {
                if (!image->moveNode(node,image->rootLayer(),below))
                    throw std::logic_error("Undo layer reordering failed");
                layers.move(old,i);
            }
        }
        active=state.active;
        texts=state.texts;
    }
    void record(const QString &label, std::function<void()> before={},
                std::function<void()> after={}, KUndo2Command *pixels=nullptr) {
        pendingStroke.reset();
        history.push(new RecordedEdit(label,std::move(before),std::move(after),pixels));
    }
    void recordStructure(const QString &label,const Structure &before) {
        const auto after=structure();
        record(label,[this,before]{restoreStructure(before);},
                     [this,after]{restoreStructure(after);});
    }
    void recordSelection(const QString &label,const KisSelectionSP &before,
                         KUndo2Command *pixels=nullptr) {
        const auto after=selection;
        record(label,[this,before]{selection=before;},
                     [this,after]{selection=after;},pixels);
    }
    bool appendLayer(const QString &name) {
        if (!validLayerName(name) || layers.size() >= project::MaxLayers) return false;
        image->waitForDone();
        KisPaintLayerSP layer = new KisPaintLayer(image,name,OPACITY_OPAQUE_U8);
        bool ok=layers.isEmpty() ? image->addNode(layer,image->rootLayer())
            : image->addNode(layer,image->rootLayer(),layers.last());
        if (!ok) return false;
        layers.append(layer);
        active=layers.size()-1;
        return true;
    }
    bool paintable(int index) const { return valid(index) && !texts.contains(layers[index].data()); }
    void commitVector(int index, const VectorEntry &vector,const PreparedText &prepared) {
        image->waitForDone();
        auto node=layers[index];
        auto device=node->paintDevice();
        const QRect dirty=replaceTextPixels(device,prepared,image->bounds());
        texts.insert(node.data(),vector);
        if (!dirty.isEmpty()) node->setDirty(dirty);
        refresh();
    }
    bool editVector(int index,const VectorEntry &after,const QString &label) {
        const auto pixels=prepareVector(after,image->bounds());
        if (!pixels) return false;
        image->waitForDone();
        auto node=layers[index];
        const auto before=texts.value(node.data());
        KisTransaction transaction(node->paintDevice());
        commitVector(index,after,*pixels);
        record(label,[this,node,before]{texts.insert(node.data(),before);},
                     [this,node,after]{texts.insert(node.data(),after);},transaction.endAndTake());
        return true;
    }
    GuideSettings guide;
    SymmetrySettings symmetry;
    KisSelectionSP newSelection() const {
        return new KisSelection(new KisDefaultBounds(image), toQShared(new KisImageResolutionProxy(image)));
    }
    bool acceptsSelectionOptions(const SelectionOptions &options) const {
        if (options.featherPixels<0 || options.featherPixels>64) return false;
        switch (options.combine) {
        case SelectionCombine::Replace:
        case SelectionCombine::Add: return true;
        case SelectionCombine::Subtract:
        case SelectionCombine::Intersect: return bool(selection);
        }
        return false;
    }
    // All selection creation paths converge here. Existing history masks
    // are immutable: combine only on a deep copy, never the original.
    bool commitSelection(KisSelectionSP candidate, const QString &label,
                         const SelectionOptions &options, bool colorMask=false) {
        const QRect canvas=image->bounds();
        auto mask=candidate->pixelSelection();
        const QRect area=mask->selectedExactRect().intersected(canvas);
        if (area.isEmpty()) return false;
        if (options.featherPixels>0) {
            const int radius=options.featherPixels;
            KisFeatherSelectionFilter filter(radius);
            filter.process(mask,area.adjusted(-radius,-radius,radius,radius).intersected(canvas));
        } else if (colorMask && options.antialias) {
            KisAntiAliasSelectionFilter filter;
            filter.process(mask,area.adjusted(-1,-1,1,1).intersected(canvas));
        }
        mask->crop(canvas);
        mask->invalidateOutlineCache();
        candidate->updateProjection();
        const auto before=selection;
        QString description=label;
        if (before && options.combine!=SelectionCombine::Replace) {
            KisSelectionSP combined=new KisSelection(*before);
            auto target=combined->pixelSelection();
            switch (options.combine) {
            case SelectionCombine::Add:
                target->applySelection(mask,SELECTION_ADD); description+=" (add)"; break;
            case SelectionCombine::Subtract:
                target->applySelection(mask,SELECTION_SUBTRACT); description+=" (subtract)"; break;
            case SelectionCombine::Intersect:
                target->applySelection(mask,SELECTION_INTERSECT); description+=" (intersect)"; break;
            case SelectionCombine::Replace: break;
            }
            target->crop(canvas);
            target->invalidateOutlineCache();
            combined->updateProjection();
            candidate=combined;
        }
        selection=candidate; // Empty combined masks stay active.
        recordSelection(description,before);
        return true;
    }
    explicit Impl(int width, int height) {
        if (!RasterResolution::native({width,height}))
            throw std::invalid_argument("Invalid canvas dimensions");
        const auto *cs = KoColorSpaceRegistry::instance()->rgb8();
        if (!cs) throw std::runtime_error("Krita RGB color space unavailable");
        image = new KisImage(new KisDumbUndoStore(), width, height, cs, QStringLiteral("Drawing"));
        symmetry.center = QPointF(width/2.0,height/2.0);
        history.setUndoLimit(64);
    }
    ~Impl() { pendingStroke.reset(); image->waitForDone(); history.clear(); texts.clear(); layers.clear(); }
    bool valid(int index) const { return index >= 0 && index < layers.size(); }
    void refresh() {
        image->refreshGraphAsync();
        image->waitForDone();
    }
};

Document::Document(int width, int height) : d(std::make_unique<Impl>(width, height)) {
    if (!d->appendLayer(QStringLiteral("Paint layer 1"))) throw std::runtime_error("Cannot create paint layer");
    d->refresh();
}
Document::~Document() = default;
QSize Document::size() const { return d->image->bounds().size(); }
bool Document::canUndo() const { return d->history.canUndo(); }
bool Document::canRedo() const { return d->history.canRedo(); }
bool Document::undo() {
    if (!canUndo()) return false;
    cancelStroke();
    d->image->waitForDone();
    d->history.undo();
    d->refresh();
    return true;
}
bool Document::redo() {
    if (!canRedo()) return false;
    cancelStroke();
    d->image->waitForDone();
    d->history.redo();
    d->refresh();
    return true;
}
QVector<HistoryEntry> Document::history() const {
    QVector<HistoryEntry> result;
    for (int i=0;i<d->history.count();++i)
        result.append({d->history.text(i),i<d->history.index()});
    return result;
}
int Document::historyIndex() const { return d->history.index(); }
int Document::historyLimit() const { return d->history.undoLimit(); }
bool Document::goToHistory(int index) {
    if (index<0 || index>d->history.count()) return false;
    // Wait for the native graph between each command, particularly when a
    // pixel transaction is followed by the removal of its layer.
    while (historyIndex()>index) if (!undo()) return false;
    while (historyIndex()<index) if (!redo()) return false;
    return true;
}
void Document::clearHistory() {
    cancelStroke();
    d->image->waitForDone();
    d->history.clear();
}
QVector<Layer> Document::layers() const {
    QVector<Layer> result;
    for (const auto &node : d->layers) {
        result.append(Layer{node->name(), node->visible(), qRound(node->opacity() * 100.0 / 255),
                           node->compositeOpId(), node->alphaLocked(), node->alphaChannelDisabled(),
                           d->texts.contains(node.data())});
    }
    return result;
}
int Document::activeLayer() const { return d->active; }
bool Document::selectLayer(int index) {
    if (!d->valid(index)) return false;
    if (index!=d->active) cancelStroke();
    d->active = index;
    return true;
}
bool Document::addLayer(const QString &name) {
    if (!validLayerName(name)) return false;
    const auto before=d->structure();
    if (!d->appendLayer(name)) return false;
    d->refresh();
    d->recordStructure("Add layer",before);
    return true;
}
QStringList Document::fontFamilies() const {
    QStringList result;
    for (const auto &family:KoFontRegistry::instance()->collectRepresentations())
        if (!family.fontFamilyName.isEmpty()) result.append(family.fontFamilyName);
    result.removeDuplicates();
    result.sort(Qt::CaseInsensitive);
    return result;
}
bool Document::addVectorLayer(const QString &name) {
    const auto before=d->structure();
    if (!d->appendLayer(name)) return false;
    d->texts.insert(d->layers[d->active].data(),VectorEntry{});
    d->recordStructure("Add vector layer",before);
    return true;
}
bool Document::replaceCenteredObjects(int index,const QVector<VectorObjectSettings> &objects) {
    if (!isTextLayer(index) || !d->layers[index]->isEditable(true) ||
        objects.size()>project::MaxVectorTexts) return false;
    VectorEntry vector;
    const auto canvas=d->image->bounds();
    for (const auto &settings:objects) {
        auto prepared=prepareObject(settings,canvas);
        if (!prepared) return false;
        auto &entry=prepared->entry;
        if (auto *text=std::get_if<TextSettings>(&entry.settings); text && !entry.bounds.isEmpty()) {
            const QPointF delta=text->position-entry.bounds.center();
            text->position+=delta;
            if (!validText(*text)) return false;
            const auto matrix=textMatrix(*text);
            entry.shape->setTransformation(matrix);
            if (entry.background) entry.background->setTransformation(matrix);
            entry.bounds.translate(delta);
        }
        vector.objects.append(entry);
    }
    vector.selected=int(vector.objects.size())-1;
    return d->editVector(index,vector,"Replace vector objects");
}
bool Document::addTextLayer(const QString &name, const TextSettings &text) {
    if (!validLayerName(name)) return false;
    const auto prepared=prepareText(text,d->image->bounds());
    if (!prepared) return false;
    VectorEntry vector{{prepared->entry},0};
    const auto pixels=prepareVector(vector,d->image->bounds());
    if (!pixels) return false;
    const auto before=d->structure();
    if (!d->appendLayer(name)) return false;
    d->commitVector(d->active,vector,*pixels);
    d->recordStructure("Add vector layer with text",before);
    return true;
}
bool Document::isTextLayer(int index) const {
    return d->valid(index) && d->texts.contains(d->layers[index].data());
}
int Document::textObjectCount(int index) const {
    return isTextLayer(index)?int(d->texts.value(d->layers[index].data()).objects.size()):0;
}
int Document::selectedTextObject(int index) const {
    return isTextLayer(index)?d->texts.value(d->layers[index].data()).selected:-1;
}
std::optional<TextSettings> Document::textObject(int index,int object) const {
    if (!isTextLayer(index) || object<0 || object>=textObjectCount(index)) return std::nullopt;
    const auto &settings=d->texts.constFind(d->layers[index].data())->objects[object].settings;
    if(const auto *text=std::get_if<TextSettings>(&settings))return *text;
    return std::nullopt;
}
std::optional<GeometrySettings> Document::geometryObject(int index,int object) const {
    if (!isTextLayer(index)||object<0||object>=textObjectCount(index))return std::nullopt;
    const auto &settings=d->texts.constFind(d->layers[index].data())->objects[object].settings;
    if(const auto *geometry=std::get_if<GeometrySettings>(&settings))return *geometry;
    return std::nullopt;
}
bool Document::setGeometryObject(int index,int object,const GeometrySettings &geometry) {
    if(!geometryObject(index,object)||!d->layers[index]->isEditable(true))return false;
    const auto prepared=prepareGeometry(geometry);
    if(!prepared)return false;
    auto vector=d->texts.value(d->layers[index].data());
    vector.objects[object]=prepared->entry;
    return d->editVector(index,vector,"Edit vector shape");
}
QImage Document::previewGeometryObject(int index,int object,const GeometrySettings &geometry) const {
    if(!geometryObject(index,object))return {};
    return previewVectorObject(index,object,geometry);
}
bool Document::splitGeometryObject(int index,int object,QPointF start,QPointF end,qreal gap) {
    const auto geometry=geometryObject(index,object);
    if(!geometry||!d->layers[index]->isEditable(true)||textObjectCount(index)>=project::MaxVectorTexts)return false;
    const auto pieces=splitGeometry(*geometry,start,end,gap);
    if(pieces.size()!=2)return false;
    const auto first=prepareGeometry(pieces[0]),second=prepareGeometry(pieces[1]);
    if(!first||!second)return false;
    auto vector=d->texts.value(d->layers[index].data());
    vector.objects[object]=first->entry;
    vector.objects.insert(object+1,second->entry);
    vector.selected=object+1;
    return d->editVector(index,vector,"Split comic panel");
}
bool Document::selectGeometryInterior(int index,int object,const SelectionOptions &options) {
    const auto geometry=geometryObject(index,object);
    if(!geometry||!geometryClosed(*geometry))return false;
    return selectPath(geometry->transform.map(geometryPath(*geometry)),"Select shape interior",options);
}
bool Document::addGeometryObjects(int index,const QVector<GeometrySettings> &objects,const QString &name) {
    if(!d->valid(index)||objects.isEmpty()||objects.size()+textObjectCount(index)>project::MaxVectorTexts
        ||!d->layers[index]->isEditable(true)||!validLayerName(name))return false;
    auto vector=d->texts.value(d->layers[index].data());
    for(const auto &geometry:objects) {
        const auto prepared=prepareGeometry(geometry);
        if(!prepared)return false;
        vector.objects.append(prepared->entry);
    }
    vector.selected=int(vector.objects.size())-1;
    if(isTextLayer(index))return d->editVector(index,vector,"Add vector shapes");
    const auto pixels=prepareVector(vector,d->image->bounds());
    if(!pixels)return false;
    const auto before=d->structure();
    if(!d->appendLayer(name))return false;
    d->commitVector(d->active,vector,*pixels);
    d->recordStructure("Add vector shape layer",before);
    return true;
}
int Document::textObjectAt(int index,QPointF position,qreal tolerance) const {
    if (!isTextLayer(index) || !finitePoint(position) || !qIsFinite(tolerance) || tolerance<0) return -1;
    const auto vector=d->texts.value(d->layers[index].data());
    for (int i=int(vector.objects.size())-1;i>=0;--i) {
        const auto bounds=vector.objects[i].bounds;
        if (!bounds.isEmpty() && bounds.adjusted(-tolerance,-tolerance,tolerance,tolerance).contains(position)) return i;
    }
    return -1;
}
bool Document::selectTextObject(int index,int object) {
    if (!isTextLayer(index) || object< -1 || object>=textObjectCount(index)) return false;
    d->texts[d->layers[index].data()].selected=object;
    return true;
}
bool Document::moveVectorObject(int index,int from,int to) {
    if(!isTextLayer(index)||!d->layers[index]->isEditable(true)||from==to||
       from<0||to<0||from>=textObjectCount(index)||to>=textObjectCount(index))return false;
    auto vector=d->texts.value(d->layers[index].data());
    vector.objects.move(from,to);
    if(vector.selected==from)vector.selected=to;
    else if(from<vector.selected&&vector.selected<=to)--vector.selected;
    else if(to<=vector.selected&&vector.selected<from)++vector.selected;
    return d->editVector(index,vector,"Reorder vector object");
}
std::optional<TextSettings> Document::textLayer(int index) const {
    return textObject(index,selectedTextObject(index));
}
QRectF Document::textBounds(int index) const {
    const int object=selectedTextObject(index);
    if (object<0) return {};
    return d->texts.value(d->layers[index].data()).objects[object].bounds;
}
bool Document::addTextObject(int index,const TextSettings &text) {
    if (!isTextLayer(index) || !d->layers[index]->isEditable(true) ||
        textObjectCount(index)>=project::MaxVectorTexts) return false;
    const auto prepared=prepareText(text,d->image->bounds());
    if (!prepared) return false;
    auto vector=d->texts.value(d->layers[index].data());
    vector.objects.append(prepared->entry);
    vector.selected=int(vector.objects.size())-1;
    return d->editVector(index,vector,"Add text object");
}
bool Document::removeTextObject(int index,int object) {
    if (!isTextLayer(index)||object<0||object>=textObjectCount(index)||!d->layers[index]->isEditable(true)) return false;
    auto vector=d->texts.value(d->layers[index].data());
    vector.objects.removeAt(object);
    if (vector.selected>object) --vector.selected;
    else if (vector.selected==object) vector.selected=qMin(object,int(vector.objects.size())-1);
    return d->editVector(index,vector,"Remove text object");
}
bool Document::setTextLayer(int index,const TextSettings &text) {
    const int object=selectedTextObject(index);
    if (!textObject(index,object) || !d->layers[index]->isEditable(true)) return false;
    const auto prepared=prepareText(text,d->image->bounds());
    if (!prepared) return false;
    auto vector=d->texts.value(d->layers[index].data());
    vector.objects[object]=prepared->entry;
    return d->editVector(index,vector,"Edit text object");
}
std::optional<TextSettings> Document::transformedTextSettings(int index,QPointF translation,
    qreal sx,qreal sy,qreal degrees) const {
    if (!textLayer(index) || !d->layers[index]->isEditable(true) ||
        !validTransform(translation,sx,sy,degrees)) return std::nullopt;
    auto text=*textLayer(index);
    const QRectF bounds=textBounds(index);
    if (bounds.isEmpty()) return std::nullopt;
    const QTransform matrix=textMatrix(text)*canvasMatrix(bounds.center(),translation,sx,sy,degrees);
    // Decompose the affine result as translate * rotate * signed scale * local shear.
    // This preserves canvas-axis scaling even after arbitrary text rotation.
    const qreal widthScale=std::hypot(matrix.m11(),matrix.m12());
    if (!qIsFinite(widthScale) || widthScale<1e-8) return std::nullopt;
    text.mirrorX=text.mirrorX!=(sx<0);
    const qreal signedX=text.mirrorX?-widthScale:widthScale;
    const qreal signedY=matrix.determinant()/signedX;
    text.mirrorY=signedY<0;
    text.scaleX=widthScale;
    text.scaleY=qAbs(signedY);
    text.rotation=qRadiansToDegrees(std::atan2(matrix.m12()/signedX,matrix.m11()/signedX));
    text.shearX=(matrix.m11()*matrix.m21()+matrix.m12()*matrix.m22())/(widthScale*widthScale);
    if (qAbs(text.shearX)<1e-12) text.shearX=0;
    text.position=QPointF(matrix.dx(),matrix.dy());
    if (!validText(text)) return std::nullopt;
    return text;
}
bool Document::transformTextLayer(int index,QPointF translation,qreal sx,qreal sy,qreal degrees) {
    if(auto geometry=geometryObject(index,selectedTextObject(index))) {
        if(!validTransform(translation,sx,sy,degrees))return false;
        if(translation.isNull()&&sx==1&&sy==1&&std::fmod(degrees,360.0)==0)return true;
        geometry->transform=geometry->transform*canvasMatrix(textBounds(index).center(),translation,sx,sy,degrees);
        return setGeometryObject(index,selectedTextObject(index),*geometry);
    }
    const auto text=transformedTextSettings(index,translation,sx,sy,degrees);
    if (!text) return false;
    if (translation.isNull() && sx==1 && sy==1 && std::fmod(degrees,360.0)==0) return true;
    return setTextLayer(index,*text);
}
QImage Document::previewTextTransform(int index,QPointF translation,qreal sx,qreal sy,qreal degrees) const {
    if(auto geometry=geometryObject(index,selectedTextObject(index))) {
        if(!d->layers[index]->isEditable(true)||!validTransform(translation,sx,sy,degrees))return {};
        if(translation.isNull()&&sx==1&&sy==1&&std::fmod(degrees,360.0)==0)return projection();
        geometry->transform=geometry->transform*canvasMatrix(textBounds(index).center(),translation,sx,sy,degrees);
        return previewVectorObject(index,selectedTextObject(index),*geometry);
    }
    const auto text=transformedTextSettings(index,translation,sx,sy,degrees);
    if (!text) return {};
    if (translation.isNull() && sx==1 && sy==1 && std::fmod(degrees,360.0)==0) return projection();
    return previewTextObject(index,selectedTextObject(index),*text);
}
QImage Document::previewTextObject(int index,int object,const TextSettings &text) const {
    if(object>=0&&!textObject(index,object))return {};
    return previewVectorObject(index,object,text);
}
QImage Document::previewVectorObject(int index,int object,const VectorObjectSettings &settings) const {
    if (!d->valid(index) || object< -1 || object>=textObjectCount(index)) return {};
    if (isTextLayer(index) && !d->layers[index]->isEditable(true)) return {};
    const auto prepared=prepareObject(settings,d->image->bounds());
    if (!prepared) return {};
    auto vector=d->texts.value(d->layers[index].data());
    if (object<0) {
        if (vector.objects.size()>=project::MaxVectorTexts) return {};
        vector.objects.append(prepared->entry);
    } else vector.objects[object]=prepared->entry;
    const auto pixels=prepareVector(vector,d->image->bounds());
    if (!pixels) return {};
    d->image->waitForDone();
    KisImageSP clone=d->image->clone();
    clone->waitForDone();
    KisNodeSP node;
    if (isTextLayer(index)) node=clone->rootLayer()->at(index);
    else {
        KisPaintLayerSP temporary=new KisPaintLayer(clone,"Text preview",OPACITY_OPAQUE_U8);
        if (!clone->addNode(temporary,clone->rootLayer(),clone->rootLayer()->at(d->layers.size()-1))) return {};
        node=temporary;
    }
    if (!node || !node->paintDevice()) return {};
    const QRect dirty=replaceTextPixels(node->paintDevice(),*pixels,clone->bounds());
    if (!dirty.isEmpty()) node->setDirty(dirty);
    clone->refreshGraphAsync();clone->waitForDone();
    return clone->projection()->convertToQImage(nullptr,clone->bounds());
}
bool Document::rasterizeTextLayer(int index) {
    if (!isTextLayer(index) || !d->layers[index]->isEditable(true)) return false;
    d->image->waitForDone();
    const auto before=d->structure();
    if (!d->texts.remove(d->layers[index].data())) return false;
    d->recordStructure("Rasterize text",before);
    return true;
}
bool Document::removeLayer(int index) {
    if (!d->valid(index) || d->layers.size() <= 1) return false;
    d->image->waitForDone();
    const auto before=d->structure();
    if (!d->image->removeNode(d->layers[index])) return false;
    d->texts.remove(d->layers[index].data());
    d->layers.removeAt(index);
    if (d->active > index) --d->active;
    else if (d->active == index) d->active = qMin(index, int(d->layers.size()) - 1);
    d->refresh();
    d->recordStructure("Remove layer",before);
    return true;
}
bool Document::duplicateLayer(int index) {
    if (!d->valid(index) || d->layers.size()>=project::MaxLayers) return false;
    d->image->waitForDone();
    const auto before=d->structure();
    const auto original=d->layers[index];
    KisPaintLayerSP copy=new KisPaintLayer(*original);
    copy->setName(original->name().left(project::MaxLayerName-8)+" (copy)");
    if (!d->image->addNode(copy,d->image->rootLayer(),original)) return false;
    d->layers.insert(index+1,copy);
    if (d->texts.contains(original.data())) d->texts.insert(copy.data(),d->texts.value(original.data()));
    d->active=index+1;
    d->refresh();
    d->recordStructure("Duplicate layer",before);
    return true;
}
bool Document::clearLayerPixels(int index) {
    if (!d->paintable(index)) return false;
    auto node=d->layers[index];
    if (!node->isEditable(true) || node->alphaLocked()) return false;
    const QRect area=d->selection?selectionBounds():d->image->bounds();
    if (area.isEmpty()) return true;
    d->image->waitForDone();
    KisTransaction transaction(node->paintDevice());
    KisFillPainter painter(node->paintDevice(),d->selection);
    painter.setCompositeOpId(COMPOSITE_ERASE);
    painter.setOpacityF(1.0);
    painter.fillSelection(area,KoColor(Qt::black,node->paintDevice()->colorSpace()));
    painter.end();
    d->record("Clear pixels",{},{},transaction.endAndTake());
    node->setDirty(area);d->image->waitForDone();
    return true;
}
bool Document::moveLayer(int from, int to) {
    if (!d->valid(from) || !d->valid(to)) return false;
    if (from == to) return true;
    d->image->waitForDone();
    const auto before=d->structure();
    const auto activeNode = d->layers[d->active];
    KisNodeSP below;
    if (to > 0) below = d->layers[to > from ? to : to - 1];
    if (!d->image->moveNode(d->layers[from], d->image->rootLayer(), below)) return false;
    d->layers.move(from, to);
    d->active = int(d->layers.indexOf(activeNode));
    d->refresh();
    d->recordStructure("Move layer",before);
    return true;
}
QImage Document::layerThumbnail(int index, QSize maximum) const {
    if (!d->valid(index) || maximum.width() < 1 || maximum.height() < 1
        || maximum.width() > 1024 || maximum.height() > 1024) return {};
    d->image->waitForDone();
    return d->layers[index]->paintDevice()->createThumbnail(maximum.width(), maximum.height(), Qt::KeepAspectRatio);
}
bool Document::renameLayer(int index, const QString &name) {
    if (!d->valid(index) || !validLayerName(name)) return false;
    d->image->waitForDone();
    auto node=d->layers[index];
    const auto before=node->name();
    const auto after=name;
    if (before==after) return true;
    node->setName(after);
    d->record("Rename layer",[node,before]() mutable {node->setName(before);},
                         [node,after]() mutable {node->setName(after);});
    return true;
}
bool Document::setLayerVisible(int index, bool visible) {
    if (!d->valid(index)) return false;
    d->image->waitForDone();
    auto node=d->layers[index];
    const auto before=node->visible();
    const auto after=visible;
    if (before==after) return true;
    node->setVisible(after);
    d->record("Layer visibility",[node,before]() mutable {node->setVisible(before);},
                         [node,after]() mutable {node->setVisible(after);});
    d->refresh();
    return true;
}
bool Document::setLayerOpacity(int index, int percent) {
    if (!d->valid(index) || percent < 0 || percent > 100) return false;
    d->image->waitForDone();
    auto node=d->layers[index];
    const auto before=node->opacity();
    const auto after=qRound(percent * 255.0 / 100);
    if (before==after) return true;
    node->setOpacity(after);
    d->record("Layer opacity",[node,before]() mutable {node->setOpacity(before);},
                         [node,after]() mutable {node->setOpacity(after);});
    d->refresh();
    return true;
}
QStringList Document::blendModes() const {
    QStringList modes;
    for (const auto &id : {COMPOSITE_OVER, COMPOSITE_MULT, COMPOSITE_SCREEN, COMPOSITE_OVERLAY, COMPOSITE_DARKEN, COMPOSITE_LIGHTEN,
        COMPOSITE_DODGE, COMPOSITE_BURN, COMPOSITE_LINEAR_BURN, COMPOSITE_LINEAR_DODGE,
        COMPOSITE_SUBTRACT, COMPOSITE_DIVIDE, COMPOSITE_DIFF, COMPOSITE_EXCLUSION,
        COMPOSITE_HARD_LIGHT, COMPOSITE_SOFT_LIGHT_PHOTOSHOP, COMPOSITE_VIVID_LIGHT,
        COMPOSITE_LINEAR_LIGHT, COMPOSITE_PIN_LIGHT, COMPOSITE_HUE, COMPOSITE_SATURATION,
        COMPOSITE_COLOR, COMPOSITE_LUMINIZE})
        if (const auto *op = d->image->colorSpace()->compositeOp(id); op && op->id() == id) modes.append(id);
    return modes;
}
bool Document::setLayerBlend(int index, const QString &id) {
    if (!d->valid(index) || !blendModes().contains(id)) return false;
    d->image->waitForDone();
    auto node=d->layers[index];
    const auto before=node->compositeOpId();
    const auto after=id;
    if (before==after) return true;
    node->setCompositeOpId(after);
    d->record("Layer blend mode",[node,before]() mutable {node->setCompositeOpId(before);},
                         [node,after]() mutable {node->setCompositeOpId(after);});
    d->refresh();
    return true;
}
bool Document::setLayerAlphaLocked(int index, bool locked) {
    if (!d->paintable(index)) return false;
    d->image->waitForDone();
    auto node=d->layers[index];
    const auto before=node->alphaLocked();
    const auto after=locked;
    if (before==after) return true;
    node->setAlphaLocked(after);
    d->record("Alpha lock",[node,before]() mutable {node->setAlphaLocked(before);},
                         [node,after]() mutable {node->setAlphaLocked(after);});
    return true;
}
bool Document::setLayerClipping(int index, bool enabled) {
    if (!d->valid(index) || (index == 0 && enabled)) return false;
    d->image->waitForDone();
    auto node=d->layers[index];
    const auto before=node->alphaChannelDisabled();
    const auto after=enabled;
    if (before==after) return true;
    node->disableAlphaChannel(after);
    d->record("Layer clipping",[node,before]() mutable {node->disableAlphaChannel(before);},
                         [node,after]() mutable {node->disableAlphaChannel(after);});
    d->refresh();
    return true;
}
bool Document::hasSelection() const { return bool(d->selection); }
bool Document::setSelectionMask(const QImage &coverage) {
    if (coverage.isNull()) {
        clearSelection();
        return true;
    }
    if (coverage.size()!=size() || coverage.format()!=QImage::Format_Alpha8) return false;
    d->image->waitForDone();
    auto candidate=d->newSelection();
    auto mask=candidate->pixelSelection();
    if (mask->pixelSize()!=1) return false;
    const QRect canvas=d->image->bounds();
    // QImage rows can be padded; Krita takes tightly packed coverage bytes.
    // Bound temporary memory and avoid allocating tiles for fully empty strips.
    for (int y=0; y<coverage.height(); y+=64) {
        const int rows=qMin(64,coverage.height()-y);
        const int width=coverage.width();
        QByteArray raw(qsizetype(width)*rows,Qt::Uninitialized);
        auto *out=reinterpret_cast<quint8*>(raw.data());
        for (int row=0; row<rows; ++row)
            std::copy_n(coverage.constScanLine(y+row),width,out+qsizetype(row)*width);
        if (std::any_of(raw.cbegin(),raw.cend(),[](char value){return value!=0;}))
            mask->writeBytes(out,QRect(canvas.x(),canvas.y()+y,width,rows));
    }
    mask->invalidateOutlineCache();
    candidate->updateProjection();
    const auto before=d->selection;
    d->selection=candidate; // Unlike a null image, zero coverage must constrain every edit.
    d->recordSelection("Import selection mask",before);
    return true;
}
QImage Document::selectionMask() const {
    if (!d->selection) return {};
    d->image->waitForDone();
    QImage coverage(size(),QImage::Format_Alpha8);
    if (coverage.isNull()) return {};
    coverage.fill(0);
    const auto source=d->selection->projection();
    for (int y=0;y<coverage.height();y+=64) {
        const int rows=qMin(64,coverage.height()-y),width=coverage.width();
        QByteArray raw(qsizetype(width)*rows,Qt::Uninitialized);
        source->readBytes(reinterpret_cast<quint8*>(raw.data()),QRect(0,y,width,rows));
        const auto *in=reinterpret_cast<const quint8*>(raw.constData());
        for (int row=0;row<rows;++row)
            std::copy_n(in+qsizetype(row)*width,width,coverage.scanLine(y+row));
    }
    return coverage;
}
bool Document::selectRectangle(const QRect &rect, const SelectionOptions &options) {
    if (!rect.isValid() || !d->acceptsSelectionOptions(options)) return false;
    const QRect bounded = rect.intersected(d->image->bounds());
    if (bounded.isEmpty()) return false;
    d->image->waitForDone();
    auto selected=d->newSelection();
    selected->pixelSelection()->select(bounded);
    return d->commitSelection(selected,"Select rectangle",options);
}
bool Document::selectPath(const QPainterPath &path, const QString &label, const SelectionOptions &options) {
    if (!d->acceptsSelectionOptions(options)) return false;
    QPainterPath canvas; canvas.addRect(QRectF(d->image->bounds()));
    const QPainterPath clipped=path.intersected(canvas);
    if (clipped.isEmpty()) return false;
    d->image->waitForDone();
    KisSelectionSP selected=d->newSelection();
    auto pixels=selected->pixelSelection();
    KisPainter painter(pixels);
    painter.setPaintColor(KoColor(Qt::black,pixels->colorSpace()));
    painter.setAntiAliasPolygonFill(options.antialias && options.featherPixels==0);
    painter.setFillStyle(KisPainter::FillStyleForegroundColor);
    painter.setStrokeStyle(KisPainter::StrokeStyleNone);
    painter.fillPainterPath(clipped);
    painter.end();
    return d->commitSelection(selected,label,options);
}
bool Document::selectEllipse(const QRectF &rect, const SelectionOptions &options) {
    if (!rect.isValid() || !qIsFinite(rect.x()) || !qIsFinite(rect.y()) ||
        !qIsFinite(rect.width()) || !qIsFinite(rect.height()) ||
        qAbs(rect.x())>32768 || qAbs(rect.y())>32768 ||
        rect.width()>65536 || rect.height()>65536) return false;
    QPainterPath path; path.addEllipse(rect);
    return selectPath(path,"Select ellipse",options);
}
bool Document::selectPolygon(const QVector<QPointF> &points, const SelectionOptions &options) {
    if (points.size()<3 || points.size()>8192) return false;
    for (const auto &point:points)
        if (!qIsFinite(point.x()) || !qIsFinite(point.y()) ||
            qAbs(point.x())>32768 || qAbs(point.y())>32768) return false;
    QPainterPath path; path.setFillRule(Qt::OddEvenFill);
    path.addPolygon(QPolygonF(points)); path.closeSubpath();
    return selectPath(path,"Select lasso",options);
}
bool Document::selectContiguous(const QPoint &seed, int tolerance, bool sampleMerged,
                                const SelectionOptions &options, int closeGapPixels) {
    return selectColorInternal(seed,tolerance,sampleMerged,options,true,closeGapPixels);
}
bool Document::selectSimilarColor(const QPoint &seed, int tolerance, bool sampleMerged,
                                  const SelectionOptions &options) {
    return selectColorInternal(seed,tolerance,sampleMerged,options,false,0);
}
bool Document::selectColorInternal(const QPoint &seed, int tolerance, bool sampleMerged,
                                   const SelectionOptions &options, bool contiguous, int closeGapPixels) {
    if (closeGapPixels<0 || closeGapPixels>32) return false;
    if (!d->image->bounds().contains(seed) || tolerance<0 || tolerance>255 ||
        !d->valid(d->active) || !d->acceptsSelectionOptions(options)) return false;
    d->image->waitForDone();
    KisPaintDeviceSP reference=sampleMerged ? d->image->projection() : d->layers[d->active]->paintDevice();
    if (!reference) return false;
    KisSelectionSP candidate=d->newSelection();
    auto mask=candidate->pixelSelection();
    KisFillPainter painter;
    painter.setFillThreshold(tolerance);
    painter.setCloseGap(closeGapPixels);
    painter.setOpacitySpread(100);
    painter.setWidth(size().width());
    painter.setHeight(size().height());
    // Do not use the previous mask as a search boundary: the combination
    // operation takes place afterward and can include new areas.
    painter.setUseSelectionAsBoundary(false);
    if (contiguous) {
        painter.createFloodSelection(mask,seed.x(),seed.y(),reference,{});
    } else {
        painter.createSimilarColorsSelection(mask,reference->pixel(seed),reference,d->image->bounds(),{});
    }
    return d->commitSelection(candidate,contiguous?"Magic wand":"Select similar color",options,true);
}
bool Document::featherSelection(int radius) {
    if (!d->selection || radius<1 || radius>64 || selectionBounds().isEmpty()) return false;
    d->image->waitForDone();
    KisSelectionSP candidate=new KisSelection(*d->selection);
    SelectionOptions options; options.featherPixels=radius;
    return d->commitSelection(candidate,"Feather selection",options);
}
QPainterPath Document::selectionOutline() const {
    QPainterPath path;
    if (!d->selection || selectionBounds().isEmpty()) return path;
    path.setFillRule(Qt::OddEvenFill);
    for (const auto &polygon:d->selection->pixelSelection()->outline()) {
        path.addPolygon(QPolygonF(polygon)); path.closeSubpath();
    }
    return path;
}
void Document::selectAll() { selectRectangle(d->image->bounds()); }
void Document::clearSelection() {
    if (!d->selection) return;
    const auto before=d->selection;
    d->selection=KisSelectionSP();
    d->recordSelection("Deselect",before);
}
bool Document::invertSelection() {
    if (!d->selection) return false;
    d->image->waitForDone();
    const auto before=d->selection;
    // Krita's inversion also inverts the infinite default pixel. The adapter
    // exposes canvas-bounded masks: materialize the native result on a fresh
    // zero-default selection so exact bounds, painting and project I/O agree.
    KisSelectionSP inverted=new KisSelection(*before);
    inverted->pixelSelection()->invert();
    inverted->updateProjection();
    KisSelectionSP bounded=d->newSelection();
    const QRect canvas=d->image->bounds();
    const auto source=inverted->projection();
    KisPixelSelectionSP target=bounded->pixelSelection();
    for (int y=canvas.top(); y<=canvas.bottom(); y+=64) {
        const QRect strip(canvas.left(),y,canvas.width(),qMin(64,canvas.bottom()-y+1));
        QByteArray coverage(qsizetype(strip.width())*strip.height(),Qt::Uninitialized);
        source->readBytes(reinterpret_cast<quint8*>(coverage.data()),strip);
        if (std::any_of(coverage.cbegin(),coverage.cend(),[](char value){return value!=0;}))
            target->writeBytes(reinterpret_cast<const quint8*>(coverage.constData()),strip);
    }
    target->invalidateOutlineCache();
    bounded->updateProjection();
    d->selection=bounded;
    d->recordSelection("Invert selection",before);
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
bool Document::fill(const QColor &color, int opacity) {
    return paintRegion(color,opacity,RegionPaintMode::Fill);
}
bool Document::paintRegion(const QColor &color,int opacity,RegionPaintMode mode) {
    if (!color.isValid() || opacity < 0 || opacity > 100 || !d->paintable(d->active)) return false;
    auto node = d->layers[d->active];
    if (!node->isEditable(true)) return false;
    QString composite;
    switch (mode) {
    case RegionPaintMode::Fill: composite=COMPOSITE_OVER; break;
    case RegionPaintMode::Erase: composite=COMPOSITE_ERASE; break;
    case RegionPaintMode::Behind: composite=COMPOSITE_BEHIND; break;
    default: return false;
    }
    if (mode!=RegionPaintMode::Fill && node->alphaLocked()) return false;
    QRect area = d->selection ? selectionBounds() : d->image->bounds();
    if (area.isEmpty() || opacity == 0 || color.alpha() == 0) return true;
    d->image->waitForDone();
    KisTransaction transaction(node->paintDevice());
    KisFillPainter painter(node->paintDevice(), d->selection);
    QColor opaque = color; opaque.setAlpha(255);
    painter.setOpacityF(opacity / 100.0 * color.alphaF());
    painter.setCompositeOpId(composite);
    painter.setChannelFlags(node->channelLockFlags());
    painter.fillSelection(area, KoColor(opaque, node->paintDevice()->colorSpace()));
    painter.end();
    d->record(mode==RegionPaintMode::Erase?"Erase region":mode==RegionPaintMode::Behind?"Fill behind":"Fill",
              {},{},transaction.endAndTake());
    node->setDirty(area);
    d->image->waitForDone();
    return true;
}
bool Document::floodFill(const QPoint &seed, const QColor &color, int threshold,
                         bool sampleMerged, int opacity, int closeGapPixels) {
    if (closeGapPixels<0 || closeGapPixels>32) return false;
    if (!d->paintable(d->active) || !d->image->bounds().contains(seed) || !color.isValid()
        || threshold < 0 || threshold > 255 || opacity < 0 || opacity > 100) return false;
    auto node = d->layers[d->active];
    if (!node->isEditable(true)) return false;
    if (opacity == 0 || color.alpha() == 0 || selectionCoverage(seed) == 0) return true;
    d->image->waitForDone();
    auto device = node->paintDevice();
    KisTransaction transaction(device);
    KisFillPainter painter(device, d->selection);
    QColor opaque = color; opaque.setAlpha(255);
    painter.setPaintColor(KoColor(opaque, device->colorSpace()));
    painter.setOpacityF(opacity / 100.0 * color.alphaF());
    painter.setCompositeOpId(COMPOSITE_OVER);
    painter.setChannelFlags(node->channelLockFlags());
    painter.setWidth(size().width());
    painter.setHeight(size().height());
    painter.setFillThreshold(threshold);
    painter.setCloseGap(closeGapPixels);
    painter.setOpacitySpread(100);
    painter.setUseCompositing(true);
    painter.setUseSelectionAsBoundary(hasSelection());
    painter.fillColor(seed.x(), seed.y(), sampleMerged ? d->image->projection() : device);
    painter.end();
    d->record("Bucket fill",{},{},transaction.endAndTake());
    node->setDirty(d->image->bounds());
    d->image->waitForDone();
    return true;
}
// All three transforms extract the same bounded native mask/pixels and
// converge on a single native transaction, or on a disposable image clone.
struct Document::SelectionMapping {
    enum Kind { Affine, Perspective, Mesh } kind = Affine;
    QPointF offset;
    qreal sx=1, sy=1, angle=0;
    QTransform perspective;
    QVector<QPointF> targets;
    QString label;
    bool implicitWholeLayer=false, smooth=false;
    QSize nodes{3,3};
};
bool Document::transformSelection(QPointF translation, qreal scaleX, qreal scaleY,
                                  qreal clockwiseDegrees) {
    return transformSelectionInternal(translation,scaleX,scaleY,clockwiseDegrees,nullptr);
}
QImage Document::previewSelectionTransform(QPointF translation, qreal scaleX, qreal scaleY,
                                            qreal clockwiseDegrees) {
    QImage preview;
    if (!transformSelectionInternal(translation,scaleX,scaleY,clockwiseDegrees,&preview)) return {};
    return preview;
}
bool Document::transformRasterSelection(QPointF translation,qreal scale,qreal degrees,bool smooth) {
    return transformSelectionInternal(translation,scale,scale,degrees,nullptr,false,smooth);
}
bool Document::transformSelectionInternal(QPointF translation, qreal scaleX, qreal scaleY,
                                          qreal clockwiseDegrees, QImage *preview,bool implicitWholeLayer,bool smooth) {
    if (!d->paintable(d->active) || !d->selection ||
        !validTransform(translation,scaleX,scaleY,clockwiseDegrees,0.01,5)) return false;
    const QRect source = selectionBounds();
    auto node = d->layers[d->active];
    if (source.isEmpty() || !node->isEditable(true) || node->alphaLocked()) return false;
    const qreal angle = qDegreesToRadians(std::fmod(clockwiseDegrees, 360.0));
    if (scaleX == 1 && scaleY == 1 && angle == 0 && translation.isNull()) {
        if (preview) *preview=projection();
        return true;
    }
    const QPointF pivot = QRectF(source).center();
    QTransform linear = QTransform::fromScale(scaleX, scaleY);
    QTransform rotation; rotation.rotateRadians(angle);
    linear *= rotation;
    const QPointF offset = pivot + translation - linear.map(pivot);
    QTransform matrix = linear * QTransform::fromTranslate(offset.x(), offset.y());
    const QRectF mapped = matrix.mapRect(QRectF(source));
    if (mapped.width() * mapped.height() > 67108864.0) return false;

    SelectionMapping mapping;
    mapping.offset=offset; mapping.sx=scaleX; mapping.sy=scaleY; mapping.angle=angle;
    mapping.smooth=smooth;
    mapping.implicitWholeLayer=implicitWholeLayer;
    mapping.label=implicitWholeLayer?QStringLiteral("Transform layer"):QStringLiteral("Transform selection");
    return applySelectionMapping(mapping,preview);
}
QRect Document::activePixelBounds() const {
    if (!d->paintable(d->active)) return {};
    if (d->selection) return selectionBounds();
    d->image->waitForDone();
    return d->layers[d->active]->paintDevice()->exactBounds().intersected(d->image->bounds());
}
bool Document::transformActivePixels(QPointF translation,qreal sx,qreal sy,qreal degrees) {
    return transformActivePixelsInternal(translation,sx,sy,degrees,nullptr);
}
QImage Document::previewActivePixels(QPointF translation,qreal sx,qreal sy,qreal degrees) {
    QImage preview;
    if (!transformActivePixelsInternal(translation,sx,sy,degrees,&preview)) return {};
    return preview;
}
bool Document::transformActivePixelsInternal(QPointF translation,qreal sx,qreal sy,qreal degrees,QImage *preview) {
    if (d->selection) return transformSelectionInternal(translation,sx,sy,degrees,preview);
    const QRect bounds=activePixelBounds();
    if (bounds.isEmpty()) return false;
    QScopedValueRollback<KisSelectionSP> restore(d->selection);
    auto mask=d->newSelection();mask->pixelSelection()->select(bounds);mask->updateProjection();
    d->selection=mask;
    return transformSelectionInternal(translation,sx,sy,degrees,preview,true);
}
QVector<QPointF> Document::deformationPoints(const QRectF &bounds, SelectionDeformation mode) {
    if (bounds.isEmpty()) return {};
    const int n=mode==SelectionDeformation::Perspective?2:
                mode==SelectionDeformation::BezierMesh?3:0;
    QVector<QPointF> points;
    for (int y=0;y<n;++y) for (int x=0;x<n;++x)
        points.append(bounds.topLeft()+QPointF(bounds.width()*x/(n-1),bounds.height()*y/(n-1)));
    return points;
}
bool Document::deformSelection(SelectionDeformation mode, const QVector<QPointF> &targets) {
    return deformSelectionInternal(mode,targets,nullptr);
}
QImage Document::previewSelectionDeformation(SelectionDeformation mode, const QVector<QPointF> &targets) {
    QImage preview;
    if (!deformSelectionInternal(mode,targets,&preview)) return {};
    return preview;
}
bool Document::deformMesh(const QVector<QPointF> &targets,QSize nodes) {
    return deformSelectionInternal(SelectionDeformation::BezierMesh,targets,nullptr,nodes);
}
bool Document::deformSelectionInternal(SelectionDeformation mode, const QVector<QPointF> &targets,
                                       QImage *preview,QSize nodes) {
    if (!d->paintable(d->active) || !d->selection) return false;
    const auto node=d->layers[d->active];
    const QRectF source(selectionBounds());
    if (source.width()<2 || source.height()<2 || !node->isEditable(true) || node->alphaLocked()) return false;
    if (mode==SelectionDeformation::Perspective) nodes=QSize(2,2);
    else if (mode!=SelectionDeformation::BezierMesh || nodes.width()<3 || nodes.height()<3 ||
             nodes.width()>13 || nodes.height()>13) return false;
    const int nx=nodes.width(),ny=nodes.height();
    QVector<QPointF> original;
    for (int y=0;y<ny;++y) for (int x=0;x<nx;++x)
        original.append(source.topLeft()+QPointF(source.width()*x/(nx-1),source.height()*y/(ny-1)));
    if (original.isEmpty() || original.size()!=targets.size()) return false;
    if (targets==original) {
        if (preview) *preview=projection();
        return true;
    }
    for (int i=0;i<targets.size();++i)
        if (!finitePoint(targets[i]) || qAbs(targets[i].x()-original[i].x())>RasterResolution::MaxSide ||
            qAbs(targets[i].y()-original[i].y())>RasterResolution::MaxSide) return false;
    // Reject crossed, collapsed and reversed cells. The mesh keeps the
    // native default tangent lengths: don't permit compressed neighboring
    // nodes to cross those tangent handles along their primary axis.
    const qreal minCross=source.width()*source.height()/(nx-1)/(ny-1)*0.005;
    for (int y=0;y<ny-1;++y) for (int x=0;x<nx-1;++x) {
        const int i=y*nx+x;
        const QPointF cell[]={targets[i],targets[i+1],targets[i+nx+1],targets[i+nx]};
        for (int j=0;j<4;++j) {
            const QPointF a=cell[(j+1)%4]-cell[j],b=cell[(j+2)%4]-cell[(j+1)%4];
            if (a.x()*b.y()-a.y()*b.x()<minCross) return false;
        }
        if (nx>=3 && (cell[1].x()-cell[0].x()<source.width()*0.36/(nx-1) ||
                      cell[2].x()-cell[3].x()<source.width()*0.36/(nx-1) ||
                      cell[3].y()-cell[0].y()<source.height()*0.36/(ny-1) ||
                      cell[2].y()-cell[1].y()<source.height()*0.36/(ny-1))) return false;
    }
    SelectionMapping mapping;
    mapping.nodes=nodes;
    mapping.targets=targets;
    const auto reasonable=[](QRectF bounds) {
        return finitePoint(bounds.topLeft()) && finitePoint(bounds.bottomRight()) &&
               bounds.width()>0 && bounds.height()>0 &&
               bounds.width()*bounds.height()<=67108864.0 &&
               bounds.width()<=32768 && bounds.height()<=32768;
    };
    if (nx==2) {
        mapping.kind=SelectionMapping::Perspective;
        mapping.label=QStringLiteral("Perspective selection");
        QPolygonF from; from << original[0] << original[1] << original[3] << original[2];
        QPolygonF to; to << targets[0] << targets[1] << targets[3] << targets[2];
        if (!QTransform::quadToQuad(from,to,mapping.perspective)) return false;
        // The native sampler grows source bounds by one pixel. Prevent a
        // projective horizon even in this padding, not just in the quad.
        const auto padded=source.adjusted(-2,-2,2,2);
        const auto &m=mapping.perspective;
        const qreal centerW=m.m13()*source.center().x()+m.m23()*source.center().y()+m.m33();
        if (!qIsFinite(centerW) || qFuzzyIsNull(centerW)) return false;
        for (const auto &point: {padded.topLeft(),padded.topRight(),padded.bottomLeft(),padded.bottomRight()}) {
            const qreal w=(m.m13()*point.x()+m.m23()*point.y()+m.m33())/centerW;
            if (!qIsFinite(w) || w<0.025) return false;
        }
        if (!reasonable(m.mapRect(padded))) return false;
    } else {
        mapping.kind=SelectionMapping::Mesh;
        mapping.label=QStringLiteral("Mesh selection");
        KisBezierTransformMesh mesh(source,nodes);
        for (int y=0;y<ny;++y) for (int x=0;x<nx;++x) {
            auto &node=mesh.node(x,y);
            node.translate(targets[y*nx+x]-node.node);
        }
        if (!reasonable(mesh.dstBoundingRect())) return false;
    }
    return applySelectionMapping(mapping,preview);
}
bool Document::applySelectionMapping(const SelectionMapping &mapping, QImage *preview) {
    const QRect source=selectionBounds();
    auto node=d->layers[d->active];
    d->image->waitForDone();
    auto device = node->paintDevice();
    // Materialize the bounded mask. Inverted selections can otherwise have
    // a nonzero default pixel that would extend beyond the canvas.
    KisSelectionSP cutMask = d->newSelection();
    KisPainter::copyAreaOptimized(source.topLeft(), d->selection->projection(),
                                  cutMask->pixelSelection(), source);
    cutMask->pixelSelection()->invalidateOutlineCache();
    cutMask->updateProjection();
    KisPaintDeviceSP pixels = new KisPaintDevice(device->colorSpace());
    KisPainter::copyAreaOptimized(source.topLeft(), device, pixels, source, cutMask);
    KisSelectionSP transformed = d->newSelection();
    KisPainter::copyAreaOptimized(source.topLeft(), cutMask->projection(),
                                  transformed->pixelSelection(), source);
    // Native workers transform temporary data first; a failed operation
    // leaves the original layer untouched.
    if (mapping.kind==SelectionMapping::Affine) {
        auto *filter = KisFilterStrategyRegistry::instance()->value(mapping.smooth?"Bilinear":"NearestNeighbor");
        if (!filter) return false;
        KisTransformWorker pixelWorker(pixels,mapping.sx,mapping.sy,0,0,mapping.angle,
                                       mapping.offset.x(),mapping.offset.y(),{},filter);
        KisTransformWorker maskWorker(transformed->pixelSelection(),mapping.sx,mapping.sy,0,0,mapping.angle,
                                      mapping.offset.x(),mapping.offset.y(),{},filter);
        if (mapping.sx<0 || mapping.sy<0) {
            pixelWorker.setForceSubPixelTranslation(true);
            maskWorker.setForceSubPixelTranslation(true);
        }
        if (!pixelWorker.run() || !maskWorker.run()) return false;
    } else if (mapping.kind==SelectionMapping::Perspective) {
        pixels->setDefaultBounds(new KisDefaultBounds(d->image));
        KisPerspectiveTransformWorker pixelWorker(pixels,mapping.perspective,true,{});
        KisPerspectiveTransformWorker maskWorker(transformed->pixelSelection(),mapping.perspective,true,{});
        pixelWorker.run();
        maskWorker.run();
    } else {
        KisBezierTransformMesh mesh(QRectF(source),mapping.nodes);
        for (int y=0;y<mapping.nodes.height();++y) for (int x=0;x<mapping.nodes.width();++x) {
            auto &node=mesh.node(x,y);
            node.translate(mapping.targets[y*mapping.nodes.width()+x]-node.node);
        }
        KisPaintDeviceSP warped=new KisPaintDevice(device->colorSpace());
        auto warpedMask=d->newSelection();
        mesh.transformMesh(pixels,warped);
        mesh.transformMesh(transformed->pixelSelection(),warpedMask->pixelSelection());
        pixels=warped;
        transformed=warpedMask;
    }
    transformed->pixelSelection()->invalidateOutlineCache();
    transformed->updateProjection();
    const QRect target = transformed->selectedExactRect().intersected(d->image->bounds());
    KisSelectionSP bounded = d->newSelection();
    if (!target.isEmpty()) KisPainter::copyAreaOptimized(target.topLeft(),
        transformed->projection(), bounded->pixelSelection(), target);
    bounded->pixelSelection()->invalidateOutlineCache();
    bounded->updateProjection();

    auto apply=[&](KisPaintDeviceSP destination) {
        destination->clearSelection(cutMask);
        if (!target.isEmpty()) {
            KisPainter painter(destination);
            painter.setCompositeOpId(COMPOSITE_OVER);
            painter.bitBlt(target.topLeft(), pixels, target);
            painter.end();
        }
    };
    if (preview) {
        KisImageSP clone=d->image->clone();
        clone->waitForDone();
        auto previewNode=clone->rootLayer()->at(d->active);
        if (!previewNode || !previewNode->paintDevice()) return false;
        apply(previewNode->paintDevice());
        previewNode->setDirty(source.united(target));
        clone->refreshGraphAsync();
        clone->waitForDone();
        *preview=clone->projection()->convertToQImage(nullptr,clone->bounds());
        return !preview->isNull();
    }
    const KisSelectionSP before=mapping.implicitWholeLayer?KisSelectionSP():d->selection;
    KisTransaction transaction(device);
    apply(device);
    d->selection = mapping.implicitWholeLayer?KisSelectionSP():bounded;
    d->recordSelection(mapping.label,before,transaction.endAndTake());
    node->setDirty(source.united(target));
    d->image->waitForDone();
    return true;
}
bool Document::initializeBrushPresets() {
    if (!initializeNativeBrushResources()) return false;
    QMap<QString, KisPaintOpPresetSP> catalog;
    KisResourceModel model(ResourceType::PaintOpPresets);
    for (int row = 0; row < model.rowCount(); ++row) {
        auto preset = model.resourceForIndex(model.index(row, 0)).dynamicCast<KisPaintOpPreset>();
        if (!supportedPreset(preset)) continue;
        const QString hash = preset->md5Sum();
        if (!hash.isEmpty()) catalog.insert("preset:" + hash, preset);
    }
    d->presets = catalog;
    return !catalog.isEmpty();
}
QString Document::brushPresetEngine(const QString &id) const {
    const auto preset=d->presets.value(id);
    return preset?preset->paintOp().id():QString{};
}
bool Document::setCloneSource(QPointF point,bool merged) {
    if(d->pendingStroke||!finitePoint(point)||point.x()<0||point.y()<0||
       point.x()>=size().width()||point.y()>=size().height()||
       (!merged&&(d->active<0||d->active>=d->layers.size())))return false;
    d->cloneAnchor=point;
    d->cloneMerged=merged;
    d->cloneLayer=merged?KisNodeWSP{}:KisNodeWSP(d->layers[d->active].data());
    return true;
}
int Document::cloneSourceLayer() const {
    if(!d->cloneAnchor||d->cloneMerged)return -1;
    const KisNodeSP source=d->cloneLayer;
    if(!source)return -1;
    for(int i=0;i<d->layers.size();++i)
        if(d->layers[i].data()==source.data())return i;
    return -1;
}
bool Document::cloneSourceMerged() const {return d->cloneAnchor.has_value()&&d->cloneMerged;}
std::optional<QPointF> Document::cloneSource() const {
    return d->cloneMerged||cloneSourceLayer()>=0?d->cloneAnchor:std::nullopt;
}
QVector<NativeBrushPreset> Document::brushPresets(bool favoritesOnly) const {
    QVector<NativeBrushPreset> result;
    const auto favorites = savedFavorites();
    for (auto it = d->presets.cbegin(); it != d->presets.cend(); ++it) {
        const bool favorite = favorites.contains(it.key());
        if (favoritesOnly && !favorite) continue;
        result.append({it.key(), it.value()->name(), it.value()->paintOp().id(),
                       it.value()->image(), favorite,eraserEngine(it.value()->paintOp().id()),it.value()->hasMaskingPreset()});
    }
    std::sort(result.begin(),result.end(),[](const NativeBrushPreset &a,const NativeBrushPreset &b){
        const int order=a.name.compare(b.name,Qt::CaseInsensitive);
        return order==0?a.id<b.id:order<0;
    });
    return result;
}
bool Document::setBrushFavorite(const QString &id, bool favorite) {
    if (!d->presets.contains(id)) return false;
    auto favorites = savedFavorites();
    favorites.removeAll(id);
    if (favorite) favorites.append(id);
    auto settings=favoriteSettings();
    settings.setValue("brushes/favorites", favorites);
    settings.sync();
    return settings.status() == QSettings::NoError;
}
QVector<NativeBrushPreset> Document::recentBrushPresets() const {
    const auto ids=favoriteSettings().value("brushes/recent").toStringList();
    const auto favorites=savedFavorites();
    QVector<NativeBrushPreset> result;
    for (const auto &id:ids) {
        const auto preset=d->presets.value(id);
        if (preset) result.append({id,preset->name(),preset->paintOp().id(),preset->image(),favorites.contains(id),eraserEngine(preset->paintOp().id()),preset->hasMaskingPreset()});
    }
    return result;
}
bool Document::rememberBrushPreset(const QString &id) {
    if (!d->presets.contains(id)) return false;
    auto settings=favoriteSettings();
    auto ids=settings.value("brushes/recent").toStringList();
    ids.removeAll(id);ids.prepend(id);
    while (ids.size()>16) ids.removeLast();
    settings.setValue("brushes/recent",ids);settings.sync();
    return settings.status()==QSettings::NoError;
}
std::optional<BrushPresetOptions> Document::brushPresetOptions(const QString &id) const {
    const auto preset=d->presets.value(id);
    if (!supportedPreset(preset)) return std::nullopt;
    return readBrushOptions(preset);
}
QVector<BrushTexture> Document::brushTextures() const {
    QVector<BrushTexture> textures;
    if(d->presets.isEmpty())return textures;
    KisResourceModel model(ResourceType::Patterns);
    for(int i=0;i<model.rowCount();++i) {
        auto pattern=model.resourceForIndex(model.index(i,0)).dynamicCast<KoPattern>();
        if(pattern && pattern->valid()&&!pattern->md5Sum().isEmpty())
            textures.append({pattern->md5Sum(),pattern->name(),pattern->pattern().scaled(48,48,Qt::KeepAspectRatio,Qt::SmoothTransformation)});
    }
    std::sort(textures.begin(),textures.end(),[](const BrushTexture &a,const BrushTexture &b){return a.name.compare(b.name,Qt::CaseInsensitive)<0;});
    return textures;
}
QVector<qreal> Document::pressureCurveSamples(const QVector<QPointF> &points) {
    return validPressureCurve(points)?KisCubicCurve(points).floatTransfer(65):QVector<qreal>{};
}
QVector<BrushTip> Document::brushTips() const {
    QVector<BrushTip> result;
    if(d->presets.isEmpty())return result;
    KisResourceModel model(ResourceType::Brushes);
    for(int row=0;row<model.rowCount();++row) {
        auto tip=model.resourceForIndex(model.index(row,0)).dynamicCast<KisPngBrush>();
        if(tip&&tip->valid()&&!tip->md5Sum().isEmpty())
            result.append({tip->md5Sum(),tip->name(),tip->brushTipImage().scaled(48,48,Qt::KeepAspectRatio,Qt::SmoothTransformation)});
    }
    std::sort(result.begin(),result.end(),[](const BrushTip &a,const BrushTip &b){return a.name.compare(b.name,Qt::CaseInsensitive)<0;});
    return result;
}
QString Document::importBrushTip(const QString &pngPath,bool alphaOnly) {
    if(!initializeNativeBrushResources()||!pngPath.endsWith(".png",Qt::CaseInsensitive))return {};
    QFile input(pngPath);
    if(!input.open(QIODevice::ReadOnly)||input.size()<=0||input.size()>16*1024*1024)return {};
    QImageReader reader(&input,"PNG");
    const auto dimensions=reader.size();
    if(!dimensions.isValid()||dimensions.width()>2048||dimensions.height()>2048)return {};
    auto source=reader.read().convertToFormat(QImage::Format_ARGB32);
    if(source.isNull()||source.size()!=dimensions)return {};
    QImage mask(source.size(),QImage::Format_Grayscale8);
    bool ink=false;
    for(int y=0;y<source.height();++y) {
        const auto *src=reinterpret_cast<const QRgb*>(source.constScanLine(y));
        auto *dst=mask.scanLine(y);
        for(int x=0;x<source.width();++x) {
            const int coverage=alphaOnly?qAlpha(src[x]):((255-qGray(src[x]))*qAlpha(src[x])+127)/255;
            dst[x]=uchar(255-coverage);ink=ink||coverage>0;
        }
    }
    if(!ink)return {};
    const auto name=QFileInfo(pngPath).completeBaseName().left(128);
    mask.setText("brush_name",name);
    QBuffer buffer;buffer.open(QIODevice::ReadWrite);
    if(!mask.save(&buffer,"PNG")||!buffer.seek(0))return {};
    const auto filename="Rebuild-tip-"+QUuid::createUuid().toString(QUuid::WithoutBraces)+".png";
    KisResourceModel model(ResourceType::Brushes);
    auto stored=model.importResource(filename,&buffer,false).dynamicCast<KisPngBrush>();
    return stored&&stored->valid()?stored->md5Sum():QString{};
}
QString Document::createBrushVariant(const QString &id,const QString &name,const BrushPresetOptions &options) {
    if(name.trimmed().isEmpty()||name.size()>128) return {};
    auto preset=editedPreset(d->presets.value(id),options);
    if(!preset)return {};
    preset->setName(name.trimmed());
    QBuffer buffer;buffer.open(QIODevice::ReadWrite);
    if(!preset->saveToDevice(&buffer)||!buffer.seek(0))return {};
    const auto filename="Rebuild-"+QUuid::createUuid().toString(QUuid::WithoutBraces)+".kpp";
    KisResourceModel model(ResourceType::PaintOpPresets);
    auto stored=model.importResource(filename,&buffer,false).dynamicCast<KisPaintOpPreset>();
    if(!supportedPreset(stored)||stored->md5Sum().isEmpty())return {};
    const QString result="preset:"+stored->md5Sum();d->presets.insert(result,stored);return result;
}
QImage Document::previewBrushVariant(const QString &id,const BrushPresetOptions &options,const Brush &brush) const {
    auto preset=editedPreset(d->presets.value(id),options);
    if(!preset||!validBrush(brush))return {};
    Document sample(320,120);
    sample.d->presets.insert(id,preset);
    Brush style=brush;style.size=qMin(48.0,style.size);
    style.eraser=false;
    const auto engine=preset->paintOp().id();
    if(engine=="duplicate"||engine=="filter") {
        // Give sampling engines real input instead of a blank preview.
        for(int x=0;x<320;x+=20) {
            if(!sample.selectRectangle(QRect(x,0,20,120))||
               !sample.fill((x/20)%2?QColor("#3466a8"):QColor("#f6b44b"))) return {};
        }
        sample.clearSelection();
        if(engine=="duplicate"&&!sample.setCloneSource({10,60}))return {};
    }
    QVector<StrokeSample> points;
    for(int i=0;i<=24;++i)
        points.append({QPointF(30+i*10,60+18*std::sin(i*0.26)),0.15+0.85*i/24.,qreal(i*12)});
    return sample.strokePreset(id,points,style)?sample.projection():QImage{};
}
QString Document::importBrushPreset(const QString &path) {
    const bool mypaint=path.endsWith(".myb",Qt::CaseInsensitive);
    if(!initializeNativeBrushResources()||(!mypaint&&!path.endsWith(".kpp",Qt::CaseInsensitive)))return {};
    QFile file(path);
    if(!file.open(QIODevice::ReadOnly)||file.size()<=0||file.size()>32*1024*1024)return {};
    const auto name=QFileInfo(path).fileName();
    const auto mime=mypaint?"application/x-mypaint-brush":"application/x-krita-paintoppreset";
    auto *loader=KisResourceLoaderRegistry::instance()->loader(ResourceType::PaintOpPresets,mime);
    if(!loader)return {};
    auto candidate=loader->load(name,file,KisGlobalResourcesInterface::instance()).dynamicCast<KisPaintOpPreset>();
    if(!supportedPreset(candidate)||(mypaint&&candidate->paintOp().id()!="mypaintbrush")||!file.seek(0))return {};
    // MyPaint's native reader converts its JSON into native paintop
    // settings. Persist the result in the normal KPP catalog, preserving
    // its settings and preventing extension/filename collisions.
    QBuffer converted;QIODevice *input=&file;
    auto filename=name;
    if(mypaint) {
        if(candidate->image().isNull()) {
            QImage thumbnail(64,64,QImage::Format_ARGB32);thumbnail.fill(Qt::transparent);
            candidate->setImage(thumbnail);
        }
        if(!converted.open(QIODevice::ReadWrite)||!candidate->saveToDevice(&converted)||!converted.seek(0))return {};
        filename="Rebuild-"+QUuid::createUuid().toString(QUuid::WithoutBraces)+".kpp";
        input=&converted;
    }
    KisResourceModel model(ResourceType::PaintOpPresets);
    if(model.importWillOverwriteResource(filename))
        filename="Rebuild-"+QUuid::createUuid().toString(QUuid::WithoutBraces)+".kpp";
    auto stored=model.importResource(filename,input,false).dynamicCast<KisPaintOpPreset>();
    if(!supportedPreset(stored)||stored->md5Sum().isEmpty())return {};
    const QString id="preset:"+stored->md5Sum();d->presets.insert(id,stored);return id;
}
bool Document::exportBrushPreset(const QString &id,const QString &path) const {
    auto original=d->presets.value(id);
    if(!supportedPreset(original)||!path.endsWith(".kpp",Qt::CaseInsensitive))return false;
    auto copy=original->clone().dynamicCast<KisPaintOpPreset>();
    QSaveFile file(path);
    return copy&&file.open(QIODevice::WriteOnly)&&copy->saveToDevice(&file)&&file.commit();
}
QVector<StrokeSample> Document::stabilizeStroke(const QVector<StrokeSample> &samples, int strength) {
    if (samples.size() < 3 || strength <= 0) return samples;
    QVector<StrokeSample> result = samples;
    // Centered, bounded smoothing across the supplied sample batch. Keep
    // endpoint positions and original pressure/time; zero is exact passthrough.
    const int radius = 1 + qBound(0, strength, 100) / 10;
    const qreal amount = qBound(0, strength, 100) / 100.0;
    for (int i = 1; i < samples.size() - 1; ++i) {
        QPointF sum;
        int weightSum = 0;
        for (int j = qMax(0, i-radius); j <= qMin(int(samples.size())-1, i+radius); ++j) {
            int weight = radius + 1 - qAbs(j-i);
            sum += samples[j].position * weight;
            weightSum += weight;
        }
        result[i].position = samples[i].position * (1-amount) + (sum / weightSum) * amount;
    }
    return result;
}
bool Document::setGuide(const GuideSettings &guide) {
    switch (guide.type) {
    case GuideType::None:
        if (!guide.handles.isEmpty()) return false;
        break;
    case GuideType::Straight:
    case GuideType::Infinite:
    case GuideType::Parallel:
        if (guide.handles.size()!=2 || !distinct(guide.handles[0],guide.handles[1])) return false;
        break;
    case GuideType::Perspective:
        if (guide.handles.isEmpty() || guide.handles.size()>3) return false;
        break;
    default: return false;
    }
    const QRectF bounds(QPointF(0,0),QSizeF(size()));
    for (int i=0; i<guide.handles.size(); ++i) {
        const auto &p=guide.handles[i];
        if (!finitePoint(p) || qAbs(p.x())>1000000 || qAbs(p.y())>1000000) return false;
        if (guide.type!=GuideType::Perspective && !bounds.contains(p)) return false;
        for (int j=0; j<i; ++j)
            if (!distinct(p,guide.handles[j])) return false;
    }
    const auto before=d->guide;
    if (before.type==guide.type && before.handles==guide.handles &&
        before.visible==guide.visible && before.snap==guide.snap) return true;
    d->guide=guide;
    auto *impl=d.get();
    d->record("Drawing guide",[impl,before]{impl->guide=before;},
                               [impl,guide]{impl->guide=guide;});
    return true;
}
GuideSettings Document::guide() const { return d->guide; }
bool Document::setSymmetry(const SymmetrySettings &symmetry) {
    const auto &p=symmetry.center;
    if (!finitePoint(p) || p.x()<0 || p.y()<0 || p.x()>size().width() || p.y()>size().height())
        return false;
    const auto before=d->symmetry;
    if (before.center==symmetry.center && before.mirrorX==symmetry.mirrorX &&
        before.mirrorY==symmetry.mirrorY && before.visible==symmetry.visible) return true;
    d->symmetry=symmetry;
    auto *impl=d.get();
    d->record("Symmetry",[impl,before]{impl->symmetry=before;},
                          [impl,symmetry]{impl->symmetry=symmetry;});
    return true;
}
SymmetrySettings Document::symmetry() const { return d->symmetry; }
QVector<QLineF> Document::symmetryAxes() const {
    QVector<QLineF> lines;
    const auto &s=d->symmetry;
    if (!s.visible) return lines;
    if (s.mirrorX) lines.append(QLineF(s.center.x(),0,s.center.x(),size().height()));
    if (s.mirrorY) lines.append(QLineF(0,s.center.y(),size().width(),s.center.y()));
    return lines;
}
QVector<QLineF> Document::guideLines() const {
    QVector<QLineF> lines;
    const auto &g=d->guide;
    if (!g.visible || g.type==GuideType::None) return lines;
    const QRectF bounds(QPointF(0,0),QSizeF(size()));
    const auto append=[&](QPointF p,QPointF direction,bool segment) {
        qreal lo,hi;
        if (clipLine(p,direction,bounds,segment,lo,hi))
            lines.append(QLineF(p+direction*lo,p+direction*hi));
    };
    if (g.type==GuideType::Perspective) {
        // Bounded fan of construction lines for each vanishing point.
        const QVector<QPointF> targets{bounds.topLeft(),bounds.topRight(),bounds.bottomLeft(),
            bounds.bottomRight(),QPointF(bounds.center().x(),0),
            QPointF(bounds.center().x(),bounds.bottom()),QPointF(0,bounds.center().y()),
            QPointF(bounds.right(),bounds.center().y()),bounds.center()};
        for (const auto &vp:g.handles)
            for (const auto &target:targets)
                if (distinct(vp,target)) append(vp,target-vp,false);
    } else {
        const QPointF delta=g.handles[1]-g.handles[0];
        append(g.handles[0],delta,g.type==GuideType::Straight);
        if (g.type==GuideType::Parallel) {
            const QPointF normal(-delta.y(),delta.x());
            const QPointF unit=normal/QLineF(QPointF(),normal).length();
            const qreal step=qMax(1.0,qMin(bounds.width(),bounds.height())/8);
            for (int i=-8;i<=8;++i)
                if (i!=0) append(g.handles[0]+unit*(i*step),delta,false);
        }
    }
    return lines;
}
QVector<QPointF> Document::snapStroke(const QVector<QPointF> &points) const {
    const auto &g=d->guide;
    if (points.isEmpty() || !g.snap || g.type==GuideType::None) return points;
    for (const auto &point:points) if (!finitePoint(point)) return {};
    QPointF anchor, direction;
    if (g.type==GuideType::Perspective) {
        anchor=points.first();
        QPointF initial;
        for (int i=1;i<points.size();++i) {
            if (distinct(anchor,points[i])) { initial=points[i]-anchor; break; }
        }
        if (!distinct(QPointF(),initial)) return points;
        // Choose the closest vanishing direction once for the entire stroke.
        // Absolute cosine supports painting both toward and away from it.
        qreal best=-1;
        for (const auto &vp:g.handles) {
            const QPointF candidate=vp-anchor;
            if (!distinct(vp,anchor)) continue;
            const qreal score=qAbs(dot(initial,candidate))/QLineF(QPointF(),candidate).length();
            if (score>best) { best=score; direction=candidate; }
        }
        if (best<0) return points;
    } else {
        anchor=g.type==GuideType::Parallel ? points.first() : g.handles[0];
        direction=g.handles[1]-g.handles[0];
    }
    qreal lo,hi;
    if (!clipLine(anchor,direction,QRectF(QPointF(0,0),QSizeF(size())),
                  g.type==GuideType::Straight,lo,hi)) return points;
    QVector<QPointF> result;
    result.reserve(points.size());
    const qreal lengthSquared=dot(direction,direction);
    for (const auto &p:points) {
        const qreal t=qBound(lo,dot(p-anchor,direction)/lengthSquared,hi);
        result.append(anchor+direction*t);
    }
    return result;
}
bool Document::beginStroke(const QString &id,const Brush &brush,int stabilization) {
    if (d->pendingStroke || !d->paintable(d->active) || !validBrush(brush) ||
        stabilization<0 || stabilization>100 || (!id.isEmpty()&&!d->presets.contains(id))) return false;
    const auto engine=brushPresetEngine(id);
    if(brush.eraser&&!id.isEmpty()&&!eraserEngine(engine))return false;
    if(engine=="duplicate"&&!cloneSource())return false;
    auto node=d->layers[d->active];
    if (!node->visible() || !node->isEditable(true)) return false;
    auto session=std::make_unique<PendingStroke>();
    session->presetId=id;session->brush=brush;session->stabilization=stabilization;
    session->noInk=brush.opacity==0 || (d->selection && selectionBounds().isEmpty());
    if (!session->noInk) {
        d->image->waitForDone();
        session->image=d->image->clone();
        session->image->refreshGraphAsync();
        session->image->waitForDone();
        session->node=session->image->rootLayer()->at(d->active);
        if (!session->node || !session->node->paintDevice()) return false;
        session->work=session->node->paintDevice();
        if (!id.isEmpty()) {
            auto preset=d->presets.value(id)->cloneWithResourcesSnapshot(
                KisGlobalResourcesInterface::instance(),{},{});
            if (!supportedPreset(preset)) return false;
            // Preserve the native preset's sensors/spacing and keep the
            // initialized paint op alive until the entire gesture ends.
            preset->settings()->setProperty("PaintOpAction",1);
            preset->settings()->setPaintOpSize(brush.size);
            // Marker writes directly to its paint device; Experiment replaces
            // its entire shape. Keep their native dabs on a transparent device
            // and composite their union with selection, opacity and alpha lock.
            const bool masked=preset->hasMaskingPreset();
            const bool isolated=masked||engine=="roundmarker"||engine=="experimentbrush";
            if(isolated) {
                session->isolatedDabs=new KisPaintDevice(session->work->colorSpace());
                session->isolatedDabs->setDefaultBounds(session->work->defaultBounds());
            }
            if(masked)session->maskRenderer=std::make_unique<KisMaskingBrushRenderer>(
                session->isolatedDabs,preset->settings()->maskingBrushCompositeOp());
            // Both primary and secondary dabs use native indirect painting.
            const qreal opacity=isolated?1.0:brush.opacity/100.0;
            preset->settings()->setPaintOpOpacity(opacity);
            preset->settings()->setEraserMode(brush.eraser&&!isolated);
            const QString composite=masked?preset->settings()->indirectPaintingCompositeOp():
                isolated?COMPOSITE_OVER:brush.eraser?COMPOSITE_ERASE:
                (engine=="deformbrush"||engine=="duplicate"||engine=="filter")?COMPOSITE_COPY:COMPOSITE_OVER;
            preset->settings()->setPaintOpCompositeOp(composite);
            if(engine=="duplicate") {
                // Sample a committed node (including the root projection)
                // rather than the changing preview image.
                auto settings=preset->settings();
                settings->setProperty("Duplicateop/CloneFromProjection",false);
                settings->setProperty("Duplicateop/MoveSourcePoint",true);
                settings->setProperty("Duplicateop/ResetSourcePoint",true);
                session->cloneNode=d->cloneMerged?KisNodeSP(d->image->rootLayer()):KisNodeSP(d->cloneLayer);
                if(!session->cloneNode)return false;
                settings->mousePressEvent(KisPaintInformation(*d->cloneAnchor,1),Qt::ControlModifier,
                                          KisNodeWSP(session->cloneNode));
                session->clone=true;
            }
            session->painter=std::make_unique<KisPainter>(
                masked?session->maskRenderer->strokeDevice():isolated?session->isolatedDabs:session->work,
                isolated?KisSelectionSP{}:d->selection);
            auto &painter=*session->painter;
            painter.setRunnableStrokeJobsInterface(&session->runner);
            painter.setMirrorInformation(d->symmetry.center,d->symmetry.mirrorX,d->symmetry.mirrorY);
            painter.setPaintColor(KoColor(brush.color,session->work->colorSpace()));
            painter.setBackgroundColor(KoColor(Qt::white,session->work->colorSpace()));
            painter.setCompositeOpId(composite);
            painter.setOpacityF(opacity);
            if(!isolated)painter.setChannelFlags(node->channelLockFlags());
            painter.setPaintOpPreset(preset,session->node,session->image);
            if (!painter.paintOp()) return false;
            if(masked) {
                auto mask=preset->createMaskingPreset();
                if(!mask||!mask->valid())return false;
                auto &target=session->maskPainter;
                target=std::make_unique<KisPainter>(session->maskRenderer->maskDevice());
                target->setRunnableStrokeJobsInterface(&session->runner);
                target->setMirrorInformation(d->symmetry.center,d->symmetry.mirrorX,d->symmetry.mirrorY);
                target->setPaintColor(KoColor(Qt::white,target->device()->colorSpace()));
                target->setBackgroundColor(KoColor(Qt::black,target->device()->colorSpace()));
                target->setCompositeOpId(COMPOSITE_ALPHA_DARKEN);
                target->setOpacityToUnit();
                target->setPaintOpPreset(mask,session->node,session->image);
                if(!target->paintOp())return false;
            }
        }
    }
    d->pendingStroke=std::move(session);
    return true;
}
bool Document::appendStrokeSample(const StrokeSample &sample) {
    auto *s=d->pendingStroke.get();
    if (!s || s->samples.size()>=8192 || !finitePoint(sample.position) ||
        !QRectF(d->image->bounds()).contains(sample.position) ||
        !qIsFinite(sample.pressure) || sample.pressure<0 || sample.pressure>1 ||
        !qIsFinite(sample.timeMs) || sample.timeMs<0 ||
        !within(sample.xTilt,-60,60)||!within(sample.yTilt,-60,60)||
        !within(sample.rotation,-360,360)||!within(sample.tangentialPressure,-1,1)||
        (!s->samples.isEmpty() && sample.timeMs<s->samples.last().timeMs)) return false;
    s->samples.append(sample);
    return true;
}
bool Document::renderPendingStroke(bool final) {
    auto *s=d->pendingStroke.get();
    if (!s || s->samples.isEmpty()) return false;
    if (s->noInk) return true;
    const int count=int(s->samples.size());
    // Centered stabilization needs future points. Paint only confirmed
    // samples with the complete lookahead; flush the tail on release.
    const int ready=final || s->stabilization==0 || !s->painter ? count :
        qMax(1,count-(1+s->stabilization/10));
    if (ready<=s->processed) return true;
    const auto smoothed=stabilizeStroke(s->samples,s->stabilization);
    QVector<QPointF> positions;positions.reserve(ready);
    for (int i=0;i<ready;++i) positions.append(smoothed[i].position);
    const auto snapped=snapStroke(positions);
    if (snapped.size()!=ready) return false;
    QRect changed;
    QRegion frameChanges;
    if (s->painter) {
        for (int i=s->processed;i<ready;++i) {
            KisPaintInformation info(snapped[i],smoothed[i].pressure,smoothed[i].xTilt,
                smoothed[i].yTilt,smoothed[i].rotation,smoothed[i].tangentialPressure,1,
                smoothed[i].timeMs,0);
            info.setRandomSource(s->random.source());
            info.setPerStrokeRandomSource(s->random.perStrokeSource());
            if (s->previous) s->painter->paintLine(*s->previous,info,&s->distance);
            else {
                if(s->clone)s->painter->preset()->settings()->mousePressEvent(info,Qt::NoModifier,s->node);
                s->painter->paintAt(info,&s->distance);
            }
            if(s->maskPainter) {
                if(s->previous)s->maskPainter->paintLine(*s->previous,info,&s->maskDistance);
                else s->maskPainter->paintAt(info,&s->maskDistance);
            }
            s->previous.emplace(info);
        }
        if (!drainPreset(*s,*s->painter)) return false;
        if(s->maskPainter) {
            if(!drainPreset(*s,*s->maskPainter))return false;
            for(const auto &rect:s->maskPainter->takeDirtyRegion()) {
                const auto clipped=rect.intersected(d->image->bounds());
                changed|=clipped;frameChanges|=clipped;
            }
        }
        for (const auto &rect:s->painter->takeDirtyRegion()) {
            const auto clipped=rect.intersected(d->image->bounds());
            changed |= clipped;frameChanges |= clipped;
        }
        if(s->isolatedDabs&&!frameChanges.isEmpty()) {
            const auto original=d->layers[d->active]->paintDevice();
            KisPainter composite(s->work,d->selection);
            composite.setCompositeOpId(s->brush.eraser?COMPOSITE_ERASE:COMPOSITE_OVER);
            composite.setOpacityF(s->brush.opacity/100.0);
            composite.setChannelFlags(d->layers[d->active]->channelLockFlags());
            for(const auto &rect:frameChanges) {
                if(s->maskRenderer)s->maskRenderer->updateProjection(rect);
                KisPainter::copyAreaOptimized(rect.topLeft(),original,s->work,rect);
                composite.bitBlt(rect.topLeft(),s->isolatedDabs,rect);
            }
            composite.end();
        }
    } else {
        // The basic brush is a single filled geometric path: replay its
        // union from the original pixels, otherwise overlapping segments
        // would darken translucent strokes or erase multiple times.
        if (!s->dirty.isEmpty()) KisPainter::copyAreaOptimized(s->dirty.topLeft(),
            d->layers[d->active]->paintDevice(),s->work,s->dirty);
        changed=paintBasicPath(s->work,d->selection,snapped,s->brush,d->symmetry,
                               d->layers[d->active]->channelLockFlags(),d->image->bounds());
        // A smoothed path can shrink between frames; refresh the old area too.
        changed |= s->dirty;
        frameChanges |= changed;
    }
    s->processed=ready;
    s->dirty |= changed;s->dirtyRegion |= frameChanges;s->changedTiles |= frameChanges;
    if (!frameChanges.isEmpty()) {
        QVector<QRect> rects;for(const auto &rect:frameChanges)rects.append(rect);
        s->node->setDirty(rects);
        s->image->waitForDone();
    }
    return true;
}
QImage Document::previewStroke(QRect *affected) {
    if (affected) *affected={};
    if (!renderPendingStroke(false)) {cancelStroke();return {};}
    auto *s=d->pendingStroke.get();
    if (s->noInk || s->dirty.isEmpty()) return affected?QImage{}:projection();
    const QRect region=affected?s->dirty:d->image->bounds();
    if (affected) *affected=region;
    return s->image->projection()->convertToQImage(nullptr,region);
}
QVector<StrokePreviewTile> Document::previewStrokeTiles() {
    if(!renderPendingStroke(false)){cancelStroke();return {};}
    auto *s=d->pendingStroke.get();
    if(s->noInk||s->changedTiles.isEmpty())return {};
    constexpr int tileSize=256;
    QSet<QPoint> tiles;
    for(const auto &rect:s->changedTiles)
        for(int y=rect.top()/tileSize;y<=rect.bottom()/tileSize;++y)
            for(int x=rect.left()/tileSize;x<=rect.right()/tileSize;++x)tiles.insert(QPoint(x,y));
    s->changedTiles={};
    QVector<StrokePreviewTile> result;result.reserve(tiles.size());
    for(const auto &tile:tiles) {
        const auto rect=QRect(tile*tileSize,QSize(tileSize,tileSize)).intersected(d->image->bounds());
        result.append({rect,s->image->projection()->convertToQImage(nullptr,rect)});
    }
    return result;
}
bool Document::finishStroke() {
    if (!renderPendingStroke(true)) {cancelStroke();return false;}
    auto s=std::move(d->pendingStroke);
    if (!s->dirty.isEmpty()) {
        if (s->painter) {s->painter->end();s->painter.reset();}
        auto node=d->layers[d->active];
        auto device=node->paintDevice();
        KisTransaction transaction(device);
        QVector<QRect> rects;
        for(const auto &rect:s->dirtyRegion) {
            KisPainter::copyAreaOptimized(rect.topLeft(),s->work,device,rect);
            rects.append(rect);
        }
        const QString label=s->presetId.isEmpty()?(s->brush.eraser?"Erase":"Brush stroke"):
                                                  (s->brush.eraser?"Erase preset":"Preset stroke");
        d->record(label,{},{},transaction.endAndTake());
        node->setDirty(rects);d->image->waitForDone();
    }
    return true;
}
void Document::cancelStroke() { d->pendingStroke.reset(); }
bool Document::strokePreset(const QString &id,const QVector<StrokeSample> &samples,
                            const Brush &brush,int stabilization) {
    if (id.isEmpty() || samples.isEmpty() || !beginStroke(id,brush,stabilization)) return false;
    for (const auto &sample:samples)
        if (!appendStrokeSample(sample)) {cancelStroke();return false;}
    return finishStroke();
}
// A session keeps only the native deformation grid. The caller always supplies
// the unwarped layer, so repeated strokes never resample already warped pixels.
struct LiquifyGrid {
    KisLiquifyTransformWorker worker;
    QSize size;
    explicit LiquifyGrid(const QRect &bounds)
        :worker(bounds,nullptr,qMax(2,qCeil(std::sqrt(double(bounds.width())*bounds.height()/250000.)))),
         size(bounds.size()){}
};

bool Document::liquify(const QVector<QPointF> &points,LiquifyMode mode,double diameter,
                       double amount,LiquifyState &state){
    if(!d->paintable(d->active)||points.isEmpty()||!qIsFinite(diameter)||diameter<1||diameter>1000||
       !qIsFinite(amount)||amount<0||amount>1||mode<LiquifyMode::Drag||mode>LiquifyMode::Restore)return false;
    auto node=d->layers[d->active];
    const auto bounds=d->image->bounds();
    if(!node->visible()||!node->isEditable(true)||bounds.width()<2||bounds.height()<2||
       (state&&state->size!=bounds.size()))return false;
    for(auto p:points)if(!finitePoint(p)||!QRectF(bounds).contains(p))return false;
    if(!amount||(d->selection&&selectionBounds().isEmpty()))return true;
    auto next=state?std::make_shared<LiquifyGrid>(*state):std::make_shared<LiquifyGrid>(bounds);
    auto &worker=next->worker;
    const double sigma=qMax(1.,diameter/6.);
    const double spacing=qMax(1.,sigma*.5);
    auto dab=[&](QPointF center){
        switch(mode){
        case LiquifyMode::Shrink:worker.scalePoints(center,-.45*amount,sigma,false,1);break;
        case LiquifyMode::Expand:worker.scalePoints(center,.55*amount,sigma,false,1);break;
        case LiquifyMode::Smooth:worker.undoPoints(center,.25*amount,sigma);break;
        case LiquifyMode::Restore:
            // A stronger, wider recovery near the center with a soft rim.
            for(int pass=0;pass<4;++pass)worker.undoPoints(center,amount,sigma);
            break;
        case LiquifyMode::Drag:break;
        }
    };
    if(mode!=LiquifyMode::Drag)dab(points.front());
    double gap=spacing;
    for(int i=1;i<points.size();++i){
        const QLineF line(points[i-1],points[i]);
        const double length=line.length();
        if(length<1e-6)continue;
        if(mode==LiquifyMode::Drag){
            const int n=qMax(1,qCeil(length/spacing));
            const QPointF delta=(line.p2()-line.p1())/n;
            for(int j=0;j<n;++j)
                worker.translatePoints(line.p1()+delta*j,delta*(amount*.8),sigma,false,1);
        }else{
            while(gap<=length){
                dab(line.pointAt(gap/length));
                gap+=spacing;
            }
            gap-=length;
        }
    }
    if(worker.isIdentity()){state.reset();return true;}
    d->image->waitForDone();
    auto device=node->paintDevice();
    KisPaintDeviceSP warped=new KisPaintDevice(device->colorSpace());
    worker.run(device,warped);
    QRect dirty=worker.accumulatedStrokesBounds().toAlignedRect().intersected(bounds);
    if(d->selection)dirty&=selectionBounds();
    if(dirty.isEmpty())return true;
    KisSelectionSP mask=d->selection;
    if(!mask&&node->alphaLocked()){
        mask=d->newSelection();
        mask->pixelSelection()->select(dirty);
        mask->updateProjection();
    }
    KisTransaction transaction(device);
    KisPainter painter(device,mask);
    painter.setCompositeOpId(COMPOSITE_COPY);
    painter.setChannelFlags(node->channelLockFlags());
    painter.bitBlt(dirty.topLeft(),warped,dirty);
    painter.end();
    d->record("Liquify",{},{},transaction.endAndTake());
    node->setDirty(dirty);
    d->image->waitForDone();
    state=next;
    return true;
}

bool Document::smudge(const QVector<QPointF> &points,const Brush &brush) {
    return smudgeSymmetric(points,brush,StrokeSymmetry{});
}
bool Document::smudgeSymmetric(const QVector<QPointF> &points,const Brush &brush,const StrokeSymmetry &guide) {
    if(!d->paintable(d->active)||points.isEmpty()||!validBrush(brush)||brush.eraser)return false;
    auto node=d->layers[d->active];
    if(!node->isEditable(true)||!node->visible())return false;
    const QRect canvas=d->image->bounds();
    for(auto p:points)if(!finitePoint(p)||(!guide.active()&&!QRectF(canvas).contains(p)))return false;
    if(!brush.opacity||points.size()<2||(d->selection&&selectionBounds().isEmpty()))return true;
    d->image->waitForDone();
    auto original=node->paintDevice();
    KisPaintDeviceSP work=new KisPaintDevice(*original);
    KisPaintDeviceSP dab=new KisPaintDevice(original->colorSpace());
    // Use one local soft tip. Copy each destination patch into the dab before
    // pulling the preceding patch over it, so overlapping reads stay stable.
    const int radius=qCeil(brush.size/2),side=2*radius+1;
    QByteArray weights(side*side,Qt::Uninitialized);
    for(int y=0;y<side;++y)for(int x=0;x<side;++x){
        const double distance=std::hypot(x-radius,y-radius);
        weights[y*side+x]=char(qRound(255*qBound(0.,(brush.size/2+.5-distance)/qMax(1.,brush.size*.35),1.)));
    }
    KisSelectionSP tip=new KisSelection();
    tip->pixelSelection()->writeBytes(reinterpret_cast<const quint8*>(weights.constData()),QRect(0,0,side,side));
    tip->pixelSelection()->invalidateOutlineCache();
    tip->updateProjection();
    QRect dirty;
    // Restart the pickup at each arm, keeping a single undo transaction.
    for(const auto &arm:guide.arms){
        auto mapped=[&](QPointF p){
            if(!guide.active())return p;
            const auto q=guide.map(arm,p);
            return QPointF(std::clamp(q.x(),0.,double(canvas.width()-1)),
                           std::clamp(q.y(),0.,double(canvas.height()-1)));
        };
        QPoint previous=mapped(points.first()).toPoint();
        const double spacing=qMax(1.,brush.size*.16);
        for(int i=1;i<points.size();++i){
            const QLineF line(mapped(points[i-1]),mapped(points[i]));
            const int steps=qMax(1,qCeil(line.length()/spacing));
            for(int j=1;j<=steps;++j){
                const QPoint center=line.pointAt(double(j)/steps).toPoint();
                if(center==previous)continue;
                const QPoint delta=center-previous,corner=center-QPoint(radius,radius);
                previous=center;
                const QRect target=QRect(corner,QSize(side,side))&canvas&canvas.translated(delta);
                if(target.isEmpty())continue;
                const QRect local=target.translated(-corner);
                KisPainter::copyAreaOptimized(local.topLeft(),work,dab,target);
                KisPainter pull(dab,tip);
                pull.setCompositeOpId(COMPOSITE_COPY);
                pull.bitBlt(local.topLeft(),work,target.translated(-delta));
                pull.end();
                KisPainter::copyAreaOptimized(target.topLeft(),dab,work,local);
                dirty|=target;
            }
        }
    }
    if(d->selection)dirty&=selectionBounds();
    if(dirty.isEmpty())return true;
    // Apply opacity and fractional selection once, including on retraced paths.
    KisSelectionSP mask=d->selection;
    if(!mask&&node->alphaLocked()){
        mask=d->newSelection();
        mask->pixelSelection()->select(dirty);
        mask->updateProjection();
    }
    KisTransaction transaction(original);
    KisPainter blend(original,mask);
    blend.setCompositeOpId(COMPOSITE_COPY);
    blend.setChannelFlags(node->channelLockFlags());
    blend.setOpacityF(brush.opacity/100.);
    blend.bitBlt(dirty.topLeft(),work,dirty);
    blend.end();
    d->record("Smudge",{},{},transaction.endAndTake());
    node->setDirty(dirty);
    d->image->waitForDone();
    return true;
}
bool Document::stroke(const QVector<QPointF> &points,const Brush &brush) {
    // Keep the batch API using the same native geometric path renderer.
    if (!d->paintable(d->active) || points.isEmpty() || !validBrush(brush)) return false;
    auto node=d->layers[d->active];
    if (!node->visible() || !node->isEditable(true)) return false;
    for (const auto &point:points)
        if (!finitePoint(point) || !QRectF(d->image->bounds()).contains(point)) return false;
    if (brush.opacity==0 || (d->selection && selectionBounds().isEmpty())) return true;
    const auto snapped=snapStroke(points);
    if (snapped.isEmpty()) return false;
    d->image->waitForDone();
    const bool mirrored=d->symmetry.mirrorX||d->symmetry.mirrorY;
    auto device=node->paintDevice();
    KisPaintDeviceSP work=mirrored?KisPaintDeviceSP(new KisPaintDevice(*device)):device;
    KisTransaction transaction(device);
    const auto dirty=paintBasicPath(work,d->selection,snapped,brush,d->symmetry,
                                    node->channelLockFlags(),d->image->bounds());
    if (mirrored && dirty.isValid()) KisPainter::copyAreaOptimized(dirty.topLeft(),work,device,dirty);
    if (dirty.isValid()) {
        d->record(brush.eraser?"Erase":"Brush stroke",{},{},transaction.endAndTake());
        node->setDirty(dirty);
    } else transaction.end();
    d->image->waitForDone();
    return true;
}
QPainterPath Document::geometryPath(DrawingShape shape,QPointF start,QPointF end) {
    QPainterPath path;
    if(!finitePoint(start)||!finitePoint(end))return path;
    const QRectF r=QRectF(start,end).normalized();
    if(shape==DrawingShape::Line){path.moveTo(start);path.lineTo(end);return path;}
    if(r.width()<0.5||r.height()<0.5)return path;
    switch(shape) {
    case DrawingShape::Rectangle:path.addRect(r);break;
    case DrawingShape::Ellipse:path.addEllipse(r);break;
    case DrawingShape::RoundedRectangle:path.addRoundedRect(r,15,15,Qt::RelativeSize);break;
    case DrawingShape::Triangle:
        path.moveTo(r.center().x(),r.top());path.lineTo(r.bottomRight());path.lineTo(r.bottomLeft());path.closeSubpath();break;
    case DrawingShape::Diamond:
        path.moveTo(r.center().x(),r.top());path.lineTo(r.right(),r.center().y());
        path.lineTo(r.center().x(),r.bottom());path.lineTo(r.left(),r.center().y());path.closeSubpath();break;
    case DrawingShape::Star:
        for(int i=0;i<10;++i) {
            const auto angle=qDegreesToRadians(-90.0+36.0*i);const qreal radius=i%2?0.42:1.0;
            const QPointF point=r.center()+QPointF(std::cos(angle)*r.width()*0.5*radius,std::sin(angle)*r.height()*0.5*radius);
            if(i==0)path.moveTo(point);else path.lineTo(point);
        }
        path.closeSubpath();break;
    default:break;
    }
    return path;
}
namespace {
qreal cross(QPointF a,QPointF b) {return a.x()*b.y()-a.y()*b.x();}
bool validPolygon(const QVector<QPointF> &points) {
    if(points.size()<3||points.size()>128)return false;
    qreal area=0;
    for(int i=0;i<points.size();++i) {
        const auto p=points[i],next=points[(i+1)%points.size()];
        if(!finitePoint(p)||qAbs(p.x())>65536||qAbs(p.y())>65536||QLineF(p,next).length()<0.01)return false;
        area+=cross(p,next);
        for(int j=i+2;j<points.size();++j) {
            if(i==0&&j==points.size()-1)continue;
            if(QLineF(p,next).intersects(QLineF(points[j],points[(j+1)%points.size()]),nullptr)==QLineF::BoundedIntersection)return false;
        }
    }
    return qAbs(area)>0.02;
}
QVector<QPointF> localVertices(const GeometrySettings &g) {
    if(g.shape==DrawingShape::Polygon)return g.vertices;
    if(g.shape==DrawingShape::Ellipse||g.shape==DrawingShape::RoundedRectangle||g.shape==DrawingShape::Bezier)return {};
    const auto path=Document::geometryPath(g.shape,g.start,g.end);
    QVector<QPointF> result;
    for(int i=0;i<path.elementCount();++i) {
        const auto e=path.elementAt(i);
        if(e.isCurveTo())return {};
        const QPointF point(e.x,e.y);
        if(i==path.elementCount()-1&&!result.isEmpty()&&point==result.first())continue;
        result.append(point);
    }
    return result;
}
bool convexPolygon(const QVector<QPointF> &p) {
    if(!validPolygon(p))return false;
    int sign=0;
    for(int i=0;i<p.size();++i) {
        const qreal z=cross(p[(i+1)%p.size()]-p[i],p[(i+2)%p.size()]-p[(i+1)%p.size()]);
        if(qAbs(z)<1e-8)continue;
        const int current=z>0?1:-1;
        if(sign&&sign!=current)return false;
        sign=current;
    }
    return sign!=0;
}
}
bool Document::geometryClosed(const GeometrySettings &g) {
    return g.shape!=DrawingShape::Line&&(g.shape!=DrawingShape::Bezier||g.curveClosed);
}
QPainterPath Document::geometryPath(const GeometrySettings &g) {
    if(g.shape==DrawingShape::Bezier) {
        QPainterPath path;
        const auto &nodes=g.curveNodes;
        if(nodes.size()<(g.curveClosed?3:2)||nodes.size()>128)return path;
        for(int i=0;i<nodes.size();++i) {
            for(const auto &p:{nodes[i].anchor,nodes[i].incoming,nodes[i].outgoing})
                if(!finitePoint(p)||qAbs(p.x())>65536||qAbs(p.y())>65536)return {};
            if(i>0&&QLineF(nodes[i-1].anchor,nodes[i].anchor).length()<0.01)return {};
        }
        if(g.curveClosed&&QLineF(nodes.first().anchor,nodes.last().anchor).length()<0.01)return {};
        path.moveTo(nodes.first().anchor);
        for(int i=1;i<nodes.size();++i)
            path.cubicTo(nodes[i-1].outgoing,nodes[i].incoming,nodes[i].anchor);
        if(g.curveClosed) {
            path.cubicTo(nodes.last().outgoing,nodes.first().incoming,nodes.first().anchor);
            path.closeSubpath();
        }
        return path;
    }
    if(g.shape!=DrawingShape::Polygon)return geometryPath(g.shape,g.start,g.end);
    QPainterPath path;
    if(validPolygon(g.vertices)){path.addPolygon(QPolygonF(g.vertices));path.closeSubpath();}
    return path;
}
QVector<QPointF> Document::geometryVertices(const GeometrySettings &g) {
    auto points=localVertices(g);
    if(g.shape==DrawingShape::Bezier)for(const auto &node:g.curveNodes)points.append(node.anchor);
    for(auto &p:points)p=g.transform.map(p);
    return points;
}
std::optional<GeometrySettings> Document::moveGeometryVertex(const GeometrySettings &g,int vertex,QPointF position) {
    if(!validGeometry(g)||!finitePoint(position))return std::nullopt;
    if(g.shape==DrawingShape::Bezier) {
        if(vertex<0||vertex>=g.curveNodes.size())return std::nullopt;
        GeometrySettings result=g;
        auto &node=result.curveNodes[vertex];
        const auto delta=g.transform.inverted().map(position)-node.anchor;
        node.anchor+=delta;node.incoming+=delta;node.outgoing+=delta;
        if(geometryPath(result).isEmpty())return std::nullopt;
        return result;
    }
    auto points=localVertices(g);
    if(vertex<0||vertex>=points.size())return std::nullopt;
    bool invertible=false;const auto inverse=g.transform.inverted(&invertible);
    if(!invertible)return std::nullopt;
    points[vertex]=inverse.map(position);
    GeometrySettings result=g;
    if(g.shape==DrawingShape::Line){result.start=points[0];result.end=points[1];}
    else {
        if(!validPolygon(points))return std::nullopt;
        result.shape=DrawingShape::Polygon;result.vertices=points;
    }
    if(!validGeometry(result)||geometryPath(result).isEmpty())return std::nullopt;
    return result;
}
std::optional<GeometrySettings> Document::moveGeometryTangent(const GeometrySettings &g,int index,
        bool outgoing,QPointF position,bool symmetric) {
    if(g.shape!=DrawingShape::Bezier||!validGeometry(g)||index<0||index>=g.curveNodes.size()||!finitePoint(position))return std::nullopt;
    GeometrySettings result=g;
    auto &node=result.curveNodes[index];
    const auto local=g.transform.inverted().map(position);
    if(outgoing) {
        node.outgoing=local;
        if(symmetric)node.incoming=2*node.anchor-local;
    } else {
        node.incoming=local;
        if(symmetric)node.outgoing=2*node.anchor-local;
    }
    if(geometryPath(result).isEmpty())return std::nullopt;
    return result;
}
QVector<GeometrySettings> Document::splitGeometry(const GeometrySettings &g,QPointF start,QPointF end,qreal gap) {
    const auto points=localVertices(g);
    const QPointF line=end-start;const qreal length=QLineF(start,end).length();
    if(!validGeometry(g)||!finitePoint(start)||!finitePoint(end)||!qIsFinite(gap)||gap<0||gap>512||
        !qIsFinite(length)||length<1||!convexPolygon(points))return {};
    const auto path=g.transform.map(geometryPath(g));
    bool touches=path.contains(start)||path.contains(end);
    for(int i=0;!touches&&i<points.size();++i)
        touches=QLineF(start,end).intersects(QLineF(g.transform.map(points[i]),g.transform.map(points[(i+1)%points.size()])),nullptr)==QLineF::BoundedIntersection;
    if(!touches)return {};
    const auto distance=[&](QPointF local){return cross(line,g.transform.map(local)-start)/length;};
    QVector<GeometrySettings> pieces;
    for(const qreal sign:{1.0,-1.0}) {
        QVector<QPointF> clipped;
        const auto append=[&](QPointF p){if(clipped.isEmpty()||QLineF(clipped.last(),p).length()>0.01)clipped.append(p);};
        for(int i=0;i<points.size();++i) {
            const auto a=points[i],b=points[(i+1)%points.size()];
            const qreal da=sign*distance(a)-gap/2,db=sign*distance(b)-gap/2;
            if(da>=0)append(a);
            if((da>=0)!=(db>=0))append(a+(b-a)*(da/(da-db)));
        }
        if(clipped.size()>1&&QLineF(clipped.first(),clipped.last()).length()<0.01)clipped.removeLast();
        if(!validPolygon(clipped))return {};
        GeometrySettings part=g;part.shape=DrawingShape::Polygon;part.vertices=clipped;pieces.append(part);
    }
    return pieces;
}
QVector<GeometrySettings> Document::comicPanels(QRectF area,int rows,int columns,qreal gutter,
                                               const QColor &fill,const QColor &stroke,qreal width) {
    QVector<GeometrySettings> result;
    if(rows<1||rows>8||columns<1||columns>8||!qIsFinite(gutter)||gutter<0||gutter>512)return result;
    area=area.normalized();
    const qreal w=(area.width()-(columns-1)*gutter)/columns,h=(area.height()-(rows-1)*gutter)/rows;
    if(!qIsFinite(w)||!qIsFinite(h)||w<2||h<2)return result;
    for(int row=0;row<rows;++row)for(int column=0;column<columns;++column) {
        GeometrySettings g;g.start=area.topLeft()+QPointF(column*(w+gutter),row*(h+gutter));
        g.end=g.start+QPointF(w,h);g.fill=fill;g.stroke=stroke;g.strokeWidth=width;
        if(!validGeometry(g))return {};
        result.append(g);
    }
    return result;
}
bool Document::drawShape(DrawingShape shape,QPointF start,QPointF end,const Brush &brush,bool filled) {
    if (!d->paintable(d->active) || !validBrush(brush) || !finitePoint(start) || !finitePoint(end) ||
        !QRectF(d->image->bounds()).contains(start) || !QRectF(d->image->bounds()).contains(end)) return false;
    auto node=d->layers[d->active];
    if (!node->visible() || !node->isEditable(true)) return false;
    if (brush.opacity==0 || (d->selection && selectionBounds().isEmpty())) return true;
    QPainterPath path=geometryPath(shape,start,end);
    if(shape==DrawingShape::Line)filled=false;
    if (path.isEmpty()) return false;
    if (!filled) {
        QPainterPathStroker stroker;stroker.setWidth(brush.size);
        stroker.setCapStyle(Qt::RoundCap);stroker.setJoinStyle(Qt::RoundJoin);
        path=stroker.createStroke(path);
    }
    d->image->waitForDone();
    auto device=node->paintDevice();
    const bool mirrored=d->symmetry.mirrorX||d->symmetry.mirrorY;
    KisPaintDeviceSP work=mirrored?KisPaintDeviceSP(new KisPaintDevice(*device)):device;
    KisTransaction transaction(device);
    const auto dirty=paintArea(work,d->selection,path,brush,d->symmetry,node->channelLockFlags(),d->image->bounds());
    if (mirrored && dirty.isValid()) KisPainter::copyAreaOptimized(dirty.topLeft(),work,device,dirty);
    if (dirty.isValid()) {
        d->record("Draw shape",{},{},transaction.endAndTake());
        node->setDirty(dirty);
    } else transaction.end();
    d->image->waitForDone();
    return true;
}
namespace {
bool validGradient(const GradientSettings &settings,QPointF start,QPointF end,const QRect &bounds) {
    return settings.first.isValid() && settings.last.isValid()
        && settings.opacity>=0 && settings.opacity<=100
        && int(settings.shape)>=0 && int(settings.shape)<=int(GradientShape::Bilinear)
        && int(settings.repeat)>=0 && int(settings.repeat)<=int(GradientRepeat::Reflect)
        && finitePoint(start) && finitePoint(end) && QLineF(start,end).length()>=0.5
        && QRectF(bounds).contains(start) && QRectF(bounds).contains(end);
}
bool renderGradient(KisPaintDeviceSP device,KisSelectionSP selection,const QBitArray &channels,
                    const QRect &area,QPointF start,QPointF end,const GradientSettings &settings) {
    if (area.isEmpty() || settings.opacity==0) return true;
    QLinearGradient colors;
    colors.setColorAt(0,settings.first);colors.setColorAt(1,settings.last);
    auto gradient=KoStopGradient::fromQGradient(&colors);
    if (!gradient) return false;
    KisGradientPainter painter(device,selection);
    painter.setGradient(gradient);
    switch (settings.shape) {
    case GradientShape::Linear: painter.setGradientShape(KisGradientPainter::GradientShapeLinear);break;
    case GradientShape::Radial: painter.setGradientShape(KisGradientPainter::GradientShapeRadial);break;
    case GradientShape::Square: painter.setGradientShape(KisGradientPainter::GradientShapeSquare);break;
    case GradientShape::Conical: painter.setGradientShape(KisGradientPainter::GradientShapeConical);break;
    case GradientShape::Bilinear: painter.setGradientShape(KisGradientPainter::GradientShapeBiLinear);break;
    }
    const auto repeat=settings.repeat==GradientRepeat::Repeat?KisGradientPainter::GradientRepeatForwards:
        settings.repeat==GradientRepeat::Reflect?KisGradientPainter::GradientRepeatAlternate:KisGradientPainter::GradientRepeatNone;
    painter.setCompositeOpId(COMPOSITE_OVER);
    painter.setChannelFlags(channels);
    painter.setOpacityF(settings.opacity/100.0);
    const bool ok=painter.paintGradient(start,end,repeat,0.0,settings.reverse,area,false);
    painter.end();
    return ok;
}
}
bool Document::paintGradient(QPointF start,QPointF end,const GradientSettings &settings) {
    if (!d->paintable(d->active) || !validGradient(settings,start,end,d->image->bounds())) return false;
    auto node=d->layers[d->active];
    if (!node->visible() || !node->isEditable(true)) return false;
    const QRect area=d->selection?selectionBounds():d->image->bounds();
    if (area.isEmpty() || settings.opacity==0) return true;
    d->image->waitForDone();
    KisTransaction transaction(node->paintDevice());
    if (!renderGradient(node->paintDevice(),d->selection,node->channelLockFlags(),area,start,end,settings)) {
        transaction.revert();return false;
    }
    node->setDirty(area);d->image->waitForDone();
    d->record("Gradient",{},{},transaction.endAndTake());
    return true;
}
QImage Document::previewGradient(QPointF start,QPointF end,const GradientSettings &settings) const {
    if (!d->paintable(d->active) || !validGradient(settings,start,end,d->image->bounds())) return {};
    auto node=d->layers[d->active];
    if (!node->visible() || !node->isEditable(true)) return {};
    const QRect area=d->selection?selectionBounds():d->image->bounds();
    if (area.isEmpty() || settings.opacity==0) return projection();
    d->image->waitForDone();
    KisImageSP clone=d->image->clone();clone->waitForDone();
    auto previewNode=clone->rootLayer()->at(d->active);
    if (!previewNode || !previewNode->paintDevice() ||
        !renderGradient(previewNode->paintDevice(),d->selection,node->channelLockFlags(),area,start,end,settings)) return {};
    previewNode->setDirty(area);clone->refreshGraphAsync();clone->waitForDone();
    return clone->projection()->convertToQImage(nullptr,clone->bounds());
}
QImage Document::copyPixels(bool merged,QPoint *placement) const {
    const QRect area=d->selection?selectionBounds():d->image->bounds();
    if (area.isEmpty()) return {};
    d->image->waitForDone();
    const auto source=merged?d->image->projection():d->layers[d->active]->paintDevice();
    if (!source) return {};
    if (placement) *placement=area.topLeft();
    if (!d->selection) return source->convertToQImage(nullptr,area);
    KisPaintDeviceSP copy=new KisPaintDevice(source->colorSpace());
    KisPainter::copyAreaOptimized(area.topLeft(),source,copy,area,d->selection);
    return copy->convertToQImage(nullptr,area);
}
bool Document::pastePixels(const QImage &pixels,QPoint placement,const QString &name) {
    if (pixels.isNull() || !RasterResolution::native(pixels.size()) || !validLayerName(name)
        || qAbs(qint64(placement.x()))>65536 || qAbs(qint64(placement.y()))>65536) return false;
    const QRect target(placement,pixels.size());
    const QRect clipped=target.intersected(d->image->bounds());
    if (clipped.isEmpty()) return false;
    const auto before=d->structure();
    const auto previousSelection=d->selection;
    if (!d->appendLayer(name)) return false;
    auto layer=d->layers[d->active];
    layer->paintDevice()->convertFromQImage(pixels.copy(clipped.translated(-placement)),nullptr,clipped.x(),clipped.y());
    auto selection=d->newSelection();selection->pixelSelection()->select(clipped);
    selection->pixelSelection()->invalidateOutlineCache();selection->updateProjection();
    d->selection=selection;
    layer->setDirty(clipped);d->refresh();
    const auto after=d->structure();
    auto *impl=d.get();
    d->record("Paste pixels",[impl,before,previousSelection]{impl->restoreStructure(before);impl->selection=previousSelection;},
                             [impl,after,selection]{impl->restoreStructure(after);impl->selection=selection;});
    return true;
}
bool Document::compositePixels(const QImage &pixels,QPoint placement,int opacity) {
    return transferPixels(pixels,placement,opacity,false);
}
bool Document::replaceFilteredPixels(const QImage &pixels) {
    if (pixels.size()!=d->image->bounds().size()) return false;
    return transferPixels(pixels,{},100,true);
}
bool Document::transferPixels(const QImage &pixels,QPoint placement,int opacity,bool replace) {
    if (pixels.isNull() || !RasterResolution::native(pixels.size()) ||
        opacity<0 || opacity>100 || !d->paintable(d->active) ||
        qAbs(qint64(placement.x()))>65536 || qAbs(qint64(placement.y()))>65536) return false;
    auto node=d->layers[d->active];
    if (!node->isEditable(true)) return false;
    const QRect imageArea=QRect(placement,pixels.size()).intersected(d->image->bounds());
    const QRect area=d->selection?imageArea.intersected(selectionBounds()):imageArea;
    if (area.isEmpty() || opacity==0) return true;
    d->image->waitForDone();
    auto destination=node->paintDevice();
    KisPaintDeviceSP source=new KisPaintDevice(destination->colorSpace());
    source->convertFromQImage(pixels.copy(area.translated(-placement)),nullptr,area.x(),area.y());
    KisTransaction transaction(destination);
    KisSelectionSP mask=d->selection;
    const auto flags=node->channelLockFlags();
    // Native fast COPY without a mask skips locked channels.
    if (replace && !mask && !flags.isEmpty() && flags.count(true)!=flags.size()) {
        mask=new KisSelection();
        mask->pixelSelection()->select(area);
        mask->updateProjection();
    }
    KisPainter painter(destination,mask);
    painter.setCompositeOpId(replace?COMPOSITE_COPY:COMPOSITE_OVER);
    painter.setOpacityF(opacity/100.0);
    painter.setChannelFlags(node->channelLockFlags());
    painter.bitBlt(area.topLeft(),source,area);
    painter.end();
    d->record(replace?"Filter pixels":"Composite pixels",{},{},transaction.endAndTake());
    node->setDirty(area);
    d->image->waitForDone();
    return true;
}
QVector<FilterInfo> Document::filters() const {
    QVector<FilterInfo> result;
    auto *registry = KisFilterRegistry::instance();
    for (auto info : supportedFilters()) {
        auto filter = registry->value(info.id);
        if (!filter) continue;
        info.name = filter->name();
        result.append(info);
    }
    return result;
}
QImage Document::previewFilter(const FilterRequest &request) const {
    if (!d->paintable(d->active)) return {};
    d->image->waitForDone();
    const auto node = d->layers[d->active];
    if (!node->isEditable(true)) return {};
    const QRect area = d->selection ? selectionBounds() : d->image->bounds();
    auto result = filteredPixels(node->paintDevice(), d->selection, area,
                                 node->channelLockFlags(), request);
    if (!result) return {};
    if (request.intensity == 0 || area.isEmpty()) return projection();
    // Native image clone preserves all compositing properties, including
    // layer opacity, blend modes and inherited alpha.
    KisImageSP preview = d->image->clone();
    auto previewNode = preview->rootLayer()->at(d->active);
    if (!previewNode || !previewNode->paintDevice()) {
        preview->waitForDone();
        return {};
    }
    preview->waitForDone();
    KisPainter::copyAreaOptimized(area.topLeft(), result, previewNode->paintDevice(), area);
    previewNode->setDirty(area);
    preview->refreshGraphAsync();
    preview->waitForDone();
    return preview->projection()->convertToQImage(nullptr, preview->bounds());
}
bool Document::applyFilter(const FilterRequest &request) {
    if (!d->paintable(d->active)) return false;
    d->image->waitForDone();
    auto node = d->layers[d->active];
    if (!node->isEditable(true)) return false;
    const QRect area = d->selection ? selectionBounds() : d->image->bounds();
    auto result = filteredPixels(node->paintDevice(), d->selection, area,
                                 node->channelLockFlags(), request);
    if (!result) return false;
    if (request.intensity == 0 || area.isEmpty()) return true;
    KisTransaction transaction(node->paintDevice());
    KisPainter::copyAreaOptimized(area.topLeft(), result, node->paintDevice(), area);
    d->record("Apply filter",{},{},transaction.endAndTake());
    node->setDirty(area);
    d->image->waitForDone();
    return true;
}
QImage Document::projection() const {
    d->image->waitForDone();
    return d->image->projection()->convertToQImage(nullptr, d->image->bounds());
}
bool Document::exportPng(const QString &path) const {
    return exportImage(path,{ImageFormat::Png});
}
std::unique_ptr<Document> Document::openImage(const QString &path,const ImageImportOptions &options,
                                               QString *error,QStringList *warnings) {
    if (error) error->clear();
    if (warnings) warnings->clear();
    imageio::RasterDocument source;
    const auto reject=[error](const QString &message)->std::unique_ptr<Document> {
        project::fail(error,message); return {};
    };
    try {
        if (!imageio::read(path,options,source,error,warnings)) return {};
        auto result=std::make_unique<Document>(source.size.width(),source.size.height());
        auto *impl=result->d.get();
        const auto modes=result->blendModes();
        for (int i=0;i<source.layers.size();++i) {
            const auto &entry=source.layers[i];
            if (!validLayerName(entry.name)) return reject("Invalid imported layer name.");
            if (!modes.contains(entry.blend)) return reject("Unsupported layer blend mode; try merged PSD import.");
            if (i>0 && !impl->appendLayer(entry.name)) return reject("Could not create imported layer.");
            impl->image->waitForDone();
            auto node=impl->layers[i];
            if (!entry.pixels.isNull()) {
                const QRect clipped=entry.area.intersected(impl->image->bounds());
                if (!clipped.isEmpty()) {
                    const QImage pixels=entry.pixels.copy(clipped.translated(-entry.area.topLeft()));
                    node->paintDevice()->convertFromQImage(pixels,nullptr,clipped.x(),clipped.y());
                    node->setDirty(clipped);
                }
            }
            node->setName(entry.name);
            node->setOpacity(entry.opacity);
            node->setCompositeOpId(entry.blend);
            node->setAlphaLocked(entry.alphaLocked);
            node->disableAlphaChannel(entry.clipping);
            node->setVisible(entry.visible);
        }
        impl->active=impl->layers.size()-1;
        impl->refresh();
        return result;
    } catch (const std::exception &exception) {
        return reject(QString::fromUtf8(exception.what()));
    }
}
bool Document::importImageLayer(const QString &path,QPoint position,QString *error,QStringList *warnings) {
    // As a layer, an external PSD contributes its explicitly merged composite.
    auto source=openImage(path,{true},error,warnings);
    if (!source) return false;
    if (qAbs(qint64(position.x()))>65536 || qAbs(qint64(position.y()))>65536)
        return project::fail(error,"Invalid image placement.");
    const QImage pixels=source->projection();
    const QRect target(position,pixels.size());
    const QRect clipped=target.intersected(d->image->bounds());
    if (clipped.isEmpty()) return project::fail(error,"Image does not intersect the canvas.");
    const auto before=d->structure();
    const QString name=QFileInfo(path).completeBaseName().left(project::MaxLayerName);
    if (!d->appendLayer(name.trimmed().isEmpty()?QStringLiteral("Imported image"):name))
        return project::fail(error,"Could not add imported layer.");
    auto layer=d->layers[d->active];
    layer->paintDevice()->convertFromQImage(pixels.copy(clipped.translated(-position)),nullptr,clipped.x(),clipped.y());
    layer->setDirty(clipped);
    d->refresh();
    d->recordStructure("Import image layer",before);
    return true;
}
bool Document::exportImage(const QString &path,const ImageExportOptions &options,
                           QString *error,QStringList *warnings) const {
    if (error) error->clear();
    if (warnings) warnings->clear();
    d->image->waitForDone();
    QVector<imageio::RasterLayer> source;
    if (options.format==ImageFormat::Psd) {
        if (d->layers.size()>256) return project::fail(error,"Too many layers for PSD export.");
        qint64 total=0;
        for (int i=0;i<d->layers.size();++i) {
            const auto node=d->layers[i];
            const auto device=node->paintDevice();
            imageio::RasterLayer layer;
            layer.name=node->name();
            layer.opacity=node->opacity();
            layer.blend=node->compositeOpId();
            layer.visible=node->visible();
            layer.alphaLocked=node->alphaLocked();
            layer.clipping=node->alphaChannelDisabled();
            layer.area=device->extent().united(device->exactBounds()).intersected(d->image->bounds());
            if (layer.area.isEmpty()) layer.area=QRect();
            total+=project::byteCount(layer.area,4);
            if (total>project::MaxDecodedBytes) return project::fail(error,"PSD pixels exceed the format limit.");
            if (!layer.area.isEmpty()) {
                layer.pixels=device->convertToQImage(nullptr,layer.area).convertToFormat(QImage::Format_ARGB32);
                if (layer.pixels.isNull()) return project::fail(error,"Could not project PSD layer.");
            }
            if (warnings && isTextLayer(i) && !warnings->contains("PSD export rasterizes text; use .rebuild to retain editability."))
                warnings->append("PSD export rasterizes text; use .rebuild to retain editability.");
            if (warnings && layer.clipping && !warnings->contains("PSD clipping differs from Krita alpha inheritance."))
                warnings->append("PSD clipping differs from Krita alpha inheritance.");
            source.append(layer);
        }
    } else if (warnings && (d->layers.size()>1 || !d->texts.isEmpty())) {
        warnings->append("Flat image export merges layers and rasterizes text.");
    }
    return imageio::write(path,options,projection(),source,error);
}
bool Document::saveProject(const QString &path,QString *error) const {
    if (error) error->clear();
    if (path.trimmed().isEmpty()) return project::fail(error,"Project path is empty.");
    d->image->waitForDone();
    if (d->layers.size()>project::MaxLayers)
        return project::fail(error,"Too many layers for this project format.");
    project::Manifest manifest;
    manifest.size=size();
    manifest.active=d->active;
    manifest.guide=d->guide;
    manifest.symmetry=d->symmetry;
    manifest.selection=bool(d->selection);
    const auto properties=layers();
    const QRect canvas=d->image->bounds();
    qint64 total=manifest.selection ? project::byteCount(canvas,1) : 0;
    for (int i=0;i<d->layers.size();++i) {
        const auto node=d->layers[i];
        const auto device=node->paintDevice();
        if (device->pixelSize()!=4 || device->colorSpace()->id()!="RGBA")
            return project::fail(error,"Only native RGB8 layers are supported by this project format.");
        project::LayerRecord layer;
        layer.layer=properties[i];
        layer.opacityByte=node->opacity();
        // Preserve allocated tiles and also any nontransparent default pixels
        // inside the canvas. A canonical empty rectangle requires no allocation.
        layer.rect=device->extent().united(device->exactBounds()).intersected(canvas);
        if (layer.rect.isEmpty()) layer.rect=QRect();
        if (layer.layer.text)
            for (const auto &object:d->texts.value(node.data()).objects)
                layer.vectorObjects.append(object.settings);
        total+=project::byteCount(layer.rect,4);
        if (total>project::MaxDecodedBytes)
            return project::fail(error,"Project pixel data exceeds the 512 MiB format limit.");
        manifest.layers.append(layer);
    }
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly)) return project::fail(error,file.errorString());
    if (!project::writeManifest(file,manifest,error)) return false;
    for (int i=0;i<manifest.layers.size();++i) {
        const QRect area=manifest.layers[i].rect;
        QByteArray raw(qsizetype(project::byteCount(area,4)),Qt::Uninitialized);
        if (!raw.isEmpty())
            d->layers[i]->paintDevice()->readBytes(reinterpret_cast<quint8*>(raw.data()),area);
        if (!project::writePixels(file,raw,error)) return false;
    }
    if (manifest.selection) {
        const auto mask=d->selection->projection();
        if (mask->pixelSize()!=1) return project::fail(error,"Unsupported selection mask format.");
        QByteArray raw(qsizetype(project::byteCount(canvas,1)),Qt::Uninitialized);
        mask->readBytes(reinterpret_cast<quint8*>(raw.data()),canvas);
        if (!project::writePixels(file,raw,error)) return false;
    }
    if (file.size()>project::MaxFileBytes)
        return project::fail(error,"Project file exceeds the format limit.");
    if (!file.commit()) return project::fail(error,file.errorString());
    return true;
}
std::unique_ptr<Document> Document::openProject(const QString &path,QString *error) {
    if (error) error->clear();
    const auto reject=[error](const QString &message)->std::unique_ptr<Document> {
        project::fail(error,message); return {};
    };
    if (path.trimmed().isEmpty()) return reject("Project path is empty.");
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return reject(file.errorString());
    if (file.size()>project::MaxFileBytes) return reject("Project file exceeds the format limit.");
    project::Manifest manifest;
    if (!project::readManifest(file,manifest,error)) return {};
    try {
        auto result=std::make_unique<Document>(manifest.size.width(),manifest.size.height());
        auto *impl=result->d.get();
        if (!result->setGuide(manifest.guide) || !result->setSymmetry(manifest.symmetry))
            return reject("Invalid drawing guide or symmetry in project.");
        const auto modes=result->blendModes();
        const QRect canvas=impl->image->bounds();
        for (int i=0;i<manifest.layers.size();++i) {
            const auto &entry=manifest.layers[i];
            if (!modes.contains(entry.layer.blend)) return reject("Unsupported layer blend mode.");
            QByteArray raw;
            if (!project::readPixels(file,project::byteCount(entry.rect,4),raw,error)) return {};
            if (i>0 && !impl->appendLayer(entry.layer.name)) return reject("Could not restore layer.");
            impl->image->waitForDone();
            auto node=impl->layers[i];
            auto device=node->paintDevice();
            if (device->pixelSize()!=4 || device->colorSpace()->id()!="RGBA")
                return reject("Incompatible native layer color space.");
            if (entry.layer.text) {
                VectorEntry vector;
                for (const auto &object:entry.vectorObjects) {
                    const auto prepared=prepareObject(object,canvas);
                    if (!prepared) return reject("Invalid or unavailable text source.");
                    vector.objects.append(prepared->entry);
                }
                vector.selected=vector.objects.isEmpty()?-1:0;
                impl->texts.insert(node.data(),vector);
            }
            if (!raw.isEmpty()) device->writeBytes(reinterpret_cast<const quint8*>(raw.constData()),entry.rect);
            node->setName(entry.layer.name);
            node->setOpacity(entry.opacityByte);
            node->setCompositeOpId(entry.layer.blend);
            node->setAlphaLocked(entry.layer.alphaLocked);
            node->disableAlphaChannel(entry.layer.alphaInherited);
            node->setVisible(entry.layer.visible);
            if (!entry.rect.isEmpty()) node->setDirty(entry.rect);
        }
        if (manifest.selection) {
            QByteArray raw;
            if (!project::readPixels(file,project::byteCount(canvas,1),raw,error)) return {};
            impl->selection=impl->newSelection();
            auto mask=impl->selection->pixelSelection();
            if (mask->pixelSize()!=1) return reject("Incompatible native selection format.");
            mask->writeBytes(reinterpret_cast<const quint8*>(raw.constData()),canvas);
            mask->invalidateOutlineCache();
            impl->selection->updateProjection();
        }
        if (!file.atEnd()) return reject("Unexpected trailing project data.");
        impl->active=manifest.active;
        result->clearHistory();
        impl->refresh();
        return result;
    } catch (const std::exception &exception) {
        return reject(QString::fromUtf8(exception.what()));
    }
}
QString Document::recoveryPath(const QString &projectPath) {
    return projectPath.trimmed().isEmpty() ? QString() : projectPath+QStringLiteral(".recovery");
}
bool Document::saveRecovery(const QString &projectPath,QString *error) const {
    return saveProject(recoveryPath(projectPath),error);
}
std::unique_ptr<Document> Document::openRecovery(const QString &projectPath,QString *error) {
    return openProject(recoveryPath(projectPath),error);
}
bool Document::hasRecovery(const QString &projectPath) {
    const auto path=recoveryPath(projectPath);
    return !path.isEmpty() && QFileInfo(path).isFile();
}
bool Document::discardRecovery(const QString &projectPath,QString *error) {
    if (error) error->clear();
    const auto path=recoveryPath(projectPath);
    if (path.isEmpty()) return project::fail(error,"Project path is empty.");
    QFile file(path);
    if (!file.exists()) return true;
    if (!file.remove()) return project::fail(error,file.errorString());
    return true;
}

}
