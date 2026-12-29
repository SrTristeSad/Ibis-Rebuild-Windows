// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QPointF>
#include <QVector>
#include <QtMath>
#include <algorithm>
#include <cmath>

namespace rebuild {
// Geometry is captured in document coordinates once, before the first dab.
// The view's zoom and rotation therefore cannot alter an ongoing stroke.
class StrokeRuler {
public:
    enum class Type { Off, Parallel, Circle, Ellipse, Radial };
    void begin(Type type,QPointF center,double degrees,double rx,double ry,QPointF start){
        kind=type;origin=center;anchor=start;
        const double angle=qDegreesToRadians(degrees);
        axis={std::cos(angle),std::sin(angle)};
        normal={-axis.y(),axis.x()};
        a=std::max(.5,rx);
        b=kind==Type::Circle?a:std::max(.5,ry);
        if(kind==Type::Radial){
            axis=start-center;
            const double length=std::hypot(axis.x(),axis.y());
            if(length<1e-6)kind=Type::Off;
            else axis/=length;
        }
    }
    bool active()const{return kind!=Type::Off;}
    bool curved()const{return kind==Type::Circle||kind==Type::Ellipse;}
    QPointF project(QPointF raw)const{
        if(!active())return raw;
        if(!curved())return anchor+axis*QPointF::dotProduct(raw-anchor,axis);
        return onArc(parameter(raw));
    }
    // Subdivide the shortest arc instead of drawing a chord between sparse
    // pen events. Bound the chord error to roughly a quarter raster pixel.
    QVector<QPointF> segment(QPointF previous,QPointF raw,double scale)const{
        if(!curved())return {project(raw)};
        if(std::hypot(raw.x()-origin.x(),raw.y()-origin.y())<1e-6)return {previous};
        const double start=parameter(previous);
        const double turn=std::remainder(parameter(raw)-start,2*std::acos(-1.));
        const int steps=std::clamp(qCeil(std::abs(turn)*std::sqrt(std::max(a,b)*scale/2.)),1,1024);
        QVector<QPointF> points;points.reserve(steps);
        for(int i=1;i<=steps;++i)points.append(onArc(start+turn*i/steps));
        return points;
    }
private:
    Type kind=Type::Off;
    QPointF origin,anchor,axis,normal;
    double a=1,b=1;
    double parameter(QPointF point)const{
        const auto delta=point-origin;
        return std::atan2(QPointF::dotProduct(delta,normal)/b,QPointF::dotProduct(delta,axis)/a);
    }
    QPointF onArc(double angle)const{
        return origin+axis*(a*std::cos(angle))+normal*(b*std::sin(angle));
    }
};
}
