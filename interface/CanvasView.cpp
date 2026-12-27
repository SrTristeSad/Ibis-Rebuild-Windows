// SPDX-License-Identifier: GPL-3.0-only
#include "CanvasView.h"
#include <QMouseEvent>
#include <QTabletEvent>
#include <QWheelEvent>
#include <QPainter>
#include <QPainterPath>
#include <QKeyEvent>
#include <QFocusEvent>
#include <QLineF>
#include <QPolygonF>
#include <QCursor>
#include <cmath>
#include <QtMath>

CanvasView::CanvasView(QWidget *parent):QWidget(parent) {
    setObjectName("drawingCanvas");
    setMinimumSize(240,200);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setCursor(Qt::CrossCursor);
    previewTimer.setSingleShot(true);
    previewTimer.setInterval(80);
    connect(&previewTimer,&QTimer::timeout,this,[this]{
        if(!doc || !dragging || gestureTool!=Tool::Move || layer!=doc->activeLayer()
           || doc->isTextLayer(layer)) return;
        // Keep large projects responsive: use the transform frame alone there.
        if(qint64(doc->size().width())*doc->size().height()>4194304) return;
        transformPreview=doc->previewSelectionTransform(delta,factor,factor,angle);
        update();
    });
}
void CanvasView::setDocument(rebuild::Document *document) {
    cancelGesture(); doc=document; fitCanvas(); reload();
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
void CanvasView::reload(const QImage &preview) {
    rendered=doc?(preview.isNull()?doc->projection():preview):QImage{};
    selectionOutline=doc?doc->selectionOutline():QPainterPath{};
    update();
}
void CanvasView::setSelectionShape(SelectionShape shape) {
    cancelGesture(); selectionShape=shape;
}
void CanvasView::setTool(Tool value) {
    cancelGesture(); tool=value;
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
    p.drawImage(area,transformPreview.isNull()?rendered:transformPreview);
    p.translate(area.topLeft()); p.scale(scale,scale);
    p.setRenderHint(QPainter::Antialiasing);
    QPen guide(QColor(0,164,210,180)); guide.setCosmetic(true);
    p.setPen(guide);
    for(const auto &line:doc->guideLines()) p.drawLine(line);
    guide.setColor(QColor(240,150,55,220)); guide.setStyle(Qt::DashLine); p.setPen(guide);
    for(const auto &line:doc->symmetryAxes()) p.drawLine(line);
    if(!selectionOutline.isEmpty()) {
        const auto outline=transformPreview.isNull()?selectionOutline:pendingTransform().map(selectionOutline);
        QPen border(Qt::black); border.setCosmetic(true); p.setPen(border); p.setBrush(Qt::NoBrush);
        p.drawPath(outline); border.setColor(Qt::white); border.setStyle(Qt::DashLine); p.setPen(border); p.drawPath(outline);
    }
    if(tool==Tool::Text && doc->isTextLayer(doc->activeLayer())) {
        QPen outline(QColor("#00a8df")); outline.setCosmetic(true); p.setPen(outline); p.setBrush(Qt::NoBrush);
        p.drawRect(doc->textBounds(doc->activeLayer()));
    }
    if(dragging && gestureTool==Tool::Select) {
        QPen pen(QColor("#008bc5")); pen.setCosmetic(true); pen.setStyle(Qt::DashLine); p.setPen(pen);
        p.setBrush(QColor(0,150,220,35));
        const auto rect=QRectF(start,last).normalized();
        if(gestureShape==SelectionShape::Ellipse) p.drawEllipse(rect);
        else if(gestureShape==SelectionShape::Lasso) p.drawPolygon(QPolygonF(lasso),Qt::OddEvenFill);
        else if(gestureShape==SelectionShape::Rectangle) p.drawRect(rect);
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
    if(tool==Tool::Move) drawTransform(p);
    if(hoverValid&&!dragging&&!panning&&!spacePan&&(tool==Tool::Brush||tool==Tool::Eraser)&&area.contains(hover)) {
        const qreal r=qMax(2.0,brush.size*scale/2);
        p.save();p.setClipRect(area);p.setBrush(Qt::NoBrush);p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(QColor(0,0,0,200),2));p.drawEllipse(hover,r,r);
        p.setPen(QPen(QColor(255,255,255,220),1));p.drawEllipse(hover,r,r);p.restore();
    }
}
void CanvasView::addSample(QPointF pos,qreal pressure) {
    if(samples.size()>=8192) return;
    const auto point=bounded(pos);
    if(!samples.isEmpty() && samples.last().position==point && samples.last().pressure==pressure) return;
    samples.append({point,qBound(0.0,pressure,1.0),qreal(clock.elapsed())});
}
QRectF CanvasView::transformBounds() const {
    if(!doc) return {};
    if(doc->isTextLayer(doc->activeLayer())) return doc->textBounds(doc->activeLayer());
    return QRectF(doc->selectionBounds());
}
QPointF CanvasView::rotationHandle() const {
    const auto bounds=transformBounds();
    return QPointF(bounds.center().x(),bounds.top()-28/scale);
}
CanvasView::Transform CanvasView::hitTransform(QPointF screen) const {
    const auto bounds=transformBounds();
    if(bounds.isEmpty()) return Transform::None;
    auto near=[&](QPointF point){return QLineF(screen,canvasRect().topLeft()+point*scale).length()<=9;};
    if(near(rotationHandle())) return Transform::Rotate;
    for(const auto &point:{bounds.topLeft(),bounds.topRight(),bounds.bottomLeft(),bounds.bottomRight()})
        if(near(point)) return Transform::Scale;
    return bounds.contains(toDocument(screen))?Transform::Translate:Transform::None;
}
QTransform CanvasView::pendingTransform() const {
    QTransform t;
    t.translate(frame.center().x()+delta.x(),frame.center().y()+delta.y());
    t.rotate(angle); t.scale(factor,factor);
    t.translate(-frame.center().x(),-frame.center().y());
    return t;
}
void CanvasView::drawTransform(QPainter &p) {
    const QRectF bounds=dragging&&gestureTool==Tool::Move?frame:transformBounds();
    if(bounds.isEmpty()) return;
    const bool active=dragging&&gestureTool==Tool::Move;
    const QTransform t=active?pendingTransform():QTransform{};
    auto screen=[&](QPointF point){return canvasRect().topLeft()+t.map(point)*scale;};
    QPolygonF polygon;
    for(const auto &point:{bounds.topLeft(),bounds.topRight(),bounds.bottomRight(),bounds.bottomLeft()})
        polygon.append(screen(point));
    p.save(); p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(QColor("#1689ad"),1.5));p.setBrush(Qt::NoBrush);p.drawPolygon(polygon);
    const QPointF top=screen(QPointF(bounds.center().x(),bounds.top()));
    // The handle stays a constant screen distance from the frame.
    QPointF vector=screen(QPointF(bounds.center().x(),bounds.top()-1))-top;
    const qreal length=std::hypot(vector.x(),vector.y());
    if(length>0) vector*=28/length;
    const QPointF rotate=top+vector;
    p.drawLine(top,rotate);
    p.setBrush(QColor("#f6fafc"));p.drawEllipse(rotate,5,5);
    for(const auto &point:polygon) p.drawRoundedRect(QRectF(point-QPointF(4,4),QSizeF(8,8)),1,1);
    p.restore();
}
void CanvasView::updateCursor(QPointF pos) {
    if(spacePan||tool==Tool::Pan) {setCursor(Qt::OpenHandCursor);return;}
    if(tool!=Tool::Move) {setCursor(Qt::CrossCursor);return;}
    switch(hitTransform(pos)) {
    case Transform::Scale: setCursor(Qt::SizeFDiagCursor);break;
    case Transform::Rotate: setCursor(Qt::CrossCursor);break;
    case Transform::Translate: setCursor(Qt::SizeAllCursor);break;
    default: setCursor(Qt::ArrowCursor);break;
    }
}
void CanvasView::cancelGesture() {
    dragging=panning=spacePan=false;samples.clear();lasso.clear();transform=Transform::None;
    previewTimer.stop();transformPreview={};
    delta={};factor=1;angle=0;updateCursor(QPointF(-100,-100));update();
}
void CanvasView::begin(QPointF pos,qreal pressure,bool pan) {
    if(!doc || dragging || panning) return;
    if(pan || spacePan || tool==Tool::Pan) {setFocus(); panning=true; lastScreen=pos; setCursor(Qt::ClosedHandCursor); return;}
    if(tool==Tool::Move) {
        transform=hitTransform(pos);
        if(transform==Transform::None) {if(rejected) rejected(tr("Selecione pixels ou uma camada de texto e use a caixa de transformação."));return;}
        frame=transformBounds();delta={};factor=1;angle=0;minFactor=0.05;maxFactor=4;
        if(const auto text=doc->textLayer(doc->activeLayer())) {
            minFactor=qMax(0.05/text->scaleX,0.05/text->scaleY);
            maxFactor=qMin(8/text->scaleX,8/text->scaleY);
        }
        start=last=toDocument(pos);
    } else {
        if(!canvasRect().contains(pos)) return;
        start=last=bounded(pos);
    }
    setFocus(); layer=doc->activeLayer();
    if(tool==Tool::Picker) { if(picked) picked(doc->sampleColor(start.toPoint(),sampleMerged)); return; }
    if(tool==Tool::Text) { if(textRequested) textRequested(start); return; }
    if(tool==Tool::Bucket) {
        if(doc->floodFill(start.toPoint(),brush.color,threshold,sampleMerged,brush.opacity)) { if(changed) changed(); }
        else if(rejected) rejected(tr("Não foi possível preencher a camada."));
        return;
    }
    dragging=true; gestureTool=tool; gestureBrush=brush; gestureBrush.eraser=tool==Tool::Eraser;
    gesturePreset=preset; gestureStabilization=stabilization; samples.clear(); clock.start();
    gestureShape=selectionShape; lasso.clear();
    gestureSelectionSettings=selectionSettings;
    gestureSelectionTolerance=selectionTolerance;
    gestureSelectionSampleMerged=selectionSampleMerged;
    if(tool==Tool::Select && gestureShape==SelectionShape::Lasso) lasso.append(start);
    if(tool==Tool::Brush||tool==Tool::Eraser) addSample(pos,pressure);
    update();
}
void CanvasView::move(QPointF pos,qreal pressure) {
    if(panning) {fit=false; panOffset+=pos-lastScreen; lastScreen=pos; update(); return;}
    if(!dragging) {hover=pos;hoverValid=true;updateCursor(pos);update();return;}
    last=gestureTool==Tool::Move?toDocument(pos):bounded(pos);
    if(gestureTool==Tool::Move) {
        const QPointF initial=start-frame.center(),current=last-frame.center();
        if(transform==Transform::Translate) delta=last-start;
        if(transform==Transform::Scale) {
            const qreal radius=std::hypot(initial.x(),initial.y());
            if(radius>0.001) factor=qBound(minFactor,std::hypot(current.x(),current.y())/radius,maxFactor);
        }
        if(transform==Transform::Rotate && std::hypot(current.x(),current.y())>0.001)
            angle=std::remainder(qRadiansToDegrees(std::atan2(current.y(),current.x())-std::atan2(initial.y(),initial.x())),360.0);
        if(!previewTimer.isActive()) previewTimer.start();
    }
    if(gestureTool==Tool::Select && gestureShape==SelectionShape::Lasso &&
       lasso.size()<8192 && (lasso.isEmpty() || lasso.last()!=last)) lasso.append(last);
    if(gestureTool==Tool::Brush||gestureTool==Tool::Eraser) addSample(pos,pressure);
    update();
}
void CanvasView::end(QPointF pos,qreal pressure) {
    if(panning) {move(pos,pressure); panning=false; updateCursor(pos);return;}
    if(!dragging) return;
    move(pos,pressure); dragging=false; previewTimer.stop(); transformPreview={};
    bool ok=false;
    if(layer==doc->activeLayer()) {
        if(gestureTool==Tool::Select) {
            const QPoint seed(qFloor(start.x()),qFloor(start.y()));
            switch(gestureShape) {
            case SelectionShape::Ellipse:
                ok=doc->selectEllipse(QRectF(start,last).normalized(),gestureSelectionSettings);break;
            case SelectionShape::Lasso:
                ok=doc->selectPolygon(lasso,gestureSelectionSettings);break;
            case SelectionShape::MagicWand:
                ok=doc->selectContiguous(seed,gestureSelectionTolerance,gestureSelectionSampleMerged,gestureSelectionSettings);break;
            case SelectionShape::SimilarColor:
                ok=doc->selectSimilarColor(seed,gestureSelectionTolerance,gestureSelectionSampleMerged,gestureSelectionSettings);break;
            case SelectionShape::Rectangle:
                ok=doc->selectRectangle(QRect(start.toPoint(),last.toPoint()).normalized(),gestureSelectionSettings);break;
            }
        } else if(gestureTool==Tool::Move) {
            if(delta.isNull()&&qFuzzyCompare(factor,1.0)&&qFuzzyIsNull(angle)) {update();return;}
            if(auto text=doc->textLayer(layer)) {
                text->position=pendingTransform().map(text->position);
                text->scaleX*=factor;text->scaleY*=factor;
                text->rotation=std::remainder(text->rotation+angle,360.0);
                ok=doc->setTextLayer(layer,*text);
            } else ok=doc->transformSelection(delta,factor,factor,angle);
        } else if(!samples.isEmpty()) {
            if(!gesturePreset.isEmpty()) ok=doc->strokePreset(gesturePreset,samples,gestureBrush,gestureStabilization);
            else {
                QVector<QPointF> points;
                for(const auto &sample:rebuild::Document::stabilizeStroke(samples,gestureStabilization)) points.append(sample.position);
                ok=doc->stroke(points,gestureBrush);
            }
        }
    }
    samples.clear(); lasso.clear(); reload();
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

void CanvasView::keyPressEvent(QKeyEvent *e) {
    if(e->key()==Qt::Key_Escape) {cancelGesture();e->accept();return;}
    if(e->key()==Qt::Key_Space&&!dragging&&!e->isAutoRepeat()) {
        spacePan=true;setCursor(Qt::OpenHandCursor);e->accept();return;
    }
    QWidget::keyPressEvent(e);
}
void CanvasView::keyReleaseEvent(QKeyEvent *e) {
    if(e->key()==Qt::Key_Space&&!e->isAutoRepeat()) {
        spacePan=false;if(!panning) updateCursor(mapFromGlobal(QCursor::pos()));e->accept();return;
    }
    QWidget::keyReleaseEvent(e);
}
void CanvasView::focusOutEvent(QFocusEvent *e) {
    hoverValid=false;cancelGesture();QWidget::focusOutEvent(e);
}
void CanvasView::leaveEvent(QEvent *e) {hoverValid=false;update();QWidget::leaveEvent(e);}
