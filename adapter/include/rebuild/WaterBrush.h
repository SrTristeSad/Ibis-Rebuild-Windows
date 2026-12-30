// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QImage>
#include <QColor>
#include <QLineF>
#include <QVector>
#include <algorithm>
#include <cmath>

namespace rebuild {
// The source is the layer at pen-down. Preview pixels never feed back into
// the sample. Carry premultiplied pigment so empty pixels cannot add black.
class WaterBrush {
    struct Pigment {
        double r=0,g=0,b=0,a=0;
        void add(QRgb color,double weight){
            const double w=weight*qAlpha(color)/255.;
            r+=qRed(color)*w;g+=qGreen(color)*w;b+=qBlue(color)*w;a+=w;
        }
        Pigment toward(const Pigment &p,double t)const{
            return {r+(p.r-r)*t,g+(p.g-g)*t,b+(p.b-b)*t,a+(p.a-a)*t};
        }
        QRgb tint(QRgb color,double t)const{
            auto channel=[&](int value,double pigment){
                return std::clamp(qRound(value*(1-t*a)+t*pigment),0,255);
            };
            return qRgb(channel(qRed(color),r),channel(qGreen(color),g),channel(qBlue(color),b));
        }
    };
    QImage source,ink;
    QRgb paint=0,current=0;
    double mix=0,wet=0,drag=0;
    // Each arm samples its own path, sharing only the source and output.
    struct Pickup {
        Pigment carried;
        QPointF previous;
        bool loaded=false;
    };
    QVector<Pickup> pickups;
public:
    bool begin(const QImage &base,QRgb color,double mixing,double moisture,double pull){
        source=base;
        ink=QImage(base.size(),QImage::Format_ARGB32);
        if(source.isNull()||ink.isNull())return false;
        paint=color;mix=mixing;wet=moisture;drag=pull;
        reset();return true;
    }
    bool active()const{return !ink.isNull();}
    const QImage &pixels()const{return ink;}
    void reset(){
        pickups.clear();current=paint;
        if(active())ink.fill(0);
    }
    void advance(QPointF position,double radius,const QImage &selection,int arm=0){
        if(!mix&&!drag)return;
        if(arm>=pickups.size())pickups.resize(arm+1);
        auto &[carried,previous,loaded]=pickups[arm];
        Pigment local;
        // A small weighted grid keeps pickup cost independent of brush size.
        for(int j=-1;j<=1;++j)for(int i=-1;i<=1;++i){
            const int x=int(std::floor(position.x()+i*radius*.5));
            const int y=int(std::floor(position.y()+j*radius*.5));
            if(!source.valid(x,y))continue;
            const double selected=selection.isNull()?1.:selection.constScanLine(y)[x]/255.;
            const double weight=(i?1.:2.)*(j?1.:2.)/16.;
            local.add(source.pixelColor(x,y).rgba(),weight*selected);
        }
        if(!loaded||!drag)carried=local;
        else{
            const double distance=QLineF(previous,position).length();
            const double reach=std::max(1.,radius*(1+5*drag)*(1+wet));
            carried=carried.toward(local,1-std::exp(-distance/reach));
        }
        previous=position;loaded=true;
        current=carried.tint(local.tint(paint,mix),drag);
    }
    QRgb *row(int y){return reinterpret_cast<QRgb*>(ink.scanLine(y));}
    QRgb deposit(int coverage,int selected)const{
        // Dilution is applied once per pixel, independently of event count.
        const int alpha=qRound(coverage*(selected/255.)*(1-.8*wet));
        return qRgba(qRed(current),qGreen(current),qBlue(current),alpha);
    }
};
}
