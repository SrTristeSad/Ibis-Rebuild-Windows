// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "NativeRaster.h"
#include <QVariantMap>
#include <QTabletEvent>
#include <cmath>
#include <QtMath>
#include <algorithm>

// One Alpha8 footprint for the entire gesture. Maximum coverage avoids
// darkening at event boundaries. Selection and layer locks apply at commit.
class NativeDynamics {
    QVector<qreal> transfer;
    QImage tip,mask,selection;
    QPointF last;
    double lastPressure=1,diameter=1,sizeGain=0,opacityGain=0,blurGain=0;
    double textureAmount=0,lower=0,spacing=.1,patternOpacity=1;
    QTransform textureMap;
    int texture=0,pattern=0;
    bool inverted=false,started=false,tablet=false;

    static double noise(int x,int y){
        quint32 v=quint32(x)*0x9e3779b1u+quint32(y)*0x85ebca77u;
        v^=v>>16;v*=0x7feb352du;v^=v>>15;
        return (v&65535)/65535.;
    }
    double surface(int x,int y)const{
        if(!texture||!textureAmount)return 1.;
        const auto p=textureMap.map(QPointF(x+.5,y+.5));
        const int u=qFloor(p.x()),v=qFloor(p.y());
        const double grain=noise(u,v);
        double value=texture==1?.38+.32*grain+.30*noise(qFloor(p.x()/6),v):grain;
        if(inverted)value=1-value;
        return 1-textureAmount*(1-std::max(lower,value));
    }
    double response(double input)const{
        if(!tablet||input<0)return 1;
        const double p=std::clamp(input,0.,1.);
        if(transfer.size()<2)return p;
        const double pos=p*(transfer.size()-1);
        const int i=std::min(int(pos),int(transfer.size())-2);
        return std::clamp(double(transfer[i]+(pos-i)*(transfer[i+1]-transfer[i])),0.,1.);
    }
    static double gain(double p,double amount){
        return 1-std::abs(amount)+std::abs(amount)*(amount<0?1-p:p);
    }
    QRect stamp(QPointF pos,double pressure){
        const double radius=.5*diameter*gain(pressure,sizeGain);
        const double alpha=patternOpacity*gain(pressure,opacityGain)*gain(pressure,blurGain);
        if(radius<=0||alpha<=0)return {};
        const QRect area=QRectF(pos.x()-radius-.5,pos.y()-radius-.5,2*radius+1,2*radius+1)
            .toAlignedRect().intersected(mask.rect());
        for(int y=area.top();y<=area.bottom();++y){
            auto *row=mask.scanLine(y);
            for(int x=area.left();x<=area.right();++x){
                const double dx=x+.5-pos.x(),dy=y+.5-pos.y();
                double coverage;
                if(!tip.isNull()){
                    const int u=qFloor((.5+dx/(2*radius))*tip.width());
                    const int v=qFloor((.5+dy/(2*radius))*tip.height());
                    if(!tip.valid(u,v))continue;
                    coverage=tip.constScanLine(v)[u]/255.;
                }else{
                    coverage=std::clamp(radius+.5-std::hypot(dx,pattern==1?2*dy:dy),0.,1.);
                }
                if(coverage>0)row[x]=std::max(row[x],uchar(qRound(255*coverage*alpha*surface(x,y))));
            }
        }
        return area;
    }
public:
    bool pressureChanged(double input)const{return tablet&&response(input)!=lastPressure;}
    bool active()const{return !mask.isNull();}
    const QImage &coverage()const{return mask;}
    bool begin(QSize size,double width,const QString &key,const QVariantMap &settings,
               const QVariantList &curve,bool pen,bool blur,const QImage &image,const QImage &selected){
        *this=NativeDynamics{};
        const auto number=[&](const QString &name,int initial){
            return settings.value(key+name,initial).toInt();
        };
        const auto percent=[&](const QString &name,int initial){
            return std::clamp(number(name,initial),0,100)/100.;
        };
        tablet=pen;
        diameter=std::clamp(width,1.,512.);
        if(pen){
            QVector<QPointF> points;
            for(const auto &entry:curve){
                auto xy=entry.toList();
                if(xy.size()==2)points.append(QPointF(xy[0].toDouble(),xy[1].toDouble()));
            }
            transfer=rebuild::Document::pressureCurveSamples(points);
            // Paint also accepts curves with 17–21 nodes, above the preset limit.
            if(transfer.isEmpty()&&points.size()>=2&&points.size()<=21){
                int j=1;
                for(int i=0;i<=100;++i){
                    const double x=i/100.;
                    while(j+1<points.size()&&points[j].x()<x)++j;
                    const auto a=points[j-1],b=points[j];
                    if(b.x()<=a.x()){transfer.clear();break;}
                    transfer.append(a.y()+(b.y()-a.y())*(x-a.x())/(b.x()-a.x()));
                }
            }
            sizeGain=std::clamp(number("5.pressureSize",100),-100,100)/100.;
            opacityGain=std::clamp(number("5.pressureOpacity",0),-100,100)/100.;
            if(blur)blurGain=std::clamp(number("5.pressureBlur",0),-100,100)/100.;
        }
        texture=number("4.texture",0);
        textureAmount=percent("4.textureOpacity",100);
        lower=percent("4.lower",0);
        inverted=number("4.invert",0);
        pattern=number("2.pattern",0);
        patternOpacity=percent("2.patternOpacity",100);
        if(!image.isNull()){
            tip=image.convertToFormat(QImage::Format_Alpha8);
            bool any=false,solid=true;
            for(int y=0;y<tip.height();++y)for(int x=0;x<tip.width();++x){
                const uchar a=tip.constScanLine(y)[x];any|=a>0;solid&=a==255;
            }
            if(!any)tip={};
            else if(solid){
                for(int y=0;y<tip.height();++y)for(int x=0;x<tip.width();++x)
                    tip.scanLine(y)[x]=uchar(255-qGray(image.pixel(x,y)));
            }
        }
        if(pattern==2&&tip.isNull()&&!texture)texture=2;
        if(!pen&&!texture&&!pattern&&tip.isNull()&&patternOpacity==1)return true;
        const double scale=std::clamp(number("4.scale",100),1,300)/100.*
            (number("4.absTexture",0)?1.:std::clamp(diameter/32.,.5,8.));
        textureMap.rotate(-std::clamp(number("4.textureAngle",0),-180,180));
        textureMap.scale(1/scale,1/scale);
        spacing=std::clamp(number("2.spacing",5),1,200)/100.;
        mask=QImage(size,QImage::Format_Alpha8);
        if(mask.isNull())return false;
        mask.fill(0);
        if(!selected.isNull()){
            selection=selected.scaled(size,Qt::IgnoreAspectRatio,Qt::SmoothTransformation).convertToFormat(QImage::Format_Alpha8);
            if(selection.isNull())return false;
        }
        return true;
    }
    QRect append(QPointF point,double input){
        const double pressure=response(input);
        QRect dirty;
        if(!started)dirty=stamp(point,pressure);
        else{
            const QLineF segment(last,point);
            const double step=std::max(.5,diameter*spacing*std::min(gain(lastPressure,sizeGain),gain(pressure,sizeGain)));
            const int count=std::max(1,qCeil(segment.length()/step));
            for(int i=1;i<=count;++i){
                const double t=double(i)/count;
                dirty|=stamp(segment.pointAt(t),lastPressure+(pressure-lastPressure)*t);
            }
        }
        last=point;lastPressure=pressure;started=true;
        return dirty;
    }
    void preview(QImage &out,const QImage &base,const QRect &dirty,QColor color,bool erase,bool lock)const{
        if(dirty.isEmpty())return;
        QImage ink(dirty.size(),QImage::Format_ARGB32_Premultiplied);
        if(ink.isNull())return;
        for(int y=0;y<ink.height();++y){
            const int v=y+dirty.y();
            auto *row=reinterpret_cast<QRgb*>(ink.scanLine(y));
            for(int x=0;x<ink.width();++x){
                const int u=x+dirty.x();
                const int a=mask.constScanLine(v)[u]*(selection.isNull()?255:selection.constScanLine(v)[u]);
                row[x]=qPremultiply(qRgba(color.red(),color.green(),color.blue(),(a*color.alpha()+32512)/65025));
            }
        }
        QPainter painter(&out);
        painter.setCompositionMode(QPainter::CompositionMode_Source);
        painter.drawImage(dirty,base,dirty);
        painter.setCompositionMode(erase?QPainter::CompositionMode_DestinationOut:
            lock?QPainter::CompositionMode_SourceAtop:QPainter::CompositionMode_SourceOver);
        painter.drawImage(dirty.topLeft(),ink);
    }
};
