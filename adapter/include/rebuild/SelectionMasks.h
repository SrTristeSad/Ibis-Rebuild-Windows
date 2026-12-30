// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <rebuild/RasterResolution.h>
#include <rebuild/Document.h>
#include <QVector>
#include <algorithm>
#include <cmath>

namespace rebuild {
// Preview operations work on Alpha8, the format accepted by Document.
// A null image means no mask. A valid all-zero mask restricts all painting.
class SelectionMasks {
    // Squared Euclidean distance to the nearest pixel of the given class.
    // First scan each row, then take the lower envelope of the vertical
    // parabolas. Runtime is independent of the expansion radius.
    static void edgePass(const QImage &mask,QImage &out,bool target,double radius,double softness){
        const int w=mask.width(),h=mask.height();
        constexpr int noSite=1000000000;
        QVector<int> horizontal(w*h),sites(h);
        QVector<double> starts(h);
        for(int y=0;y<h;++y){
            const auto *row=mask.constScanLine(y);
            auto *d=horizontal.data()+y*w;
            int last=-w;
            for(int x=0;x<w;++x){
                if((row[x]>=128)==target)last=x;
                d[x]=last<0?noSite:(x-last)*(x-last);
            }
            last=2*w;
            for(int x=w-1;x>=0;--x){
                if(!d[x])last=x;
                if(last<w)d[x]=std::min(d[x],(x-last)*(x-last));
            }
        }
        for(int x=0;x<w;++x){
            auto cost=[&](int y){return horizontal.at(y*w+x);};
            int top=-1;
            for(int y=0;y<h;++y){
                if(cost(y)==noSite)continue;
                double start=0;
                while(top>=0){
                    const int j=sites[top];
                    start=(cost(y)-cost(j)+y*y-j*j)/(2.*(y-j));
                    if(start>starts[top])break;
                    --top;
                }
                sites[++top]=y;
                starts[top]=top?start:-1e30;
            }
            int nearest=0;
            for(int y=0;y<h;++y){
                if((mask.constScanLine(y)[x]>=128)==target)continue;
                while(nearest<top&&starts[nearest+1]<=y)++nearest;
                int square=noSite;
                if(top>=0){
                    const int j=sites[nearest];
                    square=cost(j)+(y-j)*(y-j);
                }
                // Treat the area outside the canvas as unselected.
                if(!target){
                    const int border=std::min({x+1,w-x,y+1,h-y});
                    square=std::min(square,border*border);
                }
                const double distance=std::sqrt(double(square))-.5;
                const double edge=radius+(target?-distance:distance);
                out.scanLine(y)[x]=softness>0?qRound(255*std::clamp(.5+edge/softness,0.,1.)):
                    (edge>=0?255:0);
            }
        }
    }
public:
    enum class Outline { Freehand, Rectangle, Ellipse, Polygon };
    // The two corners may arrive in either order. Clip only after forming
    // the shape so dragging past the canvas keeps the intended curvature.
    static QImage outline(QSize size,Outline shape,const QVector<QPointF> &points,
                          bool antialias=true,int feather=0){
        if(size.isEmpty()||!RasterResolution::native(size)||
           feather<0||feather>64||points.size()<2||points.size()>8192)return {};
        SelectionOptions options;
        options.antialias=antialias;
        options.featherPixels=feather;
        Document doc(size.width(),size.height());
        bool ok=false;
        if(shape==Outline::Rectangle||shape==Outline::Ellipse){
            if(points.size()!=2)return {};
            for(const auto &p:points)
                if(!qIsFinite(p.x())||!qIsFinite(p.y())||qAbs(p.x())>32768||qAbs(p.y())>32768)return {};
            const auto box=QRectF(points.first(),points.last()).normalized();
            if(box.isEmpty())return {};
            ok=shape==Outline::Rectangle?doc.selectRectangle(box.toAlignedRect(),options)
                                        :doc.selectEllipse(box,options);
        }else if(shape==Outline::Freehand||shape==Outline::Polygon){
            ok=doc.selectPolygon(points,options);
        }
        return ok?doc.selectionMask():QImage();
    }

    static QImage inverted(QSize size,const QImage &mask){
        if(size.isEmpty()||!RasterResolution::native(size))return {};
        Document doc(size.width(),size.height());
        if(mask.isNull())doc.selectAll();
        else if(mask.size()!=size||!mask.hasAlphaChannel()||
                !doc.setSelectionMask(mask.convertToFormat(QImage::Format_Alpha8))||
                !doc.invertSelection())return {};
        return doc.selectionMask();
    }

    // Composite a complete tip footprint once, independently of the artwork.
    // The old selection is the destination, never a clip on the new stroke.
    // A valid empty result is distinct from a failed native edit.
    static QImage paintStroke(const QImage &base,const QImage &coverage,int opacity,bool erase){
        if(coverage.isNull()||coverage.format()!=QImage::Format_Alpha8||
           !RasterResolution::native(coverage.size())||opacity<0||opacity>100||
           (!base.isNull()&&(!base.hasAlphaChannel()||base.size()!=coverage.size())))return {};
        Document mask(coverage.width(),coverage.height());
        if(!base.isNull()){
            const auto pixels=base.convertToFormat(QImage::Format_ARGB32);
            if(pixels.isNull()||!mask.pastePixels(pixels,{},QStringLiteral("Selection")))return {};
        }
        if(!mask.setSelectionMask(coverage)||
           !mask.paintRegion(Qt::white,opacity,erase?RegionPaintMode::Erase:RegionPaintMode::Fill))return {};
        return mask.projection().convertToFormat(QImage::Format_Alpha8);
    }

