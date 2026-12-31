// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QImage>

namespace rebuild {
// Paint's PNG/project reader and image exporter share this pixel budget.
// A document either has one sample per pixel or the edit is refused.
struct RasterResolution {
    static constexpr qint64 Budget=512ll*1024*1024;
    static constexpr int MaxSide=16384;
    static constexpr qint64 MaxPixels=64000000;
    static bool supported(QSize size){
        return !size.isEmpty()&&size.width()<=MaxSide&&size.height()<=MaxSide&&
               qint64(size.width())*size.height()<=MaxPixels;
    }
    // The independent Document API has always accepted 8192 x 8192.
    static bool native(QSize size){
        return supported(size)||(!size.isEmpty()&&size.width()<=8192&&size.height()<=8192);
    }
    // Expand a legacy, reduced layer only when it is edited. Count the
    // replacement instead of charging the document for both copies.
    static QImage forEdit(const QImage &source,QSize size,qint64 used,qint64 budget){
        if(!supported(size)||used<source.sizeInBytes()||
           used-source.sizeInBytes()+qint64(size.width())*size.height()*4>budget)return {};
        if(source.isNull()){
            QImage image(size,QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::transparent);
            return image;
        }
        auto pixels=source.convertToFormat(QImage::Format_ARGB32_Premultiplied);
        if(pixels.size()!=size)pixels=pixels.scaled(size,Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
        return pixels;
    }
};
}
