// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QImage>
#include <QColor>
#include <algorithm>
#include <array>
#include <cmath>
#include <tuple>

namespace rebuild {
// A layer style. All distances refer to document pixels, including when
// drawing thumbnails or just the small window under the eyedropper.
struct ScreenTone {
    enum Pattern { Dots, Squares, Lines, Cross };
    int pattern=Dots, spacing=12, density=40, angle=45;
    bool luminance=false, originalColor=false, whitePaper=false;
    QColor ink=Qt::black;

    bool valid()const{
        return pattern>=Dots&&pattern<=Cross&&spacing>=3&&spacing<=160&&
               density>=0&&density<=100&&angle>=-180&&angle<=180&&ink.isValid()&&ink.alpha()==255;
    }
    auto fields()const{
        return std::tie(pattern,spacing,density,angle,luminance,originalColor,whitePaper,ink);
    }
    bool operator==(const ScreenTone &other)const{return fields()==other.fields();}

private:
    // The corners of a square cell fill last. Account for the four circular
    // segments outside the cell so even dense round dots keep the chosen area.
    double radius(double fill)const{
        constexpr double pi=3.141592653589793;
        if(pattern==Lines)return fill*.5;
        if(pattern==Squares)return std::sqrt(fill)*.5;
        if(pattern==Cross)return (1.-std::sqrt(1.-fill))*.5;
        if(fill<=pi*.25)return std::sqrt(fill/pi);
        double lo=.5,hi=std::sqrt(.5);
        for(int i=0;i<14;++i){
            const double r=(lo+hi)*.5;
            const double corner=r*r*std::acos(.5/r)-.5*std::sqrt(r*r-.25);
            if(pi*r*r-4*corner<fill)lo=r;else hi=r;
        }
        return (lo+hi)*.5;
    }
public:
    QImage render(QImage pixels,QSize documentSize,QPoint origin={})const{
        if(!valid()||pixels.isNull()||documentSize.isEmpty())return {};
        pixels.convertTo(QImage::Format_ARGB32_Premultiplied);
        if(pixels.isNull())return {};
        const double dx=double(documentSize.width())/pixels.width();
        const double dy=double(documentSize.height())/pixels.height();
        const double radians=angle*3.141592653589793/180.;
        const double c=std::cos(radians)/spacing,s=std::sin(radians)/spacing;
        const double footprint=std::max(dx,dy)/spacing;
        // Fade to mean coverage when individual cells are below resolution.
        const double detail=std::clamp((.5-footprint)*4.,0.,1.);
        std::array<double,256> widths{};
        for(int i=0;i<256;++i)widths[i]=radius(density*i/25500.);
        const auto color=ink.rgb();
        for(int y=0;y<pixels.height();++y){
            auto *line=reinterpret_cast<QRgb*>(pixels.scanLine(y));
            const double py=origin.y()+(y+.5)*dy;
            for(int x=0;x<pixels.width();++x){
                const int alpha=qAlpha(line[x]);
                if(!alpha)continue;
                const QRgb src=luminance||originalColor?qUnpremultiply(line[x]):color;
                const int value=luminance?255-qGray(src):255;
                const double fill=density*value/25500.;
                double coverage=fill;
                if(detail>0&&fill>0&&fill<1){
                    const double px=origin.x()+(x+.5)*dx;
                    const double u=std::abs(px*c+py*s-std::floor(px*c+py*s)-.5);
                    const double v=std::abs(py*c-px*s-std::floor(py*c-px*s)-.5);
                    const double dist=pattern==Lines?v:pattern==Squares?std::max(u,v):
                                      pattern==Cross?std::min(u,v):std::sqrt(u*u+v*v);
                    const double edge=std::clamp(.5+(widths[value]-dist)/footprint,0.,1.);
                    coverage+=detail*(edge-fill);
                }
                const auto rgb=originalColor?src:color;
                const int a=whitePaper?alpha:qRound(alpha*coverage);
                auto channel=[&](int v){
                    return whitePaper?qRound(alpha*(1.-coverage*(255-v)/255.)):(a*v+127)/255;
                };
                line[x]=qRgba(channel(qRed(rgb)),channel(qGreen(rgb)),channel(qBlue(rgb)),a);
            }
        }
        return pixels;
    }
};
}
