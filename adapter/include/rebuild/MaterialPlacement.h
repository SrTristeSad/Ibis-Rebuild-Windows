// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QPainter>
#include <QImage>
#include <QPolygonF>
#include <QVector>
#include <algorithm>
#include <cmath>
#include <QtMath>

namespace rebuild {
// Shared by the editable preview, the saved project and layer rasterization.
struct MaterialPlacement {
    QString itemId,name;QImage image;QPointF center;
    double scale=1,angle=0;int mode=0,meshX=4,meshY=4,layerId=0,opacity=100;
    bool repeat=false,smooth=true,allowScale=true,allowRotate=true,visible=true;
    QVector<QPointF> points;
    QSizeF physicalSize; // optional preview-only extent in document coordinates
    // Stretch/shear of the tile in local coordinates. Keep it separate
    // from the user's rotation and scale so both handles remain usable.
    QTransform basis;
    QTransform affine()const{
        QTransform t;t.translate(center.x(),center.y());t.rotate(angle);t.scale(scale,scale);
        return basis*t;
    }
    void mapCanvas(const QTransform &mapping){
        const QTransform linear(mapping.m11(),mapping.m12(),mapping.m21(),mapping.m22(),0,0);
        const auto m=affine()*linear;
        center=mapping.map(center);
        for(auto &p:points)p=mapping.map(p);
        if(linear.isIdentity())return;
        angle=qRadiansToDegrees(std::atan2(m.m12(),m.m11()));
        scale=std::clamp(std::sqrt(std::abs(m.determinant())),.01,100.);
        QTransform controls;controls.rotate(angle);controls.scale(scale,scale);
        basis=QTransform(m.m11(),m.m12(),m.m21(),m.m22(),0,0)*controls.inverted();
    }
    QRectF sourceRect()const{const QSizeF size=physicalSize.isValid()&&!physicalSize.isEmpty()?physicalSize:QSizeF(image.size());return QRectF(-size.width()/2,-size.height()/2,size.width(),size.height());}
    void resetPoints(){
        points.clear();const int nx=mode==1?1:meshX,ny=mode==1?1:meshY;const auto r=sourceRect();const auto t=affine();
        for(int y=0;y<=ny;++y)for(int x=0;x<=nx;++x)points.append(t.map(QPointF(r.left()+r.width()*x/nx,r.top()+r.height()*y/ny)));
    }
    QVector<QPointF> handles()const{
        if(mode!=0)return points;const auto r=sourceRect();const auto t=affine();
        return {t.map(r.center()),t.map(r.bottomRight()),t.map(QPointF(r.center().x(),r.top()-24/std::max(.01,scale)))};
    }
};
inline void renderMaterialPlacement(QPainter& p,const MaterialPlacement& item,const QRectF& artwork){
    if(item.image.isNull())return;p.save();p.setClipRect(artwork,Qt::IntersectClip);
    p.setRenderHint(QPainter::SmoothPixmapTransform,item.smooth);p.setOpacity(p.opacity()*std::clamp(item.opacity,0,100)/100.0);
    const auto r=item.sourceRect();
    if(item.mode==0){
        p.setWorldTransform(item.affine(),true);
        if(item.repeat){
            const auto extent=item.affine().inverted().mapRect(artwork);
            QBrush texture(item.image);QTransform origin;origin.translate(r.left(),r.top());texture.setTransform(origin);p.fillRect(extent,texture);
        }else p.drawImage(r,item.image);
    }else{
        const int nx=item.mode==1?1:item.meshX,ny=item.mode==1?1:item.meshY;
        if(item.points.size()==(nx+1)*(ny+1))for(int y=0;y<ny;++y)for(int x=0;x<nx;++x){
            const QRectF src(r.left()+r.width()*x/nx,r.top()+r.height()*y/ny,r.width()/nx,r.height()/ny);
            QPolygonF from,to;from<<src.topLeft()<<src.topRight()<<src.bottomRight()<<src.bottomLeft();
            const int i=y*(nx+1)+x;to<<item.points[i]<<item.points[i+1]<<item.points[i+nx+2]<<item.points[i+nx+1];
            QTransform warp;if(!QTransform::quadToQuad(from,to,warp))continue;
            p.save();p.setWorldTransform(warp,true);const QRectF relative=src.translated(-r.topLeft());const QRectF imageSource(relative.x()*item.image.width()/r.width(),relative.y()*item.image.height()/r.height(),relative.width()*item.image.width()/r.width(),relative.height()*item.image.height()/r.height());p.drawImage(src,item.image,imageSource);p.restore();
        }
    }p.restore();
}
}
