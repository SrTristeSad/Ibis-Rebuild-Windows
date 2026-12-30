// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "LayerDocument.h"
#include "NativeRaster.h"
#include "layer_blend_qt.hpp"
#include <functional>

namespace paint {
using Adjustment=LayerDocument::Adjustment;
inline QString adjustmentName(int kind){
    static const QStringList names={"Sem ajuste","Inverter cores","Escala de cinza",
        "Preto e branco","Posterizar","Gaussiano","Mosaico","Nitidez"};
    return names.value(kind);
}

// Evaluate only a temporary projection. Reuse the native adapter and its
// parameter bounds, never the working document or the artist's selection.
inline QImage adjusted(const QImage &input,Adjustment a,int opacity,double scale){
    if(input.isNull()||!a.kind||!opacity)return input;
    rebuild::FilterRequest request;
    request.intensity=opacity;
    const int radius=std::max(1,qRound(a.value*scale));
    int margin=0,step=2048;
    switch(a.kind){
        case Adjustment::Invert:request.id="invert";break;
        case Adjustment::Gray:request.id="desaturate";break;
        case Adjustment::Threshold:request.id="threshold";request.parameters["threshold"]=a.value;break;
        case Adjustment::Posterize:request.id="posterize";request.parameters["steps"]=a.value;break;
        case Adjustment::Blur:
            request.id="gaussian blur";margin=radius*4;
            request.parameters["horizRadius"]=request.parameters["vertRadius"]=radius;break;
        case Adjustment::Sharpen:
            request.id="unsharp";margin=radius*4;request.parameters["halfSize"]=radius;break;
        case Adjustment::Pixelize:
            request.id="pixelize";step-=step%radius;
            request.parameters["pixelWidth"]=request.parameters["pixelHeight"]=radius;break;
        default:return {};
    }
    NativeRaster processor;
    if(input.width()<=step&&input.height()<=step)return processor.filter(input,request);
    // Bound the native scratch image, including the neighborhood needed by
    // each kernel. Pixelization tiles start on a complete block boundary.
    QImage result(input.size(),QImage::Format_ARGB32_Premultiplied);
    if(result.isNull())return {};
    QPainter painter(&result);painter.setCompositionMode(QPainter::CompositionMode_Source);
    for(int y=0;y<input.height();y+=step)for(int x=0;x<input.width();x+=step){
        const QRect core=QRect(x,y,step,step).intersected(input.rect());
        const auto area=core.adjusted(-margin,-margin,margin,margin).intersected(input.rect());
        const auto pixels=processor.filter(input.copy(area),request);
        if(pixels.isNull())return {};
        painter.drawImage(core.topLeft(),pixels,core.translated(-area.topLeft()));
    }
    painter.end();return result;
}

// Each folder has its own blend surface, adjustment scope and clipping base.
// Lazy allocation avoids a full empty canvas for every level of a deep chain.
template<class Draw>
QImage composeLayers(const LayerDocument &doc,QSize size,Draw draw){
    std::map<int,std::vector<const Layer*>> children;
    for(const auto &l:doc.layers)children[doc.parentOf(l.id)].push_back(&l);
    const double scale=std::min({1.,double(size.width())/doc.width,double(size.height())/doc.height});
    bool ok=true;
    std::function<QImage(int)> render=[&](int parent){
        QImage combined,base;
        for(const auto *item:children[parent]){
            const auto &l=*item;
            if(l.kind==AdjustmentLayer){
                if(l.visible&&l.opacity&&!combined.isNull()){
                    auto changed=adjusted(combined,doc.adjustment(l.id),l.opacity,scale);
                    if(changed.isNull()){ok=false;return QImage();}
                    combined=std::move(changed);
                }
                continue;
            }
            if(!l.visible||!l.opacity){if(!l.clip)base={};continue;}
            QImage pixels;
            if(l.kind==FolderLayer){
                pixels=render(l.id);
                if(!ok)return QImage();
                if(!pixels.isNull()&&l.opacity!=100){
                    QPainter p(&pixels);p.setCompositionMode(QPainter::CompositionMode_DestinationIn);
                    p.fillRect(pixels.rect(),QColor(0,0,0,qRound(2.55*l.opacity)));
                }
            }else pixels=draw(l);
            if(pixels.isNull()){if(!l.clip)base={};continue;}
            if(l.clip){
                if(base.isNull())continue;
                QPainter clip(&pixels);clip.setCompositionMode(QPainter::CompositionMode_DestinationIn);
                clip.drawImage(QPoint(),base);
            }else base=pixels;
            if(combined.isNull()){
                combined=QImage(size,QImage::Format_ARGB32_Premultiplied);
                if(combined.isNull()){ok=false;return QImage();}
                combined.fill(Qt::transparent);
            }
            blend::apply(combined,pixels,l.blend);
        }
        return combined;
    };
    auto result=render(0);
    if(ok&&result.isNull()){result=QImage(size,QImage::Format_ARGB32_Premultiplied);result.fill(Qt::transparent);}
    return result;
}
}
