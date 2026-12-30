// SPDX-License-Identifier: GPL-3.0-only
#pragma once

// Included after Paint's draft types. The cel owns the editable data and
// history. Keep the corresponding native objects and projection until an edit.
class NativeVectors {
    std::unique_ptr<rebuild::Document> work;
    QByteArray key;
    QImage pixels;
    QVector<int> textIndices;

    template<class CanvasType>
    bool rebuildLayer(const CanvasType &canvas,QSize size,int layer) {
        using namespace rebuild;
        const QPointF origin(size.width()/2.,size.height()/2.);
        QVector<VectorObjectSettings> objects;
        textIndices.clear();
        for(const auto &frame:canvas.frameDrafts){
            if(frame.layerId!=layer)continue;
            if(!frame.thickness&&!frame.fillOpacity)continue;
            GeometrySettings g;
            g.shape=DrawingShape::Polygon;
            for(auto point:frame.vertices)g.vertices.append(point+origin);
            g.fill=canvas.displayColor(frame.fill);
            g.fill.setAlpha(frame.fillOpacity*255/100);
            g.stroke=canvas.displayColor(frame.border);
            g.strokeWidth=frame.thickness;
            objects.append(VectorObjectSettings(g));
            textIndices.append(-1);
        }
        for(int i=0;i<canvas.textDrafts.size();++i){
            const auto &draft=canvas.textDrafts[i];
            if(draft.layerId!=layer)continue;
            if(draft.content.isEmpty())continue;
            TextSettings t;
            t.content=draft.content;
            QFont font=QFontDatabase::font(draft.family,draft.fontStyle,draft.size);
            font.setPixelSize(draft.size);
            const QFontMetricsF metrics(font);
            t.fontFamily=font.family();
            t.fontSize=draft.size;
            t.fontWeight=std::clamp(int(font.weight()),100,900);
            t.italic=font.italic();
            t.alignment=draft.alignment==2?TextAlignment::Right:
                draft.alignment==1?TextAlignment::Center:TextAlignment::Left;
            if(draft.vertical)t.writingMode=draft.columnsLTR?
                TextWritingMode::VerticalLeftToRight:TextWritingMode::VerticalRightToLeft;
            t.lineSpacing=metrics.lineSpacing()*(1+draft.rowSpacing/100.)/draft.size;
            t.letterSpacing=metrics.averageCharWidth()*draft.letterSpacing/100.;
            t.color=canvas.displayColor(draft.color);
            t.outlineColor=canvas.displayColor(draft.outline);
            t.outlineWidth=draft.outlineWidth;
            t.backgroundColor=canvas.displayColor(draft.background);
            t.backgroundColor.setAlpha(draft.backgroundOpacity*255/100);
            t.marginX=draft.marginX*draft.size/100.;
            t.marginY=draft.marginY*draft.size/100.;
            const auto m=canvas.textTransform(draft);
            if(!m.isAffine()||!m.isInvertible())return false;
            t.position=origin+QPointF(m.dx(),m.dy());
            const int extent=draft.wrapExtent();
            if(extent>0){
                const auto flow=draft.vertical?
                    TextFlow::vertical(draft.content,metrics.height(),t.letterSpacing,extent,draft.spans,draft.size):
                    TextFlow::wrap(draft.content,font,t.letterSpacing,extent,draft.spans);
                t.spans=flow.projected(draft.spans);
                t.content=flow.lines.join('\n');
                const auto axis=draft.vertical?QPointF(m.m21(),m.m22()):QPointF(m.m11(),m.m12());
                t.position+=axis*flow.centerOffset(extent,draft.alignment);
            }else t.spans=draft.spans;
            for(auto &span:t.spans){
                if(span.color.isValid())span.color=canvas.displayColor(span.color);
                if(span.outlineColor.isValid())span.outlineColor=canvas.displayColor(span.outlineColor);
            }
            t.scaleX=std::hypot(m.m11(),m.m12());
            t.scaleY=std::abs(m.determinant())/t.scaleX;
            t.mirrorY=m.determinant()<0;
            t.rotation=qRadiansToDegrees(std::atan2(m.m12(),m.m11()));
            t.shearX=(m.m11()*m.m21()+m.m12()*m.m22())/(t.scaleX*t.scaleX);
            objects.append(VectorObjectSettings(t));
            textIndices.append(i);
        }
        if(objects.isEmpty())return false;
        if(!work){
            work=std::make_unique<rebuild::Document>(size.width(),size.height());
            if(!work->addVectorLayer(QStringLiteral("Paint")))return false;
        }
        if(!work->replaceCenteredObjects(work->activeLayer(),objects))return false;
        work->clearHistory();
        pixels=work->projection();
        return !pixels.isNull();
    }
public:
    const rebuild::Document *document()const{return pixels.isNull()?nullptr:work.get();}
    template<class CanvasType>
    QImage projection(const CanvasType &canvas,int layer){
        const QSize size(canvas.doc->width,canvas.doc->height);
        if(size.isEmpty()||size.width()>8192||size.height()>8192||
           (canvas.textDrafts.isEmpty()&&canvas.frameDrafts.isEmpty())){
            work.reset();pixels={};key.clear();return {};
        }
        QByteArray next;
        QDataStream out(&next,QIODevice::WriteOnly);
        out<<size<<canvas.colorMode<<layer<<int(canvas.frameDrafts.size());
        for(const auto &f:canvas.frameDrafts)
            if(f.layerId==layer)out<<f.vertices<<f.border<<f.fill<<f.thickness<<f.fillOpacity;
        for(int i=0;i<canvas.textDrafts.size();++i){
            const auto &t=canvas.textDrafts[i];
            if(t.layerId!=layer)continue;
            out<<int(t.spans.size());
            for(const auto &s:t.spans)out<<s.start<<s.length<<s.weight<<s.italic<<s.color
                <<s.fontFamily<<s.fontSize<<s.outlineWidth<<s.outlineColor;
            out<<i<<t.content<<t.family<<t.fontStyle<<t.size<<t.alignment<<t.letterSpacing
               <<t.wrapWidth<<t.wrapHeight<<t.columnsLTR<<t.rowSpacing<<t.outlineWidth<<t.marginX<<t.marginY<<t.backgroundOpacity
               <<t.vertical<<t.color<<t.outline<<t.background<<t.center<<t.scale<<t.rotation<<t.canvasAffine;
        }
        if(next==key)return pixels;
        if(pixels.size()!=size)work.reset();
        key=next;
        pixels={};
        try{
            if(rebuildLayer(canvas,size,layer))return pixels;
        }catch(const std::exception &e){qWarning("Native vectors: %s",e.what());}
        work.reset();
        return {};
    }
    template<class CanvasType>
    int hit(const CanvasType &canvas,QPointF point){
        if(!canvas.editableDraft(canvas.doc->active)||projection(canvas,canvas.doc->active).isNull())return -1;
        const auto index=work->textObjectAt(work->activeLayer(),point-canvas.artworkRect().topLeft());
        return textIndices.value(index,-1);
    }
};
