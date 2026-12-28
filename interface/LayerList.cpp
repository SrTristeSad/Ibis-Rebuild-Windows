// SPDX-License-Identifier: GPL-3.0-only
#include "LayerList.h"
#include <QApplication>
#include <QFocusEvent>
#include <QFontMetrics>
#include <QStyle>
#include <QVariant>
#include <QIcon>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScrollBar>
#include <QStyledItemDelegate>
#include <QStyleOptionViewItem>

namespace {
class LayerDelegate final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem &,const QModelIndex &) const override {return QSize(160,60);}
    void paint(QPainter *p,const QStyleOptionViewItem &option,const QModelIndex &index) const override {
        p->save();p->setRenderHint(QPainter::Antialiasing);
        const QRect r=option.rect;
        const bool selected=option.state&QStyle::State_Selected;
        const bool visible=index.data(LayerList::VisibleRole).toBool();
        p->fillRect(r,selected?QColor("#d0e5f2"):(index.row()%2?QColor("#e7eef2"):QColor("#f0f4f6")));
        if(selected)p->fillRect(QRect(r.left(),r.top(),3,r.height()),QColor("#407a9e"));
        p->setPen(QColor("#c5d4df"));p->drawLine(r.bottomLeft(),r.bottomRight());
        if(option.state&QStyle::State_HasFocus){
            p->setPen(QPen(QColor("#4b7f9b"),1,Qt::DotLine));p->drawRect(r.adjusted(2,2,-2,-2));
        }
        const auto eye=LayerList::visibilityRect(r);
        const QPointF center=eye.center();
        p->setPen(QPen(visible?QColor("#3c596b"):QColor("#8b9eac"),1.6,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));p->setBrush(Qt::NoBrush);
        QPainterPath shape;shape.moveTo(center.x()-8,center.y());
        shape.quadTo(center.x(),center.y()-10,center.x()+8,center.y());
        shape.quadTo(center.x(),center.y()+10,center.x()-8,center.y());
        p->drawPath(shape);
        p->drawEllipse(center,2.4,2.4);
        if(!visible)p->drawLine(center+QPointF(-9,8),center+QPointF(9,-8));
        const QRect thumb(r.left()+30,r.center().y()-22,44,44);
        const auto icon=qvariant_cast<QIcon>(index.data(Qt::DecorationRole));
        if(!icon.isNull())icon.paint(p,thumb);
        p->setPen(QColor(selected?"#4d86a7":"#9aadb9"));p->drawRect(thumb.adjusted(0,0,-1,-1));
        const QRect grip=LayerList::gripRect(r);
        p->setPen(QPen(QColor("#728e9f"),1.5,Qt::SolidLine,Qt::RoundCap));
        for(int dy:{-5,0,5})p->drawLine(grip.center()+QPoint(-5,dy),grip.center()+QPoint(5,dy));
        const int left=r.left()+81,right=grip.left()-3,width=qMax(0,right-left);
        QFont main=option.font;main.setBold(selected);
        QFont secondary=option.font;secondary.setPointSizeF(qMax(8.0,option.font.pointSizeF()-1));
        auto line=[&](const QString &text,int y,const QColor &color,const QFont &font){
            p->setFont(font);p->setPen(color);
            const QFontMetrics metrics(font);
            p->drawText(QRect(left,r.top()+y,width,17),Qt::AlignLeft|Qt::AlignVCenter,metrics.elidedText(text,Qt::ElideRight,width));
        };
        line(index.data(LayerList::NameRole).toString(),4,visible?QColor("#243847"):QColor("#788e9c"),main);
        line(index.data(LayerList::SummaryRole).toString(),23,QColor("#415d6f"),secondary);
        line(index.data(LayerList::FlagsRole).toString(),41,QColor("#516d7e"),secondary);
        p->restore();
    }
};
}
LayerList::LayerList(QWidget *parent):QListWidget(parent) {
    setItemDelegate(new LayerDelegate(this));
    setUniformItemSizes(true);setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setMouseTracking(true);
    edgeScroll.setInterval(60);
    connect(&edgeScroll,&QTimer::timeout,this,[this]{
        if(!dragging||!viewport()->rect().contains(dragPoint))return;
        const int delta=dragPoint.y()<22?-10:dragPoint.y()>viewport()->height()-22?10:0;
        if(delta){verticalScrollBar()->setValue(verticalScrollBar()->value()+delta);updateTarget();}
    });
}
QRect LayerList::visibilityRect(const QRect &row) {return QRect(row.left(),row.top(),28,row.height());}
QRect LayerList::gripRect(const QRect &row) {return QRect(row.right()-23,row.top(),24,row.height());}
void LayerList::mousePressEvent(QMouseEvent *event) {
    cancelDrag();
    if(event->button()==Qt::LeftButton){
        const auto point=event->position().toPoint();auto *hit=itemAt(point);
        if(hit){
            const QRect r=visualItemRect(hit);
            if(visibilityRect(r).contains(point)){
                eyeRow=row(hit);setFocus(Qt::MouseFocusReason);event->accept();return;
            }
            if(gripRect(r).contains(point)){
                sourceRow=row(hit);targetRow=sourceRow;pressPoint=point;dragPoint=point;
                setFocus(Qt::MouseFocusReason);event->accept();return;
            }
        }
    }
    QListWidget::mousePressEvent(event);
}
void LayerList::mouseDoubleClickEvent(QMouseEvent *event) {
    if(event->button()==Qt::LeftButton){
        const auto point=event->position().toPoint();const auto *hit=itemAt(point);
        if(hit){const auto r=visualItemRect(hit);if(visibilityRect(r).contains(point)||gripRect(r).contains(point)){cancelDrag();event->accept();return;}}
    }
    QListWidget::mouseDoubleClickEvent(event);
}
void LayerList::mouseMoveEvent(QMouseEvent *event) {
    if(sourceRow>=0){
        dragPoint=event->position().toPoint();
        if(!dragging&&(dragPoint-pressPoint).manhattanLength()>=QApplication::startDragDistance()){
            dragging=true;viewport()->setCursor(Qt::ClosedHandCursor);edgeScroll.start();
        }
        if(dragging)updateTarget();
        event->accept();return;
    }
    if(eyeRow>=0){event->accept();return;}
    const auto point=event->position().toPoint();const auto *hit=itemAt(point);
    if(hit&&gripRect(visualItemRect(hit)).contains(point))viewport()->setCursor(Qt::OpenHandCursor);
    else if(hit&&visibilityRect(visualItemRect(hit)).contains(point))viewport()->setCursor(Qt::PointingHandCursor);
    else viewport()->unsetCursor();
    QListWidget::mouseMoveEvent(event);
}
void LayerList::updateTarget() {
    targetRow=-1;
    if(viewport()->rect().contains(dragPoint)){
        auto *hit=itemAt(QPoint(viewport()->width()/2,dragPoint.y()));
        if(hit)targetRow=row(hit);
        else if(count()>0&&dragPoint.y()>visualItemRect(item(count()-1)).bottom())targetRow=count()-1;
    }
    viewport()->update();
}
void LayerList::mouseReleaseEvent(QMouseEvent *event) {
    if(event->button()==Qt::LeftButton&&eyeRow>=0){
        const int from=eyeRow;const auto *hit=itemAt(event->position().toPoint());
        const bool apply=hit&&row(hit)==from&&visibilityRect(visualItemRect(hit)).contains(event->position().toPoint());
        cancelDrag();event->accept();if(apply&&toggleVisibility)toggleVisibility(from);return;
    }
    if(event->button()==Qt::LeftButton&&sourceRow>=0){
        dragPoint=event->position().toPoint();if(dragging)updateTarget();
        const int from=sourceRow,to=targetRow;const bool apply=dragging&&to>=0&&to!=from;
        cancelDrag();event->accept();if(apply&&moveRow)moveRow(from,to);return;
    }
    QListWidget::mouseReleaseEvent(event);
}
void LayerList::cancelDrag() {
    if(eyeRow<0&&sourceRow<0&&!dragging)return;
    edgeScroll.stop();eyeRow=sourceRow=targetRow=-1;dragging=false;
    viewport()->unsetCursor();viewport()->update();
}
void LayerList::focusOutEvent(QFocusEvent *event) {cancelDrag();QListWidget::focusOutEvent(event);}
void LayerList::keyPressEvent(QKeyEvent *event) {
    if(event->key()==Qt::Key_Escape&&(sourceRow>=0||eyeRow>=0)){cancelDrag();event->accept();return;}
    QListWidget::keyPressEvent(event);
}
void LayerList::paintEvent(QPaintEvent *event) {
    QListWidget::paintEvent(event);
    if(!dragging||targetRow<0||targetRow>=count()||targetRow==sourceRow)return;
    QPainter p(viewport());p.setPen(QPen(QColor("#377ba8"),3));
    const auto r=visualItemRect(item(targetRow));const int y=targetRow<sourceRow?r.top()+1:r.bottom()-1;
    p.drawLine(r.left()+3,y,r.right()-3,y);
}
