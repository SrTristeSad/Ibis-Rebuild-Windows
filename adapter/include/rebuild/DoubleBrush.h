// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QImage>
#include <QPointF>
#include <cmath>

namespace rebuild {
// Keep independent coverage until the gesture is composited. A later shadow
// dab must never cover an earlier body dab, even when the path crosses itself.
struct DoubleBrush {
    QImage shadow,priority;
    QRgb bodyColor=0,shadowColor=0;
    QPointF offset;
    double size=0;
    bool absolute=false,textured=false;

    bool active()const{return !shadow.isNull();}
    bool begin(QSize canvas,QRgb body,QRgb shade,double diameter,double scale,
               bool fixed,double degrees,double distance,bool texture,bool rank){
        bodyColor=body;shadowColor=shade;size=scale;absolute=fixed;textured=texture;
        const double radians=degrees*std::acos(-1.)/180.;
        offset=QPointF(std::cos(radians),std::sin(radians))*(diameter*distance*.01);
        shadow=QImage(canvas,QImage::Format_Alpha8);
        if(rank&&texture)priority=QImage(canvas,QImage::Format_Alpha8);
        if(shadow.isNull()||(rank&&texture&&priority.isNull()))return false;
        clear();return true;
    }
    void clear(){
        if(active())shadow.fill(0);
        if(!priority.isNull())priority.fill(0);
    }
    double radius(double bodyRadius)const{return absolute?size*.5:bodyRadius*size*.01;}

    // Straight ARGB for the native compositor. Apply selection once to
    // the combined coverage, so feathered edges do not darken twice.
    QRgb pixel(int body,int shade,int selected)const{
        const int top=body*255,under=shade*(255-body),weight=top+under;
        if(!weight||!selected)return 0;
        auto channel=[&](int a,int b){return (a*top+b*under+weight/2)/weight;};
        return qRgba(channel(qRed(bodyColor),qRed(shadowColor)),
                     channel(qGreen(bodyColor),qGreen(shadowColor)),
                     channel(qBlue(bodyColor),qBlue(shadowColor)),
                     (weight*selected+32512)/65025);
    }
    QImage render(const QImage &body,const QImage &selection,const QRect &area)const{
        QImage ink(area.size(),QImage::Format_ARGB32);
        if(ink.isNull())return {};
        for(int j=0;j<ink.height();++j){
            const int y=j+area.y();
            const auto *front=body.constScanLine(y),*back=shadow.constScanLine(y);
            const auto *clip=selection.isNull()?nullptr:selection.constScanLine(y);
            auto *out=reinterpret_cast<QRgb*>(ink.scanLine(j));
            for(int i=0;i<ink.width();++i){
                const int x=i+area.x();
                out[i]=pixel(front[x],back[x],clip?clip[x]:255);
            }
        }
        return ink;
    }
};
}
