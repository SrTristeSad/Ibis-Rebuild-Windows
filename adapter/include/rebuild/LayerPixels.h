// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QImage>
#include <QSaveFile>
#include <algorithm>

namespace rebuild {
namespace layerPixels {
// Work in premultiplied space. Removing the same amount of white from
// RGB and alpha preserves the original appearance on a white background.
inline QImage removeWhite(const QImage &source,const QImage &selection,bool gray){
    auto image=source.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    if(image.isNull())return {};
    QImage mask;
    if(!selection.isNull()){
        mask=selection.convertToFormat(QImage::Format_Alpha8)
            .scaled(image.size(),Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
        if(mask.isNull())return {};
    }
    for(int y=0;y<image.height();++y){
        auto *row=reinterpret_cast<QRgb*>(image.scanLine(y));
        const auto *coverage=mask.isNull()?nullptr:mask.constScanLine(y);
        for(int x=0;x<image.width();++x){
            const int weight=coverage?coverage[x]:255;
            const QRgb pixel=row[x];
            if(!weight||!qAlpha(pixel))continue;
            const int white=gray?qGray(pixel):std::min({qRed(pixel),qGreen(pixel),qBlue(pixel)});
            const int removed=(white*weight+127)/255;
            auto channel=[&](int v){return gray?(v*(255-weight)+127)/255:v-removed;};
            row[x]=qRgba(channel(qRed(pixel)),channel(qGreen(pixel)),channel(qBlue(pixel)),qAlpha(pixel)-removed);
        }
    }
    return image;
}

// Blend the result of a whole-projection filter back through saved coverage.
// Filtering first lets neighborhood kernels sample across the mask boundary.
// Source-over cannot remove alpha, so interpolate all premultiplied channels.
inline QImage maskedProjection(const QImage &base,QImage filtered,const QImage &coverage){
    if(coverage.isNull())return filtered;
    if(base.isNull()||filtered.size()!=base.size()||coverage.format()!=QImage::Format_Alpha8)return {};
    const auto source=base.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    filtered.convertTo(QImage::Format_ARGB32_Premultiplied);
    const auto mask=coverage.scaled(base.size(),Qt::IgnoreAspectRatio,Qt::SmoothTransformation)
                            .convertToFormat(QImage::Format_Alpha8);
    if(source.isNull()||filtered.isNull()||mask.isNull())return {};
    for(int y=0;y<base.height();++y){
        const auto *src=source.constScanLine(y);
        const auto *weights=mask.constScanLine(y);
        auto *dst=filtered.scanLine(y);
        for(int x=0;x<base.width();++x){
            const int w=weights[x];
            if(w==255)continue;
            for(int i=x*4;i<x*4+4;++i)
                dst[i]=(src[i]*(255-w)+dst[i]*w+127)/255;
        }
    }
    return filtered;
}

inline QImage invertedCoverage(QImage mask){
    if(mask.format()!=QImage::Format_Alpha8)return {};
    for(int y=0;y<mask.height();++y){
        auto *row=mask.scanLine(y);
        for(int x=0;x<mask.width();++x)row[x]=255-row[x];
    }
    return mask;
}

inline bool savePng(const QString &path,const QImage &pixels){
    if(path.isEmpty()||pixels.isNull())return false;
    QSaveFile output(path);
    return output.open(QIODevice::WriteOnly)&&pixels.save(&output,"PNG")&&output.commit();
}
}
}
