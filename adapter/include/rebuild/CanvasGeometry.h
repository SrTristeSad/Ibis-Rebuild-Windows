// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QImage>
#include <QPainter>
#include <QTransform>
#include <algorithm>
#include <cmath>

namespace rebuild {
// All mappings use the center of the document, including when the stored
// layer or selection has fewer pixels than the artwork.
class CanvasGeometry {
    QSize before,after;
    QTransform mapping;
    QImage mapped(const QImage &image,QSize size,bool smooth)const{
        QImage result(size,QImage::Format_ARGB32_Premultiplied);
        if(result.isNull())return {};
        result.fill(Qt::transparent);
        QPainter p(&result);
        p.setRenderHint(QPainter::SmoothPixmapTransform,smooth);
        p.scale(double(size.width())/after.width(),double(size.height())/after.height());
        p.translate(after.width()*.5,after.height()*.5);
        p.setWorldTransform(mapping,true);
        p.drawImage(QRectF(-before.width()*.5,-before.height()*.5,before.width(),before.height()),image);
        p.end();
        return result;
    }
public:
    enum Filter { Geometry=-1,Nearest,Average,Bilinear };
    CanvasGeometry(QSize source,QSize target,QTransform transform)
        :before(source),after(target),mapping(transform){}
    bool valid()const{
        return !before.isEmpty()&&!after.isEmpty()&&after.width()<=16384&&after.height()<=16384&&
               mapping.isAffine()&&mapping.isInvertible();
    }
    QImage layer(const QImage &source,int filter)const{
        if(!valid()||source.isNull()||qint64(after.width())*after.height()>64000000)return {};
        if(filter==Geometry)return mapped(source,after,true);
        if(filter==Bilinear){
            QImage out(after,QImage::Format_ARGB32_Premultiplied);
            if(out.isNull())return {};
            QPainter p(&out);
            p.setCompositionMode(QPainter::CompositionMode_Source);
            p.setRenderHint(QPainter::SmoothPixmapTransform);
            p.drawImage(QRectF(QPointF(),QSizeF(after)),source);
            p.end();
            return out;
        }
        if(filter!=Nearest&&filter!=Average)return {};
        auto pixels=source.convertToFormat(QImage::Format_ARGB32_Premultiplied);
        // Average only on shrinking axes. Do not blur the enlarged axis
        // when one dimension grows while the other shrinks.
        if(filter==Average){
            const auto reduced=source.size().boundedTo(after);
            if(reduced!=source.size())pixels=pixels.scaled(reduced,Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
        }
        return pixels.scaled(after,Qt::IgnoreAspectRatio,Qt::FastTransformation);
    }
    QImage selection(const QImage &mask)const{
        if(!valid()||mask.isNull())return {};
        const double f=std::min(1.,2048./std::max(after.width(),after.height()));
        return mapped(mask,{std::max(1,qRound(after.width()*f)),std::max(1,qRound(after.height()*f))},false);
    }
    static void setResolution(QImage &image,int dpi){
        const int dots=qRound(std::clamp(dpi,1,1200)/.0254);
        image.setDotsPerMeterX(dots);
        image.setDotsPerMeterY(dots);
    }
};
}
