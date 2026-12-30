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
    strokeTimer.setSingleShot(true);
    strokeTimer.setInterval(40);
    connect(&strokeTimer,&QTimer::timeout,this,&CanvasView::updateStrokePreview);
    previewTimer.setSingleShot(true);
    previewTimer.setInterval(80);
    connect(&previewTimer,&QTimer::timeout,this,[this]{
        if(!deformationTargets.isEmpty()) {updateDeformationPreview();return;}
        if(!doc || !dragging || layer!=doc->activeLayer()) return;
        if(gestureTool==Tool::Gradient) {
            if(qint64(doc->size().width())*doc->size().height()<=4194304)
                transformPreview=doc->previewGradient(start,last,gestureGradient);
            update();return;
        }
        if(gestureTool==Tool::VectorNodes) {
            if(qint64(doc->size().width())*doc->size().height()<=4194304)
                if(const auto geometry=pendingGeometry())
                    transformPreview=doc->previewGeometryObject(layer,gestureObject,*geometry);
                else transformPreview={};
            update();return;
        }
        if(gestureTool!=Tool::Move)return;
        // Keep large projects responsive: use the transform frame alone there.
        if(qint64(doc->size().width())*doc->size().height()>4194304) return;
        transformPreview=doc->isTextLayer(layer)
            ?doc->previewTextTransform(layer,delta,factorX,factorY,angle)
            :doc->previewActivePixels(delta,factorX,factorY,angle);
        update();
    });
}
void CanvasView::setDocument(rebuild::Document *document) {
    cancelGesture(); cloneSourceArmed=false; doc=document; fitCanvas(); reload();
}
QRectF CanvasView::canvasRect() const {
    if (!doc) return {};
    const QSizeF extent=QSizeF(doc->size())*scale;
    return {QRectF(contentsRect()).center()-QPointF(extent.width()/2,extent.height()/2)+panOffset,extent};
}
QPointF CanvasView::toDocument(QPointF position) const { return (position-canvasRect().topLeft())/scale; }
QPointF CanvasView::bounded(QPointF pos) const {
    const auto p=toDocument(pos);
    return {qBound(0.0,p.x(),doc->size().width()-1.0),qBound(0.0,p.y(),doc->size().height()-1.0)};
}
void CanvasView::reload(const QImage &preview) {
    if(dragging || panning || !polygonPoints.isEmpty() || !deformationTargets.isEmpty() || !curveDraft.isEmpty()) cancelGesture();
    rendered=doc?(preview.isNull()?doc->projection():preview):QImage{};
    selectionOutline=doc?doc->selectionOutline():QPainterPath{};
    update();
}
void CanvasView::setSelectionShape(SelectionShape shape) {
    cancelGesture(); selectionShape=shape;
}
void CanvasView::setTool(Tool value) {
    cancelGesture(); cloneSourceArmed=false; tool=value;
    setCursor(tool==Tool::Pan?Qt::OpenHandCursor:tool==Tool::Move?Qt::SizeAllCursor:Qt::CrossCursor); update();
}
void CanvasView::setZoom(qreal value) {
    fit=false; scale=qBound(0.05,value,16.0); update(); if(zoomChanged) zoomChanged();
}
void CanvasView::fitCanvas() {
    fit=true; panOffset={};
    if(doc) scale=qBound(0.05,qMin((contentsRect().width()-16.0)/doc->size().width(),(contentsRect().height()-16.0)/doc->size().height()),16.0);
    update(); if(zoomChanged) zoomChanged();
}
void CanvasView::resizeEvent(QResizeEvent *) { if(fit) fitCanvas(); }
void CanvasView::paintEvent(QPaintEvent *) {
    QPainter p(this); p.fillRect(rect(),QColor("#bfbfc1"));
    if(!doc) return;
    const auto area=canvasRect();
    // The working surface and paper edge are view-only; transparent pixels
    // still use the original checkerboard and export unchanged.
    p.fillRect(area.translated(3,4).adjusted(-1,-1,1,1),QColor("#97a7b1"));
    p.fillRect(area.adjusted(-1,-1,1,1),QColor("#768a99"));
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
    if (!strokeTiles.isEmpty()) {
        auto screenRect=[&](const QRect &region){
            return QRectF(area.topLeft()+QPointF(region.topLeft())*scale,QSizeF(region.size())*scale);
        };
        // Replace the changed tiles of the composition. Transparent pixels
        // must expose the checkerboard rather than the old committed image.
        QPainterPath clip;clip.setFillRule(Qt::OddEvenFill);clip.addRect(area);
        for(const auto &tile:strokeTiles)clip.addRect(screenRect(tile.region));
        p.save();p.setClipPath(clip,Qt::IntersectClip);p.drawImage(area,rendered);p.restore();
        for(const auto &tile:strokeTiles)p.drawImage(screenRect(tile.region),tile.pixels);
    } else p.drawImage(area,transformPreview.isNull()?rendered:transformPreview);
    p.translate(area.topLeft()); p.scale(scale,scale);
    p.setRenderHint(QPainter::Antialiasing);
    QPen guide(QColor(0,164,210,180)); guide.setCosmetic(true);
    p.setPen(guide);
    for(const auto &line:doc->guideLines()) p.drawLine(line);
    guide.setColor(QColor(240,150,55,220)); guide.setStyle(Qt::DashLine); p.setPen(guide);
    for(const auto &line:doc->symmetryAxes()) p.drawLine(line);
    if(!selectionOutline.isEmpty() && deformationTargets.isEmpty()) {
        const bool rasterPreview=gestureTool==Tool::Move&&!transformPreview.isNull()&&!doc->isTextLayer(layer);
        const auto outline=rasterPreview?pendingTransform().map(selectionOutline):selectionOutline;
        QPen border(Qt::black); border.setCosmetic(true); p.setPen(border); p.setBrush(Qt::NoBrush);
        p.drawPath(outline); border.setColor(Qt::white); border.setStyle(Qt::DashLine); p.setPen(border); p.drawPath(outline);
    }
    if((tool==Tool::Brush||tool==Tool::Clone) && doc->brushPresetEngine(preset)=="duplicate" && doc->cloneSource()) {
        const auto source=*doc->cloneSource();
        QPen marker(QColor("#00a8df"),2);marker.setCosmetic(true);p.setPen(marker);p.setBrush(Qt::NoBrush);
        const qreal r=8/scale;
        p.drawEllipse(source,r,r);
        p.drawLine(source-QPointF(r*1.5,0),source+QPointF(r*1.5,0));
        p.drawLine(source-QPointF(0,r*1.5),source+QPointF(0,r*1.5));
    }
    if(tool==Tool::Text && doc->isTextLayer(doc->activeLayer())) {
        QPen outline(QColor("#00a8df")); outline.setCosmetic(true); p.setPen(outline); p.setBrush(Qt::NoBrush);
        p.drawRect(doc->textBounds(doc->activeLayer()));
    }
    if(tool==Tool::Select && selectionShape==SelectionShape::Polygon && !polygonPoints.isEmpty()) {
        QPolygonF path(polygonPoints);
        if(hoverValid&&area.contains(hover)) path.append(bounded(hover));
        QPen pen(QColor("#008bc5"));pen.setCosmetic(true);pen.setStyle(Qt::DashLine);p.setPen(pen);
        p.setBrush(QColor(0,150,220,35));
        if(path.size()>=3) p.drawPolygon(path,Qt::OddEvenFill);else p.drawPolyline(path);
        p.setBrush(QColor("#f6fafc"));pen.setStyle(Qt::SolidLine);p.setPen(pen);
        for(const auto &point:polygonPoints) p.drawEllipse(point,3/scale,3/scale);
    }
    if(dragging && gestureTool==Tool::Gradient) {
        QPen line(QColor("#152c39"),2);line.setCosmetic(true);p.setPen(line);p.setBrush(Qt::white);
        p.drawLine(start,last);p.drawEllipse(start,4/scale,4/scale);p.drawEllipse(last,4/scale,4/scale);
    }
    if(dragging && (gestureTool==Tool::Shape||gestureTool==Tool::ComicPanel)) {
        for(const auto &geometry:gestureGeometry()) {
            if(gestureTool==Tool::ComicPanel&&panelSplit) {
                QPen previewPen(QColor("#00a8df"));previewPen.setCosmetic(true);
                p.setPen(previewPen);p.setBrush(QColor(0,168,223,45));
            } else {
                p.setPen(geometry.stroke.alpha()&&geometry.strokeWidth>0?
                    QPen(geometry.stroke,geometry.strokeWidth,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin):QPen(Qt::NoPen));
                p.setBrush(geometry.fill.alpha()?QBrush(geometry.fill):QBrush(Qt::NoBrush));
            }
            p.drawPath(geometry.transform.map(rebuild::Document::geometryPath(geometry)));
        }
        if(gestureTool==Tool::ComicPanel&&panelSplit) {
            QPen cut(QColor("#00a8df"),2,Qt::DashLine);cut.setCosmetic(true);p.setPen(cut);p.setBrush(Qt::NoBrush);
            p.drawLine(start,last);
        }
    }
    const auto drawNodes=[&](const rebuild::GeometrySettings &geometry,bool tangents){
        QPen nodes(QColor("#00a8df"),1);nodes.setCosmetic(true);p.setPen(nodes);p.setBrush(Qt::NoBrush);
        p.drawPath(geometry.transform.map(rebuild::Document::geometryPath(geometry)));
        if(tangents&&geometry.shape==rebuild::DrawingShape::Bezier) {
            for(const auto &node:geometry.curveNodes) {
                const auto anchor=geometry.transform.map(node.anchor);
                for(const auto &local:{node.incoming,node.outgoing}) {
                    const auto handle=geometry.transform.map(local);
                    if(QLineF(anchor,handle).length()*scale<3)continue;
                    p.setBrush(Qt::NoBrush);p.drawLine(anchor,handle);p.setBrush(QColor("#00a8df"));
                    p.drawEllipse(handle,3.5/scale,3.5/scale);
                }
            }
        }
        p.setBrush(Qt::white);
        for(const auto &vertex:rebuild::Document::geometryVertices(geometry))
            p.drawRect(QRectF(vertex-QPointF(4/scale,4/scale),QSizeF(8/scale,8/scale)));
    };
    if(tool==Tool::VectorNodes) {
        const auto geometry=dragging?pendingGeometry():doc->geometryObject(doc->activeLayer(),doc->selectedTextObject(doc->activeLayer()));
        if(geometry)drawNodes(*geometry,nodeTangents);
    }
    if(tool==Tool::Bezier&&!curveDraft.isEmpty()) {
        const auto geometry=draftCurve();
        const auto path=rebuild::Document::geometryPath(geometry);
        p.setPen(QPen(geometry.stroke,geometry.strokeWidth,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        p.setBrush(geometry.curveClosed&&geometry.fill.alpha()?QBrush(geometry.fill):QBrush(Qt::NoBrush));
        p.drawPath(path);drawNodes(geometry,true);
        if(!dragging&&hoverValid&&area.contains(hover)) {
            QPen hint(QColor("#00a8df"),1,Qt::DashLine);hint.setCosmetic(true);p.setPen(hint);p.setBrush(Qt::NoBrush);
            p.drawLine(curveDraft.last().anchor,toDocument(hover));
        }
    }
    if(dragging && gestureTool==Tool::Select) {
        QPen pen(QColor("#008bc5")); pen.setCosmetic(true); pen.setStyle(Qt::DashLine); p.setPen(pen);
        p.setBrush(QColor(0,150,220,35));
        const auto rect=QRectF(start,last).normalized();
        if(gestureShape==SelectionShape::Ellipse) p.drawEllipse(rect);
        else if(gestureShape==SelectionShape::Lasso) p.drawPolygon(QPolygonF(lasso),Qt::OddEvenFill);
        else if(gestureShape==SelectionShape::Rectangle) p.drawRect(rect);
    }
    p.restore();
    if(tool==Tool::Move) {
        if(moveMode==MoveMode::Free) drawTransform(p);
        else drawDeformation(p);
    }
    if(hoverValid&&!dragging&&!panning&&!spacePan&&usesBrush(tool)&&area.contains(hover)) {
        const qreal r=qMax(2.0,brush.size*scale/2);
        p.save();p.setClipRect(area);p.setBrush(Qt::NoBrush);p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(QColor(0,0,0,200),2));p.drawEllipse(hover,r,r);
        p.setPen(QPen(QColor(255,255,255,220),1));p.drawEllipse(hover,r,r);p.restore();
    }
}
void CanvasView::addSample(QPointF pos,qreal pressure) {
    if(strokeSampleCount>=8192) return;
    const rebuild::StrokeSample sample{bounded(pos),qBound(0.0,pressure,1.0),qreal(clock.elapsed()),xTilt,yTilt,stylusRotation,tangentialPressure};
    if(strokeSampleCount>0 && lastStrokeSample.position==sample.position &&
       lastStrokeSample.pressure==sample.pressure && lastStrokeSample.xTilt==sample.xTilt &&
       lastStrokeSample.yTilt==sample.yTilt && lastStrokeSample.rotation==sample.rotation &&
       lastStrokeSample.tangentialPressure==sample.tangentialPressure) return;
    if(!doc->appendStrokeSample(sample)) return;
    lastStrokeSample=sample;++strokeSampleCount;
    if(!strokeTimer.isActive())strokeTimer.start();
}
void CanvasView::updateStrokePreview() {
    if(!doc||!dragging||layer!=doc->activeLayer()||
       !usesBrush(gestureTool))return;
    for(auto &tile:doc->previewStrokeTiles())
        if(!tile.pixels.isNull()) strokeTiles.insert(tile.region.topLeft(),std::move(tile));
    update();
}
QRectF CanvasView::transformBounds() const {
    if(!doc) return {};
    if(doc->isTextLayer(doc->activeLayer())) return doc->textBounds(doc->activeLayer());
    return QRectF(moveMode==MoveMode::Free?doc->activePixelBounds():doc->selectionBounds());
}
QPointF CanvasView::rotationHandle() const {
    const auto bounds=transformBounds();
    return QPointF(bounds.center().x(),bounds.top()-28/scale);
}
CanvasView::Transform CanvasView::hitTransform(QPointF screen) const {
    const auto bounds=transformBounds();
    if(bounds.isEmpty()) return Transform::None;
    auto distance=[&](QPointF point){return QLineF(screen,canvasRect().topLeft()+point*scale).length();};
    if(distance(rotationHandle())<=9) return Transform::Rotate;
    // Small text or selections can have a side handle less than 9 screen
    // pixels from their center. Keep an unambiguous translation region
    // and shrink each handle's hit area as the frame gets smaller.
    const qreal horizontal=qMin(9.0,bounds.width()*scale/4);
    const qreal vertical=qMin(9.0,bounds.height()*scale/4);
    if(bounds.contains(toDocument(screen)) &&
       distance(bounds.center())<=qMin(horizontal,vertical)) return Transform::Translate;
    for(const auto &point:{bounds.topLeft(),bounds.topRight(),bounds.bottomLeft(),bounds.bottomRight()})
        if(distance(point)<=qMin(horizontal,vertical)) return Transform::Scale;
    if(distance(QPointF(bounds.left(),bounds.center().y()))<=horizontal ||
       distance(QPointF(bounds.right(),bounds.center().y()))<=horizontal) return Transform::ScaleX;
    if(distance(QPointF(bounds.center().x(),bounds.top()))<=vertical ||
       distance(QPointF(bounds.center().x(),bounds.bottom()))<=vertical) return Transform::ScaleY;
    return bounds.contains(toDocument(screen))?Transform::Translate:Transform::None;
}
QTransform CanvasView::pendingTransform() const {
    QTransform t;
    t.translate(frame.center().x()+delta.x(),frame.center().y()+delta.y());
    t.rotate(angle); t.scale(factorX,factorY);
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
    for(const auto &point:{QPointF(bounds.left(),bounds.center().y()),QPointF(bounds.right(),bounds.center().y()),
                           QPointF(bounds.center().x(),bounds.top()),QPointF(bounds.center().x(),bounds.bottom())})
        p.drawRoundedRect(QRectF(screen(point)-QPointF(3,3),QSizeF(6,6)),1,1);
    p.restore();
}
void CanvasView::setMoveMode(MoveMode mode) {
    cancelGesture();moveMode=mode;updateCursor(QPointF(-100,-100));update();
}
rebuild::SelectionDeformation CanvasView::deformationMode() const {
    return moveMode==MoveMode::Perspective?rebuild::SelectionDeformation::Perspective:
                                          rebuild::SelectionDeformation::BezierMesh;
}
QVector<QPointF> CanvasView::deformationPoints() const {
    if (!doc || doc->isTextLayer(doc->activeLayer())) return {};
    if (!deformationTargets.isEmpty()) return deformationTargets;
    const auto bounds=transformBounds();
    if(bounds.width()<2 || bounds.height()<2) return {};
    return rebuild::Document::deformationPoints(bounds,deformationMode());
}
int CanvasView::hitDeformationPoint(QPointF screen) const {
    const auto points=deformationPoints();
    int best=-1; qreal distance=10;
    for(int i=0;i<points.size();++i) {
        const qreal candidate=QLineF(screen,canvasRect().topLeft()+points[i]*scale).length();
        if(candidate<distance){best=i;distance=candidate;}
    }
    return best;
}
void CanvasView::drawDeformation(QPainter &p) {
    const auto points=deformationPoints();
    if(points.isEmpty()) return;
    const int n=moveMode==MoveMode::Perspective?2:3;
    auto screen=[&](int x,int y){return canvasRect().topLeft()+points[y*n+x]*scale;};
    p.save();p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(QColor("#1689ad"),1.5));p.setBrush(Qt::NoBrush);
    for(int y=0;y<n;++y) for(int x=0;x<n;++x) {
        if(x+1<n)p.drawLine(screen(x,y),screen(x+1,y));
        if(y+1<n)p.drawLine(screen(x,y),screen(x,y+1));
    }
    for(int i=0;i<points.size();++i) {
        p.setBrush(i==deformationHandle?QColor("#1689ad"):QColor("#f6fafc"));
        p.drawEllipse(canvasRect().topLeft()+points[i]*scale,5,5);
    }
    p.restore();
}
void CanvasView::updateDeformationPreview() {
    if(!doc||deformationTargets.isEmpty()||deformationLayer!=doc->activeLayer()) return;
    if(qint64(doc->size().width())*doc->size().height()<=4194304)
        transformPreview=doc->previewSelectionDeformation(deformationMode(),deformationTargets);
    update();
}
void CanvasView::applyDeformation() {
    if(deformationTargets.isEmpty() || !doc || dragging) return;
    if(deformationLayer!=doc->activeLayer() || deformationSource!=transformBounds()) {
        cancelGesture();return;
    }
    if(deformationTargets==rebuild::Document::deformationPoints(deformationSource,deformationMode())) {
        cancelGesture();return;
    }
    if(!doc->deformSelection(deformationMode(),deformationTargets)) {
        if(rejected) rejected(tr("Deformação inválida. Ajuste os pontos, sem cruzá-los, ou cancele."));
        return;
    }
    cancelGesture();reload();if(changed) changed();
}
void CanvasView::updateCursor(QPointF pos) {
    if(spacePan||tool==Tool::Pan) {setCursor(Qt::OpenHandCursor);return;}
    if(tool!=Tool::Move) {setCursor(Qt::CrossCursor);return;}
    if(moveMode!=MoveMode::Free) {
        setCursor(hitDeformationPoint(pos)>=0?Qt::SizeAllCursor:Qt::ArrowCursor);return;
    }
    switch(hitTransform(pos)) {
    case Transform::Scale: setCursor(Qt::SizeFDiagCursor);break;
    case Transform::ScaleX: setCursor(Qt::SizeHorCursor);break;
    case Transform::ScaleY: setCursor(Qt::SizeVerCursor);break;
    case Transform::Rotate: setCursor(Qt::CrossCursor);break;
    case Transform::Translate: setCursor(Qt::SizeAllCursor);break;
    default: setCursor(Qt::ArrowCursor);break;
    }
}
void CanvasView::cancelGesture() {
    if(doc)doc->cancelStroke();
    strokeTimer.stop();strokeTiles.clear();strokeSampleCount=0;
    dragging=panning=spacePan=false;lasso.clear();polygonPoints.clear();polygonLayer=-1;transform=Transform::None;
    previewTimer.stop();transformPreview={};
    deformationTargets.clear();deformationLayer=deformationHandle=-1;deformationSource={};
    geometryVertex=gestureObject=geometryHandle=-1;curveDraft.clear();curveLayer=-1;
    delta={};factorX=factorY=1;angle=0;updateCursor(QPointF(-100,-100));update();
}
void CanvasView::addPolygonPoint(QPointF screen) {
    if(!doc || !canvasRect().contains(screen)) return;
    setFocus();hover=screen;hoverValid=true;
    const QPointF point=bounded(screen);
    if(!polygonPoints.isEmpty() && polygonLayer!=doc->activeLayer()) polygonPoints.clear();
    if(polygonPoints.size()>=3 && QLineF(polygonPoints.first(),point).length()*scale<=8) {
        finishPolygon();return;
    }
    if(polygonPoints.isEmpty()) {polygonSettings=selectionSettings;polygonLayer=doc->activeLayer();}
    if(polygonPoints.size()<8192 && (polygonPoints.isEmpty()||QLineF(polygonPoints.last(),point).length()>0.01))
        polygonPoints.append(point);
    update();
}
void CanvasView::finishPolygon() {
    if(!doc || polygonPoints.size()<3) return;
    const auto points=polygonPoints;polygonPoints.clear();
    const bool ok=polygonLayer==doc->activeLayer()&&doc->selectPolygon(points,polygonSettings);
    polygonLayer=-1;reload();
    if(ok) {if(changed) changed();}
    else if(rejected) rejected(tr("Não foi possível fechar a seleção poligonal."));
}
QVector<rebuild::GeometrySettings> CanvasView::gestureGeometry() const {
    QColor c=gestureBrush.color;
    if(gestureTool==Tool::ComicPanel&&panelSplit) {
        if(const auto geometry=doc->geometryObject(layer,gestureObject))
            return rebuild::Document::splitGeometry(*geometry,start,last,panelGutter);
        return {};
    }
    if(gestureTool==Tool::ComicPanel)
        return rebuild::Document::comicPanels(QRectF(start,last),panelRows,panelColumns,panelGutter,
            panelWhiteFill?QColor(Qt::white):QColor(Qt::transparent),c,panelWidth);
    c.setAlphaF(c.alphaF()*gestureBrush.opacity/100.0);
    rebuild::GeometrySettings g;g.shape=drawingShape;g.start=start;g.end=last;g.strokeWidth=gestureBrush.size;
    if(filledShape&&drawingShape!=rebuild::DrawingShape::Line)g.fill=c;
    else g.stroke=c;
    if(filledShape&&drawingShape!=rebuild::DrawingShape::Line)g.stroke=Qt::transparent;
    return {g};
}
rebuild::GeometrySettings CanvasView::draftCurve() const {
    rebuild::GeometrySettings geometry;geometry.shape=rebuild::DrawingShape::Bezier;
    geometry.curveNodes=curveDraft;geometry.curveClosed=curveClosed&&curveDraft.size()>=3;
    geometry.stroke=brush.color;geometry.strokeWidth=curveWidth;
    if(geometry.curveClosed&&curveFilled)geometry.fill=brush.color;
    return geometry;
}
void CanvasView::applyBezier() {
    if(!doc||tool!=Tool::Bezier||curveLayer!=doc->activeLayer()||dragging)return;
    if(curveDraft.size()<(curveClosed?3:2)) {
        if(rejected)rejected(tr("Insira pelo menos dois pontos (três para uma curva fechada)."));return;
    }
    if(!doc->addGeometryObjects(curveLayer,{draftCurve()},"Curvas vetoriais")) {
        if(rejected)rejected(tr("Não foi possível criar a curva."));return;
    }
    cancelGesture();reload();if(changed)changed();
}
void CanvasView::removeBezierNode() {
    if(dragging||curveDraft.isEmpty())return;
    curveDraft.removeLast();if(curveDraft.isEmpty())curveLayer=-1;update();
}
std::optional<rebuild::GeometrySettings> CanvasView::pendingGeometry() const {
    if(!doc||geometryVertex<0)return std::nullopt;
    const auto original=doc->geometryObject(layer,gestureObject);
    if(!original)return std::nullopt;
    if(geometryHandle>=0)return rebuild::Document::moveGeometryTangent(*original,geometryVertex,geometryHandle==1,
        geometryVertexOrigin+last-start,nodeSymmetric);
    return rebuild::Document::moveGeometryVertex(*original,geometryVertex,geometryVertexOrigin+last-start);
}
void CanvasView::begin(QPointF pos,qreal pressure,bool pan) {
    if(!doc || dragging || panning) return;
    if(pan || spacePan || tool==Tool::Pan) {setFocus(); panning=true; lastScreen=pos; setCursor(Qt::ClosedHandCursor); return;}
    if(tool==Tool::Select && selectionShape==SelectionShape::Polygon) {addPolygonPoint(pos);return;}
    if(tool==Tool::Bezier) {
        if(!canvasRect().contains(pos)||curveDraft.size()>=128)return;
        if(!curveDraft.isEmpty()&&curveLayer!=doc->activeLayer())cancelGesture();
        const auto point=bounded(pos);
        if(!curveDraft.isEmpty()&&QLineF(curveDraft.last().anchor,point).length()*scale<3)return;
        setFocus();curveLayer=doc->activeLayer();layer=curveLayer;
        curveDraft.append(rebuild::CurveNode{point,point,point});
        start=last=point;gestureTool=tool;dragging=true;update();return;
    }
    if(tool==Tool::VectorNodes) {
        const int current=doc->activeLayer(),object=doc->selectedTextObject(current);
        const auto geometry=doc->geometryObject(current,object);
        if(geometry) {
            const auto points=rebuild::Document::geometryVertices(*geometry);
            const auto hit=[&](QPointF point){return QLineF(pos,canvasRect().topLeft()+point*scale).length();};
            int vertex=-1,handle=-1;qreal closest=10;QPointF origin;
            if(nodeTangents&&geometry->shape==rebuild::DrawingShape::Bezier) {
                for(int i=0;i<geometry->curveNodes.size();++i) {
                    const auto &node=geometry->curveNodes[i];
                    for(int h=0;h<2;++h) {
                        const auto point=geometry->transform.map(h?node.outgoing:node.incoming);
                        if(QLineF(points[i],point).length()*scale<3)continue;
                        const qreal distance=hit(point);
                        if(distance<closest){vertex=i;handle=h;closest=distance;origin=point;}
                    }
                }
            }
            if(vertex<0)for(int i=0;i<points.size();++i) {
                const qreal distance=hit(points[i]);
                if(distance>=closest)continue;
                vertex=i;closest=distance;origin=points[i];handle=-1;
                if(nodeTangents&&geometry->shape==rebuild::DrawingShape::Bezier) {
                    handle=1;origin=geometry->transform.map(geometry->curveNodes[i].outgoing);
                }
            }
            if(vertex>=0) {
                setFocus();layer=current;gestureObject=object;geometryVertex=vertex;geometryHandle=handle;geometryVertexOrigin=origin;
                start=last=toDocument(pos);gestureTool=tool;dragging=true;update();return;
            }
        }
        const int hit=doc->textObjectAt(current,toDocument(pos));
        if(doc->geometryObject(current,hit)) {
            doc->selectTextObject(current,hit);if(textSelectionChanged)textSelectionChanged();
        } else if(rejected)rejected(tr("Selecione uma forma com vértices e arraste uma alça."));
        return;
    }
    if(tool==Tool::ComicPanel&&panelSplit) {
        const int current=doc->activeLayer();
        const int hit=doc->textObjectAt(current,toDocument(pos));
        if(doc->geometryObject(current,hit)) {
            doc->selectTextObject(current,hit);if(textSelectionChanged)textSelectionChanged();
        }
        gestureObject=doc->selectedTextObject(current);
        if(!doc->geometryObject(current,gestureObject)) {
            if(rejected)rejected(tr("Selecione um quadro vetorial antes de dividir."));return;
        }
    }
    if(tool==Tool::Move && moveMode!=MoveMode::Free) {
        const int handle=hitDeformationPoint(pos);
        if(handle<0) {
            if(rejected) rejected(tr("Selecione pixels e arraste um ponto. Use Livre para editar texto."));
            return;
        }
        if(deformationTargets.isEmpty()) {
            deformationTargets=deformationPoints();deformationSource=transformBounds();
            deformationLayer=doc->activeLayer();
        }
        setFocus();deformationHandle=handle;deformationAnchor=deformationTargets[handle];
        start=toDocument(pos);dragging=true;gestureTool=Tool::Move;
        update();return;
    }
    if(tool==Tool::Move) {
        transform=hitTransform(pos);
        // Prefer transform handles; otherwise a click selects the topmost
        // text object under the pointer, even when another is selected.
        if(doc->isTextLayer(doc->activeLayer()) &&
           (transform==Transform::None || transform==Transform::Translate)) {
            const int hit=doc->textObjectAt(doc->activeLayer(),toDocument(pos));
            if(hit>=0 && hit!=doc->selectedTextObject(doc->activeLayer())) {
                doc->selectTextObject(doc->activeLayer(),hit);
                if(textSelectionChanged)textSelectionChanged();
                transform=Transform::Translate;
            }
        }
        if(transform==Transform::None) {if(rejected) rejected(tr("Escolha uma camada com conteúdo e use a caixa de transformação."));return;}
        frame=transformBounds();delta={};factorX=factorY=1;angle=0;minFactor=0.05;maxFactor=4;
        gestureKeepProportions=keepProportions;
        if(const auto text=doc->textLayer(doc->activeLayer())) {
            minFactor=qMax(0.05,qMax(0.05/text->scaleX,0.05/text->scaleY));
            maxFactor=qMin(4.0,qMin(8/text->scaleX,8/text->scaleY));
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
        if(doc->floodFill(start.toPoint(),brush.color,threshold,sampleMerged,brush.opacity,bucketGap)) { if(changed) changed(); }
        else if(rejected) rejected(tr("Não foi possível preencher a camada."));
        return;
    }
    dragging=true; gestureTool=tool; gestureBrush=brush; gestureBrush.eraser=tool==Tool::Eraser;
    gesturePreset=preset; gestureStabilization=stabilization;
    gestureGradient=gradient;gestureGradient.first=brush.color;
    if(gestureGradient.last.alpha()==0){gestureGradient.last=brush.color;gestureGradient.last.setAlpha(0);}
    strokeSampleCount=0; clock.start();
    gestureShape=selectionShape; lasso.clear();
    gestureSelectionSettings=selectionSettings;
    gestureSelectionTolerance=selectionTolerance;
    gestureWandGap=wandGap;
    gestureSelectionSampleMerged=selectionSampleMerged;
    if(tool==Tool::Select && gestureShape==SelectionShape::Lasso) lasso.append(start);
    if(usesBrush(tool)) {
        if((tool==Tool::Blur||tool==Tool::Smudge||tool==Tool::Special||tool==Tool::Clone)&&preset.isEmpty()){
            cancelGesture();if(rejected)rejected(tr("Pincel nativo indisponível para esta ferramenta."));return;
        }
        if((tool==Tool::Brush||tool==Tool::Clone)&&doc->brushPresetEngine(preset)=="duplicate"&&!doc->cloneSource()) {
            cancelGesture();if(rejected)rejected(tr("Defina a origem do clone (Ctrl+clique ou botão Origem)."));return;
        }
        if(!doc->beginStroke(gesturePreset,gestureBrush,gestureStabilization)){
            cancelGesture();if(rejected)rejected(tr("O pincel não pode ser usado nesta camada."));return;
        }
        addSample(pos,pressure);
    }
    update();
}
void CanvasView::move(QPointF pos,qreal pressure) {
    if(panning) {fit=false; panOffset+=pos-lastScreen; lastScreen=pos; update(); return;}
    if(!dragging) {hover=pos;hoverValid=true;updateCursor(pos);update();return;}
    if(deformationHandle>=0) {
        const auto target=deformationAnchor+toDocument(pos)-start;
        if(deformationTargets[deformationHandle]!=target) {
            deformationTargets[deformationHandle]=target;
            if(!previewTimer.isActive()) previewTimer.start();
        }
        update();return;
    }
    last=(gestureTool==Tool::Move||gestureTool==Tool::VectorNodes||gestureTool==Tool::Bezier)?toDocument(pos):bounded(pos);
    if(gestureTool==Tool::Bezier&&!curveDraft.isEmpty()) {
        auto &node=curveDraft.last();
        node.outgoing=last;node.incoming=2*node.anchor-last;update();return;
    }
    if(gestureTool==Tool::Move) {
        const QPointF initial=start-frame.center(),current=last-frame.center();
        if(transform==Transform::Translate) delta=last-start;
        if(transform==Transform::Scale && gestureKeepProportions) {
            const qreal radius=std::hypot(initial.x(),initial.y());
            if(radius>0.001) factorX=factorY=qBound(minFactor,std::hypot(current.x(),current.y())/radius,maxFactor);
        } else {
            if((transform==Transform::Scale||transform==Transform::ScaleX)&&qAbs(initial.x())>0.001)
                factorX=qBound(0.05,current.x()/initial.x(),4.0);
            if((transform==Transform::Scale||transform==Transform::ScaleY)&&qAbs(initial.y())>0.001)
                factorY=qBound(0.05,current.y()/initial.y(),4.0);
        }
        if(transform==Transform::Rotate && std::hypot(current.x(),current.y())>0.001)
            angle=std::remainder(qRadiansToDegrees(std::atan2(current.y(),current.x())-std::atan2(initial.y(),initial.x())),360.0);
        if(!previewTimer.isActive()) previewTimer.start();
    }
    if((gestureTool==Tool::Gradient||gestureTool==Tool::VectorNodes)&&!previewTimer.isActive())previewTimer.start();
    if(gestureTool==Tool::Select && gestureShape==SelectionShape::Lasso &&
       lasso.size()<8192 && (lasso.isEmpty() || lasso.last()!=last)) lasso.append(last);
    if(usesBrush(gestureTool)) addSample(pos,pressure);
    update();
}
void CanvasView::end(QPointF pos,qreal pressure) {
    if(panning) {move(pos,pressure); panning=false; updateCursor(pos);return;}
    if(!dragging) return;
    if(gestureTool==Tool::Bezier){move(pos,pressure);dragging=false;update();return;}
    if(deformationHandle>=0) {
        move(pos,pressure);dragging=false;deformationHandle=-1;
        previewTimer.stop();updateDeformationPreview();updateCursor(pos);return;
    }
    move(pos,pressure); dragging=false; previewTimer.stop(); transformPreview={};
    strokeTimer.stop();strokeTiles.clear();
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
                ok=doc->selectContiguous(seed,gestureSelectionTolerance,gestureSelectionSampleMerged,gestureSelectionSettings,gestureWandGap);break;
            case SelectionShape::SimilarColor:
                ok=doc->selectSimilarColor(seed,gestureSelectionTolerance,gestureSelectionSampleMerged,gestureSelectionSettings);break;
            case SelectionShape::Rectangle:
                ok=doc->selectRectangle(QRect(start.toPoint(),last.toPoint()).normalized(),gestureSelectionSettings);break;
            case SelectionShape::Polygon: break; // committed separately via clicks
            }
        } else if(gestureTool==Tool::Gradient) {
            ok=doc->paintGradient(start,last,gestureGradient);
        } else if(gestureTool==Tool::Shape) {
            ok=vectorShape?doc->addGeometryObjects(layer,gestureGeometry(),"Formas vetoriais"):
                doc->drawShape(drawingShape,start,last,gestureBrush,filledShape);
        } else if(gestureTool==Tool::ComicPanel) {
            ok=panelSplit?doc->splitGeometryObject(layer,gestureObject,start,last,panelGutter):
                doc->addGeometryObjects(layer,gestureGeometry(),"Quadros");
        } else if(gestureTool==Tool::VectorNodes) {
            if(QLineF(start,last).length()<0.01){update();return;}
            if(const auto geometry=pendingGeometry())ok=doc->setGeometryObject(layer,gestureObject,*geometry);
        } else if(gestureTool==Tool::Move) {
            if(delta.isNull()&&qFuzzyCompare(factorX,1.0)&&qFuzzyCompare(factorY,1.0)&&qFuzzyIsNull(angle)) {update();return;}
            if(doc->isTextLayer(layer)) ok=doc->transformTextLayer(layer,delta,factorX,factorY,angle);
            else ok=doc->transformActivePixels(delta,factorX,factorY,angle);
        } else if(strokeSampleCount>0) {
            ok=doc->finishStroke();
        }
    }
    doc->cancelStroke();strokeSampleCount=0;lasso.clear();reload();
    if(ok) {if(changed) changed();} else if(rejected) rejected(tr("A ferramenta não pode ser usada nesta camada ou seleção."));
}
void CanvasView::armCloneSource() {
    if(!doc||(tool!=Tool::Brush&&tool!=Tool::Clone)||doc->brushPresetEngine(preset)!="duplicate")return;
    cancelGesture();cloneSourceArmed=true;
    if(rejected)rejected(tr("Clique no ponto de origem que deseja copiar."));
}
bool CanvasView::chooseCloneSource(QPointF pos,Qt::KeyboardModifiers modifiers) {
    if(!doc||(tool!=Tool::Brush&&tool!=Tool::Clone)||doc->brushPresetEngine(preset)!="duplicate") {
        cloneSourceArmed=false;return false;
    }
    if(!cloneSourceArmed&&!(modifiers&Qt::ControlModifier))return false;
    if(dragging||!canvasRect().contains(pos))return true;
    if(doc->setCloneSource(bounded(pos),cloneSampleMerged)) {
        cloneSourceArmed=false;update();
        const QString source=doc->cloneSourceMerged()?tr("imagem mesclada"):
            doc->layers()[doc->cloneSourceLayer()].name;
        if(rejected)rejected(tr("Origem definida: %1. Escolha a camada de destino e pinte.").arg(source));
    }
    return true;
}
void CanvasView::mousePressEvent(QMouseEvent *e) {
    // A temporary eyedropper: retain the current brush/profile and do not
    // create a stroke or history entry. The selected reference is shared
    // with the normal eyedropper.
    if(e->button()==Qt::RightButton&&tool==Tool::Brush&&doc&&!dragging&&!panning&&canvasRect().contains(e->position())) {
        if(picked)picked(doc->sampleColor(bounded(e->position()).toPoint(),sampleMerged));
        e->accept();return;
    }
    if(e->button()==Qt::LeftButton&&chooseCloneSource(e->position(),e->modifiers())){e->accept();return;}
    xTilt=yTilt=stylusRotation=tangentialPressure=0;
    if(e->button()==Qt::MiddleButton||e->button()==Qt::LeftButton) {begin(e->position(),1,e->button()==Qt::MiddleButton);e->accept();}
}
void CanvasView::mouseDoubleClickEvent(QMouseEvent *e) {
    if(tool==Tool::Select && selectionShape==SelectionShape::Polygon && e->button()==Qt::LeftButton) {
        if(polygonPoints.size()>=3) finishPolygon();
        else addPolygonPoint(e->position());
        e->accept();return;
    }
    QWidget::mouseDoubleClickEvent(e);
}
void CanvasView::mouseMoveEvent(QMouseEvent *e) {move(e->position(),1);}
void CanvasView::mouseReleaseEvent(QMouseEvent *e) {
    if(e->button()==Qt::LeftButton||e->button()==Qt::MiddleButton) end(e->position(),1);
}
void CanvasView::tabletEvent(QTabletEvent *e) {
    xTilt=qBound(-60.0,e->xTilt(),60.0);yTilt=qBound(-60.0,e->yTilt(),60.0);
    stylusRotation=qBound(-360.0,e->rotation(),360.0);
    tangentialPressure=qBound(-1.0,e->tangentialPressure(),1.0);
    switch(e->type()) {
    case QEvent::TabletPress: if(!chooseCloneSource(e->position(),e->modifiers()))begin(e->position(),e->pressure());break;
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
    if(e->key()==Qt::Key_Escape) {cloneSourceArmed=false;cancelGesture();if(tool==Tool::Text&&textPlacementCancelled)textPlacementCancelled();e->accept();return;}
    if(tool==Tool::Bezier) {
        if(e->key()==Qt::Key_Return||e->key()==Qt::Key_Enter){applyBezier();e->accept();return;}
        if(e->key()==Qt::Key_Backspace){removeBezierNode();e->accept();return;}
    }
    if((e->key()==Qt::Key_Return||e->key()==Qt::Key_Enter) && !deformationTargets.isEmpty()) {
        applyDeformation();e->accept();return;
    }
    if((e->key()==Qt::Key_Return||e->key()==Qt::Key_Enter) && !polygonPoints.isEmpty()) {
        finishPolygon();e->accept();return;
    }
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
    hoverValid=false;
    if(!deformationTargets.isEmpty()) {
        // Clicking Apply/Cancel transfers focus but should not discard the
        // pending control points. Other document changes call reload().
        dragging=panning=spacePan=false;deformationHandle=-1;
        previewTimer.stop();updateDeformationPreview();
    } else if(tool==Tool::Bezier&&!curveDraft.isEmpty()){
        dragging=panning=spacePan=false;update();
    } else cancelGesture();
    QWidget::focusOutEvent(e);
}
void CanvasView::leaveEvent(QEvent *e) {hoverValid=false;update();QWidget::leaveEvent(e);}
