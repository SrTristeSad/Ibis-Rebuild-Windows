// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "NativeShapes.h"
#include "LayerDocument.h"
#include <rebuild/VectorTools.h>
#include <QJsonArray>
#include <QJsonObject>
#include <QPainterPathStroker>

namespace paintShapes {
// Preserve cubic control points and separate subpaths (e.g. arrowheads).
struct Object {
    QString name;
    QColor stroke=Qt::black,fill=Qt::transparent;
    double width=1;
    bool felt=true;
    QVector<rebuild::GeometrySettings> parts;

    bool operator==(const Object &o)const{
        if(felt!=o.felt||name!=o.name||stroke!=o.stroke||fill!=o.fill||width!=o.width||parts.size()!=o.parts.size())return false;
        for(int i=0;i<parts.size();++i){
            const auto &a=parts[i],&b=o.parts[i];
            if(a.startCap!=b.startCap||a.endCap!=b.endCap||a.curveClosed!=b.curveClosed||a.curveNodes.size()!=b.curveNodes.size())return false;
            for(int j=0;j<a.curveNodes.size();++j){
                const auto &x=a.curveNodes[j],&y=b.curveNodes[j];
                if(x.anchor!=y.anchor||x.incoming!=y.incoming||x.outgoing!=y.outgoing)return false;
            }
        }
        return true;
    }
    bool valid()const{
        if(parts.isEmpty()||parts.size()>16||!stroke.isValid()||!fill.isValid()||
           !std::isfinite(width)||width<.1||width>512)return false;
        for(const auto &g:parts)
            if(rebuild::Document::geometryPath(g).isEmpty()||(!stroke.alpha()&&!(g.curveClosed&&fill.alpha())))return false;
        return true;
    }
    void map(const QTransform &m){
        for(auto &g:parts)for(auto &n:g.curveNodes){
            n.anchor=m.map(n.anchor);n.incoming=m.map(n.incoming);n.outgoing=m.map(n.outgoing);
        }
    }
    QPainterPath path()const{
        QPainterPath p;
        for(const auto &g:parts)p.addPath(rebuild::Document::geometryPath(g));
        return p;
    }
    bool contains(QPointF point,double tolerance)const{
        QPainterPathStroker hit;hit.setWidth(width+2*tolerance);
        for(const auto &g:parts){
            const auto p=rebuild::Document::geometryPath(g);
            if((fill.alpha()&&g.curveClosed&&p.contains(point))||hit.createStroke(p).contains(point))return true;
        }
        return false;
    }
    void importPath(const QPainterPath &p){
        parts.clear();
        for(int i=0;i<p.elementCount();++i){
            auto e=p.elementAt(i);
            if(e.isMoveTo()){
                rebuild::GeometrySettings part;part.shape=rebuild::DrawingShape::Bezier;
                parts.append(part);
            }
            auto &nodes=parts.last().curveNodes;
            QPointF anchor(e.x,e.y),in=anchor;
            if(e.isCurveTo()){
                nodes.last().outgoing=anchor;
                auto c=p.elementAt(++i),end=p.elementAt(++i);
                in={c.x,c.y};anchor={end.x,end.y};
            }
            nodes.append(rebuild::CurveNode{anchor,in,anchor});
        }
        for(auto &g:parts){
            auto &nodes=g.curveNodes;
            if(nodes.size()>3&&QLineF(nodes.first().anchor,nodes.last().anchor).length()<.01){
                nodes.first().incoming=nodes.last().incoming;nodes.removeLast();g.curveClosed=true;
            }else if(fill.alpha()&&nodes.size()>=3)g.curveClosed=true;
        }
    }
};
using Objects=QVector<Object>;
using Layers=QMap<int,Objects>;
// Match the decoder's document-wide budgets when adding a batch.
constexpr int MaxShapes=4096,MaxNodes=262144;
struct ShapeBudget {
    qint64 objects=0,nodes=0;
    bool include(const Object &object,int copies=1){
        objects+=copies;
        for(const auto &part:object.parts){
            if(part.curveNodes.size()>128)return false;
            nodes+=qint64(copies)*part.curveNodes.size();
        }
        return objects<=MaxShapes&&nodes<=MaxNodes;
    }
    bool include(const Objects &list,int copies=1){
        for(const auto &o:list)if(!include(o,copies))return false;
        return true;
    }
};
inline bool fitsProject(const Layers &layers,const Object &source,int copies){
    ShapeBudget budget;
    if(!budget.include(source,copies))return false;
    for(const auto &list:layers)if(!budget.include(list))return false;
    return true;
}
inline bool fitsReplacement(const Layers &layers,int id,const Objects &replacement){
    ShapeBudget budget;
    if(!budget.include(replacement))return false;
    for(auto it=layers.cbegin();it!=layers.cend();++it)
        if(it.key()!=id&&!budget.include(it.value()))return false;
    return true;
}
inline bool fitsDuplicate(const Layers &layers,const paint::LayerDocument &doc,int branch){
    ShapeBudget budget;
    for(auto it=layers.cbegin();it!=layers.cend();++it)
        if(!budget.include(it.value(),doc.within(it.key(),branch)?2:1))return false;
    return true;
}
inline QJsonArray encode(const Layers &layers){
    QJsonArray list;
    for(auto it=layers.cbegin();it!=layers.cend();++it)for(const auto &o:it.value()){
        QJsonArray parts;
        for(const auto &g:o.parts){
            QJsonArray nodes;
            for(auto n:g.curveNodes)nodes.append(QJsonArray{n.anchor.x(),n.anchor.y(),n.incoming.x(),
                n.incoming.y(),n.outgoing.x(),n.outgoing.y()});
            parts.append(QJsonObject{{"startCap",g.startCap},{"endCap",g.endCap},{"closed",g.curveClosed},{"nodes",nodes}});
        }
        list.append(QJsonObject{{"layer",it.key()},{"name",o.name},{"width",o.width},{"felt",o.felt},
            {"stroke",o.stroke.name(QColor::HexArgb)},{"fill",o.fill.name(QColor::HexArgb)},{"parts",parts}});
    }
    return list;
}
inline bool decode(QJsonValue value,const paint::Document &doc,Layers &layers){
    layers.clear();
    if(value.isUndefined())return true;
    if(!value.isArray()||value.toArray().size()>MaxShapes)return false;
    int total=0;
    for(auto v:value.toArray()){
        const auto j=v.toObject();const int id=j.value("layer").toInt();
        if(std::none_of(doc.layers.begin(),doc.layers.end(),[id](const auto &l){
            return l.id==id&&l.kind==paint::VectorLayer;}))return false;
        Object o;o.felt=j.value("felt").toBool(true);o.name=j.value("name").toString().left(80);o.width=j.value("width").toDouble();
        o.stroke=QColor(j.value("stroke").toString());o.fill=QColor(j.value("fill").toString());
        for(auto part:j.value("parts").toArray()){
            if(o.parts.size()>=16)return false;
            rebuild::GeometrySettings g;g.shape=rebuild::DrawingShape::Bezier;
            g.startCap=std::clamp(part.toObject().value("startCap").toInt(-1),-1,1);
            g.endCap=std::clamp(part.toObject().value("endCap").toInt(-1),-1,1);
            g.curveClosed=part.toObject().value("closed").toBool();
            for(auto item:part.toObject().value("nodes").toArray()){
                auto a=item.toArray();
                if(a.size()!=6||g.curveNodes.size()>=128||++total>MaxNodes)return false;
                for(auto val:a)if(!val.isDouble())return false;
                g.curveNodes.append(rebuild::CurveNode{{a[0].toDouble(),a[1].toDouble()},
                    {a[2].toDouble(),a[3].toDouble()},{a[4].toDouble(),a[5].toDouble()}});
            }
            o.parts.append(g);
        }
        if(!o.valid())return false;
        layers[id].append(o);
    }
    return true;
}
struct Projection {
    Objects source;
    int mode=-1;
    QImage pixels;
    template<class Canvas> bool render(const Canvas &canvas,const Objects &objects){
        const QSize size(canvas.doc->width,canvas.doc->height);
        if(size.width()>8192||size.height()>8192)return false;
        if(pixels.size()==size&&mode==canvas.colorMode&&objects==source)return true;
        try{
            QVector<rebuild::GeometrySettings> paths;
            for(const auto &o:objects)for(auto g:o.parts){
                g.flatNib=!o.felt;g.stroke=canvas.displayColor(o.stroke);g.strokeWidth=o.width;
                g.fill=canvas.displayColor(o.fill);
                g.transform.translate(size.width()/2.,size.height()/2.);
                paths.append(g);
            }
            rebuild::Document doc(size.width(),size.height());
            if(!doc.addGeometryObjects(doc.activeLayer(),paths,QStringLiteral("Formas")))return false;
            auto image=doc.projection();
            if(image.isNull())return false;
            source=objects;mode=canvas.colorMode;pixels=image;return true;
        }catch(const std::exception &e){qWarning("Paint vector projection: %s",e.what());return false;}
    }
};
}
