// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <rebuild/Document.h>

// The UI owns the gallery, animation cels and undo snapshots. Keep one native
// working layer. A different image (undo, layer switch, etc.) invalidates it.
class NativeRaster {
    std::unique_ptr<rebuild::Document> work;
    qint64 key=0;
    bool prepare(const QImage &base) {
        if(base.isNull()||base.width()>8192||base.height()>8192)return false;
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
    template<class Operation> QImage apply(const QImage &base,Operation operation){
        try {
            if(prepare(base)){
                key=0;
                if(operation(*work)){
                    auto result=work->projection().convertToFormat(QImage::Format_ARGB32_Premultiplied);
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
public:
    int commits=0;
    QImage filter(const QImage &base,const rebuild::FilterRequest &request){
        return apply(base,[&](auto &doc){return doc.applyFilter(request);});
    }
    QImage stroke(const QImage &base,const QVector<QPointF> &points,const rebuild::Brush &brush){
        return apply(base,[&](auto &doc){return doc.stroke(points,brush);});
    }
    QImage gradient(const QImage &base,QPointF a,QPointF b,QColor first,QColor last,bool radial){
        rebuild::GradientSettings settings;
        settings.first=first;settings.last=last;
        settings.shape=radial?rebuild::GradientShape::Radial:rebuild::GradientShape::Linear;
        return apply(base,[&](auto &doc){return doc.paintGradient(a,b,settings);});
    }
    QImage fillInk(QSize size,QColor color,int opacity){
        QImage blank(size,QImage::Format_ARGB32_Premultiplied);
        blank.fill(Qt::transparent);
        return apply(blank,[&](auto &doc){return doc.fill(color,opacity);});
    }
};
