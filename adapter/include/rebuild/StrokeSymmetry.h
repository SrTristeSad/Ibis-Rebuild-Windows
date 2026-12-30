// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "StrokeGrid.h"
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
        QTransform projection;
        bool projected=false;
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
    bool array(const StrokeGrid &grid,QPointF start,bool locked){
        const auto source=grid.locate(start);
        if(source.x()<0||(locked&&source!=grid.workCell()))return false;
        for(int y=0;y<grid.rows;++y)for(int x=0;x<grid.columns;++x){
            if(source==QPoint(x,y))continue;
            Arm arm;
            arm.projected=true;
            arm.projection=grid.copy(source,x,y);
            arms.append(arm);
        }
        return true;
    }
    // Shape guides and editable nodes use centered document coordinates.
    // Conjugate the raster mapping once per gesture, excluding the original.
    QVector<QTransform> shapeCopies(const QTransform &toPixels)const{
        QVector<QTransform> result;
        const auto toDocument=toPixels.inverted();
        const auto shift=QTransform::fromTranslate(center.x(),center.y());
        for(int i=1;i<arms.size();++i){
            const auto &arm=arms[i];
            const double sign=arm.reflected?-1.:1.;
            const auto linear=arm.projected?arm.projection:
                QTransform(arm.c,arm.s,-arm.s*sign,arm.c*sign,0.,0.);
            result.append(toPixels*shift.inverted()*linear*shift*toDocument);
        }
        return result;
    }
    QPointF map(const Arm &arm,QPointF p)const{
        if(arm.projected){
            // center also accounts for the cropped soft-tool preview.
            const auto q=arm.projection.map(p-center);
            // The horizon can be crossed if a gesture leaves a warped cell.
            if(!std::isfinite(q.x())||!std::isfinite(q.y())||
               std::abs(q.x())>1e6||std::abs(q.y())>1e6)return {-1e6,-1e6};
            return center+q;
        }
        return center+arm.vector(p-center);
    }
};
}
