// SPDX-License-Identifier: GPL-3.0-only
#include <rebuild/RasterResolution.h>
#include "ProjectFormat.h"
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtEndian>
#include <cmath>
#include <zlib.h>

namespace rebuild::project {
namespace {
const QByteArray Magic("RBLDPRJ\0",8);
constexpr quint32 LegacyVersion=1;
constexpr quint32 AffineTextVersion=2;
constexpr quint32 TypographyVersion=8;
constexpr quint32 ExtendedSpanVersion=9;
constexpr qint64 MaxManifest=4LL*1024*1024;
constexpr qint64 MaxBlock=270LL*1024*1024;

bool writeExact(QIODevice &file,const QByteArray &data) {
    return file.write(data)==data.size();
}
bool writeU32(QIODevice &file,quint32 number) {
    char bytes[4];
    qToBigEndian(number,bytes);
    return file.write(bytes,4)==4;
}
bool readU32(QIODevice &file,quint32 &number) {
    const auto bytes=file.read(4);
    if (bytes.size()!=4) return false;
    number=qFromBigEndian<quint32>(bytes.constData());
    return true;
}
bool writeChunk(QIODevice &file,const QByteArray &data) {
    return writeU32(file,quint32(data.size()))
        && writeExact(file,QCryptographicHash::hash(data,QCryptographicHash::Sha256))
        && writeExact(file,data);
}
bool readChunk(QIODevice &file,qint64 maximum,QByteArray &data) {
    quint32 length=0;
    if (!readU32(file,length) || length>maximum || file.bytesAvailable()<qint64(length)+32)
        return false;
    const auto hash=file.read(32);
    data=file.read(length);
    return hash.size()==32 && data.size()==length
        && QCryptographicHash::hash(data,QCryptographicHash::Sha256)==hash;
}
QJsonArray point(const QPointF &p) { return {p.x(),p.y()}; }
QJsonArray rect(const QRect &r) { return {r.x(),r.y(),r.width(),r.height()}; }
bool integer(const QJsonValue &v,int minimum,int maximum,int &result) {
    if (!v.isDouble()) return false;
    const double x=v.toDouble();
    if (!std::isfinite(x) || x<minimum || x>maximum || std::floor(x)!=x) return false;
    result=int(x); return true;
}
bool real(const QJsonValue &v,qreal &result) {
    if (!v.isDouble() || !std::isfinite(v.toDouble())) return false;
    result=v.toDouble(); return true;
}
bool boolean(const QJsonValue &v,bool &result) {
    if (!v.isBool()) return false;
    result=v.toBool(); return true;
}
bool string(const QJsonValue &v,int maximum,QString &result) {
    if (!v.isString() || v.toString().size()>maximum) return false;
    result=v.toString(); return true;
}
bool readPoint(const QJsonValue &v,QPointF &p) {
    if (!v.isArray()) return false;
    const auto a=v.toArray(); qreal x,y;
    if (a.size()!=2 || !real(a[0],x) || !real(a[1],y)) return false;
    p=QPointF(x,y); return true;
}
bool readRect(const QJsonValue &v,const QSize &size,QRect &r) {
    if (!v.isArray()) return false;
    const auto a=v.toArray(); int x,y,w,h;
    if (a.size()!=4 || !integer(a[0],0,size.width(),x) ||
        !integer(a[1],0,size.height(),y) ||
        !integer(a[2],0,size.width()-x,w) ||
        !integer(a[3],0,size.height()-y,h)) return false;
    if ((w==0 || h==0) && (x!=0 || y!=0 || w!=0 || h!=0)) return false;
    r=QRect(x,y,w,h); return true;
}
bool color(const QJsonValue &v,QColor &c) {
    QString s;
    if (!string(v,9,s) || s.size()!=9 || !s.startsWith('#')) return false;
    c=QColor(s); return c.isValid();
}
bool hasTextBackground(const TextSettings &t) {
    return t.backgroundColor!=QColor(Qt::transparent)||t.marginX!=0||t.marginY!=0;
}
bool hasExtendedSpans(const TextSettings &t){
    for(const auto &s:t.spans)if(s.extended())return true;
    return false;
}
bool hasTypography(const TextSettings &t) {
    return t.writingMode!=TextWritingMode::Horizontal||!t.spans.isEmpty();
}
QJsonObject encodeText(const TextSettings &t) {
    QJsonObject object{{"content",t.content},{"fontFamily",t.fontFamily},{"fontSize",t.fontSize},
            {"color",t.color.name(QColor::HexArgb)},{"outlineColor",t.outlineColor.name(QColor::HexArgb)},
            {"outlineWidth",t.outlineWidth},{"fontWeight",t.fontWeight},{"italic",t.italic},
            {"alignment",int(t.alignment)},{"letterSpacing",t.letterSpacing},{"lineSpacing",t.lineSpacing},
            {"position",point(t.position)},{"rotation",t.rotation},{"scaleX",t.scaleX},{"scaleY",t.scaleY}};
    if(t.shearX!=0 || t.mirrorX || t.mirrorY) {
        object["shearX"]=t.shearX;object["mirrorX"]=t.mirrorX;object["mirrorY"]=t.mirrorY;
    }
    if(hasTextBackground(t)){
        object["backgroundColor"]=t.backgroundColor.name(QColor::HexArgb);
        object["marginX"]=t.marginX;object["marginY"]=t.marginY;
    }
    if(hasTypography(t)){
        object["writingMode"]=int(t.writingMode);
        QJsonArray spans;
        for(const auto &span:t.spans){
            QJsonObject entry{{"start",span.start},{"length",span.length},{"weight",span.weight},{"italic",span.italic}};
            if(span.color.isValid())entry["color"]=span.color.name(QColor::HexArgb);
            if(!span.fontFamily.isEmpty())entry["fontFamily"]=span.fontFamily;
            if(span.fontSize)entry["fontSize"]=span.fontSize;
            if(span.outlineWidth>=0)entry["outlineWidth"]=span.outlineWidth;
            if(span.outlineColor.isValid())entry["outlineColor"]=span.outlineColor.name(QColor::HexArgb);
            spans.append(entry);
        }
        object["spans"]=spans;
    }
    return object;
}
bool decodeText(const QJsonValue &value,TextSettings &t) {
    if (!value.isObject()) return false;
    const auto o=value.toObject(); int alignment;
    if (!string(o["content"],4096,t.content) || !string(o["fontFamily"],256,t.fontFamily)
        || !real(o["fontSize"],t.fontSize) || !color(o["color"],t.color)
        || !color(o["outlineColor"],t.outlineColor) || !real(o["outlineWidth"],t.outlineWidth)
        || !integer(o["fontWeight"],100,900,t.fontWeight) || !boolean(o["italic"],t.italic)
        || !integer(o["alignment"],0,2,alignment) || !real(o["letterSpacing"],t.letterSpacing)
        || !real(o["lineSpacing"],t.lineSpacing) || !readPoint(o["position"],t.position)
        || !real(o["rotation"],t.rotation) || !real(o["scaleX"],t.scaleX) || !real(o["scaleY"],t.scaleY))
        return false;
    if (o.contains("shearX") || o.contains("mirrorX") || o.contains("mirrorY")) {
        if (!real(o["shearX"],t.shearX) || !boolean(o["mirrorX"],t.mirrorX) ||
            !boolean(o["mirrorY"],t.mirrorY) || qAbs(t.shearX)>16) return false;
    }
    if(o.contains("backgroundColor")||o.contains("marginX")||o.contains("marginY")){
        if(!color(o["backgroundColor"],t.backgroundColor)||
           !real(o["marginX"],t.marginX)||!real(o["marginY"],t.marginY)||
           t.marginX<0||t.marginX>512||t.marginY<0||t.marginY>512)return false;
    }
    if(o.contains("writingMode")||o.contains("spans")){
        int mode;
        if(!integer(o["writingMode"],0,int(TextWritingMode::VerticalLeftToRight),mode)||!o["spans"].isArray())return false;
        t.writingMode=TextWritingMode(mode);
        const auto spans=o["spans"].toArray();
        if(spans.size()>4096)return false;
        for(const auto &value:spans){
            if(!value.isObject())return false;
            const auto entry=value.toObject();
            TextSpan span;
            if(!integer(entry["start"],0,int(t.content.size()),span.start)||
               !integer(entry["length"],1,int(t.content.size()),span.length)||
               !integer(entry["weight"],0,900,span.weight)||!integer(entry["italic"],-1,1,span.italic)||
               (entry.contains("color")&&!color(entry["color"],span.color)))return false;
            if((entry.contains("fontFamily")&&!string(entry["fontFamily"],256,span.fontFamily))||
               (entry.contains("fontSize")&&!integer(entry["fontSize"],1,512,span.fontSize))||
               (entry.contains("outlineWidth")&&!integer(entry["outlineWidth"],0,64,span.outlineWidth))||
               (entry.contains("outlineColor")&&!color(entry["outlineColor"],span.outlineColor)))return false;
            t.spans.append(span);
        }
    }
    t.alignment=TextAlignment(alignment); return t.validTypography();
}
QJsonObject encodeGeometry(const GeometrySettings &g) {
    const auto &t=g.transform;
    QJsonObject result{{"shape",int(g.shape)},{"start",point(g.start)},{"end",point(g.end)},
            {"fill",g.fill.name(QColor::HexArgb)},{"stroke",g.stroke.name(QColor::HexArgb)},
            {"strokeWidth",g.strokeWidth},{"transform",QJsonArray{t.m11(),t.m12(),t.m21(),t.m22(),t.dx(),t.dy()}}};
    if(g.shape==DrawingShape::Polygon) {
        QJsonArray vertices;for(const auto &vertex:g.vertices)vertices.append(point(vertex));
        result["vertices"]=vertices;
    }
    if(g.shape==DrawingShape::Bezier) {
        QJsonArray nodes;
        for(const auto &node:g.curveNodes)nodes.append(QJsonArray{point(node.anchor),point(node.incoming),point(node.outgoing)});
        result["curveNodes"]=nodes;result["curveClosed"]=g.curveClosed;
    }
    return result;
}
bool decodeGeometry(const QJsonValue &value,GeometrySettings &g) {
    if(!value.isObject())return false;
    const auto o=value.toObject();int shape;
    if(!integer(o["shape"],0,int(DrawingShape::Bezier),shape)
       ||!readPoint(o["start"],g.start)||!readPoint(o["end"],g.end)
       ||!color(o["fill"],g.fill)||!color(o["stroke"],g.stroke)
       ||!real(o["strokeWidth"],g.strokeWidth)||g.strokeWidth<0||g.strokeWidth>512
       ||!o["transform"].isArray())return false;
    const auto array=o["transform"].toArray();
    if(array.size()!=6)return false;
    qreal values[6];
    for(int i=0;i<6;++i)if(!real(array[i],values[i])||qAbs(values[i])>65536)return false;
    for(const auto &p:{g.start,g.end})if(qAbs(p.x())>65536||qAbs(p.y())>65536)return false;
    g.transform=QTransform(values[0],values[1],values[2],values[3],values[4],values[5]);
    g.shape=DrawingShape(shape);
    if(g.shape==DrawingShape::Polygon) {
        if(!o["vertices"].isArray())return false;
        const auto vertices=o["vertices"].toArray();
        if(vertices.size()<3||vertices.size()>128)return false;
        for(const auto &v:vertices){QPointF vertex;if(!readPoint(v,vertex))return false;g.vertices.append(vertex);}
    } else if(o.contains("vertices"))return false;
    if(g.shape==DrawingShape::Bezier) {
        if(!o["curveNodes"].isArray()||!boolean(o["curveClosed"],g.curveClosed))return false;
        const auto nodes=o["curveNodes"].toArray();
        if(nodes.size()>128)return false;
        for(const auto &value:nodes) {
            if(!value.isArray())return false;
            const auto array=value.toArray();CurveNode node;
            if(array.size()!=3||!readPoint(array[0],node.anchor)||!readPoint(array[1],node.incoming)||!readPoint(array[2],node.outgoing))return false;
            g.curveNodes.append(node);
        }
    } else if(o.contains("curveNodes")||o.contains("curveClosed"))return false;
    return g.transform.isInvertible()&&!Document::geometryPath(g).isEmpty();
}
bool hasGeometry(const LayerRecord &layer) {
    for(const auto &object:layer.vectorObjects)if(std::holds_alternative<GeometrySettings>(object))return true;
    return false;
}
bool hasCustomPolygon(const LayerRecord &layer) {
    for(const auto &object:layer.vectorObjects)
        if(const auto *g=std::get_if<GeometrySettings>(&object);g&&g->shape==DrawingShape::Polygon)return true;
    return false;
}
bool hasBezier(const LayerRecord &layer) {
    for(const auto &object:layer.vectorObjects)
        if(const auto *g=std::get_if<GeometrySettings>(&object);g&&g->shape==DrawingShape::Bezier)return true;
    return false;
}
QByteArray encodeManifest(const Manifest &m) {
    QJsonArray layers,handles;
    for (const auto &r:m.layers) {
        QJsonObject o{{"name",r.layer.name},{"visible",r.layer.visible},{"opacity",r.opacityByte},
                      {"blend",r.layer.blend},{"alphaLocked",r.layer.alphaLocked},
                      {"alphaInherited",r.layer.alphaInherited},{"rect",rect(r.rect)}};
        if(r.layer.text&&hasGeometry(r)) {
            QJsonArray objects;
            for(const auto &object:r.vectorObjects) {
                if(const auto *text=std::get_if<TextSettings>(&object))objects.append(QJsonObject{{"text",encodeText(*text)}});
                else objects.append(QJsonObject{{"geometry",encodeGeometry(std::get<GeometrySettings>(object))}});
            }
            o["vectorObjects"]=objects;
        } else if(r.layer.text&&r.vectorObjects.size()==1)
            o["text"]=encodeText(std::get<TextSettings>(r.vectorObjects.first()));
        else if(r.layer.text) {
            QJsonArray objects;
            for(const auto &object:r.vectorObjects)objects.append(encodeText(std::get<TextSettings>(object)));
            o["vectorTexts"]=objects;
        }
        layers.append(o);
    }
    for (const auto &p:m.guide.handles) handles.append(point(p));
    const QJsonObject guide{{"type",int(m.guide.type)},{"handles",handles},
                            {"visible",m.guide.visible},{"snap",m.guide.snap}};
    const QJsonObject symmetry{{"center",point(m.symmetry.center)},{"mirrorX",m.symmetry.mirrorX},
                               {"mirrorY",m.symmetry.mirrorY},{"visible",m.symmetry.visible}};
    return QJsonDocument(QJsonObject{{"width",m.size.width()},{"height",m.size.height()},
        {"active",m.active},{"layers",layers},{"guide",guide},{"symmetry",symmetry},
        {"selection",m.selection},{"pixels","BGRA8"}}).toJson(QJsonDocument::Compact);
}
bool decodeManifest(const QByteArray &data,Manifest &m) {
    QJsonParseError parse;
    const auto doc=QJsonDocument::fromJson(data,&parse);
    if (parse.error!=QJsonParseError::NoError || !doc.isObject()) return false;
    const auto o=doc.object(); int w,h;
    if (!integer(o["width"],1,RasterResolution::MaxSide,w) || !integer(o["height"],1,RasterResolution::MaxSide,h) ||
        !RasterResolution::native({w,h}) ||
        o["pixels"].toString()!="BGRA8" || !o["layers"].isArray() ||
        !boolean(o["selection"],m.selection) || !o["guide"].isObject() ||
        !o["symmetry"].isObject()) return false;
    m.size=QSize(w,h);
    const auto layers=o["layers"].toArray();
    if (layers.isEmpty() || layers.size()>MaxLayers ||
        !integer(o["active"],0,int(layers.size())-1,m.active)) return false;
    qint64 total=m.selection ? qint64(w)*h : 0;
    for (const auto &value:layers) {
        if (!value.isObject()) return false;
        const auto l=value.toObject(); LayerRecord r;
        if (!string(l["name"],MaxLayerName,r.layer.name) || r.layer.name.trimmed().isEmpty()
            || !boolean(l["visible"],r.layer.visible) || !integer(l["opacity"],0,255,r.opacityByte)
            || !string(l["blend"],128,r.layer.blend) || r.layer.blend.isEmpty()
            || !boolean(l["alphaLocked"],r.layer.alphaLocked)
            || !boolean(l["alphaInherited"],r.layer.alphaInherited)
            || !readRect(l["rect"],m.size,r.rect)) return false;
        r.layer.opacity=qRound(r.opacityByte*100.0/255);
        const int vectorTypes=int(l.contains("text"))+int(l.contains("vectorTexts"))+int(l.contains("vectorObjects"));
        r.layer.text=vectorTypes>0;
        if(r.layer.text) {
            if(r.layer.alphaLocked||vectorTypes!=1)return false;
            if(l.contains("vectorObjects")) {
                if(!l["vectorObjects"].isArray())return false;
                const auto objects=l["vectorObjects"].toArray();
                if(objects.size()>MaxVectorTexts)return false;
                for(const auto &value:objects) {
                    if(!value.isObject())return false;
                    const auto obj=value.toObject();
                    if(obj.size()!=1)return false;
                    if(obj.contains("text")) {
                        TextSettings t;if(!decodeText(obj["text"],t))return false;
                        r.vectorObjects.append(t);
                    } else if(obj.contains("geometry")) {
                        GeometrySettings g;if(!decodeGeometry(obj["geometry"],g))return false;
                        r.vectorObjects.append(g);
                    } else return false;
                }
                if(!hasGeometry(r))return false;
            } else if(l.contains("vectorTexts")) {
                if(!l["vectorTexts"].isArray())return false;
                const auto objects=l["vectorTexts"].toArray();
                if(objects.size()>MaxVectorTexts)return false;
                for(const auto &object:objects) {
                    TextSettings t;if(!decodeText(object,t))return false;
                    r.vectorObjects.append(t);
                }
            } else {
                TextSettings t;if(!decodeText(l["text"],t))return false;
                r.vectorObjects.append(t);
            }
        }
        total+=byteCount(r.rect,4);
        if (total>MaxDecodedBytes) return false;
        m.layers.append(r);
    }
    const auto g=o["guide"].toObject(); int type;
    if (!integer(g["type"],0,4,type) || !g["handles"].isArray() ||
        !boolean(g["visible"],m.guide.visible) || !boolean(g["snap"],m.guide.snap)) return false;
    m.guide.type=GuideType(type);
    const auto handles=g["handles"].toArray();
    if (handles.size()>3) return false;
    for (const auto &v:handles) {
        QPointF p;
        if (!readPoint(v,p)) return false;
        m.guide.handles.append(p);
    }
    const auto s=o["symmetry"].toObject();
    return readPoint(s["center"],m.symmetry.center) &&
        boolean(s["mirrorX"],m.symmetry.mirrorX) && boolean(s["mirrorY"],m.symmetry.mirrorY)
        && boolean(s["visible"],m.symmetry.visible);
}
}

bool fail(QString *error,const QString &message) {
    if (error) *error=message;
    return false;
}
qint64 byteCount(const QRect &r,int channels) {
    return r.isEmpty() ? 0 : qint64(r.width())*r.height()*channels;
}
bool writeManifest(QIODevice &file,const Manifest &m,QString *error) {
    const auto data=encodeManifest(m);
    Manifest validated;
    if (data.size()>MaxManifest || !decodeManifest(data,validated))
        return fail(error,"Project exceeds format limits or contains invalid metadata.");
    // Version 3 introduces collections; old readers must reject rather than
    // silently flatten the editable objects.
    quint32 version=LegacyVersion;
    for(const auto &layer:m.layers) {
        if(hasBezier(layer))version=qMax(version,quint32(6));
        if(hasCustomPolygon(layer))version=qMax(version,quint32(5));
        if(hasGeometry(layer))version=qMax(version,quint32(4));
        if(layer.layer.text&&layer.vectorObjects.size()!=1)version=qMax(version,quint32(3));
        for(const auto &object:layer.vectorObjects)
            if(const auto *t=std::get_if<TextSettings>(&object)){
                if(hasExtendedSpans(*t))version=qMax(version,ExtendedSpanVersion);
                if(hasTypography(*t))version=qMax(version,TypographyVersion);
                if(hasTextBackground(*t))version=qMax(version,quint32(7));
                if(t->shearX!=0||t->mirrorX||t->mirrorY)version=qMax(version,AffineTextVersion);
            }
    }
    if (!writeExact(file,Magic) || !writeU32(file,version) || !writeChunk(file,data))
        return fail(error,"Could not write project header.");
    return true;
}
bool readManifest(QIODevice &file,Manifest &m,QString *error) {
    quint32 version=0; QByteArray data;
    if (file.read(Magic.size())!=Magic || !readU32(file,version))
        return fail(error,"Invalid Rebuild project header.");
    if (version!=LegacyVersion && version!=AffineTextVersion && version!=3 && version!=4 && version!=5 && version!=6 && version!=7 && version!=TypographyVersion && version!=ExtendedSpanVersion)
        return fail(error,"Unsupported Rebuild project version.");
    if (!readChunk(file,MaxManifest,data) || !decodeManifest(data,m))
        return fail(error,"Damaged or invalid project manifest.");
    if(version<ExtendedSpanVersion)
        for(const auto &layer:m.layers)
            for(const auto &object:layer.vectorObjects)
                if(const auto *t=std::get_if<TextSettings>(&object);t&&hasExtendedSpans(*t))
                    return fail(error,"Text span fonts, sizes and outlines require project version 9.");
    if(version<TypographyVersion)
        for(const auto &layer:m.layers)
            for(const auto &object:layer.vectorObjects)
                if(const auto *t=std::get_if<TextSettings>(&object);t&&hasTypography(*t))
                    return fail(error,"Vertical text and text spans require project version 8.");
    if(version<7)
        for(const auto &layer:m.layers)
            for(const auto &object:layer.vectorObjects)
                if(const auto *t=std::get_if<TextSettings>(&object);t&&hasTextBackground(*t))
                    return fail(error,"Text backgrounds and margins require project version 7.");
    if(version<6)
        for(const auto &layer:m.layers)if(hasBezier(layer))
            return fail(error,"Editable Bezier curves require project version 6.");
    if(version<5)
        for(const auto &layer:m.layers)if(hasCustomPolygon(layer))
            return fail(error,"Editable polygons require project version 5.");
    if(version<4)
        for(const auto &layer:m.layers)if(hasGeometry(layer))
            return fail(error,"Vector paths require project version 4.");
    if (version<3)
        for (const auto &layer:m.layers)
            if(layer.layer.text && layer.vectorObjects.size()!=1)
                return fail(error,"Multiple text objects require project version 3.");
    if (version==LegacyVersion)
        for (const auto &layer:m.layers)
            for (const auto &object:layer.vectorObjects)
                if(const auto *t=std::get_if<TextSettings>(&object);t&&(t->shearX!=0||t->mirrorX||t->mirrorY))
                    return fail(error,"Affine text requires project version 2.");
    return true;
}
bool writePixels(QIODevice &file,const QByteArray &raw,QString *error) {
    if (raw.isEmpty()) return writeChunk(file,{}) || fail(error,"Could not write empty pixel block.");
    uLongf length=compressBound(uLong(raw.size()));
    QByteArray compressed(qsizetype(length),Qt::Uninitialized);
    const int result=compress2(reinterpret_cast<Bytef*>(compressed.data()),&length,
        reinterpret_cast<const Bytef*>(raw.constData()),uLong(raw.size()),Z_BEST_SPEED);
    if (result!=Z_OK) return fail(error,"Could not compress project pixels.");
    compressed.resize(qsizetype(length));
    return writeChunk(file,compressed) || fail(error,"Could not write pixel block.");
}
bool readPixels(QIODevice &file,qint64 expected,QByteArray &raw,QString *error) {
    QByteArray compressed;
    if (expected<0 || expected>MaxDecodedBytes ||
        !readChunk(file,expected ? qMin(MaxBlock,qint64(compressBound(uLong(expected)))) : 0,compressed))
        return fail(error,"Damaged or oversized project pixel block.");
    if (!expected) { raw.clear(); return true; }
    raw.resize(qsizetype(expected));
    uLongf length=uLongf(expected);
    uLong sourceLength=uLong(compressed.size());
    // Unlike an unbounded unpack helper, zlib cannot write past this buffer.
    if (uncompress2(reinterpret_cast<Bytef*>(raw.data()),&length,
        reinterpret_cast<const Bytef*>(compressed.constData()),&sourceLength)!=Z_OK
        || length!=uLongf(expected) || sourceLength!=uLong(compressed.size()))
        return fail(error,"Pixel block does not match its declared dimensions.");
    return true;
}
}
