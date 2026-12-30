// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QPointF>
#include <QVector>
#include <QtMath>
#include <algorithm>
#include <cmath>

namespace rebuild {
// Each arm maps both the dab center and the local frame of the brush tip.
// Keep the original first so ordinary drawing needs no separate render pass.
struct StrokeSymmetry {
    struct Arm {
        double c=1,s=0;
        bool reflected=false;
        QPointF vector(QPointF p)const{
            const double y=reflected?-p.y():p.y();
            return {c*p.x()-s*y,s*p.x()+c*y};
        }
    };
    QPointF center;
    QVector<Arm> arms{Arm{}};
    bool active()const{return arms.size()>1;}
    void add(double degrees,bool reflect=false){
        const auto a=qDegreesToRadians(degrees);
        arms.append(Arm{std::cos(a),std::sin(a),reflect});
    }
    void mirror(QPointF pivot,double axis){
        center=pivot;
        add(2*axis,true);
    }
    void radial(QPointF pivot,int divisions,double axis,bool kaleidoscope){
        center=pivot;
        const int count=std::clamp(divisions,2,100);
        for(int i=0;i<count;++i){
            const double angle=360.*i/count;
            if(i)add(angle);
            if(kaleidoscope)add(angle+2*axis,true);
        }
    }
    QPointF map(const Arm &arm,QPointF p)const{
        return center+arm.vector(p-center);
    }
};
}
