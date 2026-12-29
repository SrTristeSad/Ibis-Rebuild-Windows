// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QImage>
#include <QLineF>
#include <QRandomGenerator>
#include <QTransform>
#include <QtMath>
#include <algorithm>
#include <cmath>

namespace rebuild {
// Keep a source snapshot until release, including when painting onto the
// source itself. Selection, opacity and alpha lock belong to compositePixels.
class CopyPen {
public:
    enum class Mode { Relative, Fixed, Moving };
    struct Settings {
        Mode mode=Mode::Relative;
        int pattern=0;
        double diameter=50,spacing=.22,zoom=1,rotation=0,tipAngle=0,jitter=0;
    };
    bool begin(const QImage &image,QPointF origin,QPointF destination,Settings settings){
        if(image.isNull()||settings.zoom<=0||settings.diameter<=0)return false;
        options=settings;
        source=image.convertToFormat(QImage::Format_ARGB32);
        ink=QImage(image.size(),QImage::Format_ARGB32);
        if(source.isNull()||ink.isNull())return false;
        ink.fill(0);
        anchor=origin;start=last=destination;
        step=std::max(1.,options.diameter*options.zoom*options.spacing);
        remaining=step;
        mapping=QTransform();
        mapping.rotate(-options.rotation);
        mapping.scale(1/options.zoom,1/options.zoom);
        tip=QTransform();
        tip.rotate(-options.tipAngle);
        stamp(destination);
        return true;
    }
    void move(QPointF point){
        const QLineF line(last,point);
        const double length=line.length();
        if(!length)return;
        while(remaining<=length+1e-8){
            stamp(line.pointAt(remaining/length));
            remaining+=step;
        }
        remaining-=length;
        last=point;
    }
    QPointF origin()const{return sampleCenter(last);}
    bool moving()const{return options.mode==Mode::Moving;}
    const QImage &pixels()const{return ink;}
private:
    Settings options;
    QImage source,ink;
    QPointF anchor,start,last;
    QTransform mapping,tip;
    double step=1,remaining=0;
    QPointF sampleCenter(QPointF p)const{
        return options.mode==Mode::Fixed?anchor:anchor+mapping.map(p-start);
    }
    // Coverage profiles follow the order of the Paint tip selector.
    double coverage(QPointF p,double radius)const{
        double x=std::abs(p.x()),y=std::abs(p.y());
        double distance=std::hypot(x,y),soft=.5;
        switch(options.pattern){
        case 1:soft=0;break;
        case 2:soft=.75;break;
        case 3:case 4:case 5:
            distance=std::max(x,y*1.5);
            soft=options.pattern==4?0.:options.pattern==3?.35:1.;
            break;
        case 6:return std::pow(std::max(0.,1-distance*distance),3.);
        case 7:soft=1;break;
        case 8:soft=.8;break;
        case 9:soft=.6;break;
        case 10:distance=std::hypot(x,1.8*y);soft=.15;break;
        case 11:soft=.2;break;
        }
        return std::clamp((1-distance+.5/radius)/std::max(1/radius,soft),0.,1.);
    }
    void stamp(QPointF center){
        const double radius=std::max(.5,options.diameter*options.zoom*.5);
        const auto bounds=QRectF(center-QPointF(radius,radius),QSizeF(2*radius,2*radius))
            .toAlignedRect().intersected(ink.rect());
        const QPointF from=sampleCenter(center);
        auto transform=mapping;
        if(options.jitter>0)transform.rotate((QRandomGenerator::global()->generateDouble()*360-180)*options.jitter);
        for(int y=bounds.top();y<=bounds.bottom();++y){
            auto *out=reinterpret_cast<QRgb*>(ink.scanLine(y));
            for(int x=bounds.left();x<=bounds.right();++x){
                const QPointF delta=QPointF(x+.5,y+.5)-center;
                const auto at=from+transform.map(delta);
                const int u=qFloor(at.x()),v=qFloor(at.y());
                if(!source.valid(u,v))continue;
                const auto pixel=reinterpret_cast<const QRgb*>(source.constScanLine(v))[u];
                const int a=qRound(qAlpha(pixel)*coverage(tip.map(delta/radius),radius));
                if(a&&a>=qAlpha(out[x]))out[x]=qRgba(qRed(pixel),qGreen(pixel),qBlue(pixel),a);
            }
        }
    }
};
}
