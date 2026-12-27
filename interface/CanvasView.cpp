// SPDX-License-Identifier: GPL-3.0-only
#include "CanvasView.h"
#include <QMouseEvent>
#include <QTabletEvent>
#include <QWheelEvent>
#include <QPainter>
#include <QPainterPath>
#include <QtMath>

CanvasView::CanvasView(QWidget *parent):QWidget(parent) {
    setObjectName("drawingCanvas");
    setMinimumSize(240,200);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setCursor(Qt::CrossCursor);
}
void CanvasView::setDocument(rebuild::Document *document) {
    doc=document; dragging=panning=false; samples.clear(); fitCanvas(); reload();
}
QRectF CanvasView::canvasRect() const {
    if (!doc) return {};
    const QSizeF extent=QSizeF(doc->size())*scale;
    return {QPointF(width()/2.0,height()/2.0)-QPointF(extent.width()/2,extent.height()/2)+panOffset,extent};
}
QPointF CanvasView::toDocument(QPointF position) const { return (position-canvasRect().topLeft())/scale; }
QPointF CanvasView::bounded(QPointF pos) const {
    const auto p=toDocument(pos);
    return {qBound(0.0,p.x(),doc->size().width()-1.0),qBound(0.0,p.y(),doc->size().height()-1.0)};
}
void CanvasView::reload(const QImage &preview) { rendered=doc?(preview.isNull()?doc->projection():preview):QImage{}; update(); }
void CanvasView::setTool(Tool value) {
    tool=value; dragging=panning=false; samples.clear();
    setCursor(tool==Tool::Pan?Qt::OpenHandCursor:tool==Tool::Move?Qt::SizeAllCursor:Qt::CrossCursor); update();
}
void CanvasView::setZoom(qreal value) {
    fit=false; scale=qBound(0.05,value,16.0); update(); if(zoomChanged) zoomChanged();
}
void CanvasView::fitCanvas() {
    fit=true; panOffset={};
    if(doc) scale=qBound(0.05,qMin((width()-48.0)/doc->size().width(),(height()-48.0)/doc->size().height()),16.0);
    update(); if(zoomChanged) zoomChanged();
}
void CanvasView::resizeEvent(QResizeEvent *) { if(fit) fitCanvas(); }
void CanvasView::paintEvent(QPaintEvent *) {
    QPainter p(this); p.fillRect(rect(),QColor("#242932"));
    if(!doc) return;
    const auto area=canvasRect();
    p.fillRect(area.adjusted(-1,-1,1,1),QColor("#77808e"));
    p.save(); p.setClipRect(area);
    // Draw only visible screen tiles, independent of canvas resolution.
    p.fillRect(area,QColor("#f4f4f4"));
    const auto visible=area.intersected(QRectF(rect()));
    if (visible.isEmpty()) {p.restore();return;}
    const int tile=12;
    const int x0=qFloor((visible.left()-area.left())/tile),y0=qFloor((visible.top()-area.top())/tile);
    for(int y=y0;y<qCeil((visible.bottom()-area.top())/tile);++y)
        for(int x=x0;x<qCeil((visible.right()-area.left())/tile);++x)
            if((x+y)%2) p.fillRect(QRectF(area.left()+x*tile,area.top()+y*tile,tile,tile),QColor("#d8dce0"));
    p.setRenderHint(QPainter::SmoothPixmapTransform,scale<1);
    p.drawImage(area,rendered);
    p.translate(area.topLeft()); p.scale(scale,scale);
    p.setRenderHint(QPainter::Antialiasing);
    QPen guide(QColor(0,164,210,180)); guide.setCosmetic(true);
    p.setPen(guide);
    for(const auto &line:doc->guideLines()) p.drawLine(line);
    guide.setColor(QColor(240,150,55,220)); guide.setStyle(Qt::DashLine); p.setPen(guide);
    for(const auto &line:doc->symmetryAxes()) p.drawLine(line);
    if(doc->hasSelection()&&!doc->selectionBounds().isEmpty()) {
        QPen border(Qt::black); border.setCosmetic(true); p.setPen(border); p.setBrush(Qt::NoBrush);
        p.drawRect(doc->selectionBounds()); border.setColor(Qt::white); border.setStyle(Qt::DashLine); p.setPen(border); p.drawRect(doc->selectionBounds());
    }
    if(tool==Tool::Text || tool==Tool::Move) {
        if(doc->isTextLayer(doc->activeLayer())) {
            QPen outline(QColor("#00a8df")); outline.setCosmetic(true); p.setPen(outline); p.setBrush(Qt::NoBrush);
            p.drawRect(doc->textBounds(doc->activeLayer()));
        }
    }
    if(dragging && gestureTool==Tool::Select) {
        QPen pen(QColor("#008bc5")); pen.setCosmetic(true); pen.setStyle(Qt::DashLine); p.setPen(pen);
        p.setBrush(QColor(0,150,220,35)); p.drawRect(QRectF(start,last).normalized());
    } else if(dragging && gestureTool==Tool::Move) {
        QPen pen(QColor("#008bc5")); pen.setCosmetic(true); pen.setStyle(Qt::DashLine); p.setPen(pen); p.setBrush(Qt::NoBrush);
        QRectF bounds=doc->isTextLayer(layer)?doc->textBounds(layer):QRectF(doc->selectionBounds());
        p.drawRect(bounds.translated(last-start));
    } else if(!samples.isEmpty() && (gestureTool==Tool::Brush||gestureTool==Tool::Eraser)) {
        QColor c=gestureBrush.eraser?QColor("#777777"):gestureBrush.color;
        c.setAlphaF(0.60*gestureBrush.opacity/100.0);
        for(int i=0;i<samples.size();++i) {
            const auto &s=samples[i];
            p.setPen(QPen(c,gestureBrush.size*qMax(0.05,s.pressure),Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
            if(i==0) p.drawPoint(s.position); else p.drawLine(samples[i-1].position,s.position);
        }
    }
    p.restore();
}
void CanvasView::addSample(QPointF pos,qreal pressure) {
    if(samples.size()>=8192) return;
    const auto point=bounded(pos);
    if(!samples.isEmpty() && samples.last().position==point && samples.last().pressure==pressure) return;
    samples.append({point,qBound(0.0,pressure,1.0),qreal(clock.elapsed())});
}
void CanvasView::begin(QPointF pos,qreal pressure,bool pan) {
    if(!doc || dragging || panning) return;
    if(pan || tool==Tool::Pan) { panning=true; lastScreen=pos; setCursor(Qt::ClosedHandCursor); return; }
    if(!canvasRect().contains(pos)) return;
    setFocus(); start=last=bounded(pos); layer=doc->activeLayer();
    if(tool==Tool::Picker) { if(picked) picked(doc->sampleColor(start.toPoint(),sampleMerged)); return; }
    if(tool==Tool::Text) { if(textRequested) textRequested(start); return; }
    if(tool==Tool::Bucket) {
        if(doc->floodFill(start.toPoint(),brush.color,threshold,sampleMerged,brush.opacity)) { if(changed) changed(); }
        else if(rejected) rejected(tr("Não foi possível preencher a camada."));
        return;
    }
    dragging=true; gestureTool=tool; gestureBrush=brush; gestureBrush.eraser=tool==Tool::Eraser;
    gesturePreset=preset; gestureStabilization=stabilization; samples.clear(); clock.start();
    if(tool==Tool::Brush||tool==Tool::Eraser) addSample(pos,pressure);
    update();
}
void CanvasView::move(QPointF pos,qreal pressure) {
    if(panning) {fit=false; panOffset+=pos-lastScreen; lastScreen=pos; update(); return;}
    if(!dragging) return;
    last=bounded(pos);
    if(gestureTool==Tool::Brush||gestureTool==Tool::Eraser) addSample(pos,pressure);
    update();
}
void CanvasView::end(QPointF pos,qreal pressure) {
    if(panning) {move(pos,pressure); panning=false; setCursor(tool==Tool::Pan?Qt::OpenHandCursor:Qt::CrossCursor);return;}
    if(!dragging) return;
    move(pos,pressure); dragging=false;
    bool ok=false;
    if(layer==doc->activeLayer()) {
        if(gestureTool==Tool::Select) {
            ok=doc->selectRectangle(QRect(start.toPoint(),last.toPoint()).normalized());
        } else if(gestureTool==Tool::Move) {
            if(auto text=doc->textLayer(layer)) {text->position+=last-start; ok=doc->setTextLayer(layer,*text);}
            else ok=doc->transformSelection(last-start);
        } else if(!samples.isEmpty()) {
            if(!gesturePreset.isEmpty()) ok=doc->strokePreset(gesturePreset,samples,gestureBrush,gestureStabilization);
            else {
                QVector<QPointF> points;
                for(const auto &sample:rebuild::Document::stabilizeStroke(samples,gestureStabilization)) points.append(sample.position);
                ok=doc->stroke(points,gestureBrush);
            }
        }
    }
    samples.clear(); reload();
    if(ok) {if(changed) changed();} else if(rejected) rejected(tr("A ferramenta não pode ser usada nesta camada ou seleção."));
}
void CanvasView::mousePressEvent(QMouseEvent *e) {
    if(e->button()==Qt::MiddleButton||e->button()==Qt::LeftButton) {begin(e->position(),1,e->button()==Qt::MiddleButton);e->accept();}
}
void CanvasView::mouseMoveEvent(QMouseEvent *e) {move(e->position(),1);}
void CanvasView::mouseReleaseEvent(QMouseEvent *e) {
    if(e->button()==Qt::LeftButton||e->button()==Qt::MiddleButton) end(e->position(),1);
}
void CanvasView::tabletEvent(QTabletEvent *e) {
    switch(e->type()) {
    case QEvent::TabletPress: begin(e->position(),e->pressure());break;
    case QEvent::TabletMove: move(e->position(),e->pressure());break;
    case QEvent::TabletRelease: end(e->position(),e->pressure());break;
    default: break;
    }
    e->accept();
}
void CanvasView::wheelEvent(QWheelEvent *e) {
    if(!doc||dragging||panning) return;
    const QPointF anchor=toDocument(e->position());
    setZoom(scale*qPow(1.15,e->angleDelta().y()/120.0));
    panOffset+=e->position()-(canvasRect().topLeft()+anchor*scale);
    update(); e->accept();
}
