// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QImage>

namespace rebuild {
// The dab mask already holds opacity, texture and edge coverage. Keep the
// original hue here, including opaque white pixels that Mono treats as paper.
class ColorTip {
    QImage pattern,ink;
public:
    bool begin(const QImage &image,QSize canvas){
        pattern=image.convertToFormat(QImage::Format_ARGB32);
        ink=QImage(canvas,QImage::Format_ARGB32);
        if(pattern.isNull()||ink.isNull())return false;
        clear();return true;
    }
    bool active()const{return !ink.isNull();}
    void clear(){if(active())ink.fill(0);}
    const QImage &pixels()const{return ink;}
    QRgb *row(int y){return reinterpret_cast<QRgb*>(ink.scanLine(y));}

    // Weight the subsamples by alpha to avoid black edges at transparent pixels.
    struct Sample {
        int red=0,green=0,blue=0,weight=0;
        QRgb pixel(int alpha)const{
            if(!weight)return 0;
            return qRgba((red+weight/2)/weight,(green+weight/2)/weight,
                         (blue+weight/2)/weight,alpha);
        }
    };
    void collect(Sample &s,int x,int y)const{
        const auto p=reinterpret_cast<const QRgb*>(pattern.constScanLine(y))[x];
        const int a=qAlpha(p);
        s.red+=qRed(p)*a;s.green+=qGreen(p)*a;s.blue+=qBlue(p)*a;s.weight+=a;
    }
};
}
