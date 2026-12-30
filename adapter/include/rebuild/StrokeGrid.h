// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QTransform>
#include <QPolygonF>
#include <algorithm>
#include <cmath>

namespace rebuild {
// Grid coordinates count cells. A single homography drives the overlay,
// pen-down hit test and the transformations between repeated cells.
struct StrokeGrid {
    int columns=1,rows=1;
    QTransform toPlane,fromPlane;
    bool valid=false;
    StrokeGrid(const QPolygonF &corners,int nx,int ny)
        :columns(std::clamp(nx,1,10)),rows(std::clamp(ny,1,10)){
        if(corners.size()!=4)return;
        double sign=0;
        for(int i=0;i<4;++i){
            const auto a=corners[(i+1)%4]-corners[i],b=corners[(i+2)%4]-corners[(i+1)%4];
            const double cross=a.x()*b.y()-a.y()*b.x();
            if(!std::isfinite(cross)||std::abs(cross)<1e-5||cross*sign<0)return;
            sign=cross;
        }
        const double w=columns,h=rows;
        QPolygonF domain;domain<<QPointF()<<QPointF(w,0)<<QPointF(w,h)<<QPointF(0,h);
        if(!QTransform::quadToQuad(domain,corners,toPlane))return;
        fromPlane=toPlane.inverted(&valid);
    }
    QPointF point(double x,double y)const{return toPlane.map(QPointF(x,y));}
    QPoint workCell()const{return {columns/2,0};}
    QPolygonF cell(QPoint index)const{
        const int x=index.x(),y=index.y();
        QPolygonF result;result<<point(x,y)<<point(x+1,y)<<point(x+1,y+1)<<point(x,y+1);
        return result;
    }
    QPoint locate(QPointF p)const{
        const auto q=fromPlane.map(p);
        if(!valid||!(q.x()>=0&&q.x()<=columns&&q.y()>=0&&q.y()<=rows))return {-1,-1};
        return {std::min(int(q.x()),columns-1),std::min(int(q.y()),rows-1)};
    }
    QTransform copy(QPoint source,int x,int y)const{
        return fromPlane*QTransform::fromTranslate(x-source.x(),y-source.y())*toPlane;
    }
};
}
