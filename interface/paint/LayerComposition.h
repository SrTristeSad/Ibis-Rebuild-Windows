// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "LayerDocument.h"
#include "NativeRaster.h"
#include "NativeEffects.h"
#include <rebuild/LayerPixels.h>
#include "layer_blend_qt.hpp"
#include <functional>

namespace paint {
using Adjustment=LayerDocument::Adjustment;
inline QJsonObject encodeTone(const rebuild::ScreenTone &t){
    return {{"pattern",t.pattern},{"spacing",t.spacing},{"density",t.density},{"angle",t.angle},
            {"luminance",t.luminance},{"originalColor",t.originalColor},{"whitePaper",t.whitePaper},
            {"ink",t.ink.name()}};
}
inline bool decodeTone(const QJsonObject &o,rebuild::ScreenTone &t){
    if(!o.value("luminance").isBool()||!o.value("originalColor").isBool()||
       !o.value("whitePaper").isBool())return false;
    t.pattern=o.value("pattern").toInt(-1);t.spacing=o.value("spacing").toInt(-1);
    t.density=o.value("density").toInt(-1);t.angle=o.value("angle").toInt(181);
    t.luminance=o.value("luminance").toBool();t.originalColor=o.value("originalColor").toBool();
    t.whitePaper=o.value("whitePaper").toBool();t.ink=QColor(o.value("ink").toString());
    return t.valid();
}
inline QString adjustmentName(int kind){
    static const QStringList names={"Sem ajuste","Inverter cores","Escala de cinza",
        "Preto e branco","Posterizar","Gaussiano","Mosaico","Nitidez"};
    if(kind<=Adjustment::Sharpen)return names.value(kind);
    for(const auto &item:catalogEntries())if(item.adjustmentId==kind)return item.name;
    return {};
}
inline QJsonObject packOptions(QVariantMap options){
    for(auto it=options.begin();it!=options.end();++it)
        if(it.value().metaType().id()==QMetaType::QColor)
            it.value()=it.value().value<QColor>().name(QColor::HexArgb);
    return QJsonObject::fromVariantMap(options);
}
inline QVariantMap unpackOptions(const QJsonObject &parameters){
    auto options=parameters.toVariantMap();
    for(auto it=options.begin();it!=options.end();++it)
        if(it.key()=="color"||it.key()=="color0"||it.key()=="color1")
            it.value()=QColor(it.value().toString());
    return options;
}

// Evaluate only a temporary projection. Reuse the native adapter and its
// parameter bounds, never the working document or the artist's selection.
inline QImage filterProjection(const QImage &input,const Adjustment &a,int opacity,double scale,QSize documentSize){
    if(a.kind>Adjustment::Sharpen||(a.kind==Adjustment::Sharpen&&a.value>50)||
       (a.kind==Adjustment::Invert&&a.parameters.value("channel").toInt())||
       (a.kind==Adjustment::Threshold&&a.parameters.value("method").toInt())){
        auto options=unpackOptions(a.parameters);
        if(a.kind==Adjustment::Threshold)options["threshold"]=a.value;
        if(a.kind==Adjustment::Sharpen){
            options["radius"]=a.value;
            options["strength"]=100; // The adjustment opacity controls strength.
        }
        for(const auto &item:catalogEntries())if(item.adjustmentId==a.kind)
            return rebuild::effects::renderAdjustment(input,item.kind,options,opacity,documentSize);
        return {};
    }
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

inline QImage adjusted(const QImage &input,const Adjustment &a,int opacity,double scale,QSize documentSize={}){
    if(input.isNull()||!a.kind||!opacity)return input;
    if(documentSize.isEmpty())documentSize=input.size();
    auto filtered=filterProjection(input,a,opacity,scale,documentSize);
    return rebuild::layerPixels::maskedProjection(input,std::move(filtered),a.mask);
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
                if(l.visible&&l.opacity){
                    const auto effect=doc.adjustment(l.id);
                    if(combined.isNull()){
                        if(effect.kind<=Adjustment::Sharpen)continue;
                        // Generators such as gradients can paint on transparent input.
                        combined=QImage(size,QImage::Format_ARGB32_Premultiplied);
                        if(combined.isNull()){ok=false;return QImage();}
                        combined.fill(Qt::transparent);
                    }
                    auto changed=adjusted(combined,effect,l.opacity,scale,{doc.width,doc.height});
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
            const auto tone=doc.tones.find(l.id);
            if(tone!=doc.tones.end()){
                pixels=tone->second.render(std::move(pixels),{doc.width,doc.height});
                if(pixels.isNull()){ok=false;return QImage();}
            }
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
