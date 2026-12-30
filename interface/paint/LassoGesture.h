// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <rebuild/SelectionMasks.h>
#include <QPainter>
#include <QPolygonF>
#include <cmath>
#include <utility>

// Draft coordinates stay in artwork space while the view pans or zooms.
// A polygon's hover point is never part of the committed selection.
struct LassoGesture {
    using Shape=rebuild::SelectionMasks::Outline;
    Shape shape=Shape::Freehand;
    QPolygonF points;
    QPointF hover;
    bool antialias=true;
    int feather=0;
    bool active()const{return !points.isEmpty();}
    bool polygon()const{return shape==Shape::Polygon;}
    void cancel(){points.clear();}
    void choose(Shape value){cancel();shape=value;}
    bool handles(int key)const{
        return active()&&(key==Qt::Key_Escape||(polygon()&&
            (key==Qt::Key_Return||key==Qt::Key_Enter||key==Qt::Key_Backspace)));
    }
    // Return true to close at the first vertex.
    bool press(QPointF p,double scale){
        if(!polygon())cancel();
        hover=p;
        if(polygon()&&points.size()>=3&&QLineF(p,points.first()).length()*scale<=7)return true;
        if(points.isEmpty()||(points.last()!=p&&points.size()<8192))points<<p;
        return false;
    }
    void move(QPointF p,double scale,bool square,bool release=false){
        if(!active())return;
        hover=p;
        if(polygon())return;
        if(shape==Shape::Freehand){
            if(release||QLineF(points.last(),p).length()*scale>1){
                if(points.size()==8192){
                    // Decimate long freehand gestures to fit the native point limit.
                    QPolygonF shorter;
                    for(int i=0;i<points.size();i+=2)shorter<<points.at(i);
                    points=std::move(shorter);
                }
                if(points.last()!=p)points<<p;
            }
            return;
        }
        if(square){
            const auto delta=p-points.first();
            const auto side=std::max(std::abs(delta.x()),std::abs(delta.y()));
            p=points.first()+QPointF(std::copysign(side,delta.x()),std::copysign(side,delta.y()));
        }
        if(points.size()==1)points<<p;else points.last()=p;
    }
    void paint(QPainter &p,double scale)const{
        if(!active()||scale<=0)return;
        p.save();
        QPen pen(QColor("#537ca6"),1.6,Qt::DashLine);pen.setCosmetic(true);
        p.setPen(pen);p.setBrush(QColor(83,124,166,32));
        if(shape==Shape::Rectangle||shape==Shape::Ellipse){
            const auto box=QRectF(points.first(),points.last()).normalized();
            if(shape==Shape::Rectangle)p.drawRect(box);else p.drawEllipse(box);
        }else if(polygon()){
            auto line=points;line<<hover;
            p.drawPolygon(line);
            pen.setStyle(Qt::SolidLine);p.setPen(pen);
            for(int i=0;i<points.size();++i){
                const double radius=(i?3.:5.)/scale;
                p.setBrush(i?Qt::white:QColor("#7ec2ff"));
                p.drawEllipse(points[i],radius,radius);
            }
        }else p.drawPolyline(points);
        p.restore();
    }
};