    static bool hasCoverage(const QImage &alpha){
        if(alpha.format()!=QImage::Format_Alpha8)return false;
        for(int y=0;y<alpha.height();++y){
            const auto *row=alpha.constScanLine(y);
            if(std::any_of(row,row+alpha.width(),[](uchar v){return v!=0;}))return true;
        }
        return false;
    }

    static QImage offset(const QImage &base,double radius,double softness){
        if(base.isNull()||!RasterResolution::native(base.size())||
           !std::isfinite(radius)||!std::isfinite(softness)||softness<0)return {};
        const auto mask=base.convertToFormat(QImage::Format_Alpha8);
        if(mask.isNull()||(!radius&&!softness))return mask;
        QImage out(mask.size(),QImage::Format_Alpha8);
        if(out.isNull())return {};
        out.fill(radius>=0?255:0);
        if(radius>=0||softness>0)edgePass(mask,out,true,radius,softness);
        if(radius<0||softness>0)edgePass(mask,out,false,radius,softness);
        return out;
    }

    static QImage combine(const QImage &base,const QImage &next,SelectionCombine mode){
        auto out=next.convertToFormat(QImage::Format_Alpha8);
        if(out.isNull()||mode==SelectionCombine::Replace)return out;
        if(base.isNull()){
            if(mode==SelectionCombine::Subtract)out.fill(0);
            return out;
        }
        const auto old=base.convertToFormat(QImage::Format_Alpha8).scaled(out.size());
        if(old.isNull())return {};
        for(int y=0;y<out.height();++y){
            const auto *a=old.constScanLine(y);
            auto *b=out.scanLine(y);
            for(int x=0;x<out.width();++x){
                if(mode==SelectionCombine::Add)b[x]=std::max(a[x],b[x]);
                else b[x]=a[x]*(mode==SelectionCombine::Subtract?255-b[x]:b[x])/255;
            }
        }
        return out;
    }

    static QImage colorRange(const QImage &reference,const QVector<QPoint> &seeds,
                             int tolerance,double reach,bool alphaOnly=false,bool unpainted=false){
        if(reference.isNull()||seeds.isEmpty()||seeds.size()>5||!std::isfinite(reach)||reach<0)return {};
        const auto pixels=reference.convertToFormat(QImage::Format_ARGB32);
        QImage result(reference.size(),QImage::Format_Alpha8);
        if(pixels.isNull()||result.isNull())return {};
        struct Sample{QPoint point;QRgb color;bool alpha;};
        QVector<Sample> samples;
        for(auto seed:seeds){
            if(!pixels.valid(seed))return {};
            const auto c=pixels.pixel(seed);
            samples.append(Sample{seed,c,alphaOnly||(unpainted&&qAlpha(c)<16)});
        }
        const double limit=std::max(1.,510.*std::clamp(tolerance,0,100)/100.);
        const double fade=std::max(1.,limit*.15);
        for(int y=0;y<pixels.height();++y){
            const auto *row=reinterpret_cast<const QRgb*>(pixels.constScanLine(y));
            auto *out=result.scanLine(y);
            for(int x=0;x<pixels.width();++x){
                const auto c=row[x];
                int best=0;
                for(const auto &s:samples){
                    const double dx=x-s.point.x(),dy=y-s.point.y();
                    if(reach&&dx*dx+dy*dy>reach*reach)continue;
                    const int dr=qRed(c)-qRed(s.color),dg=qGreen(c)-qGreen(s.color);
                    const int db=qBlue(c)-qBlue(s.color),da=qAlpha(c)-qAlpha(s.color);
                    const int d2=s.alpha?4*da*da:dr*dr+dg*dg+db*db+da*da;
                    if(d2>limit*limit)continue;
                    best=std::max(best,qRound(255*std::clamp((limit-std::sqrt(double(d2)))/fade,0.,1.)));
                    if(best==255)break;
                }
                out[x]=uchar(best);
            }
        }
        return result;
    }
    // Wand and bucket share the same seed, reference and native connectivity.
    // For opacity and empty-area matching, send a binary passability image to
    // the flood painter, then restore the soft coverage on reachable pixels.
    static QImage referenceRegion(const QImage &reference,QPoint seed,int tolerance,
                                  bool contiguous,int gap,bool alphaOnly,bool unpainted){
        if(!reference.valid(seed)||!RasterResolution::native(reference.size())||
           tolerance<0||tolerance>100||gap<0||gap>32)return {};
        QImage source=reference,coverage;
        SelectionOptions options;
        int threshold=qRound(255.*tolerance/100);
        if(alphaOnly||unpainted){
            coverage=colorRange(reference,{seed},tolerance,0,alphaOnly,unpainted);
            if(coverage.isNull()||!contiguous)return coverage;
            source=QImage(reference.size(),QImage::Format_ARGB32);
            if(source.isNull())return {};
            for(int y=0;y<source.height();++y){
                const auto *in=coverage.constScanLine(y);
                auto *out=reinterpret_cast<QRgb*>(source.scanLine(y));
                for(int x=0;x<source.width();++x)out[x]=in[x]?qRgb(255,255,255):qRgb(0,0,0);
            }
            options.antialias=false;
            threshold=0;
        }
        Document doc(source.width(),source.height());
        if(!doc.pastePixels(source,{},QStringLiteral("Reference")))return {};
        const bool ok=contiguous?doc.selectContiguous(seed,threshold,false,options,gap)
                                :doc.selectSimilarColor(seed,threshold,false,options);
        if(!ok)return {};
        const auto region=doc.selectionMask();
        if(coverage.isNull()||region.isNull())return region;
        return combine(coverage,region,SelectionCombine::Intersect);
    }
};
}
