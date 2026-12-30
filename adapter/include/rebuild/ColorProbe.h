// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <rebuild/Document.h>
#include <QPainter>
#include <algorithm>

namespace rebuild {
// A document-pixel window, independent of screen zoom and UI overlays.
// Supply layers bottom to top. Preserve the unclipped source for the
// active-layer mode while finding the top visible hit after clipping.
class ColorProbe {
    QImage merged,active,base;
    int hit=0;
    QPoint middle;
public:
    explicit ColorProbe(int size):merged(size,size,QImage::Format_ARGB32_Premultiplied),
                                  middle(size/2,size/2){
        merged.fill(Qt::transparent);
    }
    template<class Blend>
    void append(QImage pixels,int id,bool selected,bool visible,bool clipped,Blend blend){
        if(selected)active=pixels;
        if(!visible||pixels.isNull()){
            if(!clipped)base={};
            return;
        }
        if(clipped){
            if(base.isNull())return;
            QPainter clip(&pixels);
            clip.setCompositionMode(QPainter::CompositionMode_DestinationIn);
            clip.drawImage(QPoint(),base);
        }else base=pixels;
        if(qAlpha(pixels.pixel(middle)))hit=id;
        blend(merged,pixels);
    }
    int layer()const{return hit;}
    QImage patch(bool current)const{
        if(!current)return merged;
        if(!active.isNull())return active;
        QImage blank(merged.size(),merged.format());
        blank.fill(Qt::transparent);
        return blank;
    }
    // Only confirm through the native paint device on release. Never
    // replace the painting document, its active layer or the user's mask.
    static QColor read(const QImage &patch){
        if(patch.isNull())return {};
        const QPoint center(patch.width()/2,patch.height()/2);
        Document sample(patch.width(),patch.height());
        if(!sample.pastePixels(patch.convertToFormat(QImage::Format_ARGB32),{},QStringLiteral("Sample")))return {};
        return sample.sampleColor(center,false);
    }
};
}
