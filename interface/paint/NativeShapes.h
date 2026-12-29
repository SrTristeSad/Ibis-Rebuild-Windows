// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <rebuild/Document.h>
#include <QVariantMap>
#include <QLineF>
#include <QtMath>
#include <algorithm>
#include <cmath>

namespace paintShapes {
using Nodes=QVector<rebuild::CurveNode>;
inline QPainterPath curve(const Nodes &nodes,bool closed=false){
    rebuild::GeometrySettings g;
    g.shape=rebuild::DrawingShape::Bezier;
    g.curveNodes=nodes;
    g.curveClosed=closed;
    return rebuild::Document::geometryPath(g);
}
inline QPainterPath bubble(QRectF r){
    r=r.normalized();
    if(r.width()<.5||r.height()<.5)return {};
    auto p=[&](double x,double y){return r.topLeft()+QPointF(x*r.width(),y*r.height());};
    QPainterPath path(p(.5,0));
    path.cubicTo(p(.83,0),p(1,.1),p(1,.4));
    path.cubicTo(p(1,.69),p(.85,.8),p(.55,.8));
    path.lineTo(p(.24,1));path.lineTo(p(.32,.78));
    path.cubicTo(p(.1,.74),p(0,.62),p(0,.4));
    path.cubicTo(p(0,.1),p(.17,0),p(.5,0));path.closeSubpath();
    return path;
}
struct Match {QString name;QPainterPath path;};

// Compare equally spaced samples, so a slow corner does not outweigh an edge.
inline QPolygonF sample(const QPainterPath &path){
    QPolygonF points;
    const double length=path.length();
    if(length<=0)return points;
    for(int i=0;i<=64;++i)points<<path.pointAtPercent(path.percentAtLength(length*i/64.));
    return points;
}
inline double error(const QPolygonF &a,const QPolygonF &b){
    double sum=0;
    for(auto p:a){
        double best=1e30;
        for(auto q:b)best=std::min(best,QPointF::dotProduct(p-q,p-q));
        sum+=best;
    }
    return std::sqrt(sum/a.size());
}
inline void simplify(const QPolygonF &points,int first,int last,double tolerance,QPolygonF &out){
    const QPointF d=points[last]-points[first];
    const double norm=std::max(1e-12,QPointF::dotProduct(d,d));
    int split=-1;
    for(int i=first+1;i<last;++i){
        const double t=std::clamp(QPointF::dotProduct(points[i]-points[first],d)/norm,0.,1.);
        const double distance=QLineF(points[i],points[first]+d*t).length();
        if(distance>tolerance){split=i;tolerance=distance;}
    }
    if(split<0){out<<points[last];return;}
    simplify(points,first,split,tolerance,out);
    simplify(points,split,last,tolerance,out);
}
inline Match recognize(const QPolygonF &input,const QVariantMap &settings,double viewScale){
    using rebuild::Document;
    using rebuild::DrawingShape;
    if(input.size()<2)return {};
    const QRectF box=input.boundingRect();
    const double span=std::max(box.width(),box.height());
    if(span*viewScale<12||span<=0)return {};
    QPainterPath raw;raw.addPolygon(input);
    if(raw.length()>span*5)return {};
    const auto points=sample(raw);
    if(points.isEmpty())return {};
    Match best;
    double score=1e9;
    auto consider=[&](QString name,const QPainterPath &path,double penalty,double limit){
        const int priority=std::clamp(settings.value("shape.smart.priority."+name,100).toInt(),0,200);
        if(!priority||path.isEmpty())return;
        const auto target=sample(path);
        if(target.isEmpty())return;
        const double mismatch=std::max(error(points,target),error(target,points))/span;
        if(mismatch>limit)return;
        const double cost=(mismatch+penalty)*100/priority;
        if(cost<score){best={name,path};score=cost;}
    };
    const bool closed=QLineF(points.first(),points.last()).length()<span*.21;
    if(!closed)consider("line",Document::geometryPath(DrawingShape::Line,input.first(),input.last()),.008,.055);
    else{
        const auto center=box.center();
        const double radius=(box.width()+box.height())/4;
        QPainterPath circle;circle.addEllipse(center,radius,radius);
        consider("circle",circle,.007,.06);
        consider("ellipse",Document::geometryPath(DrawingShape::Ellipse,box.topLeft(),box.bottomRight()),.016,.065);
        consider("rectangle",Document::geometryPath(DrawingShape::Rectangle,box.topLeft(),box.bottomRight()),.008,.07);
        // Estimate a regular polygon's center from its vertices, then fit its radius and rotation.
        QPolygonF vertices;vertices<<points.first();
        simplify(points,0,int(points.size())-1,.055*span,vertices);
        vertices.removeLast();
        if(vertices.size()>=3&&vertices.size()<=16){
            QPointF c;for(auto p:vertices)c+=p;c/=double(vertices.size());
            double r=0;for(auto p:vertices)r+=QLineF(c,p).length();r/=vertices.size();
            const double angle=std::atan2(vertices.first().y()-c.y(),vertices.first().x()-c.x());
            rebuild::GeometrySettings g;g.shape=DrawingShape::Polygon;
            for(int i=0;i<vertices.size();++i){
                const double a=angle+qDegreesToRadians(360.*i/vertices.size());
                g.vertices.append(c+r*QPointF(std::cos(a),std::sin(a)));
            }
            consider("polygon",Document::geometryPath(g),.026,.062);
        }
    }
    for(bool smooth:{false,true}){
        const QString name=smooth?"bezier":"polyline";
        const double correction=std::clamp(settings.value("shape.smart."+name,smooth?25:50).toInt(),0,100)/100.;
        QPolygonF corners;corners<<points.first();
        simplify(points,0,int(points.size())-1,span*(.008+.065*correction),corners);
        if(closed)corners.removeLast();
        const int n=int(corners.size());
        if(n<3||n>20)continue;
        Nodes nodes;
        for(int i=0;i<n;++i){
            const auto a=corners[i];
            const auto prev=i?corners[i-1]:closed?corners.last():a;
            const auto next=i+1<n?corners[i+1]:closed?corners.first():a;
            const auto handle=smooth?(next-prev)*((.5+correction)/6.):QPointF();
            nodes.append(rebuild::CurveNode{a,a-handle,a+handle});
        }
        consider(name,curve(nodes,closed),.047+.002*n,.09);
    }
    return best;
}
}
