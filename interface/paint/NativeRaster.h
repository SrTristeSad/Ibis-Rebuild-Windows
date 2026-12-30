// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <rebuild/RasterResolution.h>
#include <rebuild/Document.h>
#include <rebuild/SelectionMasks.h>
#include <rebuild/ColorProbe.h>
#include <QPainter>

// The UI owns the gallery, animation cels and undo snapshots. Keep one native
// working layer. A different image (undo, layer switch, etc.) invalidates it.
class NativeRaster {
    std::unique_ptr<rebuild::Document> work;
    qint64 key=0;
    bool prepare(const QImage &base) {
        if(base.isNull()||!rebuild::RasterResolution::native(base.size()))return false;
        if(work&&key==base.cacheKey())return true;
        work.reset();
        key=0;
        auto doc=std::make_unique<rebuild::Document>(base.width(),base.height());
        if(!doc->pastePixels(base,{},QStringLiteral("Raster")))return false;
        doc->clearSelection();
        doc->clearHistory();
        work=std::move(doc);
        return true;
    }
    bool syncSelection(const QImage &mask,const QSize &size) {
        if(mask.isNull())return work->setSelectionMask({});
        if(!mask.hasAlphaChannel())return false;
        // Legacy projects can have smaller masks or layers. Map them once,
        // preserving feathering and the distinction between empty and absent.
        const auto scaled=mask.size()==size?mask:mask.scaled(size,Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
        const auto coverage=scaled.convertToFormat(QImage::Format_Alpha8);
        return !coverage.isNull()&&work->setSelectionMask(coverage);
    }
    template<class Operation> QImage apply(const QImage &base,const QImage &mask,Operation operation,bool alphaLocked=false){
        try {
            if(prepare(base)){
                key=0;
                // The cached raster can be reused while the UI selection changes.
                // Always sync it, including deselection, before a native edit.
                if(syncSelection(mask,base.size())&&work->setLayerAlphaLocked(work->activeLayer(),alphaLocked)&&operation(*work)){
                    auto result=work->hasSelection()&&work->selectionBounds().isEmpty()
                        ?base:work->projection().convertToFormat(QImage::Format_ARGB32_Premultiplied);
                    work->clearHistory();
                    key=result.cacheKey();
                    ++commits;
                    return result;
                }
            }
        }catch(const std::exception &e){qWarning("Native raster: %s",e.what());}
        work.reset();
        return {};
    }
    static QImage coverageAtSize(const QImage &mask,QSize size) {
        if(mask.isNull()||!mask.hasAlphaChannel())return {};
        return (mask.size()==size?mask:mask.scaled(size,Qt::IgnoreAspectRatio,Qt::SmoothTransformation))
            .convertToFormat(QImage::Format_Alpha8);
    }
    static QImage combinedCoverage(const QImage &region,const QImage &selection,QSize size) {
        auto result=coverageAtSize(region,size);
        if(result.isNull()||selection.isNull())return result;
        const auto other=coverageAtSize(selection,size);
        if(other.isNull())return {};
        for(int y=0;y<result.height();++y){
            auto *out=result.scanLine(y);const auto *in=other.constScanLine(y);
            for(int x=0;x<result.width();++x)out[x]=uchar((int(out[x])*in[x]+127)/255);
        }
        return result;
    }
    // The shell expects white premultiplied pixels with coverage in alpha.
    static QImage uiMask(const QImage &coverage) {
        if(coverage.isNull())return {};
        QImage result(coverage.size(),QImage::Format_ARGB32_Premultiplied);
        if(result.isNull())return {};
        for(int y=0;y<result.height();++y){
            auto *out=reinterpret_cast<QRgb*>(result.scanLine(y));
            const auto *in=coverage.constScanLine(y);
            for(int x=0;x<result.width();++x)out[x]=qRgba(in[x],in[x],in[x],in[x]);
        }
        return result;
    }
public:
    int commits=0,reads=0,selections=0;
    static QColor sampleColor(const QImage &patch){
        try{
            return rebuild::ColorProbe::read(patch);
        }catch(const std::exception &e){
            qWarning("Native eyedropper: %s",e.what());
            return {};
        }
    }
    static QImage composeMask(const QImage &base,const QImage &next,int mode){
        if(next.isNull())return base;
        using Combine=rebuild::SelectionCombine;
        const auto op=mode==1?Combine::Add:mode==2?Combine::Subtract:
                      mode==3?Combine::Intersect:Combine::Replace;
        return uiMask(rebuild::SelectionMasks::combine(base,next,op));
    }
    static QImage offsetMask(const QImage &base,double radius,double softness){
        if(!radius&&!softness)return base;
        return uiMask(rebuild::SelectionMasks::offset(base,radius,softness));
    }
    static QImage sampleMask(const QImage &reference,const QVector<QPoint> &seeds,
                             int tolerance,double reach,bool alphaOnly,bool unpainted){
        return uiMask(rebuild::SelectionMasks::colorRange(reference,seeds,tolerance,reach,alphaOnly,unpainted));
    }
    static QImage outlineMask(QSize size,rebuild::SelectionMasks::Outline shape,
                              const QVector<QPointF> &points,bool antialias,int feather){
        try{
            return uiMask(rebuild::SelectionMasks::outline(size,shape,points,antialias,feather));
        }catch(const std::exception &e){qWarning("Native outline: %s",e.what());}
        return {};
    }
    static QImage polygonMask(QSize size,const QVector<QPointF> &points){
        return outlineMask(size,rebuild::SelectionMasks::Outline::Polygon,points,true,0);
    }
    static QImage invertMask(QSize size,const QImage &mask){
        try{
            return uiMask(rebuild::SelectionMasks::inverted(size,mask));
        }catch(const std::exception &e){qWarning("Native invert: %s",e.what());}
        return {};
    }
    QImage colorMask(const QImage &reference,QPoint seed,int tolerance,bool contiguous,
                     int gap,bool alphaOnly,bool unpainted) {
        try {
            auto result=uiMask(rebuild::SelectionMasks::referenceRegion(
                reference,seed,tolerance,contiguous,gap,alphaOnly,unpainted));
            if(!result.isNull())++selections;
            return result;
        }catch(const std::exception &e){qWarning("Native color selection: %s",e.what());}
        return {};
    }
    // Leave the caller's mask intact on failure. Erasing the last selected
    // pixel exits selection, while a zero-coverage gesture is a no-op.
    bool paintSelection(QImage &target,const QImage &coverage,int opacity,bool erase){
        if(!opacity||(erase&&target.isNull())||!rebuild::SelectionMasks::hasCoverage(coverage))return true;
        try{
            const auto alpha=rebuild::SelectionMasks::paintStroke(target,coverage,opacity,erase);
            if(alpha.isNull())return false;
            if(!rebuild::SelectionMasks::hasCoverage(alpha)){
                if(erase&&rebuild::SelectionMasks::hasCoverage(target.convertToFormat(QImage::Format_Alpha8)))
                    target={};
            }else{
                const auto converted=uiMask(alpha);
                if(converted.isNull())return false;
                target=converted;
            }
            ++selections;
            return true;
        }catch(const std::exception &e){qWarning("Native selection brush: %s",e.what());}
        return false;
    }
    QImage region(const QImage &base,const QImage &coverage,const QImage &selection,
                  QColor color,int opacity,rebuild::RegionPaintMode mode,bool alphaLocked=false) {
        const auto mask=combinedCoverage(coverage,selection,base.size());
        if(mask.isNull())return {};
        return apply(base,mask,[&](auto &doc){return doc.paintRegion(color,opacity,mode);},alphaLocked);
    }
    QImage clear(const QImage &base,const QImage &mask={}) {
        return apply(base,mask,[&](auto &doc){return doc.clearLayerPixels(doc.activeLayer());});
    }
    QImage copy(const QImage &base,const QImage &mask,QPoint &origin) {
        try {
            if(prepare(base)&&syncSelection(mask,base.size())){
                auto result=work->copyPixels(false,&origin).convertToFormat(QImage::Format_ARGB32_Premultiplied);
                work->clearHistory();
                if(!result.isNull())++reads;
                return result;
            }
        }catch(const std::exception &e){qWarning("Native copy: %s",e.what());}
        return {};
    }
    QImage composite(const QImage &base,const QImage &pixels,int opacity=100,bool alphaLocked=false,const QImage &selection={}) {
        return apply(base,selection,[&](auto &doc){return doc.compositePixels(pixels,{},opacity);},alphaLocked);
    }
    // Isolate the transform until both pixels and mask are available. A failed
    // transform must leave the live layer and its cached native copy untouched.
    QImage transform(const QImage &base,const QImage &mask,int mode,QPointF delta,
                     double scale,double degrees,bool smooth,const QVector<QPointF> &points,
                     QSize nodes,QImage &movedMask) {
        if(base.isNull()||!rebuild::RasterResolution::native(base.size()))return {};
        try {
            rebuild::Document doc(base.width(),base.height());
            if(!doc.pastePixels(base,{},QStringLiteral("Transform")))return {};
            doc.clearSelection();
            if(mask.isNull()){
                if(!doc.selectRectangle(doc.activePixelBounds()))return {};
            }else{
                const auto coverage=coverageAtSize(mask,base.size());
                if(coverage.isNull()||!doc.setSelectionMask(coverage))return {};
            }
            bool ok=false;
            switch(mode){
            case 0: ok=doc.transformRasterSelection(delta,scale,degrees,smooth);break;
            case 1: ok=doc.deformSelection(rebuild::SelectionDeformation::Perspective,points);break;
            case 2: ok=doc.deformMesh(points,nodes);break;
            default:return {};
            }
            if(!ok)return {};
            QImage next;
            if(!mask.isNull()){
                next=uiMask(doc.selectionMask());
                if(next.size()!=mask.size())next=next.scaled(mask.size(),Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
                if(next.isNull())return {};
            }
            auto result=doc.projection().convertToFormat(QImage::Format_ARGB32_Premultiplied);
            if(result.isNull())return {};
            movedMask=next;
            ++commits;
            return result;
        }catch(const std::exception &e){qWarning("Native transform: %s",e.what());return {};}
    }
    QImage mirror(const QImage &base,bool horizontal) {
        return apply(base,{},[&](auto &doc){
            const auto bounds=doc.activePixelBounds();
            if(bounds.isEmpty())return true;
            const QPointF pivot=QRectF(bounds).center(),canvasCenter=QRectF(base.rect()).center();
            const QPointF delta=horizontal?QPointF(2*(canvasCenter.x()-pivot.x()),0)
                                          :QPointF(0,2*(canvasCenter.y()-pivot.y()));
            return doc.transformActivePixels(delta,horizontal?-1:1,horizontal?1:-1);
        });
    }
    QImage filteredPixels(const QImage &base,const QImage &pixels,const QImage &mask,bool locked){
        if(pixels.isNull()||pixels.size()!=base.size())return {};
        return apply(base,mask,[&](auto &doc){return doc.replaceFilteredPixels(pixels);},locked);
    }
    QImage filter(const QImage &base,const rebuild::FilterRequest &request,const QImage &mask={},bool alphaLocked=false){
        return apply(base,mask,[&](auto &doc){return doc.applyFilter(request);},alphaLocked);
    }
    QImage liquify(const QImage &original,const QVector<QPointF> &points,rebuild::LiquifyMode mode,
                    double diameter,double amount,const QImage &selection,bool lock,rebuild::LiquifyState &state){
        return apply(original,selection,[&](auto &doc){
            return doc.liquify(points,mode,diameter,amount,state);
        },lock);
    }
    QImage smudge(const QImage &base,const QVector<QPointF> &points,const rebuild::Brush &brush,
                  const QImage &selection,bool alphaLocked){
        return apply(base,selection,[&](auto &doc){return doc.smudge(points,brush);},alphaLocked);
    }
    QImage blurStroke(const QImage &base,const QVector<QPointF> &points,const rebuild::Brush &brush,
                      int strength,const QImage &selection,bool alphaLocked){
        if(points.isEmpty()||base.isNull())return {};
        QImage path(base.size(),QImage::Format_Alpha8);
        if(path.isNull())return {};
        path.fill(0);
        {
            QPainter p(&path);
            p.setRenderHint(QPainter::Antialiasing);
            p.setPen(QPen(Qt::white,brush.size,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
            if(points.size()==1)p.drawPoint(points.first());
            else p.drawPolyline(points.constData(),int(points.size()));
        }
        return softStroke(base,points,brush,path,selection,alphaLocked,true,strength);
    }
    QImage symmetricSmudge(const QImage &base,const QVector<QPointF> &points,const rebuild::Brush &brush,
                           const QImage &path,const QImage &selection,bool lock,const rebuild::StrokeSymmetry &guide){
        const auto mask=combinedCoverage(path,selection,base.size());
        if(mask.isNull())return {};
        return apply(base,mask,[&](auto &doc){return doc.smudgeSymmetric(points,brush,guide);},lock);
    }
    QImage softStroke(const QImage &base,const QVector<QPointF> &points,const rebuild::Brush &brush,
                      const QImage &path,const QImage &selection,bool alphaLocked,bool blur,int strength){
        const auto mask=combinedCoverage(path,selection,base.size());
        if(mask.isNull())return {};
        if(!blur)return smudge(base,points,brush,mask,alphaLocked);
        const double radius=std::clamp(brush.size*(.05+.45*strength/100.),.5,100.);
        return filter(base,{"gaussian blur",brush.opacity,{{"horizRadius",radius},{"vertRadius",radius}}},mask,alphaLocked);
    }
    QImage stroke(const QImage &base,const QVector<QPointF> &points,const rebuild::Brush &brush,const QImage &mask={},bool alphaLocked=false){
        return apply(base,mask,[&](auto &doc){return doc.stroke(points,brush);},alphaLocked);
    }
    QImage gradient(const QImage &base,QPointF a,QPointF b,const rebuild::GradientSettings &settings,
                    const QImage &mask,bool alphaLocked,bool preview){
        if(!preview)return apply(base,mask,[&](auto &doc){return doc.paintGradient(a,b,settings);},alphaLocked);
        try{
            if(!prepare(base)||!syncSelection(mask,base.size())||
               !work->setLayerAlphaLocked(work->activeLayer(),alphaLocked))return {};
            work->clearHistory();
            key=base.cacheKey();
            if(work->hasSelection()&&work->selectionBounds().isEmpty())return base;
            return work->previewGradient(a,b,settings).convertToFormat(QImage::Format_ARGB32_Premultiplied);
        }catch(const std::exception &e){qWarning("Gradient preview: %s",e.what());}
        work.reset();key=0;
        return {};
    }
    QImage gradient(const QImage &base,QPointF a,QPointF b,QColor first,QColor last,bool radial,const QImage &mask={},bool alphaLocked=false){
        rebuild::GradientSettings settings;
        settings.first=first;settings.last=last;
        settings.shape=radial?rebuild::GradientShape::Radial:rebuild::GradientShape::Linear;
        return gradient(base,a,b,settings,mask,alphaLocked,false);
    }
    QImage fillInk(QSize size,QColor color,int opacity){
        QImage blank(size,QImage::Format_ARGB32_Premultiplied);
        blank.fill(Qt::transparent);
        return apply(blank,{},[&](auto &doc){return doc.fill(color,opacity);});
    }
};
