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

inline bool savePng(const QString &path,const QImage &pixels){
    if(path.isEmpty()||pixels.isNull())return false;
    QSaveFile output(path);
    return output.open(QIODevice::WriteOnly)&&pixels.save(&output,"PNG")&&output.commit();
}
}
}
