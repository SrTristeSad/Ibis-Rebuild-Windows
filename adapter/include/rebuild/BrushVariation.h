// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QPointF>
#include <QRect>
#include <QtGlobal>
#include <algorithm>
#include <cmath>

namespace rebuild {
// Unit amounts, except deviation (-1..1) and particle diameter (px at
// reference width 100). Random channels are indexed, so replaying a gesture
// or changing one property does not reshuffle unrelated properties.
struct BrushVariation {
    double position=0,size=0,opacity=0,spacing=0,angle=0;
    double particle=5,density=1,deviation=0;
    bool scatter=false,absolute=false,radial=false;
    quint32 seed=0;

    bool enabled() const {return scatter||position||size||opacity||spacing||angle;}
    double sample(quint32 dab,quint32 channel) const {
        quint32 v=seed+dab*0x9e3779b1u+channel*0x85ebca77u;
        v^=v>>16;v*=0x7feb352du;v^=v>>15;v*=0x846ca68bu;v^=v>>16;
        return v/4294967296.;
    }
    double step(double base,quint32 dab) const {
        return std::max(.5,base*(1+spacing*(2*sample(dab,0)-1)));
    }
    template<class Draw>
    QRect apply(quint32 dab,QPointF center,double radius,double alpha,double rotation,Draw draw) const {
        if(radius<=0||alpha<=0)return {};
        constexpr double turn=6.283185307179586;
        if(position){
            const double a=turn*sample(dab,1);
            center+=QPointF(std::cos(a),std::sin(a))*(radius*position*std::sqrt(sample(dab,2)));
        }
        // Bound both the number and total area of particles for large tips.
        const double r=scatter?std::min(radius,absolute?particle*.5:radius*particle*.01):radius;
        const double count=scatter?density*std::clamp(radius/r,1.,24.):1.;
        const int n=int(count+sample(dab,3));
        QRect dirty;
        for(int i=0;i<n;++i){
            const quint32 channel=4+5*i;
            QPointF p=center;
            double a=rotation;
            if(scatter){
                const double direction=turn*sample(dab,channel);
                const double u=sample(dab,channel+1);
                const double distance=(radius-r)*std::pow(u,.5*std::exp2(-3*deviation));
                p+=QPointF(std::cos(direction),std::sin(direction))*distance;
                if(radial)a+=direction;
            }
            if(angle)a+=turn*angle*(sample(dab,channel+2)-.5);
            const double width=r*(1-size*sample(dab,channel+3));
            const double value=alpha*(1-opacity*sample(dab,channel+4));
            dirty|=draw(p,width,value,a);
        }
        return dirty;
    }
};
}
