// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <rebuild/RasterResolution.h>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>
#include <algorithm>
#include <cmath>

namespace rebuild {
// Convex comic panels in document coordinates, relative to the canvas center.
// Keep vector boundaries until the destination transform is known.
class PanelMask {
    QPainterPath path;
public:
    PanelMask(){path.setFillRule(Qt::WindingFill);}
    bool empty()const{return path.isEmpty();}
    bool add(QPolygonF polygon){
        if(polygon.size()<3||polygon.size()>256)return false;
        double area=0;
        for(int i=0;i<polygon.size();++i){
            const auto a=polygon.at(i),b=polygon.at((i+1)%polygon.size());
            area+=a.x()*b.y()-b.x()*a.y();
        }
        if(!std::isfinite(area)||area==0)return false;
        // Panels mirrored by a canvas operation may wind in either direction.
        // A consistent winding makes overlapping regions a union, not a hole.
        if(area<0)std::reverse(polygon.begin(),polygon.end());
        path.addPolygon(polygon);path.closeSubpath();
        return true;
    }
    void intersect(QPainter &p)const{
        p.setClipPath(path,Qt::IntersectClip);
    }
    QImage coverage(QSize document,QSize size)const{
        if(empty()||document.isEmpty()||size.isEmpty()||!RasterResolution::native(size))return {};
        QImage result(size,QImage::Format_Alpha8);
        if(result.isNull())return {};
        result.fill(0);
        QPainter p(&result);
        if(!p.isActive())return {};
        p.setRenderHint(QPainter::Antialiasing);
        p.translate(size.width()*.5,size.height()*.5);
        p.scale(double(size.width())/document.width(),double(size.height())/document.height());
        p.fillPath(path,Qt::white);
        p.end();
        return result;
    }
};
}
