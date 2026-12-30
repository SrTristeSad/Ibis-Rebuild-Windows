// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "NativeDynamics.h"

// Keep the preview separate from the committed mask used by history,
// autosave, clipboard and paint operations until the pointer is released.
class SelectionBrush {
    NativeDynamics tip;
    QImage base,preview;
    QPointF last;
    int opacity=100;
    bool erase=false,started=false;
public:
    bool active()const{return !preview.isNull();}
    const QImage &draft()const{return preview;}
    void clear(){*this=SelectionBrush{};}

    template<class Configure>
    bool begin(const QImage &mask,QSize size,int amount,bool subtract,Configure configure){
        clear();
        if(!amount||(subtract&&mask.isNull()))return true;
        if(size.isEmpty()||!configure(tip,size)||!tip.active()){clear();return false;}
        if(mask.isNull()){
            base=QImage(size,QImage::Format_ARGB32_Premultiplied);
            base.fill(Qt::transparent);
        }else{
            base=mask.convertToFormat(QImage::Format_ARGB32_Premultiplied);
            if(base.size()!=size)base=base.scaled(size,Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
        }
        if(base.isNull()){clear();return false;}
        preview=base;
        opacity=amount;
        erase=subtract;
        return true;
    }

    QRect append(QPointF point,double pressure,quint64 time){
        if(!active()||(started&&point==last&&!tip.pressureChanged(pressure)))return {};
        started=true;
        last=point;
        const QRect dirty=tip.append(point,pressure,time);
        if(dirty.isEmpty())return {};
        QColor white(Qt::white);
        white.setAlphaF(opacity/100.);
        tip.preview(preview,base,dirty,white,erase,false);
        return dirty;
    }

    bool commit(NativeRaster &raster,QImage &mask){
        if(!active())return false;
        QVector<QPointF> path;
        tip.finish(path);
        auto result=mask.isNull()?QImage():base;
        const bool ok=raster.paintSelection(result,tip.coverage(),opacity,erase);
        if(ok)mask=result;
        clear();
        return ok;
    }
};
