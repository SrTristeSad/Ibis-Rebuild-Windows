// SPDX-License-Identifier: GPL-3.0-only
#include "EditorWindow.h"
#include "CanvasView.h"
#include "EditorDialogs.h"
#include "GalleryPage.h"
#include "LayerList.h"
#include <QStackedWidget>
#include <QApplication>
#include <QEventLoop>
#include <exception>
#include <functional>
#include <QAction>
#include <QButtonGroup>
#include <QCheckBox>
#include <QCloseEvent>
#include <QClipboard>
#include <QMimeData>
#include <QFrame>
#include <QTextEdit>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextCharFormat>
#include <QTextDocument>
#include <QFont>
#include <QShortcut>
#include <QPointer>
#include <QColorDialog>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QListWidget>
#include <QMenuBar>
#include <QMessageBox>
#include <QProgressDialog>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QResizeEvent>
#include <QSettings>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QStatusBar>
#include <QTabWidget>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QPixmap>
#include <QPainter>
#include <QPainterPath>
#include <QMouseEvent>
#include <QLineF>
#include <cmath>
#include <algorithm>
#include <QPolygonF>
#include <QIcon>
#include <QKeySequence>

namespace {
using Tool=CanvasView::Tool;

// Explicit overrides use private QTextCharFormat properties; ordinary font
// changes are the object's base style, not a new override on every glyph.
constexpr int SpanWeight=QTextFormat::UserProperty+1;
constexpr int SpanItalic=QTextFormat::UserProperty+2;
constexpr int SpanColor=QTextFormat::UserProperty+3;
QTextCharFormat spanFormat(const rebuild::TextSpan &span){
    QTextCharFormat f;
    if(span.weight){f.setProperty(SpanWeight,span.weight);f.setFontWeight(span.weight);}
    if(span.italic>=0){f.setProperty(SpanItalic,span.italic);f.setFontItalic(span.italic!=0);}
    if(span.color.isValid()){f.setProperty(SpanColor,span.color);f.setForeground(span.color);}
    return f;
}
QVector<rebuild::TextSpan> textSpans(const QTextDocument *doc){
    QVector<rebuild::TextSpan> result;
    for(auto block=doc->begin();block.isValid();block=block.next())
        for(auto it=block.begin();!it.atEnd();++it){
            const auto fragment=it.fragment();if(!fragment.isValid())continue;
            const auto f=fragment.charFormat();
            rebuild::TextSpan span;
            span.start=fragment.position();span.length=fragment.length();
            if(f.hasProperty(SpanWeight))span.weight=f.intProperty(SpanWeight);
            if(f.hasProperty(SpanItalic))span.italic=f.intProperty(SpanItalic);
            if(f.hasProperty(SpanColor))span.color=f.property(SpanColor).value<QColor>();
            if(span.weight==0&&span.italic==-1&&!span.color.isValid())continue;
            if(!result.isEmpty()){
                auto &last=result.last();
                if(last.start+last.length==span.start&&last.weight==span.weight&&
                   last.italic==span.italic&&last.color==span.color){last.length+=span.length;continue;}
            }
            result.append(span);
        }
    return result;
}

// Floating chrome is positioned independently of the document viewport.
// Reserve fixed gutters for controls; switching tools, scrolling properties
// or opening the inspector must never recenter a fitted drawing.
class WorkspaceSurface final : public QWidget {
public:
    explicit WorkspaceSurface(QWidget *parent=nullptr):QWidget(parent) {
        setObjectName("canvasWorkspace");
        setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
    }
    void setChrome(QWidget *view,QWidget *tools,QWidget *properties,QWidget *actions) {
        canvas=view;rail=tools;options=properties;commands=actions;
        for(auto *widget:{canvas,rail,options,commands}){
            if(widget->parentWidget()!=this)widget->setParent(this);
            widget->show();
        }
        rail->raise();options->raise();commands->raise();
        positionChrome();
    }
    void setInspector(QWidget *panel) { inspector=panel;positionInspector(); }
    void setFocused(bool enabled){focused=enabled;positionChrome();}
    std::function<void()> resized;
    void positionChrome() {
        if(!canvas||!rail||!options||!commands)return;
        constexpr int edge=8,railWidth=68,left=84,bottom=120,gap=6;
        // Fitted paper stays clear of the controls. Zoom and pan may use
        // the entire surface behind them, including the left and bottom edges.
        canvas->setGeometry(rect());
        canvas->setContentsMargins(focused?edge:left,edge,edge,focused?edge:bottom);
        if(!focused){
            rail->setGeometry(edge,edge,railWidth,qMax(0,height()-2*edge));
            const int available=qMax(0,width()-left-edge);
            const int commandsWidth=qMin(960,available);
            const int commandsTop=height()-edge-commands->height();
            commands->setGeometry(left+(available-commandsWidth)/2,commandsTop,commandsWidth,commands->height());
            const int optionsWidth=qMin(1050,available);
            options->setGeometry(left+(available-optionsWidth)/2,commandsTop-gap-options->height(),optionsWidth,options->height());
        }
        positionInspector();
    }
    void positionInspector() {
        if(!inspector||!canvas)return;
        const QRect content=canvas->contentsRect();
        const int w=qMin(content.width(),qBound(258,content.width()/3,350));
        inspector->setGeometry(content.right()-w+1,content.top(),w,content.height());
    }
protected:
    void resizeEvent(QResizeEvent *event) override {
        QWidget::resizeEvent(event);positionChrome();if(resized)resized();
    }
private:
    QWidget *canvas=nullptr,*rail=nullptr,*options=nullptr,*commands=nullptr,*inspector=nullptr;
    bool focused=false;
};

// Context controls can grow wider than a small window without imposing
// that minimum width on the main window. Recalculate only the strip height
// when its visible contents or available width change.
class ContextStrip final : public QScrollArea {
public:
    explicit ContextStrip(QWidget *contents,QWidget *parent=nullptr):QScrollArea(parent) {
        setObjectName("toolOptionsStrip");
        setFrameShape(QFrame::NoFrame);setWidgetResizable(true);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        setWidget(contents);contents->installEventFilter(this);
        recalculate();
    }
    std::function<void()> extentChanged;
    void setHeightLimit(int limit){
        heightLimit=limit;setVerticalScrollBarPolicy(limit>0?Qt::ScrollBarAsNeeded:Qt::ScrollBarAlwaysOff);recalculate();
    }
    void recalculate() {
        if(!widget())return;
        if(widget()->layout())widget()->layout()->activate();
        const int contentHeight=qMax(0,widget()->sizeHint().height());
        const bool overflow=widget()->minimumSizeHint().width()>width();
        const int bar=overflow?horizontalScrollBar()->sizeHint().height():0;
        const int natural=qMax(36,contentHeight+bar+2);
        const int target=heightLimit>0?qMin(heightLimit,natural):natural;
        if(minimumHeight()!=target||maximumHeight()!=target){
            setFixedHeight(target);if(extentChanged)extentChanged();
        }
    }
protected:
    bool eventFilter(QObject *watched,QEvent *event) override {
        if(watched==widget()&&event->type()==QEvent::LayoutRequest)
            QTimer::singleShot(0,this,[this]{recalculate();});
        return QScrollArea::eventFilter(watched,event);
    }
    void resizeEvent(QResizeEvent *event) override {
        QScrollArea::resizeEvent(event);
        if(event->oldSize().width()!=event->size().width())
            QTimer::singleShot(0,this,[this]{recalculate();});
    }
private:
    int heightLimit=0;
};
// The widget draws the actual native cubic transfer, not a different
// approximation of the pressure curve. Endpoints stay at x=0 and x=1.
class PressureCurveEditor final : public QWidget {
public:
    explicit PressureCurveEditor(const QVector<QPointF> &initial,QWidget *parent=nullptr)
        :QWidget(parent) {setMinimumHeight(145);setMinimumWidth(170);setCurve(initial);}
    std::function<void(const QVector<QPointF>&)> changed;
    void setCurve(const QVector<QPointF> &curve) {
        points=curve.isEmpty()?QVector<QPointF>{{0,0},{1,1}}:curve;selected=-1;update();
    }
protected:
    QRectF plot() const {return QRectF(rect()).adjusted(34,10,-14,-26);}
    QPointF screen(const QPointF &p) const {
        const auto r=plot();return {r.left()+p.x()*r.width(),r.bottom()-p.y()*r.height()};
    }
    QPointF normalized(const QPointF &p) const {
        const auto r=plot();return {qBound(0.,(p.x()-r.left())/r.width(),1.),qBound(0.,(r.bottom()-p.y())/r.height(),1.)};
    }
    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);painter.setRenderHint(QPainter::Antialiasing);
        const auto r=plot();painter.fillRect(r,palette().base());
        painter.setPen(QPen(palette().mid().color(),1));
        for(int i=0;i<=4;++i){
            const qreal t=i/4.;painter.drawLine(screen({t,0}),screen({t,1}));painter.drawLine(screen({0,t}),screen({1,t}));
        }
        painter.setPen(palette().text().color());
        painter.drawText(QRectF(0,r.top()-3,30,17),Qt::AlignRight,"100%");
        painter.drawText(QRectF(0,r.bottom()-14,30,17),Qt::AlignRight,"0%");
        painter.drawText(QRectF(r.left(),r.bottom()+3,r.width(),20),Qt::AlignCenter,"Pressão  →");
        const auto samples=rebuild::Document::pressureCurveSamples(points);
        if(samples.size()>1){
            QPainterPath path;path.moveTo(screen({0,samples[0]}));
            for(int i=1;i<samples.size();++i)path.lineTo(screen({qreal(i)/(samples.size()-1),samples[i]}));
            painter.setPen(QPen(palette().highlight().color(),2.5));painter.drawPath(path);
        }
        for(int i=0;i<points.size();++i){
            painter.setPen(QPen(palette().highlight().color(),2));
            painter.setBrush(i==selected?palette().highlight():palette().base());painter.drawEllipse(screen(points[i]),4.8,4.8);
        }
    }
    void mousePressEvent(QMouseEvent *event) override {
        if(!plot().adjusted(-7,-7,7,7).contains(event->position()))return;
        int hit=-1;
        for(int i=0;i<points.size();++i)if(QLineF(screen(points[i]),event->position()).length()<=9){hit=i;break;}
        if(event->button()==Qt::RightButton){
            if(hit>0&&hit<points.size()-1){points.removeAt(hit);selected=-1;notify();}
            return;
        }
        if(event->button()!=Qt::LeftButton)return;
        selected=hit;
        if(selected<0&&points.size()<16){
            const auto p=normalized(event->position());
            for(int i=1;i<points.size();++i)
                if(p.x()>=points[i-1].x()+0.01&&p.x()<=points[i].x()-0.01){points.insert(i,p);selected=i;notify();break;}
        }
        movePoint(event->position());
    }
    void mouseMoveEvent(QMouseEvent *event) override {
        if(event->buttons().testFlag(Qt::LeftButton))movePoint(event->position());
    }
    void mouseReleaseEvent(QMouseEvent *) override {selected=-1;update();}
private:
    QVector<QPointF> points;int selected=-1;
    void notify(){update();if(changed)changed(points);}
    void movePoint(const QPointF &position){
        if(selected<0)return;
        auto p=normalized(position);
        if(selected==0)p.setX(0);
        else if(selected==points.size()-1)p.setX(1);
        else p.setX(qBound(points[selected-1].x()+0.01,p.x(),points[selected+1].x()-0.01));
        if(points[selected]!=p){points[selected]=p;notify();}
        else update();
    }
};
QPushButton *button(const QString &text,const QString &name={}) {
    auto *b=new QPushButton(text);if(!name.isEmpty())b->setObjectName(name);return b;
}
QIcon swatch(const QColor &color) {QPixmap p(22,22);p.fill(color);return QIcon(p);}
QIcon layerIcon(const QImage &image) {
    QPixmap pix(44,44);pix.fill(QColor("#f5f5f5"));
    QPainter p(&pix);
    for(int y=0;y<44;y+=6)for(int x=0;x<44;x+=6)
        if((x/6+y/6)%2)p.fillRect(x,y,6,6,QColor("#cdd2d7"));
    if(!image.isNull()) {
        const QImage thumbnail=image.scaled(44,44,Qt::KeepAspectRatio,Qt::SmoothTransformation);
        p.drawImage(QPoint((44-thumbnail.width())/2,(44-thumbnail.height())/2),thumbnail);
    }
    p.end();return QIcon(pix);
}
QString blendLabel(const QString &mode){
    static const QMap<QString,QString> names{{"normal","Normal"},{"multiply","Multiplicar"},{"screen","Tela"},{"overlay","Sobrepor"},
            {"darken","Escurecer"},{"lighten","Clarear"},{"dodge","Clareamento de cor"},{"burn","Queima de cor"},
            {"linear_burn","Queima linear"},{"linear_dodge","Adicionar (luz linear)"},{"subtract","Subtrair"},{"divide","Dividir"},
            {"diff","Diferença"},{"exclusion","Exclusão"},{"hard_light","Luz forte"},{"soft_light","Luz suave"},
            {"vivid_light","Luz vívida"},{"linear light","Luz linear"},{"pin_light","Luz pontual"},
            {"hue","Matiz"},{"saturation","Saturação"},{"color","Cor"},{"luminize","Luminosidade"}};
    return names.value(mode,mode);
}
// Original monochrome tool glyphs; the same actions retain text labels.
QIcon toolIcon(Tool tool) {
    QPixmap pix(48,48);pix.fill(Qt::transparent);
    QPainter p(&pix);p.setRenderHint(QPainter::Antialiasing);p.scale(2,2);
    QPen pen(QColor("#edf6fa"),1.7,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin);
    p.setPen(pen);p.setBrush(Qt::NoBrush);
    switch(tool) {
    case Tool::Brush:
        p.drawLine(7,15,19,3);p.drawLine(10,18,22,6);p.drawLine(19,3,22,6);p.drawLine(7,15,10,18);
        p.drawEllipse(QRectF(2,15,7,7));break;
    case Tool::Eraser:
        p.drawPolygon(QPolygonF({{3,15},{13,4},{21,12},{11,22}}));p.drawLine(7,11,15,19);p.drawLine(11,22,22,22);break;
    case Tool::Bucket:
        p.drawPolygon(QPolygonF({{3,11},{12,3},{20,11},{11,20}}));p.drawLine(3,11,20,11);p.drawLine(8,3,14,9);p.drawEllipse(QRectF(19,15,3,6));break;
    case Tool::Picker:
        p.drawLine(4,20,17,7);p.drawLine(6,22,19,9);p.drawLine(13,6,20,13);p.drawRoundedRect(QRectF(16,2,5,7),2,2);break;
    case Tool::Select:
        pen.setStyle(Qt::DashLine);p.setPen(pen);p.drawRoundedRect(QRectF(3,3,18,18),2,2);break;
    case Tool::Move:
        p.drawLine(12,2,12,22);p.drawLine(2,12,22,12);
        p.drawPolyline(QPolygonF({{8,6},{12,2},{16,6}}));p.drawPolyline(QPolygonF({{8,18},{12,22},{16,18}}));
        p.drawPolyline(QPolygonF({{6,8},{2,12},{6,16}}));p.drawPolyline(QPolygonF({{18,8},{22,12},{18,16}}));break;
    case Tool::Text:
        p.drawLine(4,4,20,4);p.drawLine(12,4,12,21);p.drawLine(8,21,16,21);break;
    case Tool::Smudge:
        p.drawLine(4,19,17,6);p.drawEllipse(QRectF(13,2,8,8));p.drawArc(QRectF(2,10,14,12),180*16,180*16);break;
    case Tool::Blur:
        p.drawEllipse(QRectF(4,4,16,16));p.drawEllipse(QRectF(8,8,8,8));p.drawPoint(12,12);break;
    case Tool::Gradient: {
        QLinearGradient g(3,0,21,0);g.setColorAt(0,QColor("#edf6fa"));g.setColorAt(1,QColor(237,246,250,0));
        p.fillRect(QRectF(3,4,18,16),g);p.drawRect(QRectF(3,4,18,16));break;
    }
    case Tool::Clone:
        p.drawRoundedRect(QRectF(3,3,13,13),2,2);p.drawRoundedRect(QRectF(9,9,12,12),2,2);break;
    case Tool::Special:
        p.drawEllipse(QRectF(4,4,16,16));p.drawLine(3,13,21,11);p.drawLine(13,3,11,21);break;
    case Tool::Bezier: {
        QPainterPath path;path.moveTo(3,18);path.cubicTo(6,1,17,23,21,5);p.drawPath(path);
        p.drawRect(QRectF(1.5,16.5,3,3));p.drawRect(QRectF(19.5,3.5,3,3));break;
    }
    case Tool::VectorNodes:
        p.drawLine(4,18,12,4);p.drawLine(12,4,21,18);p.drawLine(4,18,21,18);
        p.drawRect(QRectF(2,16,4,4));p.drawRect(QRectF(10,2,4,4));p.drawRect(QRectF(19,16,4,4));break;
    case Tool::ComicPanel:
        p.drawRect(QRectF(3,3,18,18));p.drawLine(3,12,21,12);p.drawLine(13,3,13,12);break;
    case Tool::Shape:
        p.drawRect(QRectF(3,4,13,13));p.drawEllipse(QRectF(11,11,11,11));break;
    case Tool::Pan:
        p.drawRoundedRect(QRectF(7,7,13,15),4,4);p.drawLine(7,14,3,10);p.drawLine(10,7,10,3);p.drawLine(14,7,14,2);p.drawLine(18,8,18,4);break;
    }
    p.end();pix.setDevicePixelRatio(2);return QIcon(pix);
}
QSpinBox *spin(int lo,int hi,int value,const QString &suffix={}) {
    auto *s=new QSpinBox;s->setRange(lo,hi);s->setValue(value);s->setSuffix(suffix);return s;
}
}
struct EditorWindow::Ui {
    std::unique_ptr<rebuild::Document> document=std::make_unique<rebuild::Document>(1024,768);
    QString path;bool dirty=false;
    CanvasView *canvas=nullptr;
    QStackedWidget *pages=nullptr;
    QWidget *workspacePage=nullptr;
    editor::GalleryPage *gallery=nullptr;
    Tool tool=Tool::Brush;
    QButtonGroup *tools=nullptr;
    LayerList *layers=nullptr;
    QListWidget *history=nullptr;
    QCheckBox *visible=nullptr,*alpha=nullptr,*clip=nullptr,*cloneMerged=nullptr;
    QSpinBox *layerOpacity=nullptr;
    QSlider *layerOpacitySlider=nullptr;
    QAction *raiseAction=nullptr,*lowerAction=nullptr,*clearAction=nullptr,*rasterizeAction=nullptr;
    QPushButton *clearLayer=nullptr;
    QComboBox *blend=nullptr,*colors=nullptr;
    QPushButton *color=nullptr,*preset=nullptr,*cloneOrigin=nullptr,*textEdit=nullptr,*remove=nullptr,*raise=nullptr,*lower=nullptr,*layerToggle=nullptr;
    QWidget *brushOptions=nullptr,*bucketOptions=nullptr,*selectionOptions=nullptr,*textOptions=nullptr,*shapeOptions=nullptr,*gradientOptions=nullptr,*panelOptions=nullptr,*nodeOptions=nullptr,*curveOptions=nullptr;
    QLabel *zoomLabel=nullptr,*info=nullptr,*activeTool=nullptr,*documentTitle=nullptr;
    QWidget *textEditor=nullptr;
    QComboBox *textObjects=nullptr,*textContextObjects=nullptr;
    QPushButton *newText=nullptr,*contextEditText=nullptr,*contextMoveText=nullptr,*contextDuplicateText=nullptr,*contextDeleteText=nullptr;
    QPushButton *contextOrderText=nullptr;
    QAction *objectForward=nullptr,*objectBackward=nullptr,*objectFront=nullptr,*objectBack=nullptr;
    QPointF textAnchor;
    bool placingText=false;
    QPushButton *deleteText=nullptr,*selectInterior=nullptr;
    QAction *undo=nullptr,*redo=nullptr;
    QStringList recentColors,favoriteColors;
    bool presetsLoaded=false;
    struct BrushProfile {
        QString id,name=QStringLiteral("Pincel básico");
        int size=12,opacity=100,stabilization=0;
    };
    BrushProfile pen,eraser,smudge,blur,special,clone;
    BrushProfile &profile() {
        if(tool==Tool::Eraser)return eraser;
        if(tool==Tool::Smudge)return smudge;
        if(tool==Tool::Blur)return blur;
        if(tool==Tool::Special)return special;
        if(tool==Tool::Clone)return clone;
        return pen;
    }
    QSpinBox *brushSize=nullptr,*brushOpacity=nullptr,*brushStabilization=nullptr;
    QSlider *sizeSlider=nullptr,*opacitySlider=nullptr;
};
EditorWindow::EditorWindow(bool startInGallery):ui(std::make_unique<Ui>()) {
    resize(1280,850);setMinimumSize(800,540);
    // Provisional drawing workspace: floating controls and a fixed viewport.
    // Native Qt controls remain connected to the existing actions.
    setStyleSheet(R"(
QMainWindow { background:#273642; }
QWidget#workspace, QWidget#canvasWorkspace { background:#bfbfc1; }
QWidget#contextBar, QWidget#actionBar { background:#30313c; color:#e8eef3; }
QLabel { color:#e8eef3; } QMenuBar { background:#273642; color:#e8eef3; }
QMenuBar::item:selected { background:#405769; } QMenu { background:#f3f6f8; color:#172b38; }
QPushButton, QToolButton { background:#344857; color:#f1f5f7; border:1px solid #4a6070; border-radius:5px; padding:6px 8px; }
QPushButton:hover, QToolButton:hover { background:#435e70; }
QWidget#toolRail, QWidget#toolPalette { background:#30313c; border:0; }
QScrollArea#toolRailScroll { background:#30313c; border:1px solid #536c7b; border-radius:9px; }
QScrollArea#toolRailScroll QScrollBar:vertical { width:6px; background:#30313c; margin:1px; }
QScrollArea#toolRailScroll QScrollBar::handle:vertical { background:#7799ad; border-radius:2px; min-height:22px; }
QScrollArea#toolRailScroll QScrollBar::add-line:vertical,QScrollArea#toolRailScroll QScrollBar::sub-line:vertical { height:0; }
QWidget#toolPalette QToolButton, QWidget#toolPalette QPushButton {
    background:transparent; border:1px solid transparent; border-radius:7px;
    padding:0px; font-size:10px; color:#dce9ee;
}
QWidget#toolPalette QToolButton:hover, QWidget#toolPalette QPushButton:hover { background:#405463; }
QWidget#toolPalette QToolButton:checked, QWidget#toolPalette QPushButton:checked {
    background:#67539b; border:1px solid #c8baff; color:white;
}
QWidget#toolPalette QFrame[toolSeparator="true"] { background:#4c6272; border:0; }
QWidget#sidePanel { background:#f4f7f8; border:1px solid #8298a6; border-radius:12px; }
QWidget#layerPage, QWidget#historyPage { background:#f4f7f8; color:#263845; }
QWidget#sidePanel QLabel, QWidget#sidePanel QCheckBox { color:#263845; }
QWidget#sidePanel QPushButton { background:#e7eff3;color:#263845;border:1px solid #afc1ca;padding:6px 8px; }
QWidget#sidePanel QPushButton:hover { background:#d3e5ef; }
QWidget#sidePanel QPushButton:disabled { background:#e8edf0;color:#98a5ad;border-color:#d6dfe4; }
QWidget#sidePanel QTabBar::tab { background:#e1e9ee;color:#273e4b;padding:8px 16px; }
QWidget#sidePanel QTabBar::tab:selected { background:#385f7a;color:white; }
QWidget#sidePanel QTabWidget::pane { background:#f4f7f8;border:0; }
QWidget#sidePanel QSpinBox, QWidget#sidePanel QComboBox { background:white;color:#263845;border:1px solid #afc1ca;border-radius:5px;padding:4px; }
QWidget#sidePanel QListWidget#historyList { background:white;color:#263845;border:1px solid #b8c9d3; }
QWidget#toolOptions { background:#393a45; color:white; }
QWidget#toolOptions QLabel, QWidget#toolOptions QCheckBox { color:#ffffff; }
QWidget#toolOptions QPushButton { background:#f6f8f9; color:#263845; border:1px solid #b1c2cd; padding:4px 7px; }
QWidget#toolOptions QPushButton:hover { background:#dbe8f0; }
QWidget#toolOptions QPushButton:checked { background:#c9e0ee; border-color:#5d91b2; }
QWidget#toolOptions QPushButton:disabled { color:#95a4ad; background:#e0e7eb; border-color:#ccd5db; }
QWidget#toolOptions QSpinBox, QWidget#toolOptions QDoubleSpinBox, QWidget#toolOptions QComboBox { background:#fafcfd; color:#263845; border:1px solid #b1c2cd; border-radius:4px; padding:3px; }
QScrollArea#commandStrip { background:#30313c;border:0; }
QScrollArea#actionStrip { background:#30313c;border:1px solid #66818f;border-radius:11px; }
QScrollArea#layerPageScroll { background:#f4f7f8;border:0; }
QWidget#toolOptions QPushButton[stepControl="true"] {background:#22232a;color:white;border:1px solid #aaaabd;border-radius:12px;padding:0;font-size:16px;}
QScrollArea#toolOptionsStrip { background:#393a45;border:1px solid #9db2bf;border-radius:10px; }
QWidget#contextBar QPushButton { background:#444552;border:0;border-radius:14px;padding:7px 10px; }
QWidget#actionBar QPushButton { background:transparent;border:1px solid transparent;border-radius:8px; padding:5px 9px; }
QWidget#actionBar QPushButton:hover { background:#496b7d; }
QWidget#actionBar QPushButton:disabled { background:#2a414e;color:#91a4ae;border-color:#3f5968; }
QWidget#actionBar QPushButton:checked { background:#67539b;border-color:#a4ccde; }
QWidget#toolOptions QLabel#activeToolLabel { font-weight:600; color:#f8f7ff; background:#5c4988; border-radius:6px; padding:6px 9px; }
QLabel#documentTitle { font-size:14px; font-weight:600; color:#f0f5f7; }
QSlider::groove:horizontal { height:5px; background:#162b39; border-radius:2px; }
QSlider::sub-page:horizontal { background:#78b4d4; border-radius:2px; }
QSlider::handle:horizontal { background:#f3f7fa; border:1px solid #6d8a9d; width:14px; margin:-5px 0; border-radius:7px; }
QWidget#toolOptions QSlider::groove:horizontal { background:#b9c8d2; }
QWidget#toolOptions QSlider::sub-page:horizontal { background:#755db3; }
QPushButton:checked, QToolButton:checked { background:#385f7a; border-color:#83b7d1; }
QPushButton:disabled { color:#8c9ba7; background:#2c3c49; border-color:#3d505e; }
QListWidget { background:#223440; color:#e6edf2; border:1px solid #4b6374; border-radius:5px; }
QListWidget::item:selected { background:#385f7a; color:white; }
QTabBar::tab { background:#344857; color:#e6edf2; padding:7px 12px; }
QTabBar::tab:selected { background:#385f7a; }
QTabWidget::pane { background:#273642; border:1px solid #4a6070; border-radius:4px; }
QWidget#actionBar QComboBox { background:#223440; color:#f0f3f6; border:1px solid #597083; border-radius:4px; padding:3px; }
QWidget#layerPage QCheckBox:disabled { color:#8b9ba6; }
QCheckBox { color:#e6edf2; } QStatusBar { color:#e3edf2; background:#273642; }
QDialog QLabel, QDialog QCheckBox { color:#26313c; }
)");
    auto *root=new QWidget;root->setObjectName("workspace");
    ui->pages=new QStackedWidget;ui->workspacePage=root;ui->pages->addWidget(root);
    ui->gallery=new editor::GalleryPage;ui->pages->addWidget(ui->gallery);setCentralWidget(ui->pages);
    ui->gallery->resume=[this]{showEditor();};
    ui->gallery->create=[this]{newProject();};
    ui->gallery->browse=[this]{openProject();};
    ui->gallery->importImage=[this]{openImage();};
    ui->gallery->edit=[this](const QString &path){openProjectPath(path);};
    auto *outer=new QVBoxLayout(root);outer->setContentsMargins(0,0,0,0);outer->setSpacing(0);
    auto *context=new QWidget;context->setObjectName("contextBar");auto *top=new QHBoxLayout(context);top->setContentsMargins(8,4,8,4);top->setSpacing(6);
    auto *actionBar=new QWidget;actionBar->setObjectName("actionBar");
    auto *bottom=new QHBoxLayout(actionBar);bottom->setContentsMargins(8,4,8,4);bottom->setSpacing(7);
    auto *documentMenuButton=button("Menu","workspaceMenu");
    auto *documentMenu=new QMenu(documentMenuButton);documentMenuButton->setMenu(documentMenu);
    auto *undoButton=button("↶","undoButton"),*redoButton=button("↷","redoButton");
    undoButton->setToolTip("Desfazer (Ctrl+Z)");undoButton->setAccessibleName("Desfazer");
    redoButton->setToolTip("Refazer");redoButton->setAccessibleName("Refazer");
    auto *galleryButton=button("‹ Galeria","projectGallery");
    ui->documentTitle=new QLabel("Sem título");ui->documentTitle->setObjectName("documentTitle");
    ui->documentTitle->setTextFormat(Qt::PlainText);
    ui->documentTitle->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    top->addWidget(ui->documentTitle,1);
    connect(galleryButton,&QPushButton::clicked,this,&EditorWindow::showGallery);
    undoButton->setFixedSize(40,32);redoButton->setFixedSize(40,32);
    undoButton->setIconSize(QSize(20,20));redoButton->setIconSize(QSize(20,20));
    undoButton->setText("");redoButton->setText("");
    auto historyIcon=[](bool forward){
        QPixmap pix(40,40);pix.fill(Qt::transparent);pix.setDevicePixelRatio(2);
        QPainter painter(&pix);painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(QColor("#e6f0f5"),1.7,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        if(forward){painter.translate(20,0);painter.scale(-1,1);}
        QPainterPath path;path.moveTo(4,7);path.lineTo(11,7);path.cubicTo(19,7,19,16,11,16);
        painter.drawPath(path);painter.drawPolyline(QPolygonF({{8,3},{4,7},{8,11}}));painter.end();return QIcon(pix);
    };
    undoButton->setIcon(historyIcon(false));redoButton->setIcon(historyIcon(true));
    auto *swap=button("","swapBrushEraser");
    swap->setIcon(toolIcon(Tool::Eraser));swap->setIconSize(QSize(23,23));
    swap->setToolTip("Alternar pincel e borracha");swap->setAccessibleName(swap->toolTip());
    connect(swap,&QPushButton::clicked,this,[this]{
        ui->tools->button(int(ui->tool==Tool::Eraser?Tool::Brush:Tool::Eraser))->click();
    });
    bottom->addWidget(swap);bottom->addStretch(1);
    ui->color=button("","colorButton");ui->color->setIconSize(QSize(25,25));ui->color->setMinimumHeight(32);ui->color->setAccessibleName("Cor");ui->color->setToolTip("Escolher cor");bottom->addWidget(ui->color);
    connect(ui->color,&QPushButton::clicked,this,[this]{auto c=QColorDialog::getColor(ui->canvas->brush.color,this,"Cor",QColorDialog::ShowAlphaChannel);if(c.isValid())setColor(c);});
    ui->colors=new QComboBox;ui->colors->setToolTip("Cores recentes e favoritas");
    ui->colors->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    ui->colors->setMinimumContentsLength(8);ui->colors->setMaximumWidth(140);bottom->addWidget(ui->colors);
    ui->favoriteColors=QSettings().value("colors/favorites").toStringList();
    connect(ui->colors,qOverload<int>(&QComboBox::activated),this,[this](int i){const QColor c(ui->colors->itemData(i).toString());if(c.isValid())setColor(c);});
    auto *fav=button("☆","favoriteColor");fav->setFixedWidth(35);fav->setToolTip("Adicionar/remover cor dos favoritos");bottom->addWidget(fav);bottom->addStretch(1);
    connect(fav,&QPushButton::clicked,this,[this]{const auto value=ui->canvas->brush.color.name(QColor::HexArgb);
        if(ui->favoriteColors.contains(value))ui->favoriteColors.removeAll(value);else ui->favoriteColors.prepend(value);
        QSettings().setValue("colors/favorites",ui->favoriteColors);setColor(ui->canvas->brush.color);});
    auto *optionsContents=new QWidget;optionsContents->setObjectName("toolOptions");
    auto *optionsLayout=new QHBoxLayout(optionsContents);optionsLayout->setContentsMargins(8,4,8,4);optionsLayout->setSpacing(8);
    ui->activeTool=new QLabel("Pincel");ui->activeTool->setObjectName("activeToolLabel");
    optionsLayout->addWidget(ui->activeTool);
    ui->brushOptions=new QWidget;auto *brushLayout=new QHBoxLayout(ui->brushOptions);brushLayout->setContentsMargins(0,0,0,0);optionsLayout->addWidget(ui->brushOptions);
    ui->preset=button("Pincel básico","presetButton");ui->preset->setMaximumWidth(160);brushLayout->addWidget(ui->preset);connect(ui->preset,&QPushButton::clicked,this,&EditorWindow::choosePreset);
    ui->cloneOrigin=button("Origem","cloneOriginButton");brushLayout->addWidget(ui->cloneOrigin);
    ui->cloneOrigin->setToolTip("Definir origem do clone (Ctrl+clique)");
    ui->cloneOrigin->hide();
    ui->cloneMerged=new QCheckBox("Mesclada");ui->cloneMerged->setObjectName("cloneMerged");
    ui->cloneMerged->setToolTip("A próxima origem será capturada da imagem mesclada, e não da camada selecionada.");
    brushLayout->addWidget(ui->cloneMerged);ui->cloneMerged->hide();
    connect(ui->cloneMerged,&QCheckBox::toggled,this,[this](bool value){ui->canvas->cloneSampleMerged=value;});
    connect(ui->cloneOrigin,&QPushButton::clicked,this,[this]{ui->canvas->armCloneSource();});
    auto *size=spin(1,512,12," px"),*opacity=spin(0,100,100,"%"),*stabilization=spin(0,100,0,"%");
    ui->brushSize=size;ui->brushOpacity=opacity;ui->brushStabilization=stabilization;
    size->setObjectName("brushSize");opacity->setObjectName("brushOpacity");stabilization->setObjectName("brushStabilization");
    auto stepButton=[this](QSpinBox *value,int direction,const QString &label){
        auto *step=button(direction>0?"+":"−",value->objectName()+(direction>0?"Plus":"Minus"));
        step->setAccessibleName(label);step->setToolTip(label);step->setAutoRepeat(true);
        step->setFixedSize(25,25);step->setProperty("stepControl",true);
        connect(step,&QPushButton::clicked,value,[value,direction]{if(direction>0)value->stepUp();else value->stepDown();});
        return step;
    };
    brushLayout->setSpacing(4);
    brushLayout->addWidget(stepButton(size,-1,"Diminuir tamanho"));
    ui->sizeSlider=new QSlider(Qt::Horizontal);ui->sizeSlider->setObjectName("brushSizeSlider");
    ui->sizeSlider->setRange(1,512);ui->sizeSlider->setValue(12);ui->sizeSlider->setMinimumWidth(70);
    brushLayout->addWidget(ui->sizeSlider,1);brushLayout->addWidget(stepButton(size,1,"Aumentar tamanho"));brushLayout->addWidget(size);
    brushLayout->addWidget(stepButton(opacity,-1,"Diminuir opacidade"));
    ui->opacitySlider=new QSlider(Qt::Horizontal);ui->opacitySlider->setObjectName("brushOpacitySlider");
    ui->opacitySlider->setRange(0,100);ui->opacitySlider->setValue(100);ui->opacitySlider->setMinimumWidth(60);
    brushLayout->addWidget(ui->opacitySlider,1);brushLayout->addWidget(stepButton(opacity,1,"Aumentar opacidade"));brushLayout->addWidget(opacity);
    connect(ui->sizeSlider,&QSlider::valueChanged,size,&QSpinBox::setValue);
    connect(size,qOverload<int>(&QSpinBox::valueChanged),ui->sizeSlider,&QSlider::setValue);
    connect(ui->opacitySlider,&QSlider::valueChanged,opacity,&QSpinBox::setValue);
    connect(opacity,qOverload<int>(&QSpinBox::valueChanged),ui->opacitySlider,&QSlider::setValue);
    auto *stabLabel=new QLabel("Estab.");stabLabel->setToolTip("Estabilização do traço");stabilization->setToolTip("Estabilização do traço");
    brushLayout->addWidget(stabLabel);brushLayout->addWidget(stabilization);
    connect(size,qOverload<int>(&QSpinBox::valueChanged),this,[this](int v){ui->profile().size=v;ui->canvas->brush.size=v;ui->canvas->update();});
    connect(opacity,qOverload<int>(&QSpinBox::valueChanged),this,[this](int v){ui->profile().opacity=v;ui->canvas->brush.opacity=v;});
    connect(stabilization,qOverload<int>(&QSpinBox::valueChanged),this,[this](int v){ui->profile().stabilization=v;ui->canvas->stabilization=v;});
    ui->bucketOptions=new QWidget;auto *bucketLayout=new QHBoxLayout(ui->bucketOptions);bucketLayout->setContentsMargins(0,0,0,0);optionsLayout->addWidget(ui->bucketOptions);
    auto *threshold=spin(0,255,0);auto *merged=new QCheckBox("Todas as camadas");merged->setChecked(true);
    bucketLayout->addWidget(new QLabel("Tolerância"));bucketLayout->addWidget(threshold);bucketLayout->addWidget(merged);
    connect(threshold,qOverload<int>(&QSpinBox::valueChanged),this,[this](int v){ui->canvas->threshold=v;});
    connect(merged,&QCheckBox::toggled,this,[this](bool v){ui->canvas->sampleMerged=v;});
    auto *fill=button("Preencher");bucketLayout->addWidget(fill);
    connect(fill,&QPushButton::clicked,this,[this]{if(ui->document->fill(ui->canvas->brush.color,ui->canvas->brush.opacity))changed();else warn("Camada não pode ser preenchida.");});
    ui->selectionOptions=new QWidget;
    auto *selectionLayout=new QVBoxLayout(ui->selectionOptions);
    selectionLayout->setContentsMargins(0,0,0,0);selectionLayout->setSpacing(4);
    optionsLayout->addWidget(ui->selectionOptions);
    auto *selectionConfig=new QWidget;auto *configLayout=new QHBoxLayout(selectionConfig);
    configLayout->setContentsMargins(0,0,0,0);selectionLayout->addWidget(selectionConfig);
    auto *shape=new QComboBox;shape->setObjectName("selectionShape");
    shape->addItems({"Retângulo","Elipse","Laço","Varinha mágica","Cores similares","Polígono por cliques"});
    shape->setToolTip("Tipo de seleção");configLayout->addWidget(shape);
    auto *combine=new QComboBox;combine->setObjectName("selectionCombine");
    combine->addItems({"Substituir","Adicionar","Subtrair","Intersectar"});
    combine->setToolTip("Como combinar com a seleção atual");configLayout->addWidget(combine);
    auto *antialias=new QCheckBox("Antisserrilhado");antialias->setObjectName("selectionAntialias");antialias->setChecked(true);
    antialias->setToolTip("Suavizar o serrilhado das bordas de seleções livres e por cor");
    configLayout->addWidget(antialias);
    auto *feather=spin(0,64,0," px");feather->setObjectName("selectionFeather");
    feather->setToolTip("Raio de suavização gaussiana da próxima seleção");
    configLayout->addWidget(new QLabel("Desvanecer"));configLayout->addWidget(feather);
    configLayout->addStretch();
    auto *colorConfig=new QWidget;auto *colorLayout=new QHBoxLayout(colorConfig);
    colorLayout->setContentsMargins(0,0,0,0);selectionLayout->addWidget(colorConfig);
    auto *colorTolerance=spin(0,255,0);colorTolerance->setObjectName("selectionTolerance");
    auto *colorMerged=new QCheckBox("Todas as camadas");colorMerged->setObjectName("selectionSampleMerged");colorMerged->setChecked(true);
    colorLayout->addWidget(new QLabel("Tolerância de cor"));colorLayout->addWidget(colorTolerance);
    colorLayout->addWidget(colorMerged);colorLayout->addStretch();colorConfig->hide();
    connect(shape,qOverload<int>(&QComboBox::currentIndexChanged),this,[this,colorConfig](int i){
        ui->canvas->setSelectionShape(static_cast<CanvasView::SelectionShape>(i));
        if(i==int(CanvasView::SelectionShape::Polygon)) statusBar()->showMessage("Clique nos vértices; Enter, duplo clique ou o primeiro ponto fecha. Esc cancela.",7000);
        colorConfig->setVisible(ui->tool==Tool::Select&&(i==int(CanvasView::SelectionShape::MagicWand)||i==int(CanvasView::SelectionShape::SimilarColor)));
    });
    connect(combine,qOverload<int>(&QComboBox::currentIndexChanged),this,[this](int i){
        ui->canvas->cancelGesture();
        ui->canvas->selectionSettings.combine=static_cast<rebuild::SelectionCombine>(i);
    });
    connect(antialias,&QCheckBox::toggled,this,[this](bool v){ui->canvas->selectionSettings.antialias=v;});
    connect(feather,qOverload<int>(&QSpinBox::valueChanged),this,[this](int v){ui->canvas->selectionSettings.featherPixels=v;});
    connect(colorTolerance,qOverload<int>(&QSpinBox::valueChanged),this,[this](int v){ui->canvas->selectionTolerance=v;});
    connect(colorMerged,&QCheckBox::toggled,this,[this](bool v){ui->canvas->selectionSampleMerged=v;});
    auto *selectLayout=new QHBoxLayout;selectionLayout->addLayout(selectLayout);
    auto *all=button("Tudo","selectAll"),*invert=button("Inverter","invertSelection"),*clear=button("Limpar","clearSelection"),*transform=button("Transformar");
    auto *soften=button("Suavizar…","featherCurrentSelection");
    soften->setToolTip("Suavizar as bordas da seleção existente");
    for(auto *b:{all,invert,clear,transform,soften})selectLayout->addWidget(b);
    auto *clipboard=button("Recortar / copiar","selectionClipboard");auto *clipboardMenu=new QMenu(clipboard);
    clipboardMenu->addAction("Recortar pixels",[this]{copyPixels(false,true);});
    clipboardMenu->addAction("Copiar camada",[this]{copyPixels();});
    clipboardMenu->addAction("Copiar composição",[this]{copyPixels(true);});
    clipboardMenu->addAction("Colar como camada",[this]{pastePixels();});
    clipboard->setMenu(clipboardMenu);selectLayout->addWidget(clipboard);selectLayout->addStretch();
    connect(soften,&QPushButton::clicked,this,[this]{
        if(!ui->document->hasSelection()||ui->document->selectionBounds().isEmpty()){warn("Faça uma seleção primeiro.");return;}
        bool accepted=false;
        const int radius=QInputDialog::getInt(this,"Suavizar seleção","Raio em pixels",4,1,64,1,&accepted);
        if(accepted){if(ui->document->featherSelection(radius))changed();else warn("Não foi possível suavizar a seleção.");}
    });
    connect(all,&QPushButton::clicked,this,[this]{ui->document->selectAll();changed();});
    connect(invert,&QPushButton::clicked,this,[this]{if(ui->document->invertSelection())changed();else warn("Faça uma seleção primeiro.");});
    connect(clear,&QPushButton::clicked,this,[this]{ui->document->clearSelection();changed();});
    auto applyTransform=[this](QPointF offset,qreal sx,qreal sy,qreal degrees) {
        ui->canvas->cancelGesture();
        const int index=ui->document->activeLayer();
        const bool ok=ui->document->isTextLayer(index)
            ?ui->document->transformTextLayer(index,offset,sx,sy,degrees)
            :ui->document->transformActivePixels(offset,sx,sy,degrees);
        if(ok)changed();else warn("Não foi possível transformar a camada ou seleção.");
    };
    transform->setObjectName("transformNumeric");
    connect(transform,&QPushButton::clicked,this,[this,applyTransform]{
        QDialog d(this);d.setWindowTitle("Transformação numérica");auto *form=new QFormLayout(&d);
        auto axis=[&](const QString &label,double min,double max,double value) {
            auto *field=new QDoubleSpinBox;field->setRange(min,max);field->setDecimals(2);field->setValue(value);
            form->addRow(label,field);return field;
        };
        auto *sx=axis("Escala X",0.05,4,1),*sy=axis("Escala Y",0.05,4,1);
        sx->setObjectName("transformScaleX");sy->setObjectName("transformScaleY");
        auto *dx=axis("Mover X (px)",-8192,8192,0),*dy=axis("Mover Y (px)",-8192,8192,0);
        auto *angle=axis("Rotação (°)",-360,360,0);
        auto *flipX=new QCheckBox("Horizontal"),*flipY=new QCheckBox("Vertical");
        auto *flips=new QWidget;auto *flipLayout=new QHBoxLayout(flips);flipLayout->setContentsMargins(0,0,0,0);
        flipLayout->addWidget(flipX);flipLayout->addWidget(flipY);form->addRow("Espelhar",flips);
        auto *actions=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);form->addRow(actions);
        connect(actions,&QDialogButtonBox::accepted,&d,&QDialog::accept);connect(actions,&QDialogButtonBox::rejected,&d,&QDialog::reject);
        if(d.exec()==QDialog::Accepted)
            applyTransform({dx->value(),dy->value()},sx->value()*(flipX->isChecked()?-1:1),
                sy->value()*(flipY->isChecked()?-1:1),angle->value());
    });
    auto *moveConfig=new QWidget;auto *moveLayout=new QHBoxLayout(moveConfig);
    moveLayout->setContentsMargins(0,0,0,0);selectionLayout->addWidget(moveConfig);
    auto *proportions=new QCheckBox("Proporção nos cantos");proportions->setObjectName("keepTransformProportions");proportions->setChecked(true);
    auto *flipH=button("Espelhar H","flipHorizontal"),*flipV=button("Espelhar V","flipVertical");
    flipH->setToolTip("Espelhar horizontalmente em torno do centro");flipV->setToolTip("Espelhar verticalmente em torno do centro");
    auto *mode=new QComboBox;mode->setObjectName("moveMode");
    mode->addItems({"Livre","Perspectiva","Malha 3 × 3"});moveLayout->addWidget(mode);
    moveLayout->addWidget(proportions);moveLayout->addWidget(flipH);moveLayout->addWidget(flipV);
    auto *applyDeform=button("Aplicar","applyDeformation"),*cancelDeform=button("Cancelar","cancelDeformation");
    moveLayout->addWidget(applyDeform);moveLayout->addWidget(cancelDeform);
    applyDeform->hide();cancelDeform->hide();moveLayout->addStretch();moveConfig->hide();
    connect(mode,qOverload<int>(&QComboBox::currentIndexChanged),this,
        [this,proportions,flipH,flipV,transform,applyDeform,cancelDeform](int index){
            ui->canvas->setMoveMode(static_cast<CanvasView::MoveMode>(index));
            const bool free=index==0;
            for(auto *b:{flipH,flipV,transform})b->setVisible(free);
            proportions->setVisible(free);applyDeform->setVisible(!free);cancelDeform->setVisible(!free);
            if(!free)statusBar()->showMessage("Arraste os pontos de uma seleção raster; Aplicar (Enter) confirma, Esc cancela.",9000);
        });
    connect(applyDeform,&QPushButton::clicked,this,[this]{ui->canvas->applyDeformation();});
    connect(cancelDeform,&QPushButton::clicked,this,[this]{ui->canvas->cancelGesture();});
    connect(proportions,&QCheckBox::toggled,this,[this](bool v){ui->canvas->cancelGesture();ui->canvas->keepProportions=v;});
    connect(flipH,&QPushButton::clicked,this,[applyTransform]{applyTransform({},-1,1,0);});
    connect(flipV,&QPushButton::clicked,this,[applyTransform]{applyTransform({},1,-1,0);});
    ui->textOptions=new QWidget;auto *textLayout=new QHBoxLayout(ui->textOptions);textLayout->setContentsMargins(0,0,0,0);optionsLayout->addWidget(ui->textOptions);
    ui->newText=button("+ Texto","newTextObject");ui->newText->setCheckable(true);
    ui->newText->setToolTip("Escolher onde inserir um novo texto, inclusive sobre outro objeto");
    textLayout->addWidget(ui->newText);
    ui->textContextObjects=new QComboBox;ui->textContextObjects->setObjectName("textContextObjects");
    ui->textContextObjects->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    ui->textContextObjects->setMinimumContentsLength(16);ui->textContextObjects->setMaximumWidth(230);
    ui->textContextObjects->setPlaceholderText("Escolher texto");textLayout->addWidget(ui->textContextObjects);
    ui->contextEditText=button("Editar","contextEditText");ui->contextMoveText=button("Transformar","contextMoveText");
    ui->contextDuplicateText=button("Duplicar","contextDuplicateText");ui->contextDeleteText=button("Excluir","contextDeleteText");
    for(auto *b:{ui->contextEditText,ui->contextMoveText,ui->contextDuplicateText,ui->contextDeleteText})textLayout->addWidget(b);
    ui->contextOrderText=button("Ordem","contextOrderText");textLayout->addWidget(ui->contextOrderText);
    auto *objectOrder=new QMenu(ui->contextOrderText);ui->contextOrderText->setMenu(objectOrder);
    auto bindOrder=[this,objectOrder](const QString &label,const char *name,int offset,bool edge){
        auto *a=objectOrder->addAction(label);a->setObjectName(name);
        connect(a,&QAction::triggered,this,[this,offset,edge]{
            if(ui->textEditor)return;resetTextPlacement();
            const int layer=ui->document->activeLayer(),from=ui->document->selectedTextObject(layer);
            if(!ui->document->textObject(layer,from))return;
            const int last=ui->document->textObjectCount(layer)-1;
            const int to=edge?(offset>0?last:0):qBound(0,from+offset,last);
            if(from!=to&&ui->document->moveVectorObject(layer,from,to))changed();
            ui->canvas->setFocus();
        });
        return a;
    };
    ui->objectFront=bindOrder("Trazer à frente","objectBringFront",1,true);
    ui->objectForward=bindOrder("Subir um objeto","objectMoveForward",1,false);
    ui->objectBackward=bindOrder("Descer um objeto","objectMoveBackward",-1,false);
    ui->objectBack=bindOrder("Enviar para trás","objectSendBack",-1,true);
    connect(ui->newText,&QPushButton::toggled,this,[this](bool armed){if(armed)armTextPlacement();else resetTextPlacement();});
    connect(ui->textContextObjects,qOverload<int>(&QComboBox::activated),this,[this](int row){
        if(ui->textEditor||row<0)return;
        resetTextPlacement();
        if(ui->document->selectTextObject(ui->document->activeLayer(),ui->textContextObjects->itemData(row).toInt()))refresh(false);
        ui->canvas->setFocus();
    });
    connect(ui->contextEditText,&QPushButton::clicked,this,[this]{resetTextPlacement();editTextAt({});});
    connect(ui->contextMoveText,&QPushButton::clicked,this,[this,mode]{
        resetTextPlacement();mode->setCurrentIndex(int(CanvasView::MoveMode::Free));ui->tools->button(int(Tool::Move))->click();
    });
    connect(ui->contextDuplicateText,&QPushButton::clicked,this,[this]{
        const int layer=ui->document->activeLayer();
        auto text=ui->document->textLayer(layer);if(!text||ui->textEditor)return;
        resetTextPlacement();
        // Duplicate the editable object, not the layer or a raster projection.
        const auto bounds=ui->document->textBounds(layer);
        const auto extent=ui->document->size();
        const qreal step=18/ui->canvas->zoom();
        text->position+=QPointF(bounds.right()+step<extent.width()?step:-step,
                                bounds.bottom()+step<extent.height()?step:-step);
        if(ui->document->addTextObject(layer,*text))changed();else warn("Não foi possível duplicar o texto.");
        ui->canvas->setFocus();
    });
    connect(ui->contextDeleteText,&QPushButton::clicked,this,[this]{
        if(ui->textEditor)return;resetTextPlacement();const int layer=ui->document->activeLayer();
        const int object=ui->document->selectedTextObject(layer);
        if(ui->document->textObject(layer,object)&&ui->document->removeTextObject(layer,object))changed();
        ui->canvas->setFocus();
    });
    ui->shapeOptions=new QWidget;auto *geometryLayout=new QHBoxLayout(ui->shapeOptions);geometryLayout->setContentsMargins(0,0,0,0);
    auto *geometry=new QComboBox;geometry->setObjectName("drawingShape");geometry->addItems({"Linha","Retângulo","Elipse","Triângulo","Losango","Estrela","Retângulo arredondado"});
    auto *filled=new QCheckBox("Preenchida");filled->setObjectName("filledShape");filled->setEnabled(false);
    auto *editableShape=new QCheckBox("Vetorial");editableShape->setObjectName("vectorShape");
    auto *shapeSize=spin(1,512,12," px"),*shapeOpacity=spin(0,100,100,"%");
    shapeSize->setObjectName("shapeSize");shapeOpacity->setObjectName("shapeOpacity");
    geometryLayout->addWidget(geometry);geometryLayout->addWidget(filled);geometryLayout->addWidget(editableShape);geometryLayout->addWidget(new QLabel("Espessura"));geometryLayout->addWidget(shapeSize);
    geometryLayout->addWidget(new QLabel("Opacidade"));geometryLayout->addWidget(shapeOpacity);optionsLayout->addWidget(ui->shapeOptions);
    connect(geometry,qOverload<int>(&QComboBox::currentIndexChanged),this,[this,filled](int i){
        ui->canvas->cancelGesture();ui->canvas->drawingShape=rebuild::DrawingShape(i);filled->setEnabled(i!=0);
    });
    connect(filled,&QCheckBox::toggled,this,[this](bool v){ui->canvas->cancelGesture();ui->canvas->filledShape=v;});
    connect(shapeSize,qOverload<int>(&QSpinBox::valueChanged),this,[this](int v){ui->canvas->brush.size=v;});
    connect(shapeOpacity,qOverload<int>(&QSpinBox::valueChanged),this,[this](int v){ui->canvas->brush.opacity=v;});
    connect(editableShape,&QCheckBox::toggled,this,[this](bool v){ui->canvas->cancelGesture();ui->canvas->vectorShape=v;});
    ui->panelOptions=new QWidget;auto *panelConfig=new QHBoxLayout(ui->panelOptions);panelConfig->setContentsMargins(0,0,0,0);
    auto *panelRows=spin(1,8,2),*panelColumns=spin(1,8,2),*panelGutter=spin(0,512,20," px"),*panelWidth=spin(1,128,3," px");
    panelRows->setObjectName("panelRows");panelColumns->setObjectName("panelColumns");
    panelGutter->setObjectName("panelGutter");panelWidth->setObjectName("panelWidth");
    auto *panelMode=new QComboBox;panelMode->setObjectName("panelMode");panelMode->addItems({"Grade","Dividir quadro"});
    panelConfig->addWidget(panelMode);
    auto *whitePanels=new QCheckBox("Fundo branco");whitePanels->setObjectName("panelWhiteFill");
    panelConfig->addWidget(new QLabel("Linhas"));panelConfig->addWidget(panelRows);
    panelConfig->addWidget(new QLabel("Colunas"));panelConfig->addWidget(panelColumns);
    panelConfig->addWidget(new QLabel("Espaço"));panelConfig->addWidget(panelGutter);
    panelConfig->addWidget(new QLabel("Borda"));panelConfig->addWidget(panelWidth);panelConfig->addWidget(whitePanels);
    optionsLayout->addWidget(ui->panelOptions);
    const auto panelChanged=[=]{
        ui->canvas->cancelGesture();ui->canvas->panelRows=panelRows->value();ui->canvas->panelColumns=panelColumns->value();
        ui->canvas->panelGutter=panelGutter->value();ui->canvas->panelWidth=panelWidth->value();ui->canvas->panelWhiteFill=whitePanels->isChecked();
    };
    for(auto *control:{panelRows,panelColumns,panelGutter,panelWidth})
        connect(control,qOverload<int>(&QSpinBox::valueChanged),this,panelChanged);
    connect(whitePanels,&QCheckBox::toggled,this,panelChanged);
    connect(panelMode,qOverload<int>(&QComboBox::currentIndexChanged),this,[=](int index){
        ui->canvas->cancelGesture();ui->canvas->panelSplit=index==1;
        panelRows->setEnabled(index==0);panelColumns->setEnabled(index==0);panelWidth->setEnabled(index==0);whitePanels->setEnabled(index==0);
        if(index==1)statusBar()->showMessage("Selecione um quadro e arraste a linha de corte. Esc cancela.",5000);
    });
    ui->nodeOptions=new QWidget;auto *nodeLayout=new QHBoxLayout(ui->nodeOptions);nodeLayout->setContentsMargins(0,0,0,0);
    auto *tangents=new QCheckBox("Tangentes");tangents->setObjectName("nodeTangents");
    auto *symmetricTangents=new QCheckBox("Vincular alças");symmetricTangents->setObjectName("nodeSymmetric");symmetricTangents->setChecked(true);symmetricTangents->setEnabled(false);
    nodeLayout->addWidget(tangents);nodeLayout->addWidget(symmetricTangents);
    nodeLayout->addWidget(new QLabel("Arraste uma alça da forma."));nodeLayout->addStretch();
    optionsLayout->addWidget(ui->nodeOptions);
    connect(tangents,&QCheckBox::toggled,this,[this,symmetricTangents](bool enabled){
        ui->canvas->cancelGesture();ui->canvas->nodeTangents=enabled;symmetricTangents->setEnabled(enabled);ui->canvas->update();
    });
    connect(symmetricTangents,&QCheckBox::toggled,this,[this](bool enabled){ui->canvas->nodeSymmetric=enabled;});
    ui->curveOptions=new QWidget;auto *curveLayout=new QHBoxLayout(ui->curveOptions);curveLayout->setContentsMargins(0,0,0,0);
    auto *curveClosed=new QCheckBox("Fechada"),*curveFilled=new QCheckBox("Preenchida");
    curveClosed->setObjectName("curveClosed");curveFilled->setObjectName("curveFilled");curveFilled->setEnabled(false);
    auto *curveWidth=spin(1,512,3," px");curveWidth->setObjectName("curveWidth");
    auto *curveApply=button("Aplicar","applyBezier"),*curveRemove=button("Remover ponto","removeBezierNode"),*curveCancel=button("Cancelar","cancelBezier");
    curveLayout->addWidget(curveClosed);curveLayout->addWidget(curveFilled);curveLayout->addWidget(new QLabel("Espessura"));
    curveLayout->addWidget(curveWidth);curveLayout->addWidget(curveRemove);curveLayout->addWidget(curveApply);curveLayout->addWidget(curveCancel);
    curveLayout->addStretch();optionsLayout->addWidget(ui->curveOptions);
    connect(curveClosed,&QCheckBox::toggled,this,[this,curveFilled](bool enabled){ui->canvas->curveClosed=enabled;curveFilled->setEnabled(enabled);ui->canvas->update();});
    connect(curveFilled,&QCheckBox::toggled,this,[this](bool enabled){ui->canvas->curveFilled=enabled;ui->canvas->update();});
    connect(curveWidth,qOverload<int>(&QSpinBox::valueChanged),this,[this](int width){ui->canvas->curveWidth=width;ui->canvas->update();});
    connect(curveApply,&QPushButton::clicked,this,[this]{ui->canvas->applyBezier();});
    connect(curveRemove,&QPushButton::clicked,this,[this]{ui->canvas->removeBezierNode();});
    connect(curveCancel,&QPushButton::clicked,this,[this]{ui->canvas->cancelGesture();});
    ui->gradientOptions=new QWidget;
    auto *gradientLayout=new QHBoxLayout(ui->gradientOptions);gradientLayout->setContentsMargins(0,0,0,0);
    auto *gradientType=new QComboBox;gradientType->setObjectName("gradientShape");
    gradientType->addItems({"Linear","Radial","Quadrado","Cônico","Bilinear"});
    auto *gradientRepeat=new QComboBox;gradientRepeat->setObjectName("gradientRepeat");
    gradientRepeat->addItems({"Sem repetição","Repetir","Espelhar"});
    auto *gradientEnd=button("Cor final","gradientEndColor");gradientEnd->setIcon(swatch(Qt::transparent));
    auto *transparent=button("Transparente","gradientTransparent");transparent->setCheckable(true);transparent->setChecked(true);
    auto *reverse=new QCheckBox("Inverter");reverse->setObjectName("gradientReverse");
    auto *gradientOpacity=spin(0,100,100,"%");gradientOpacity->setObjectName("gradientOpacity");
    gradientLayout->addWidget(gradientType);gradientLayout->addWidget(gradientRepeat);gradientLayout->addWidget(gradientEnd);
    gradientLayout->addWidget(transparent);gradientLayout->addWidget(reverse);gradientLayout->addWidget(new QLabel("Opacidade"));gradientLayout->addWidget(gradientOpacity);
    gradientLayout->addStretch();optionsLayout->addWidget(ui->gradientOptions);
    connect(gradientType,qOverload<int>(&QComboBox::currentIndexChanged),this,[this](int i){ui->canvas->cancelGesture();ui->canvas->gradient.shape=rebuild::GradientShape(i);});
    connect(gradientRepeat,qOverload<int>(&QComboBox::currentIndexChanged),this,[this](int i){ui->canvas->cancelGesture();ui->canvas->gradient.repeat=rebuild::GradientRepeat(i);});
    connect(gradientEnd,&QPushButton::clicked,this,[this,gradientEnd,transparent]{
        auto c=QColorDialog::getColor(ui->canvas->gradient.last,this,"Cor final do degradê",QColorDialog::ShowAlphaChannel);
        if(c.isValid()){ui->canvas->cancelGesture();ui->canvas->gradient.last=c;gradientEnd->setIcon(swatch(c));
            const QSignalBlocker guard(transparent);transparent->setChecked(c.alpha()==0);}
    });
    connect(transparent,&QPushButton::toggled,this,[this,gradientEnd](bool enabled){
        ui->canvas->cancelGesture();auto c=ui->canvas->gradient.last;
        if(enabled)c=ui->canvas->brush.color;
        c.setAlpha(enabled?0:255);ui->canvas->gradient.last=c;gradientEnd->setIcon(swatch(c));
    });
    connect(reverse,&QCheckBox::toggled,this,[this](bool v){ui->canvas->cancelGesture();ui->canvas->gradient.reverse=v;});
    connect(gradientOpacity,qOverload<int>(&QSpinBox::valueChanged),this,[this](int v){ui->canvas->gradient.opacity=v;});
    top->addWidget(documentMenuButton);
    auto *workspace=new WorkspaceSurface;outer->addWidget(workspace,1);
    auto *rail=new QWidget;rail->setObjectName("toolRail");
    auto *railLayout=new QVBoxLayout(rail);railLayout->setContentsMargins(3,5,3,5);railLayout->setSpacing(2);
    auto *palette=new QWidget;palette->setObjectName("toolPalette");auto *toolGrid=new QGridLayout(palette);
    toolGrid->setContentsMargins(0,0,0,0);toolGrid->setSpacing(1);railLayout->addWidget(palette);
    auto *railScroll=new QScrollArea(workspace);railScroll->setWidgetResizable(true);railScroll->setFrameShape(QFrame::NoFrame);
    railScroll->setObjectName("toolRailScroll");railScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    railScroll->setFixedWidth(68);railScroll->setWidget(rail);
    ui->canvas=new CanvasView(workspace);
    ui->tools=new QButtonGroup(this);ui->tools->setExclusive(true);
    struct ToolItem {Tool tool;const char *label;const char *key;const char *name;};
    const ToolItem items[]={{Tool::Brush,"Pincel","B","toolBrush"},{Tool::Eraser,"Borracha","E","toolEraser"},
        {Tool::Smudge,"Misturar","J","toolSmudge"},{Tool::Blur,"Desfocar","K","toolBlur"},
        {Tool::Bucket,"Balde","G","toolBucket"},{Tool::Picker,"Pipeta","I","toolPicker"},
        {Tool::Select,"Seleção","M","toolSelect"},{Tool::Move,"Mover","V","toolMove"},
        {Tool::Text,"Texto","T","toolText"},{Tool::Shape,"Formas","U","toolShape"},{Tool::Special,"Especial","D","toolSpecial"},{Tool::Gradient,"Degradê","L","toolGradient"},{Tool::Clone,"Clonar","C","toolClone"},{Tool::ComicPanel,"Quadros","Q","toolComicPanel"},{Tool::VectorNodes,"Vértices","N","toolVectorNodes"},{Tool::Bezier,"Curvas","Y","toolBezier"},{Tool::Pan,"Navegar","H","toolPan"}};
    int tile=0;
    auto separator=[&]{
        auto *line=new QFrame;line->setProperty("toolSeparator",true);line->setFixedHeight(1);
        toolGrid->addWidget(line,tile++,0);
    };
    auto *lasso=new QToolButton,*wand=new QToolButton;
    lasso->setObjectName("toolLasso");lasso->setText("Laço");
    wand->setObjectName("toolMagicWand");wand->setText("Varinha");
    auto modeIcon=[](bool magic){
        QPixmap pix(36,36);pix.fill(Qt::transparent);pix.setDevicePixelRatio(2);
        QPainter painter(&pix);painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(QColor("#edf6fa"),1.45,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        if(magic){
            painter.drawLine(3,15,12,6);painter.drawLine(10,4,14,8);
            painter.drawLine(13,1,13,3);painter.drawLine(16,5,18,5);painter.drawLine(15,2,17,0);
        }else{
            QPainterPath path;path.moveTo(9,13);path.cubicTo(-3,10,3,1,10,3);path.cubicTo(20,3,16,12,9,13);
            path.cubicTo(4,14,5,17,10,16);painter.drawPath(path);
        }
        painter.end();return QIcon(pix);
    };
    lasso->setIcon(modeIcon(false));wand->setIcon(modeIcon(true));
    lasso->setIconSize(QSize(18,18));wand->setIconSize(QSize(18,18));
    // Both retain their original handlers below. Their placement next to
    // other selection controls makes selection modes discoverable.
    for(const auto &item:items){
        if(item.tool==Tool::Select||item.tool==Tool::Text||item.tool==Tool::Pan)separator();
        auto *b=new QToolButton;b->setObjectName(item.name);b->setText(QString::fromUtf8(item.label));b->setCheckable(true);
        b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);b->setIcon(toolIcon(item.tool));b->setIconSize(QSize(22,22));
        b->setFixedHeight(41);b->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        auto *shortcut=new QAction(this);shortcut->setShortcut(QKeySequence(QString::fromLatin1(item.key)));
        // Single-letter shortcuts belong to the drawing surface, never
        // to a text editor or a numeric input field.
        shortcut->setShortcutContext(Qt::WidgetShortcut);ui->canvas->addAction(shortcut);
        connect(shortcut,&QAction::triggered,b,&QToolButton::click);
        b->setToolTip(QString("%1 (%2)").arg(QString::fromUtf8(item.label),QString::fromLatin1(item.key)));
        if(item.tool==Tool::Bucket)b->setToolTip("Preencher (G)");
        b->setAccessibleName(QString::fromUtf8(item.label));ui->tools->addButton(b,int(item.tool));
        toolGrid->addWidget(b,tile++,0);
        if(item.tool==Tool::Select){
            for(auto *control:{lasso,wand}){
                control->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);control->setFixedHeight(41);control->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
                toolGrid->addWidget(control,tile++,0);
            }
        }
    }
    connect(lasso,&QToolButton::clicked,this,[this,shape]{ui->tools->button(int(Tool::Select))->click();shape->setCurrentIndex(int(CanvasView::SelectionShape::Lasso));});
    connect(wand,&QToolButton::clicked,this,[this,shape]{ui->tools->button(int(Tool::Select))->click();shape->setCurrentIndex(int(CanvasView::SelectionShape::MagicWand));});
    auto *effect=button("Filtros","filterButton");
    // Tool adjuncts remain reachable even when the tool list is scrolled.
    auto *assist=button("Assistências","assistMenu");
    auto *assistMenu=new QMenu(assist);
    auto *guide=assistMenu->addAction("Réguas e perspectiva");
    auto *symmetry=assistMenu->addAction("Simetria");
    assist->setMenu(assistMenu);
    top->insertWidget(top->count()-1,assist);top->insertWidget(top->count()-1,effect);
    railLayout->addStretch();
    connect(guide,&QAction::triggered,this,[this]{if(ui->textEditor){warn("Aplique ou cancele o texto primeiro.");return;}if(auto g=editor::editGuide(this,ui->document->size(),ui->document->guide())){if(ui->document->setGuide(*g))changed();else warn("Geometria da régua inválida.");}});
    connect(symmetry,&QAction::triggered,this,[this]{if(ui->textEditor){warn("Aplique ou cancele o texto primeiro.");return;}if(auto s=editor::editSymmetry(this,ui->document->size(),ui->document->symmetry())){if(ui->document->setSymmetry(*s))changed();else warn("Centro da simetria inválido.");}});
    connect(effect,&QPushButton::clicked,this,[this]{if(ui->textEditor){warn("Aplique ou cancele o texto primeiro.");return;}auto r=editor::chooseFilter(this,*ui->document,[this](const QImage &p){ui->canvas->reload(p);});
        if(r){if(ui->document->applyFilter(*r))changed();else warn("Não foi possível aplicar o efeito.");}});
    ui->canvas->changed=[this]{changed();};
    ui->canvas->picked=[this](QColor c){if(c.isValid())setColor(c);};
    ui->canvas->textRequested=[this](QPointF p){
        const bool insert=ui->placingText;resetTextPlacement();editTextAt(p,insert,true);
    };
    ui->canvas->textPlacementCancelled=[this]{resetTextPlacement();};
    workspace->resized=[this]{QTimer::singleShot(0,this,[this]{positionTextEditor();});};
    ui->canvas->textSelectionChanged=[this]{refresh();};ui->canvas->rejected=[this](QString m){warn(m);};
    auto *optionsStrip=new ContextStrip(optionsContents,workspace);
    optionsStrip->setHeightLimit(76);
    optionsStrip->extentChanged=[workspace]{workspace->positionChrome();};
    connect(ui->tools,&QButtonGroup::idClicked,this,[this,shape,selectionConfig,colorConfig,moveConfig,mode,transform,shapeSize,shapeOpacity,optionsStrip,railScroll](int id){
        if(ui->textEditor){
            ui->tools->button(int(ui->tool))->setChecked(true);
            warn("Aplique ou cancele o texto antes de trocar de ferramenta.");return;
        }
        resetTextPlacement();ui->tool=static_cast<Tool>(id);ui->canvas->setTool(ui->tool);
        if(ui->tool==Tool::Smudge||ui->tool==Tool::Blur||ui->tool==Tool::Special||ui->tool==Tool::Clone) {
            if(!ui->presetsLoaded){
                statusBar()->showMessage("Carregando pincéis nativos…");QApplication::setOverrideCursor(Qt::WaitCursor);
                QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
                try {ui->presetsLoaded=ui->document->initializeBrushPresets();}catch(...){ui->presetsLoaded=false;}
                QApplication::restoreOverrideCursor();
            }
            auto &profile=ui->profile();
            if(profile.id.isEmpty()&&ui->presetsLoaded) {
                const QString target=ui->tool==Tool::Clone?"Clone Tool":ui->tool==Tool::Special?"Distort Move":ui->tool==Tool::Blur?"Blender Blur":"Blender Basic";
                const QString engine=ui->tool==Tool::Clone?"duplicate":ui->tool==Tool::Special?"deformbrush":"colorsmudge";
                for(const auto &preset:ui->document->brushPresets()) {
                    QString name=preset.name;name.replace('_',' ');
                    if(preset.engine==engine&&name.contains(target,Qt::CaseInsensitive)){
                        profile.id=preset.id;profile.name=preset.name;break;
                    }
                }
                if(profile.id.isEmpty())profile.name="Preset indisponível";
            }
        }
        applyBrushProfile();
        ui->brushOptions->setVisible(CanvasView::usesBrush(ui->tool));
        ui->bucketOptions->setVisible(ui->tool==Tool::Bucket||ui->tool==Tool::Picker);
        ui->selectionOptions->setVisible(ui->tool==Tool::Select||ui->tool==Tool::Move);
        selectionConfig->setVisible(ui->tool==Tool::Select);
        colorConfig->setVisible(ui->tool==Tool::Select&&(shape->currentIndex()==int(CanvasView::SelectionShape::MagicWand)||
            shape->currentIndex()==int(CanvasView::SelectionShape::SimilarColor)));
        moveConfig->setVisible(ui->tool==Tool::Move);
        transform->setVisible(ui->tool==Tool::Select||(ui->tool==Tool::Move&&mode->currentIndex()==0));
        ui->textOptions->setVisible(ui->tool==Tool::Text);
        ui->shapeOptions->setVisible(ui->tool==Tool::Shape);
        ui->gradientOptions->setVisible(ui->tool==Tool::Gradient);
        ui->panelOptions->setVisible(ui->tool==Tool::ComicPanel);
        ui->nodeOptions->setVisible(ui->tool==Tool::VectorNodes);
        ui->curveOptions->setVisible(ui->tool==Tool::Bezier);
        if(ui->tool==Tool::Shape){ui->canvas->brush.size=shapeSize->value();ui->canvas->brush.opacity=shapeOpacity->value();}
        if(ui->tool==Tool::Move) statusBar()->showMessage(mode->currentIndex()==0?
            "Centro move; lados esticam um eixo; cantos escalam; círculo gira.":
            "Arraste os pontos; Enter aplica, Esc cancela.",5000);
        else statusBar()->showMessage("Ferramenta: "+ui->tools->checkedButton()->text(),1800);
        ui->activeTool->setText(ui->tools->checkedButton()->text());
        if(auto *toggle=findChild<QPushButton*>("swapBrushEraser"))
            toggle->setIcon(toolIcon(ui->tool==Tool::Eraser?Tool::Brush:Tool::Eraser));
        if(railScroll->isVisible())railScroll->ensureWidgetVisible(ui->tools->checkedButton(),0,8);
        optionsStrip->horizontalScrollBar()->setValue(0);
        optionsStrip->recalculate();
        ui->canvas->setFocus();
    });
    // The workspace owns a true overlay; its footprint never enters the canvas layout.
    auto *panel=new QWidget(workspace);panel->setObjectName("sidePanel");
    workspace->setInspector(panel);panel->hide();
    auto *side=new QVBoxLayout(panel);side->setContentsMargins(6,6,6,6);side->setSpacing(4);
    // The overlay must never derive an implicit minimum from its contents.
    // Its scroll areas handle overflow at the size chosen by the workspace.
    side->setSizeConstraint(QLayout::SetNoConstraint);
    auto *focusMode=button("Foco","focusMode");focusMode->setCheckable(true);focusMode->setShortcut(QKeySequence("F11"));
    focusMode->setToolTip("Ocultar ou mostrar ferramentas, camadas e controles inferiores (F11)");top->insertWidget(top->count()-1,focusMode);
    auto *layerToggle=button("Camadas","toggleLayers");ui->layerToggle=layerToggle;
    layerToggle->setCheckable(true);layerToggle->setChecked(false);layerToggle->setShortcut(QKeySequence("F7"));
    layerToggle->setMinimumWidth(116);
    layerToggle->setToolTip("Mostrar camadas e histórico (F7)");
    bottom->addWidget(undoButton);bottom->addWidget(redoButton);bottom->addStretch(1);
    bottom->addWidget(layerToggle);bottom->addStretch(1);bottom->addWidget(galleryButton);
    auto *actionStrip=new ContextStrip(actionBar,workspace);actionStrip->setObjectName("actionStrip");
    actionStrip->extentChanged=[workspace]{workspace->positionChrome();};
    workspace->setChrome(ui->canvas,railScroll,optionsStrip,actionStrip);
    auto *commandStrip=new ContextStrip(context);commandStrip->setObjectName("commandStrip");
    outer->insertWidget(0,commandStrip);
    auto *tabs=new QTabWidget;side->addWidget(tabs,1);
    auto *closeInspector=button("×","closeLayerPanel");closeInspector->setToolTip("Fechar painel");closeInspector->setAccessibleName("Fechar painel");
    closeInspector->setFixedWidth(32);tabs->setCornerWidget(closeInspector,Qt::TopRightCorner);
    connect(closeInspector,&QPushButton::clicked,layerToggle,[layerToggle]{layerToggle->setChecked(false);});
    connect(layerToggle,&QPushButton::toggled,this,[this,panel,focusMode,workspace](bool enabled){
        const bool show=enabled&&!focusMode->isChecked();
        if(show)workspace->positionInspector();
        panel->setVisible(show);
        if(show){
            workspace->positionInspector();panel->raise();
            if(ui->textEditor)ui->textEditor->raise();
        }else if(!ui->textEditor)ui->canvas->setFocus();
    });
    connect(focusMode,&QPushButton::toggled,this,[this,railScroll,panel,layerToggle,optionsStrip,actionStrip,workspace](bool enabled){
        ui->canvas->cancelGesture();workspace->setFocused(enabled);railScroll->setVisible(!enabled);
        optionsStrip->setVisible(!enabled);actionStrip->setVisible(!enabled);layerToggle->setEnabled(!enabled);
        panel->setVisible(!enabled&&layerToggle->isChecked());
        if(panel->isVisible()){workspace->positionInspector();panel->raise();if(ui->textEditor)ui->textEditor->raise();}
        if(!enabled&&ui->tools->checkedButton())railScroll->ensureWidgetVisible(ui->tools->checkedButton(),0,8);
        if(!ui->textEditor)ui->canvas->setFocus();
        positionTextEditor();
    });
    auto *layerPage=new QWidget;layerPage->setObjectName("layerPage");auto *layerLayout=new QVBoxLayout(layerPage);layerLayout->setContentsMargins(5,5,5,5);
    auto *layerScroll=new QScrollArea;layerScroll->setObjectName("layerPageScroll");
    layerScroll->setWidgetResizable(true);layerScroll->setFrameShape(QFrame::NoFrame);
    layerScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    layerScroll->setWidget(layerPage);tabs->addTab(layerScroll,"Camadas");
    ui->layers=new LayerList;ui->layers->setObjectName("layerList");ui->layers->setIconSize(QSize(44,44));ui->layers->setMinimumHeight(120);
    ui->layers->setWordWrap(false);
    ui->layers->setToolTip("Clique no olho para mostrar/ocultar. Arraste a alça à direita para reordenar.");
    layerLayout->addWidget(ui->layers,1);
    auto *row=new QHBoxLayout;row->setSpacing(4);layerLayout->addLayout(row);
    auto *add=button("+ Pintura","addLayer"),*rename=button("Nome","renameLayer"),*del=button("−","removeLayer");ui->remove=del;
    auto *vectorAdd=button("+ Vetor","addVectorLayer"),*more=button("⋯","layerMore");
    ui->raise=button("↑","raiseLayer");ui->lower=button("↓","lowerLayer");
    auto *duplicate=button("Duplicar","duplicateLayer"),*clearPixelsButton=button("Limpar","clearLayer");ui->clearLayer=clearPixelsButton;
    // Keep the same command handlers for older callers/shortcuts, while
    // grouping secondary actions in a compact menu and the row context menu.
    for(auto *b:{rename,ui->raise,ui->lower,duplicate,clearPixelsButton}){b->setParent(layerPage);b->hide();}
    for(auto *b:{add,vectorAdd,del,more})row->addWidget(b);
    add->setToolTip("Nova camada de pintura");vectorAdd->setToolTip("Nova camada vetorial");
    del->setToolTip("Excluir camada selecionada");del->setAccessibleName("Excluir camada");
    more->setToolTip("Operações da camada selecionada");more->setAccessibleName("Mais operações de camada");
    auto *layerMenu=new QMenu(more);more->setMenu(layerMenu);
    auto bindLayerAction=[&](const QString &label,const char *name,QPushButton *target){
        auto *action=layerMenu->addAction(label);action->setObjectName(name);
        connect(action,&QAction::triggered,target,&QPushButton::click);return action;
    };
    bindLayerAction("Renomear","layerRenameAction",rename);
    bindLayerAction("Duplicar","layerDuplicateAction",duplicate);
    ui->raiseAction=bindLayerAction("Subir","layerRaiseAction",ui->raise);
    ui->lowerAction=bindLayerAction("Descer","layerLowerAction",ui->lower);
    layerMenu->addSeparator();
    ui->clearAction=bindLayerAction("Limpar pixels","layerClearAction",clearPixelsButton);
    ui->rasterizeAction=layerMenu->addAction("Rasterizar vetores…");ui->rasterizeAction->setObjectName("layerRasterizeAction");
    connect(ui->rasterizeAction,&QAction::triggered,this,[this]{
        const int i=ui->document->activeLayer();if(!ui->document->isTextLayer(i))return;
        if(QMessageBox::question(this,"Rasterizar","O texto e as formas deixarão de ser editáveis. Continuar?",QMessageBox::Yes|QMessageBox::No,QMessageBox::No)==QMessageBox::Yes&&ui->document->rasterizeTextLayer(i))changed();
    });
    ui->layers->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(ui->layers,&QListWidget::customContextMenuRequested,this,[this,layerMenu](const QPoint &point){
        if(auto *hit=ui->layers->itemAt(point)){
            const int row=ui->layers->row(hit);ui->layers->setCurrentRow(row);
            layerMenu->popup(ui->layers->viewport()->mapToGlobal(point));
        }
    });
    connect(duplicate,&QPushButton::clicked,this,[this]{if(ui->document->duplicateLayer(ui->document->activeLayer()))changed();else warn("Não foi possível duplicar a camada.");});
    connect(clearPixelsButton,&QPushButton::clicked,this,[this]{if(ui->document->clearLayerPixels(ui->document->activeLayer()))changed();else warn("Selecione uma camada raster sem bloqueio alfa.");});
    connect(vectorAdd,&QPushButton::clicked,this,[this]{
        if(ui->document->addVectorLayer("Vetorial"))changed();
    });
    ui->textObjects=new QComboBox;ui->textObjects->setObjectName("textObjects");
    ui->textObjects->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    ui->textObjects->setMinimumContentsLength(12);layerLayout->addWidget(ui->textObjects);
    auto *objectRow=new QHBoxLayout;layerLayout->addLayout(objectRow);
    ui->textEdit=button("Editar texto","editText");objectRow->addWidget(ui->textEdit,1);
    ui->deleteText=button("Excluir","deleteTextObject");objectRow->addWidget(ui->deleteText);
    ui->selectInterior=button("Selecionar interior","selectShapeInterior");layerLayout->addWidget(ui->selectInterior);
    connect(ui->selectInterior,&QPushButton::clicked,this,[this]{
        const int layer=ui->document->activeLayer();
        if(ui->document->selectGeometryInterior(layer,ui->document->selectedTextObject(layer)))changed();
        else warn("Escolha uma forma fechada.");
    });
    connect(ui->textObjects,qOverload<int>(&QComboBox::activated),this,[this](int i){
        closeTextEditor();ui->document->selectTextObject(ui->document->activeLayer(),i);refresh();
    });
    connect(ui->deleteText,&QPushButton::clicked,this,[this]{
        closeTextEditor();const int i=ui->document->activeLayer();
        if(ui->document->removeTextObject(i,ui->document->selectedTextObject(i)))changed();
    });ui->visible=new QCheckBox("Visível");ui->alpha=new QCheckBox("Alfa");ui->clip=new QCheckBox("Recorte");
    ui->visible->setObjectName("layerVisible");ui->alpha->setObjectName("alphaLock");ui->clip->setObjectName("layerClip");
    ui->alpha->setToolTip("Bloquear alfa da camada de pintura");ui->clip->setToolTip("Recortar à composição das camadas inferiores");
    auto *flags=new QHBoxLayout;flags->setSpacing(5);flags->addWidget(ui->visible);flags->addWidget(ui->alpha);flags->addWidget(ui->clip);layerLayout->addLayout(flags);
    auto *properties=new QFormLayout;layerLayout->addLayout(properties);
    ui->layerOpacity=spin(0,100,100,"%");ui->layerOpacity->setObjectName("layerOpacity");ui->layerOpacity->setMaximumWidth(70);
    ui->layerOpacitySlider=new QSlider(Qt::Horizontal);ui->layerOpacitySlider->setRange(0,100);ui->layerOpacitySlider->setValue(100);
    ui->layerOpacitySlider->setObjectName("layerOpacitySlider");ui->layerOpacitySlider->setToolTip("Ajustar opacidade; solte para aplicar uma edição no histórico");
    ui->layerOpacitySlider->setAccessibleName("Opacidade da camada");
    auto *opacityRow=new QHBoxLayout;opacityRow->addWidget(ui->layerOpacitySlider,1);opacityRow->addWidget(ui->layerOpacity);
    properties->addRow("Opacidade",opacityRow);
    ui->blend=new QComboBox;ui->blend->setObjectName("blendMode");
    ui->blend->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);ui->blend->setMinimumContentsLength(14);properties->addRow("Mesclagem",ui->blend);
    auto *historyPage=new QWidget;historyPage->setObjectName("historyPage");auto *historyLayout=new QVBoxLayout(historyPage);ui->history=new QListWidget;ui->history->setObjectName("historyList");historyLayout->addWidget(ui->history);
    tabs->addTab(historyPage,"Histórico");
    connect(add,&QPushButton::clicked,this,[this]{if(ui->document->addLayer(QString("Camada %1").arg(ui->document->layers().size()+1)))changed();});
    connect(rename,&QPushButton::clicked,this,[this]{int i=ui->document->activeLayer();bool ok=false;auto n=QInputDialog::getText(this,"Renomear camada","Nome",QLineEdit::Normal,ui->document->layers()[i].name,&ok);if(ok){if(ui->document->renameLayer(i,n))changed();else warn("Nome inválido.");}});
    connect(del,&QPushButton::clicked,this,[this]{if(ui->document->removeLayer(ui->document->activeLayer()))changed();else warn("Mantenha pelo menos uma camada de pintura.");});
    connect(ui->raise,&QPushButton::clicked,this,[this]{int i=ui->document->activeLayer();if(ui->document->moveLayer(i,i+1))changed();});
    connect(ui->lower,&QPushButton::clicked,this,[this]{int i=ui->document->activeLayer();if(ui->document->moveLayer(i,i-1))changed();});
    ui->layers->toggleVisibility=[this](int row){
        if(ui->textEditor){warn("Aplique ou cancele o texto antes de alterar camadas.");return;}
        const auto layers=ui->document->layers();const int index=layers.size()-1-row;
        if(index>=0&&index<layers.size()&&ui->document->setLayerVisible(index,!layers[index].visible))changed();
    };
    ui->layers->moveRow=[this](int from,int to){
        if(ui->textEditor){warn("Aplique ou cancele o texto antes de alterar camadas.");return;}
        const int last=ui->document->layers().size()-1;
        if(from!=to&&ui->document->moveLayer(last-from,last-to))changed();
    };
    connect(ui->layers,&QListWidget::currentRowChanged,this,[this](int row){if(row>=0&&ui->document->selectLayer(ui->document->layers().size()-1-row))refresh(false);});
    connect(ui->layers,&QListWidget::itemDoubleClicked,this,[this,rename](QListWidgetItem*){if(ui->document->isTextLayer(ui->document->activeLayer()))editVectorObject();else rename->click();});
    connect(ui->textEdit,&QPushButton::clicked,this,[this]{editVectorObject();});
    connect(ui->visible,&QCheckBox::toggled,this,[this](bool v){if(ui->document->setLayerVisible(ui->document->activeLayer(),v))changed();else refresh();});
    connect(ui->alpha,&QCheckBox::toggled,this,[this](bool v){if(ui->document->setLayerAlphaLocked(ui->document->activeLayer(),v))changed();else refresh();});
    connect(ui->clip,&QCheckBox::toggled,this,[this](bool v){if(ui->document->setLayerClipping(ui->document->activeLayer(),v))changed();else refresh();});
    const auto commitOpacity=[this](int value){
        const int index=ui->document->activeLayer();
        if(ui->document->layers()[index].opacity==value)return;
        if(ui->textEditor){
            const QSignalBlocker spinBlock(ui->layerOpacity),sliderBlock(ui->layerOpacitySlider);
            const int opacity=ui->document->layers()[index].opacity;
            ui->layerOpacity->setValue(opacity);ui->layerOpacitySlider->setValue(opacity);
            warn("Aplique ou cancele o texto antes de alterar camadas.");return;
        }
        if(ui->document->setLayerOpacity(index,value))changed();else refresh();
    };
    connect(ui->layerOpacity,qOverload<int>(&QSpinBox::valueChanged),this,[this](int value){
        const QSignalBlocker block(ui->layerOpacitySlider);ui->layerOpacitySlider->setValue(value);
    });
    connect(ui->layerOpacity,&QSpinBox::editingFinished,this,[this,commitOpacity]{commitOpacity(ui->layerOpacity->value());});
    connect(ui->layerOpacitySlider,&QSlider::valueChanged,this,[this,commitOpacity](int value){
        {const QSignalBlocker block(ui->layerOpacity);ui->layerOpacity->setValue(value);}
        if(!ui->layerOpacitySlider->isSliderDown())commitOpacity(value);
    });
    connect(ui->layerOpacitySlider,&QSlider::sliderReleased,this,[this,commitOpacity]{commitOpacity(ui->layerOpacitySlider->value());});
    connect(ui->blend,qOverload<int>(&QComboBox::currentIndexChanged),this,[this](int i){if(i>=0&&ui->document->setLayerBlend(ui->document->activeLayer(),ui->blend->itemData(i).toString()))changed();else refresh();});
    connect(ui->history,&QListWidget::currentRowChanged,this,[this](int row){if(row>=0&&ui->document->goToHistory(row)){changed();}});
    auto *file=documentMenu->addMenu("Arquivo");auto *edit=documentMenu->addMenu("Editar");auto *layer=documentMenu->addMenu("Camada");
    menuBar()->hide();
    auto action=[this,root](QMenu *menu,const QString &label,const QKeySequence &keys,const std::function<void()> &fn){
        auto *a=menu->addAction(label);a->setShortcut(keys);
        // Register window shortcuts even when the compact document menu is closed.
        if(!keys.isEmpty()){root->addAction(a);a->setShortcutContext(Qt::WindowShortcut);}
        const bool layerAction=menu->title()=="Camada";
        connect(a,&QAction::triggered,this,[this,fn,layerAction]{if(ui->pages->currentWidget()!=ui->workspacePage)return;
            if(layerAction&&ui->textEditor){warn("Aplique ou cancele o texto antes de alterar camadas.");return;}fn();});return a;};
    action(file,"Novo",QKeySequence::New,[this]{newProject();});
    action(file,"Abrir projeto",QKeySequence::Open,[this]{openProject();});
    action(file,"Abrir imagem",{},[this]{openImage();});
    auto *saveAction=action(file,"Salvar projeto",QKeySequence::Save,[this]{saveProject();});
    saveAction->setParent(this);saveAction->setObjectName("saveProjectAction");
    action(file,"Salvar como",QKeySequence::SaveAs,[this]{saveProject(true);});
    action(file,"Exportar imagem",QKeySequence("Ctrl+Shift+E"),[this]{exportImage();});
    action(file,"Importar como camada",{},[this]{if(ui->textEditor){warn("Aplique ou cancele o texto primeiro.");return;}auto p=QFileDialog::getOpenFileName(this,"Importar camada",{},"Imagens (*.png *.jpg *.jpeg *.webp *.psd)");if(p.isEmpty())return;QString e;QStringList w;if(ui->document->importImageLayer(p,{},&e,&w)){changed();if(!w.isEmpty())warn(w.join("\n"));}else warn(e);});
    action(edit,"Recortar pixels",QKeySequence::Cut,[this]{copyPixels(false,true);});
    action(edit,"Copiar pixels",QKeySequence::Copy,[this]{copyPixels();});
    action(edit,"Copiar composição",QKeySequence("Ctrl+Shift+C"),[this]{copyPixels(true);});
    auto *pasteAction=action(edit,"Colar como camada",QKeySequence("Ctrl+V"),[this]{pastePixels();});
    pasteAction->setParent(this);pasteAction->setObjectName("pastePixelsAction");
    pasteAction->setShortcuts({QKeySequence("Ctrl+V"),QKeySequence("Shift+Insert")});
    action(file,"Galeria de projetos",{},[this]{showGallery();});
    ui->undo=action(edit,"Desfazer",QKeySequence::Undo,[this]{if(ui->textEditor){warn("Aplique ou cancele o texto antes de desfazer o documento.");return;}if(ui->document->undo())changed();});
    ui->redo=action(edit,"Refazer",QKeySequence::Redo,[this]{if(ui->textEditor){warn("Aplique ou cancele o texto antes de refazer o documento.");return;}if(ui->document->redo())changed();});
    connect(undoButton,&QPushButton::clicked,ui->undo,&QAction::trigger);connect(redoButton,&QPushButton::clicked,ui->redo,&QAction::trigger);
    connect(ui->undo,&QAction::changed,this,[this,undoButton]{undoButton->setEnabled(ui->undo->isEnabled());});
    connect(ui->redo,&QAction::changed,this,[this,redoButton]{redoButton->setEnabled(ui->redo->isEnabled());});
    action(layer,"Nova camada de pintura",{},[add]{add->click();});
    action(layer,"Nova camada vetorial",{},[vectorAdd]{vectorAdd->click();});
    action(layer,"Duplicar camada",{},[duplicate]{duplicate->click();});
    action(layer,"Limpar pixels",{},[clearPixelsButton]{clearPixelsButton->click();});
    action(layer,"Novo texto",{},[this]{armTextPlacement();});
    action(layer,"Rasterizar vetores",{},[this]{ui->rasterizeAction->trigger();});
    auto *zoomOut=button("−","zoomOut"),*zoomIn=button("+","zoomIn"),*fit=button("Ajustar","fitCanvas");
    zoomOut->setToolTip("Diminuir zoom");zoomIn->setToolTip("Aumentar zoom");fit->setToolTip("Enquadrar toda a obra");
    zoomOut->setFixedWidth(30);zoomIn->setFixedWidth(30);
    ui->zoomLabel=new QLabel;ui->zoomLabel->setObjectName("zoomPercent");ui->zoomLabel->setMinimumWidth(38);ui->zoomLabel->setAlignment(Qt::AlignCenter);
    ui->info=new QLabel;
    for(auto *widget:QList<QWidget*>{zoomOut,ui->zoomLabel,zoomIn,fit})top->insertWidget(top->count()-1,widget);
    statusBar()->setSizeGripEnabled(false);statusBar()->addWidget(ui->info,1);
    commandStrip->recalculate();
    ui->canvas->zoomChanged=[this]{ui->zoomLabel->setText(QString("%1%").arg(qRound(ui->canvas->zoom()*100)));};
    connect(zoomOut,&QPushButton::clicked,this,[this]{ui->canvas->setZoom(ui->canvas->zoom()/1.25);});connect(zoomIn,&QPushButton::clicked,this,[this]{ui->canvas->setZoom(ui->canvas->zoom()*1.25);});connect(fit,&QPushButton::clicked,ui->canvas,&CanvasView::fitCanvas);
    auto *recovery=new QTimer(this);recovery->setInterval(120000);
    connect(recovery,&QTimer::timeout,this,[this]{if(ui->dirty&&!ui->path.isEmpty()){QString error;if(!ui->document->saveRecovery(ui->path,&error))warn("Recuperação: "+error);}});recovery->start();
    ui->canvas->setDocument(ui->document.get());ui->tools->button(int(Tool::Brush))->click();setColor(Qt::black);refresh();
    if(startInGallery){showGallery();ui->gallery->showHome();}
}
void EditorWindow::warn(const QString &message){statusBar()->showMessage(message,9000);}
void EditorWindow::changed(){ui->dirty=true;refresh();}
void EditorWindow::refresh(bool rebuildLayerRows){
    if(ui->textEditor){closeTextEditor();warn("Rascunho de texto cancelado pela mudança de documento ou camada.");}
    resetTextPlacement();
    const QSignalBlocker l(ui->layers),h(ui->history),v(ui->visible),a(ui->alpha),c(ui->clip),o(ui->layerOpacity),b(ui->blend),s(ui->layerOpacitySlider);
    const auto layers=ui->document->layers();const int index=ui->document->activeLayer();
    // A selection change need not recreate the item currently handling the mouse event.
    if(rebuildLayerRows){
        const bool sameCount=ui->layers->count()==layers.size();
        const int scroll=ui->layers->verticalScrollBar()->value();
        ui->layers->resetGesture();ui->layers->clear();
        for(int i=layers.size()-1;i>=0;--i){
            const auto &layer=layers[i];
            auto *item=new QListWidgetItem(layerIcon(ui->document->layerThumbnail(i,QSize(44,44))),
                (layer.text?QString("V  [%1] ").arg(ui->document->textObjectCount(i)):QString())+layer.name+(layer.visible?QString():QStringLiteral("  (oculta)")),ui->layers);
            const auto kind=layer.text?QString("Vetorial — %1 objetos").arg(ui->document->textObjectCount(i)):QString("Pintura");
            const auto details=QString("%1 • %2% • %3").arg(kind).arg(layer.opacity).arg(layer.blend);
            item->setData(LayerList::NameRole,layer.name);
            item->setData(LayerList::VisibleRole,layer.visible);
            item->setData(LayerList::SummaryRole,QString("%1% · %2").arg(layer.opacity).arg(blendLabel(layer.blend)));
            QStringList flags{layer.text?QString("Vetor · %1 obj.").arg(ui->document->textObjectCount(i)):QStringLiteral("Pintura")};
            if(layer.alphaLocked)flags.append("Alfa");
            if(layer.alphaInherited)flags.append("Recorte");
            item->setData(LayerList::FlagsRole,flags.join(" · "));
            item->setToolTip(layer.name+"\n"+details+"\n"+flags.join(" · ")+"\n"+(layer.text?"Duplo clique para editar o objeto selecionado":"Duplo clique para renomear"));
        }
        ui->layers->setCurrentRow(layers.size()-1-index);
        ui->layers->doItemsLayout();
        if(sameCount)ui->layers->verticalScrollBar()->setValue(scroll);else ui->layers->scrollToItem(ui->layers->currentItem());
    }
    const auto &layer=layers[index];ui->visible->setChecked(layer.visible);ui->alpha->setChecked(layer.alphaLocked);
    ui->alpha->setEnabled(!layer.text);ui->clip->setChecked(layer.alphaInherited);ui->clip->setEnabled(index>0);
    ui->layerOpacity->setValue(layer.opacity);ui->layerOpacitySlider->setValue(layer.opacity);if(ui->blend->count()==0){
        for(const auto &mode:ui->document->blendModes())ui->blend->addItem(blendLabel(mode),mode);
    }
    ui->blend->setCurrentIndex(ui->blend->findData(layer.blend));
    ui->textEdit->setVisible(layer.text);ui->deleteText->setVisible(layer.text);
    ui->textObjects->setVisible(layer.text);
    {
        const QSignalBlocker objects(ui->textObjects);ui->textObjects->clear();
        for(int j=0;j<ui->document->textObjectCount(index);++j) {
            const auto text=ui->document->textObject(index,j);
            QString label;
            if(text)label=text->content.simplified().left(30);
            else if(const auto geometry=ui->document->geometryObject(index,j)) {
                const QStringList names={"Linha","Retângulo","Elipse","Triângulo","Losango","Estrela","Retângulo arredondado","Polígono","Bézier"};
                label=names.value(int(geometry->shape),"Forma");
            }
            ui->textObjects->addItem(QString("%1. %2").arg(j+1).arg(label.isEmpty()?"Texto vazio":label));
        }
        ui->textObjects->setCurrentIndex(ui->document->selectedTextObject(index));
        const int selected=ui->document->selectedTextObject(index);
        ui->textEdit->setText(ui->document->geometryObject(index,selected)?"Editar forma":selected>=0?"Editar texto":"+ Texto");
        ui->deleteText->setEnabled(ui->textObjects->currentIndex()>=0);
        const auto geometry=ui->document->geometryObject(index,selected);
        ui->selectInterior->setVisible(geometry&&rebuild::Document::geometryClosed(*geometry));
    }refreshTextActions();ui->raise->setEnabled(index<layers.size()-1);ui->lower->setEnabled(index>0);
    ui->remove->setEnabled(layers.size()>1);
    ui->raiseAction->setEnabled(ui->raise->isEnabled());ui->lowerAction->setEnabled(ui->lower->isEnabled());
    ui->clearLayer->setEnabled(!layer.text&&!layer.alphaLocked);ui->clearAction->setEnabled(ui->clearLayer->isEnabled());
    ui->rasterizeAction->setEnabled(layer.text);
    ui->history->clear();ui->history->addItem("Estado inicial");
    for(const auto &entry:ui->document->history()){
        auto *item=new QListWidgetItem(entry.label,ui->history);
        if(!entry.applied)item->setForeground(QColor("#8797a5"));
    }
    ui->history->setCurrentRow(ui->document->historyIndex());
    ui->undo->setEnabled(ui->document->canUndo());ui->redo->setEnabled(ui->document->canRedo());
    const QString name=ui->path.isEmpty()?"Sem título":editor::GalleryPage::displayName(ui->path);
    setWindowTitle(name+(ui->dirty?" *":"")+" — Rebuild Studio");
    ui->documentTitle->setText(name+(ui->dirty?" •":""));
    ui->documentTitle->setToolTip(name);
    ui->info->setText(QString("%1 × %2  ·  %3 camadas").arg(ui->document->size().width()).arg(ui->document->size().height()).arg(layers.size()));
    ui->layerToggle->setText(QString("Camadas · %1").arg(layers.size()));
    ui->canvas->reload();
}
void EditorWindow::setColor(QColor color){
    if(!color.isValid())return;ui->canvas->brush.color=color;ui->canvas->update();
    ui->color->setIcon(swatch(color));ui->color->setToolTip("Cor atual: "+color.name(QColor::HexArgb)+" — clique para alterar");
    if(auto *favorite=findChild<QPushButton*>("favoriteColor"))
        favorite->setText(ui->favoriteColors.contains(color.name(QColor::HexArgb))?QStringLiteral("★"):QStringLiteral("☆"));
    const auto str=color.name(QColor::HexArgb);ui->recentColors.removeAll(str);ui->recentColors.prepend(str);
    while(ui->recentColors.size()>12)ui->recentColors.removeLast();
    const QSignalBlocker blocker(ui->colors);ui->colors->clear();
    for(const auto &value:ui->favoriteColors)ui->colors->addItem(swatch(QColor(value)),"★ "+value,value);
    for(const auto &value:ui->recentColors)if(!ui->favoriteColors.contains(value))ui->colors->addItem(swatch(QColor(value)),value,value);
    ui->colors->setCurrentIndex(ui->colors->findData(str));
}
void EditorWindow::closeTextEditor(){
    if(!ui->textEditor)return;
    auto *panel=ui->textEditor;ui->textEditor=nullptr;
    panel->hide();panel->deleteLater();ui->canvas->reload();refreshTextActions();
}
void EditorWindow::armTextPlacement(){
    if(ui->textEditor){warn("Aplique ou cancele o texto antes de inserir outro.");return;}
    if(ui->tool!=Tool::Text)ui->tools->button(int(Tool::Text))->click();
    ui->placingText=true;
    {const QSignalBlocker block(ui->newText);ui->newText->setChecked(true);}
    ui->canvas->setFocus();statusBar()->showMessage("Clique no ponto do novo texto. Esc cancela a inserção.");
}
void EditorWindow::resetTextPlacement(){
    if(!ui->placingText)return;
    ui->placingText=false;
    {const QSignalBlocker block(ui->newText);ui->newText->setChecked(false);}
    statusBar()->clearMessage();
}
void EditorWindow::refreshTextActions(){
    const int layer=ui->document->activeLayer(),object=ui->document->selectedTextObject(layer);
    const QSignalBlocker block(ui->textContextObjects);ui->textContextObjects->clear();
    for(int i=0;i<ui->document->textObjectCount(layer);++i){
        if(const auto text=ui->document->textObject(layer,i))
            ui->textContextObjects->addItem(QString("%1. %2").arg(i+1).arg(text->content.simplified().left(36)),i);
    }
    ui->textContextObjects->setCurrentIndex(ui->textContextObjects->findData(object));
    const bool ready=!ui->textEditor;
    if(auto *inspector=findChild<QWidget*>("sidePanel"))inspector->setEnabled(ready);
    ui->newText->setEnabled(ready);
    ui->textContextObjects->setEnabled(ready&&ui->textContextObjects->count()>0);
    const bool selected=ready&&ui->document->textObject(layer,object).has_value();
    for(auto *b:{ui->contextEditText,ui->contextMoveText,ui->contextDuplicateText,ui->contextDeleteText})b->setEnabled(selected);
    const int last=ui->document->textObjectCount(layer)-1;
    ui->contextOrderText->setEnabled(selected&&last>0);
    ui->objectFront->setEnabled(selected&&object<last);
    ui->objectForward->setEnabled(ui->objectFront->isEnabled());
    ui->objectBack->setEnabled(selected&&object>0);
    ui->objectBackward->setEnabled(ui->objectBack->isEnabled());
}
void EditorWindow::positionTextEditor(){
    if(!ui->textEditor||!ui->canvas)return;
    auto *panel=ui->textEditor;
    const QRect work=ui->canvas->contentsRect();
    const auto anchor=ui->canvas->canvasRect().topLeft()+ui->textAnchor*ui->canvas->zoom()-QPointF(work.topLeft());
    const int w=qMin(384,qMax(0,work.width()-12));
    const int h=qMin(360,qMax(0,work.height()-12));
    // Keep the insertion point on the other side of the editor whenever
    // possible. The panel is re-clamped when the window or focus mode changes.
    const int x=anchor.x()>work.width()/2.0?6:work.width()-w-6;
    const int y=qBound(6,qRound(anchor.y()),qMax(6,work.height()-h-6));
    panel->setGeometry(work.x()+x,work.y()+y,w,h);
}
void EditorWindow::editVectorObject() {
    const int layer=ui->document->activeLayer(),object=ui->document->selectedTextObject(layer);
    auto geometry=ui->document->geometryObject(layer,object);
    if(!geometry){editTextAt({});return;}
    closeTextEditor();
    QDialog dialog(this);dialog.setWindowTitle("Propriedades da forma");dialog.setObjectName("geometryEditor");
    QFormLayout form(&dialog);
    QComboBox type;type.addItems({"Linha","Retângulo","Elipse","Triângulo","Losango","Estrela","Retângulo arredondado"});if(geometry->shape==rebuild::DrawingShape::Polygon||geometry->shape==rebuild::DrawingShape::Bezier){
        type.addItems({"Polígono","Bézier"});type.setEnabled(false);
    }
    type.setCurrentIndex(int(geometry->shape));
    QDoubleSpinBox width;width.setRange(0,512);width.setValue(geometry->strokeWidth);width.setSuffix(" px");
    QPushButton fillColor("Alterar"),strokeColor("Alterar");fillColor.setIcon(swatch(geometry->fill));strokeColor.setIcon(swatch(geometry->stroke));
    const auto choose=[&](QPushButton &button,QColor &color){
        const auto chosen=QColorDialog::getColor(color,&dialog,"Cor da forma",QColorDialog::ShowAlphaChannel);
        if(chosen.isValid()){color=chosen;button.setIcon(swatch(color));}
    };
    connect(&fillColor,&QPushButton::clicked,&dialog,[&]{choose(fillColor,geometry->fill);});
    connect(&strokeColor,&QPushButton::clicked,&dialog,[&]{choose(strokeColor,geometry->stroke);});
    form.addRow("Forma",&type);form.addRow("Espessura",&width);form.addRow("Preenchimento",&fillColor);form.addRow("Contorno",&strokeColor);
    QCheckBox closedCurve("Fechada");
    if(geometry->shape==rebuild::DrawingShape::Bezier){
        closedCurve.setChecked(geometry->curveClosed);closedCurve.setEnabled(geometry->curveNodes.size()>=3);
        form.addRow("Curva",&closedCurve);
    }
    QDialogButtonBox controls(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
    form.addRow(&controls);connect(&controls,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
    connect(&controls,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    if(dialog.exec()!=QDialog::Accepted)return;
    geometry->shape=rebuild::DrawingShape(type.currentIndex());geometry->strokeWidth=width.value();
    if(geometry->shape==rebuild::DrawingShape::Bezier)geometry->curveClosed=closedCurve.isChecked();
    if(ui->document->setGeometryObject(layer,object,*geometry))changed();
    else warn("Forma inválida.");
}
void EditorWindow::editTextAt(QPointF position,bool forceNew,bool canvasHit){
    if(ui->textEditor){ui->textEditor->raise();ui->textEditor->findChild<QTextEdit*>("canvasTextInput")->setFocus();return;}
    if(ui->tool!=Tool::Text)ui->tools->button(int(Tool::Text))->click();
    const int index=ui->document->activeLayer();
    if(ui->document->isTextLayer(index)&&!ui->document->layers()[index].visible){warn("Mostre a camada vetorial para editar seus textos.");return;}
    int object=forceNew?-1:ui->document->selectedTextObject(index);
    if(canvasHit&&!forceNew)object=ui->document->textObjectAt(index,position,4/ui->canvas->zoom());
    const auto existing=ui->document->textObject(index,object);
    if(!existing)object=-1;
    rebuild::TextSettings initial=existing.value_or(rebuild::TextSettings{});
    if(!existing){
        initial.position=canvasHit||forceNew?position:QPointF(24,48);
        initial.color=ui->canvas->brush.color;
    }else{
        ui->document->selectTextObject(index,object);refresh();
    }
    // An in-canvas, non-modal editing surface, with the geometric transform
    // left to the Move tool. No separate text layer is created on cancel.
    auto *panel=new QFrame(ui->canvas->parentWidget());ui->textEditor=panel;ui->textAnchor=initial.position;refreshTextActions();
    panel->setObjectName("canvasTextEditor");
    panel->setStyleSheet(R"(
QFrame#canvasTextEditor {background:#f3f6f8;border:1px solid #7591a4;border-radius:10px;}
QLabel,QCheckBox {color:#283c49;}
QTabWidget::pane {background:#e8eff3;border:1px solid #c3d1db;}
QTabBar::tab {background:#dce5eb;color:#344a58;padding:7px 10px;}
QTabBar::tab:selected {background:#bcd8e9;color:#203b4e;}
QPushButton {background:#f9fbfc;color:#263845;border:1px solid #b6c7d3;padding:5px 7px;}
QPushButton:hover {background:#d8e8f1;} QPushButton:disabled {color:#92a1ad;background:#e2e9ee;}
QPushButton#applyTextObject {background:#385f7a;color:white;border-color:#385f7a;}
QTextEdit {background:white;color:#172b38;border:1px solid #bbcbd6;border-radius:5px;}
)");
    auto *layout=new QVBoxLayout(panel);layout->setContentsMargins(8,8,8,8);layout->setSpacing(5);
    auto *heading=new QLabel(existing?"Editar objeto de texto":"Novo objeto de texto");layout->addWidget(heading);
    auto *scroll=new QScrollArea;scroll->setObjectName("textEditorScroll");scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);scroll->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
    auto *body=new QWidget;auto *bodyLayout=new QVBoxLayout(body);bodyLayout->setContentsMargins(0,0,0,0);bodyLayout->setSpacing(5);
    scroll->setWidget(body);layout->addWidget(scroll,1);
    auto *input=new QTextEdit;input->setObjectName("canvasTextInput");input->setAcceptRichText(false);
    input->setPlainText(initial.content);input->setPlaceholderText("Digite seu texto…");input->setMinimumHeight(58);input->setMaximumHeight(110);
    for(const auto &span:initial.spans){
        QTextCursor cursor(input->document());cursor.setPosition(span.start);
        cursor.setPosition(span.start+span.length,QTextCursor::KeepAnchor);cursor.mergeCharFormat(spanFormat(span));
    }
    input->document()->clearUndoRedoStacks();
    bodyLayout->addWidget(input,1);
    auto *spanRow=new QHBoxLayout;spanRow->setSpacing(4);
    auto *spanBold=button("Negrito","textSpanBold"),*spanItalic=button("Itálico","textSpanItalic"),
         *spanColor=button("Cor","textSpanColor"),*spanClear=button("Limpar","textSpanClear");
    for(auto *control:{spanBold,spanItalic,spanColor,spanClear}){
        control->setFocusPolicy(Qt::NoFocus);
        control->setToolTip("Aplica apenas ao trecho selecionado no texto");
        spanRow->addWidget(control);
    }
    bodyLayout->addLayout(spanRow);
    const auto selectionControls=[=]{
        for(auto *control:{spanBold,spanItalic,spanColor,spanClear})control->setEnabled(input->textCursor().hasSelection());
    };
    connect(input,&QTextEdit::selectionChanged,panel,selectionControls);selectionControls();
    auto *tabs=new QTabWidget;tabs->setObjectName("textStyleTabs");bodyLayout->addWidget(tabs);
    auto *fontPage=new QWidget;auto *fontLayout=new QFormLayout(fontPage);
    fontLayout->setContentsMargins(6,6,6,6);fontLayout->setSpacing(4);
    tabs->addTab(fontPage,"Fonte");
    auto *font=new QComboBox;font->setObjectName("textFont");font->setEditable(true);
    font->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    font->setMinimumContentsLength(12);font->addItems(ui->document->fontFamilies());font->setCurrentText(initial.fontFamily);
    auto *size=new QDoubleSpinBox;size->setObjectName("textSize");size->setRange(1,512);size->setValue(initial.fontSize);size->setSuffix(" px");
    auto *weight=new QComboBox;weight->setObjectName("textWeight");
    const QStringList weights={"Fina","Extra leve","Leve","Normal","Média","Seminegrito","Negrito","Extra negrito","Pesada"};
    for(int i=0;i<weights.size();++i)weight->addItem(weights[i],(i+1)*100);
    if(weight->findData(initial.fontWeight)<0)weight->addItem(QString::number(initial.fontWeight),initial.fontWeight);
    weight->setCurrentIndex(weight->findData(initial.fontWeight));
    auto *italic=new QCheckBox("Itálico");italic->setObjectName("textItalic");italic->setChecked(initial.italic);
    fontLayout->addRow("Família",font);fontLayout->addRow("Tamanho",size);
    auto *weightRow=new QHBoxLayout;weightRow->addWidget(weight,1);weightRow->addWidget(italic);fontLayout->addRow("Peso",weightRow);

    auto *stylePage=new QWidget;auto *styleLayout=new QFormLayout(stylePage);
    styleLayout->setContentsMargins(6,6,6,6);styleLayout->setSpacing(4);
    tabs->addTab(stylePage,"Aparência");
    auto *fill=button("Cor do texto","textFillColor"),*outline=button("Cor do contorno","textOutlineColor");
    fill->setIcon(swatch(initial.color));outline->setIcon(swatch(initial.outlineColor));
    auto colors=std::make_shared<QPair<QColor,QColor>>(initial.color,initial.outlineColor);
    connect(fill,&QPushButton::clicked,panel,[this,fill,colors]{auto c=QColorDialog::getColor(colors->first,this,"Cor do texto",QColorDialog::ShowAlphaChannel);if(c.isValid()){colors->first=c;fill->setIcon(swatch(c));}});
    connect(outline,&QPushButton::clicked,panel,[this,outline,colors]{auto c=QColorDialog::getColor(colors->second,this,"Cor do contorno",QColorDialog::ShowAlphaChannel);if(c.isValid()){colors->second=c;outline->setIcon(swatch(c));}});
    auto *width=new QDoubleSpinBox;width->setObjectName("textOutlineWidth");width->setRange(0,64);width->setValue(initial.outlineWidth);width->setSuffix(" px");
    styleLayout->addRow(fill);styleLayout->addRow(outline);styleLayout->addRow("Espessura",width);

    auto *paragraphPage=new QWidget;auto *paragraphLayout=new QFormLayout(paragraphPage);
    paragraphLayout->setContentsMargins(6,6,6,6);paragraphLayout->setSpacing(4);
    tabs->addTab(paragraphPage,"Parágrafo");
    auto *align=new QComboBox;align->setObjectName("textAlignment");align->addItems({"Esquerda","Centro","Direita"});align->setCurrentIndex(int(initial.alignment));
    auto *spacing=new QDoubleSpinBox;spacing->setObjectName("textLetterSpacing");spacing->setRange(-128,128);spacing->setValue(initial.letterSpacing);spacing->setSuffix(" px");
    auto *line=new QDoubleSpinBox;line->setObjectName("textLineSpacing");line->setRange(0.5,4);line->setSingleStep(0.1);line->setValue(initial.lineSpacing);
    auto *direction=new QComboBox;direction->setObjectName("textWritingMode");
    direction->addItems({"Horizontal","Vertical ←","Vertical →"});
    direction->setToolTip("Colunas verticais da direita para a esquerda ou da esquerda para a direita");
    direction->setCurrentIndex(int(initial.writingMode));
    const auto alignmentLabels=[=]{
        const bool vertical=direction->currentIndex()!=0;
        align->setItemText(0,vertical?"Início":"Esquerda");
        align->setItemText(2,vertical?"Fim":"Direita");
    };
    connect(direction,qOverload<int>(&QComboBox::currentIndexChanged),panel,alignmentLabels);alignmentLabels();
    paragraphLayout->addRow("Escrita",direction);
    paragraphLayout->addRow("Alinhamento",align);paragraphLayout->addRow("Espaçamento",spacing);paragraphLayout->addRow("Entrelinhas",line);

    auto *backgroundPage=new QWidget;auto *backgroundLayout=new QFormLayout(backgroundPage);
    backgroundLayout->setContentsMargins(6,6,6,6);backgroundLayout->setSpacing(4);
    tabs->addTab(backgroundPage,"Fundo");
    auto *backgroundEnabled=new QCheckBox("Mostrar fundo");backgroundEnabled->setObjectName("textBackgroundEnabled");
    backgroundEnabled->setChecked(initial.backgroundColor.alpha()>0);
    auto backgroundColor=std::make_shared<QColor>(initial.backgroundColor.alpha()>0?initial.backgroundColor:QColor(Qt::white));
    auto *background=button("Cor do fundo","textBackgroundColor");background->setIcon(swatch(*backgroundColor));
    background->setEnabled(backgroundEnabled->isChecked());
    connect(backgroundEnabled,&QCheckBox::toggled,background,&QPushButton::setEnabled);
    connect(background,&QPushButton::clicked,panel,[this,background,backgroundColor]{
        const auto chosen=QColorDialog::getColor(*backgroundColor,this,"Cor do fundo",QColorDialog::ShowAlphaChannel|QColorDialog::DontUseNativeDialog);
        if(chosen.isValid()){*backgroundColor=chosen;background->setIcon(swatch(chosen));}
    });
    auto *marginX=new QDoubleSpinBox; marginX->setObjectName("textMarginX");marginX->setRange(0,512);marginX->setValue(initial.marginX);marginX->setSuffix(" px");
    auto *marginY=new QDoubleSpinBox; marginY->setObjectName("textMarginY");marginY->setRange(0,512);marginY->setValue(initial.marginY);marginY->setSuffix(" px");
    auto *backgroundRow=new QHBoxLayout;backgroundRow->addWidget(backgroundEnabled);backgroundRow->addWidget(background);
    backgroundLayout->addRow(backgroundRow);
    backgroundLayout->addRow("Margem horizontal",marginX);backgroundLayout->addRow("Margem vertical",marginY);
    auto *actions=new QHBoxLayout;layout->addLayout(actions);
    auto *cancel=button("Cancelar","cancelTextObject"),*apply=button("Aplicar","applyTextObject");
    actions->addStretch();actions->addWidget(cancel);actions->addWidget(apply);
    const auto previewFont=[=]{
        QFont f(font->currentText());f.setPixelSize(qBound(10,qRound(size->value()*ui->canvas->zoom()),54));
        f.setWeight(static_cast<QFont::Weight>(weight->currentData().toInt()));f.setItalic(italic->isChecked());input->document()->setDefaultFont(f);
    };
    connect(font,&QComboBox::currentTextChanged,panel,previewFont);
    connect(size,qOverload<double>(&QDoubleSpinBox::valueChanged),panel,previewFont);
    connect(weight,qOverload<int>(&QComboBox::currentIndexChanged),panel,previewFont);connect(italic,&QCheckBox::toggled,panel,previewFont);previewFont();
    connect(cancel,&QPushButton::clicked,panel,[this]{closeTextEditor();ui->canvas->setFocus();});
    const auto settings=[=]{
        auto result=initial;result.content=input->toPlainText();
        result.fontFamily=font->currentText();result.fontSize=size->value();
        result.fontWeight=weight->currentData().toInt();
        result.italic=italic->isChecked();result.color=colors->first;result.outlineColor=colors->second;
        result.outlineWidth=width->value();result.alignment=rebuild::TextAlignment(align->currentIndex());
        result.letterSpacing=spacing->value();result.lineSpacing=line->value();
        result.backgroundColor=backgroundEnabled->isChecked()?*backgroundColor:QColor(Qt::transparent);
        result.marginX=marginX->value();result.marginY=marginY->value();
        result.writingMode=rebuild::TextWritingMode(direction->currentIndex());
        result.spans=textSpans(input->document());
        return result;
    };
    auto *previewTimer=new QTimer(panel);previewTimer->setSingleShot(true);previewTimer->setInterval(160);
    connect(previewTimer,&QTimer::timeout,panel,[=]{
        if(ui->textEditor!=panel)return;
        const auto image=ui->document->previewTextObject(index,object,settings());
        ui->canvas->reload(image);
    });
    const auto schedule=[=]{previewTimer->start();};
    connect(spanBold,&QPushButton::clicked,panel,[=]{
        auto cursor=input->textCursor();if(!cursor.hasSelection())return;
        auto format=cursor.charFormat();rebuild::TextSpan span;
        const int current=format.hasProperty(SpanWeight)?format.intProperty(SpanWeight):weight->currentData().toInt();
        span.weight=current>=700?400:700;cursor.mergeCharFormat(spanFormat(span));schedule();
    });
    connect(spanItalic,&QPushButton::clicked,panel,[=]{
        auto cursor=input->textCursor();if(!cursor.hasSelection())return;
        auto format=cursor.charFormat();rebuild::TextSpan span;
        const bool current=format.hasProperty(SpanItalic)?format.intProperty(SpanItalic)!=0:italic->isChecked();
        span.italic=current?0:1;cursor.mergeCharFormat(spanFormat(span));schedule();
    });
    connect(spanColor,&QPushButton::clicked,panel,[=]{
        auto cursor=input->textCursor();if(!cursor.hasSelection())return;
        rebuild::TextSpan span;span.color=QColorDialog::getColor(colors->first,this,"Cor do trecho",QColorDialog::ShowAlphaChannel|QColorDialog::DontUseNativeDialog);
        if(span.color.isValid()){cursor.mergeCharFormat(spanFormat(span));schedule();}
    });
    connect(spanClear,&QPushButton::clicked,panel,[=]{
        auto cursor=input->textCursor();if(!cursor.hasSelection())return;
        cursor.setCharFormat(QTextCharFormat());schedule();
    });
    connect(direction,qOverload<int>(&QComboBox::currentIndexChanged),panel,schedule);
    connect(input,&QTextEdit::textChanged,panel,schedule);
    connect(font,&QComboBox::currentTextChanged,panel,schedule);
    for(auto *control:{size,width,spacing,line,marginX,marginY})connect(control,qOverload<double>(&QDoubleSpinBox::valueChanged),panel,schedule);
    connect(weight,qOverload<int>(&QComboBox::currentIndexChanged),panel,schedule);connect(italic,&QCheckBox::toggled,panel,schedule);
    connect(align,qOverload<int>(&QComboBox::currentIndexChanged),panel,schedule);
    connect(fill,&QPushButton::clicked,panel,schedule);connect(outline,&QPushButton::clicked,panel,schedule);
    connect(background,&QPushButton::clicked,panel,schedule);connect(backgroundEnabled,&QCheckBox::toggled,panel,schedule);
    connect(apply,&QPushButton::clicked,panel,[=]{
        if(ui->textEditor!=panel||ui->document->activeLayer()!=index){closeTextEditor();return;}
        const auto result=settings();
        if(result.content.trimmed().isEmpty()){warn("Digite um texto ou use Excluir para remover o objeto.");return;}
        const bool ok=existing?(ui->document->selectTextObject(index,object)&&ui->document->setTextLayer(index,result)):
            ui->document->isTextLayer(index)?ui->document->addTextObject(index,result):
            ui->document->addTextLayer("Vetorial",result);
        if(ok){closeTextEditor();changed();ui->canvas->setFocus();}
        else warn("Não foi possível salvar este objeto de texto.");
    });
    auto *acceptKey=new QShortcut(QKeySequence("Ctrl+Return"),panel);acceptKey->setContext(Qt::WidgetWithChildrenShortcut);
    connect(acceptKey,&QShortcut::activated,apply,&QPushButton::click);
    auto *cancelKey=new QShortcut(QKeySequence("Esc"),panel);cancelKey->setContext(Qt::WidgetWithChildrenShortcut);
    connect(cancelKey,&QShortcut::activated,cancel,&QPushButton::click);
    panel->adjustSize();positionTextEditor();
    panel->show();panel->raise();input->setFocus();if(existing)input->selectAll();
}
void EditorWindow::choosePreset(){
    if(!ui->presetsLoaded){
        statusBar()->showMessage("Carregando os recursos nativos de pincel…");
        QApplication::setOverrideCursor(Qt::WaitCursor);
        QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
        try {ui->presetsLoaded=ui->document->initializeBrushPresets();}
        catch(...){QApplication::restoreOverrideCursor();warn("Falha ao carregar os recursos nativos.");return;}
        QApplication::restoreOverrideCursor();
        if(!ui->presetsLoaded){warn("Pincéis nativos indisponíveis; o pincel básico continua disponível.");return;}
    }
    QDialog dialog(this);dialog.setObjectName("brushCatalog");dialog.setWindowTitle("Pincéis");dialog.resize(480,560);auto *layout=new QVBoxLayout(&dialog);
    auto *search=new QLineEdit;search->setObjectName("brushSearch");search->setPlaceholderText("Buscar pelo nome…");search->setClearButtonEnabled(true);layout->addWidget(search);
    auto *scope=new QComboBox;scope->setObjectName("brushScope");scope->addItems({"Todos","Favoritos","Recentes"});layout->addWidget(scope);
    auto *engine=new QComboBox;engine->setObjectName("brushEngine");engine->addItem("Todos os motores",QString());
    const QMap<QString,QString> engineNames{{"paintbrush","Pixel"},{"colorsmudge","Mistura de cores"},
        {"curvebrush","Curva"},{"gridbrush","Grade"},{"hairybrush","Cerdas"},{"hatchingbrush","Hachura"},
        {"sketchbrush","Esboço"},{"spraybrush","Spray"},{"particlebrush","Partículas"},{"deformbrush","Deformação"},
        {"duplicate","Clonagem"},{"filter","Filtro"},{"roundmarker","Marcador rápido"},
        {"experimentbrush","Forma experimental"},{"tangentnormal","Mapa normal"},{"mypaintbrush","MyPaint"}};
    for(auto it=engineNames.cbegin();it!=engineNames.cend();++it)engine->addItem(it.value(),it.key());
    layout->addWidget(engine);
    auto *list=new QListWidget;list->setObjectName("brushList");list->setIconSize(QSize(52,52));layout->addWidget(list,1);
    auto *summary=new QLabel;layout->addWidget(summary);
    auto *favorite=button("Adicionar aos favoritos","brushFavorite");layout->addWidget(favorite);
    auto *actions=new QHBoxLayout;layout->addLayout(actions);
    auto *customize=button("Personalizar","customizeBrush"),*importPreset=button("Importar pincel","importBrushPreset"),*exportPreset=button("Exportar .kpp","exportBrushPreset");
    for(auto *b:{customize,importPreset,exportPreset})actions->addWidget(b);
    auto *buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);layout->addWidget(buttons);
    connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    auto updateActions=[&]{
        auto *item=list->currentItem();
        buttons->button(QDialogButtonBox::Ok)->setEnabled(item!=nullptr);
        const bool native=item&&!item->data(Qt::UserRole).toString().isEmpty();
        favorite->setEnabled(native);customize->setEnabled(native);exportPreset->setEnabled(native);
        favorite->setText(item&&item->data(Qt::UserRole+1).toBool()?"Remover dos favoritos":"Adicionar aos favoritos");
    };
    auto populate=[&](const QString &selected){
        list->clear();
        const auto query=search->text().trimmed();
        if(ui->tool!=Tool::Smudge && ui->tool!=Tool::Blur && ui->tool!=Tool::Special && ui->tool!=Tool::Clone && scope->currentIndex()==0 && engine->currentData().toString().isEmpty() && QStringLiteral("Pincel básico").contains(query,Qt::CaseInsensitive)) {
            auto *basic=new QListWidgetItem("Pincel básico",list);
            basic->setData(Qt::UserRole,QString());basic->setData(Qt::UserRole+2,basic->text());
            if(selected.isEmpty())list->setCurrentItem(basic);
        }
        const auto entries=scope->currentIndex()==2?ui->document->recentBrushPresets():
            ui->document->brushPresets(scope->currentIndex()==1);
        for(const auto &preset:entries){
            if(!preset.name.contains(query,Qt::CaseInsensitive) ||
               (ui->tool==Tool::Eraser&&!preset.eraserCompatible) ||
               ((ui->tool==Tool::Smudge||ui->tool==Tool::Blur)&&preset.engine!="colorsmudge") ||
               (ui->tool==Tool::Special&&preset.engine!="deformbrush") ||
               (ui->tool==Tool::Clone&&preset.engine!="duplicate") ||
               (!engine->currentData().toString().isEmpty()&&engine->currentData().toString()!=preset.engine))continue;
            auto *item=new QListWidgetItem(QIcon(QPixmap::fromImage(preset.thumbnail)),(preset.favorite?"★ ":"")+preset.name,list);
            item->setData(Qt::UserRole,preset.id);item->setData(Qt::UserRole+1,preset.favorite);
            item->setData(Qt::UserRole+2,preset.name);item->setToolTip(engineNames.value(preset.engine,preset.engine)+(preset.secondaryMask?" — máscara secundária":""));
            if(preset.id==selected)list->setCurrentItem(item);
        }
        if(!list->currentItem()&&list->count())list->setCurrentRow(0);
        summary->setText(list->count()?QString("%1 pincéis").arg(list->count()):QStringLiteral("Nenhum pincel encontrado."));
        updateActions();
    };
    const auto selectedId=[&]{return list->currentItem()?list->currentItem()->data(Qt::UserRole).toString():ui->canvas->preset;};
    connect(list,&QListWidget::currentItemChanged,&dialog,[&]{updateActions();});
    populate(ui->canvas->preset);
    connect(search,&QLineEdit::textChanged,&dialog,[&]{populate(selectedId());});
    connect(scope,qOverload<int>(&QComboBox::currentIndexChanged),&dialog,[&]{populate(selectedId());});
    connect(engine,qOverload<int>(&QComboBox::currentIndexChanged),&dialog,[&]{populate(selectedId());});
    connect(favorite,&QPushButton::clicked,&dialog,[&]{auto *item=list->currentItem();if(!item)return;const auto id=item->data(Qt::UserRole).toString();
        if(!id.isEmpty()){if(ui->document->setBrushFavorite(id,!item->data(Qt::UserRole+1).toBool()))populate(id);else warn("Não foi possível salvar o favorito.");}});
    auto selectNew=[&](const QString &id) {
        const QSignalBlocker a(search),b(scope),c(engine);
        search->clear();scope->setCurrentIndex(0);engine->setCurrentIndex(0);populate(id);
    };
    connect(importPreset,&QPushButton::clicked,&dialog,[&]{
        const auto path=QFileDialog::getOpenFileName(&dialog,"Importar pincel",{},"Pincéis (*.kpp *.myb);;Krita (*.kpp);;MyPaint (*.myb)");
        if(path.isEmpty())return;
        const auto id=ui->document->importBrushPreset(path);
        if(id.isEmpty())QMessageBox::warning(&dialog,"Importação","Preset inválido ou motor não compatível.");
        else selectNew(id);
    });
    connect(exportPreset,&QPushButton::clicked,&dialog,[&]{
        const auto id=selectedId();if(id.isEmpty())return;
        auto path=QFileDialog::getSaveFileName(&dialog,"Exportar pincel",{},"Pincel do Krita (*.kpp)");
        if(path.isEmpty())return;
        if(!path.endsWith(".kpp",Qt::CaseInsensitive))path+=".kpp";
        if(!ui->document->exportBrushPreset(id,path))QMessageBox::warning(&dialog,"Exportação","Não foi possível salvar o preset.");
    });
    connect(customize,&QPushButton::clicked,&dialog,[&]{
        const auto id=selectedId();const auto original=ui->document->brushPresetOptions(id);
        if(!original)return;
        QDialog editor(&dialog);editor.setObjectName("brushEditor");editor.setWindowTitle("Personalizar pincel");editor.resize(450,520);
        auto *layout=new QVBoxLayout(&editor);auto *preview=new QLabel;preview->setObjectName("brushVariantPreview");
        preview->setMinimumHeight(120);preview->setAlignment(Qt::AlignCenter);preview->setStyleSheet("background:#cbd3db; color:#27313c;");
        layout->addWidget(preview);
        auto *scroll=new QScrollArea;scroll->setWidgetResizable(true);layout->addWidget(scroll,1);
        auto *panel=new QWidget;auto *form=new QFormLayout(panel);scroll->setWidget(panel);
        auto *name=new QLineEdit(list->currentItem()->data(Qt::UserRole+2).toString()+" — cópia");name->setObjectName("brushVariantName");name->setMaxLength(128);form->addRow("Nome da cópia",name);
        auto *timer=new QTimer(&editor);timer->setSingleShot(true);timer->setInterval(180);
        auto *buttons=new QDialogButtonBox(QDialogButtonBox::Save|QDialogButtonBox::Cancel);
        buttons->setObjectName("brushVariantButtons");
        auto *save=buttons->button(QDialogButtonBox::Save);
        save->setText("Salvar cópia");save->setEnabled(false);
        auto schedulePreview=[&]{save->setEnabled(false);timer->start();};
        auto value=*original;
        auto numeric=[&](const QString &label,const QString &object,qreal lo,qreal hi,qreal step,qreal initial,qreal rebuild::BrushPresetOptions::*member){
            auto *field=new QDoubleSpinBox;field->setObjectName(object);field->setDecimals(2);field->setRange(lo,hi);field->setSingleStep(step);field->setValue(initial);form->addRow(label,field);
            connect(field,qOverload<double>(&QDoubleSpinBox::valueChanged),&editor,[&,member](double v){value.*member=v;schedulePreview();});
            return field;
        };
        auto check=[&](const QString &label,const QString &object,bool initial,bool rebuild::BrushPresetOptions::*member){
            auto *field=new QCheckBox;field->setObjectName(object);field->setChecked(initial);form->addRow(label,field);
            connect(field,&QCheckBox::toggled,&editor,[&,member](bool v){value.*member=v;schedulePreview();});return field;
        };
        if(value.pixelDynamics)numeric("Fluxo (0–1)","brushFlow",0,1,0.05,value.flow,&rebuild::BrushPresetOptions::flow);
        if(value.tipAvailable){
            numeric("Ângulo (°)","brushAngle",-360,360,5,value.angle,&rebuild::BrushPresetOptions::angle);
            numeric("Espaçamento (× diâmetro)","brushSpacing",0.01,5,0.05,value.spacing,&rebuild::BrushPresetOptions::spacing);
            check("Espaçamento automático","brushAutoSpacing",value.autoSpacing,&rebuild::BrushPresetOptions::autoSpacing);
            numeric("Coeficiente automático","brushAutoSpacingCoeff",0.1,10,0.1,value.autoSpacingCoeff,&rebuild::BrushPresetOptions::autoSpacingCoeff);
        }
        if(value.automaticTip){
            auto *shape=new QComboBox;shape->setObjectName("brushTipShape");shape->addItems({"Circular","Retangular"});shape->setCurrentIndex(value.shape);form->addRow("Ponta",shape);
            connect(shape,qOverload<int>(&QComboBox::currentIndexChanged),&editor,[&](int v){value.shape=v;schedulePreview();});
            numeric("Proporção","brushTipRatio",0.05,1,0.05,value.ratio,&rebuild::BrushPresetOptions::ratio);
            numeric("Dureza","brushHardness",0,1,0.05,value.hardness,&rebuild::BrushPresetOptions::hardness);
            numeric("Densidade","brushDensity",0.01,1,0.05,value.density,&rebuild::BrushPresetOptions::density);
        }
        if(value.secondaryMaskAvailable)
            check("Máscara secundária","brushSecondaryMask",value.secondaryMaskEnabled,&rebuild::BrushPresetOptions::secondaryMaskEnabled);
        if(value.pixelDynamics){
            check("Dinâmica do tamanho","brushSizeDynamics",value.sizeDynamics,&rebuild::BrushPresetOptions::sizeDynamics);
            check("Dinâmica da opacidade","brushOpacityDynamics",value.opacityDynamics,&rebuild::BrushPresetOptions::opacityDynamics);
            auto curveEditor=[&](const QString &label,const QString &object,QVector<QPointF> rebuild::BrushPresetOptions::*member){
                auto *wrap=new QWidget;auto *column=new QVBoxLayout(wrap);column->setContentsMargins(0,0,0,0);
                const auto initial=value.*member;
                auto *graph=new PressureCurveEditor(initial);graph->setObjectName(object);column->addWidget(graph);
                auto *hint=new QLabel(initial.isEmpty()?"Editar substitui os sensores originais pela pressão.":"Clique para adicionar, arraste para ajustar e clique direito para apagar pontos.");
                hint->setWordWrap(true);column->addWidget(hint);
                auto *controls=new QHBoxLayout;auto *linear=button("Linear",object+"Linear"),*reset=button("Original",object+"Original");
                controls->addWidget(linear);controls->addWidget(reset);column->addLayout(controls);
                graph->changed=[&,member](const QVector<QPointF> &points){value.*member=points;schedulePreview();};
                connect(linear,&QPushButton::clicked,&editor,[&,member,graph]{value.*member={{0,0},{1,1}};graph->setCurve(value.*member);schedulePreview();});
                connect(reset,&QPushButton::clicked,&editor,[&,member,graph,initial]{value.*member=initial;graph->setCurve(initial);schedulePreview();});
                form->addRow(label,wrap);
            };
            curveEditor("Curva de tamanho","brushSizeCurve",&rebuild::BrushPresetOptions::sizePressureCurve);
            curveEditor("Curva de opacidade","brushOpacityCurve",&rebuild::BrushPresetOptions::opacityPressureCurve);
            auto *tipPicker=new QComboBox;tipPicker->setObjectName("brushPngTip");
            tipPicker->addItem("Manter ponta original",original->pngTipId);
            for(const auto &tip:ui->document->brushTips())
                if(tip.id!=original->pngTipId)tipPicker->addItem(QIcon(QPixmap::fromImage(tip.thumbnail)),tip.name,tip.id);
            form->addRow("Ponta de imagem",tipPicker);
            connect(tipPicker,qOverload<int>(&QComboBox::currentIndexChanged),&editor,[&,tipPicker](int){value.pngTipId=tipPicker->currentData().toString();schedulePreview();});
            auto *maskMode=new QComboBox;maskMode->setObjectName("brushMaskMode");
            maskMode->addItems({"Escuros desenham (luminosidade)","Silhueta (canal alfa)"});
            form->addRow("Máscara PNG",maskMode);
            auto *importTip=button("Importar PNG…","importBrushTip");
            form->addRow("",importTip);
            connect(importTip,&QPushButton::clicked,&editor,[&,tipPicker,maskMode]{
                const auto path=QFileDialog::getOpenFileName(&editor,"Importar ponta de pincel",{},"Imagem PNG (*.png)");
                if(path.isEmpty())return;
                const auto id=ui->document->importBrushTip(path,maskMode->currentIndex()==1);
                if(id.isEmpty()){QMessageBox::warning(&editor,"Ponta inválida","Use um PNG não vazio de até 2048 × 2048 pixels.");return;}
                if(tipPicker->findData(id)<0)for(const auto &tip:ui->document->brushTips())if(tip.id==id){
                    tipPicker->addItem(QIcon(QPixmap::fromImage(tip.thumbnail)),tip.name,tip.id);break;
                }
                const int index=tipPicker->findData(id);
                if(index>=0)tipPicker->setCurrentIndex(index);
            });
            auto *tipHint=new QLabel("Uma ponta PNG substitui a forma automática. Espaçamento e ângulo continuam editáveis.");
            tipHint->setWordWrap(true);form->addRow("",tipHint);
            auto *texture=new QComboBox;texture->setObjectName("brushTexture");
            texture->addItem("Sem textura",QString());
            for(const auto &pattern:ui->document->brushTextures())texture->addItem(QIcon(QPixmap::fromImage(pattern.thumbnail)),pattern.name,pattern.id);
            if(value.textureEnabled&&texture->findData(value.textureId)<0)texture->addItem("Textura original do preset",value.textureId);
            texture->setCurrentIndex(value.textureEnabled?qMax(0,texture->findData(value.textureId)):0);form->addRow("Textura",texture);
            connect(texture,qOverload<int>(&QComboBox::currentIndexChanged),&editor,[&,texture](int i){value.textureEnabled=i>0;value.textureId=texture->currentData().toString();schedulePreview();});
            numeric("Escala da textura","brushTextureScale",0.05,10,0.1,value.textureScale,&rebuild::BrushPresetOptions::textureScale);
        }
        if(!value.tipAvailable&&!value.pixelDynamics)form->addRow(new QLabel("Este motor permite criar uma cópia, mas não oferece os parâmetros de ponta deste editor."));
        layout->addWidget(buttons);
        auto renderPreview=[&]{
            auto brush=ui->canvas->brush;brush.eraser=false;brush.size=36;
            const auto image=ui->document->previewBrushVariant(id,value,brush);
            if(image.isNull()){preview->setText("Prévia indisponível");save->setEnabled(false);}
            else {preview->setPixmap(QPixmap::fromImage(image));save->setEnabled(true);}
        };
        connect(timer,&QTimer::timeout,&editor,renderPreview);
        connect(buttons,&QDialogButtonBox::rejected,&editor,&QDialog::reject);
        QString savedId;
        connect(buttons,&QDialogButtonBox::accepted,&editor,[&]{
            if(!save->isEnabled())return;
            timer->stop();const auto copy=ui->document->createBrushVariant(id,name->text(),value);
            if(copy.isEmpty())QMessageBox::warning(&editor,"Pincel","Não foi possível salvar a cópia.");
            else {savedId=copy;editor.accept();}
        });
        // Start the expensive native preview only once the dialog is visible.
        // Until this frame (and any subsequent edit) is rendered, Save is disabled.
        schedulePreview();
        const int result=editor.exec();timer->stop();
        if(result==QDialog::Accepted&&!savedId.isEmpty())selectNew(savedId);
    });
    connect(list,&QListWidget::itemDoubleClicked,&dialog,[&](QListWidgetItem*){dialog.accept();});
    if(dialog.exec()==QDialog::Accepted&&list->currentItem()){
        auto &profile=ui->profile();
        profile.id=list->currentItem()->data(Qt::UserRole).toString();
        profile.name=list->currentItem()->data(Qt::UserRole+2).toString();
        if(!profile.id.isEmpty()&&!ui->document->rememberBrushPreset(profile.id))warn("Não foi possível salvar os pincéis recentes.");
        applyBrushProfile();
    }
}
void EditorWindow::applyBrushProfile(){
    const auto &profile=ui->profile();
    const QSignalBlocker size(ui->brushSize),opacity(ui->brushOpacity),stabilization(ui->brushStabilization);
    ui->brushSize->setValue(profile.size);ui->brushOpacity->setValue(profile.opacity);
    const QSignalBlocker ss(ui->sizeSlider),os(ui->opacitySlider);
    ui->sizeSlider->setValue(profile.size);ui->opacitySlider->setValue(profile.opacity);
    ui->brushStabilization->setValue(profile.stabilization);
    ui->canvas->brush.size=profile.size;ui->canvas->brush.opacity=profile.opacity;
    ui->canvas->stabilization=profile.stabilization;ui->canvas->preset=profile.id;
    const bool clone=(ui->tool==Tool::Brush||ui->tool==Tool::Clone)&&ui->document&&ui->document->brushPresetEngine(profile.id)=="duplicate";
    ui->cloneOrigin->setVisible(clone);ui->cloneMerged->setVisible(clone);
    ui->preset->setText(profile.name);ui->preset->setToolTip(clone?profile.name+" — Ctrl+clique para definir a origem":profile.name);
    ui->canvas->update();
}
void EditorWindow::replaceDocument(std::unique_ptr<rebuild::Document> document,const QString &path,bool dirty){
    closeTextEditor();
    ui->canvas->setDocument(nullptr);ui->document=std::move(document);ui->path=path;ui->dirty=dirty;
    // Retain the two tool profiles across document changes. The catalog is
    // per document; rediscover known ids before allowing native painting.
    if(ui->presetsLoaded) {
        try {ui->presetsLoaded=ui->document->initializeBrushPresets();}
        catch(...) {ui->presetsLoaded=false;}
    }
    const auto catalog=ui->document->brushPresets();
    for(auto *profile:{&ui->pen,&ui->eraser,&ui->smudge,&ui->blur,&ui->special,&ui->clone}) {
        if(profile->id.isEmpty())continue;
        bool found=false;for(const auto &preset:catalog)if(preset.id==profile->id){found=true;profile->name=preset.name;break;}
        if(!found){profile->id.clear();profile->name="Pincel básico";}
    }
    applyBrushProfile();
    ui->canvas->setDocument(ui->document.get());showEditor();refresh();
}
bool EditorWindow::confirmDiscard(){
    if(ui->textEditor&&QMessageBox::question(this,"Texto em edição","Existe um rascunho de texto. Descartar o rascunho e continuar?",QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return false;
    if(!ui->dirty)return true;
    const auto choice=QMessageBox::question(this,"Alterações não salvas","Salvar o projeto antes de continuar?",QMessageBox::Save|QMessageBox::Discard|QMessageBox::Cancel,QMessageBox::Save);
    if(choice==QMessageBox::Save){closeTextEditor();return saveProject();}
    return choice==QMessageBox::Discard;
}
bool EditorWindow::saveProject(bool choosePath){
    if(ui->textEditor){warn("Aplique ou cancele o rascunho de texto antes de salvar.");ui->textEditor->raise();ui->textEditor->findChild<QTextEdit*>("canvasTextInput")->setFocus();return false;}
    QString path=ui->path;
    if(choosePath||path.isEmpty())path=QFileDialog::getSaveFileName(this,"Salvar projeto",path,"Projeto Rebuild (*.rebuild)");
    if(path.isEmpty())return false;
    if(!path.endsWith(".rebuild",Qt::CaseInsensitive))path+=".rebuild";
    QString error;
    if(!ui->document->saveProject(path,&error)){QMessageBox::warning(this,"Falha ao salvar",error);return false;}
    ui->path=path;ui->dirty=false;rememberProject();
    if(rebuild::Document::hasRecovery(path)&&!rebuild::Document::discardRecovery(path,&error))warn("Projeto salvo; recuperação anterior não removida: "+error);
    refresh();statusBar()->showMessage("Projeto salvo.",4000);return true;
}
void EditorWindow::openProject(){
    const auto path=QFileDialog::getOpenFileName(this,"Abrir projeto",{},"Projeto Rebuild (*.rebuild)");
    if(!path.isEmpty())openProjectPath(path);
}
void EditorWindow::openProjectPath(const QString &path){
    if(path.isEmpty())return;
    if(!ui->path.isEmpty()&&QFileInfo(path).absoluteFilePath()==QFileInfo(ui->path).absoluteFilePath()){
        showEditor();return;
    }
    if(!confirmDiscard())return;
    QString error;bool recovered=false;
    std::unique_ptr<rebuild::Document> doc;
    if(rebuild::Document::hasRecovery(path)&&QMessageBox::question(this,"Recuperação","Existe uma recuperação automática. Abrir essa versão?")==QMessageBox::Yes){
        doc=rebuild::Document::openRecovery(path,&error);recovered=bool(doc);
        if(!doc){QMessageBox::warning(this,"Falha na recuperação",error);return;}
    }else doc=rebuild::Document::openProject(path,&error);
    if(!doc){QMessageBox::warning(this,"Falha ao abrir",error);return;}
    replaceDocument(std::move(doc),path,recovered);
    if(!recovered)rememberProject();
}
void EditorWindow::copyPixels(bool merged,bool cut){
    // Text inputs keep their normal clipboard behavior.
    if(auto *text=qobject_cast<QTextEdit*>(QApplication::focusWidget())){
        if(cut)text->cut();else text->copy();return;
    }
    if(auto *line=qobject_cast<QLineEdit*>(QApplication::focusWidget())){
        if(cut)line->cut();else line->copy();return;
    }
    QPoint placement;
    const auto pixels=ui->document->copyPixels(merged,&placement);
    if(pixels.isNull()){warn("Não há pixels na seleção.");return;}
    if(cut&&!ui->document->clearLayerPixels(ui->document->activeLayer())){
        warn("Recortar pixels exige uma camada raster sem bloqueio alfa.");return;
    }
    auto *mime=new QMimeData;mime->setImageData(pixels);
    mime->setData("application/x-rebuild-pixel-origin",QString("%1,%2").arg(placement.x()).arg(placement.y()).toUtf8());
    QApplication::clipboard()->setMimeData(mime);
    if(cut)changed();
    statusBar()->showMessage(cut?"Pixels recortados.":"Pixels copiados.",3500);
}
void EditorWindow::pastePixels(){
    if(auto *text=qobject_cast<QTextEdit*>(QApplication::focusWidget())){text->paste();return;}
    if(auto *line=qobject_cast<QLineEdit*>(QApplication::focusWidget())){line->paste();return;}
    if(ui->textEditor){warn("Aplique ou cancele o texto primeiro.");return;}
    const auto *mime=QApplication::clipboard()->mimeData();
    if(!mime||!mime->hasImage()){warn("Não há uma imagem na área de transferência.");return;}
    const auto data=mime->imageData();
    QImage pixels=qvariant_cast<QImage>(data);
    if(pixels.isNull()&&data.canConvert<QPixmap>())pixels=qvariant_cast<QPixmap>(data).toImage();
    if(pixels.isNull()){warn("Imagem da área de transferência inválida.");return;}
    const auto bounds=QRect(QPoint(),ui->document->size());
    QPoint placement((bounds.width()-pixels.width())/2,(bounds.height()-pixels.height())/2);
    const auto origin=QString::fromUtf8(mime->data("application/x-rebuild-pixel-origin")).split(',');
    if(origin.size()==2){
        bool xOk=false,yOk=false;const int x=origin[0].toInt(&xOk),y=origin[1].toInt(&yOk);
        if(xOk&&yOk&&qAbs(qint64(x))<=65536&&qAbs(qint64(y))<=65536&&bounds.intersects(QRect(QPoint(x,y),pixels.size())))placement={x,y};
    }
    if(!ui->document->pastePixels(pixels,placement,"Colado")){warn("Não foi possível colar a imagem.");return;}
    changed();ui->tools->button(int(Tool::Move))->click();
}
void EditorWindow::rememberProject(){
    if(ui->path.isEmpty())return;
    editor::GalleryPage::remember(ui->path,ui->document->projection(),ui->gallery->folder());
}
void EditorWindow::showGallery(){
    const QString name=ui->path.isEmpty()?QStringLiteral("Sem título"):editor::GalleryPage::displayName(ui->path);
    ui->gallery->reload("Sessão aberta: "+name+(ui->dirty?" • alterações não salvas":"")+(ui->textEditor?" • texto em edição":""),ui->path);
    ui->pages->setCurrentWidget(ui->gallery);
    menuBar()->hide();statusBar()->hide();
    setWindowTitle("Biblioteca — Rebuild Studio");
}
void EditorWindow::showEditor(){
    ui->pages->setCurrentWidget(ui->workspacePage);
    menuBar()->hide();statusBar()->show();
    if(ui->textEditor)ui->textEditor->findChild<QTextEdit*>("canvasTextInput")->setFocus();else ui->canvas->setFocus();
    const QString name=ui->path.isEmpty()?QStringLiteral("Sem título"):editor::GalleryPage::displayName(ui->path);
    setWindowTitle(name+(ui->dirty?" *":"")+" — Rebuild Studio");
}
bool EditorWindow::adoptNewDocument(std::unique_ptr<rebuild::Document> document,bool dirty){
    if(ui->pages->currentWidget()!=ui->gallery){
        replaceDocument(std::move(document),{},dirty);return true;
    }
    // Create a real editable project in the local library before replacing
    // the current session. A failed save must leave that session untouched.
    const QString path=editor::GalleryPage::newManagedPath();
    QString error;
    if(path.isEmpty()||!document->saveProject(path,&error)){
        QMessageBox::warning(this,"Falha ao criar",path.isEmpty()?"A pasta de projetos não está disponível.":error);return false;
    }
    replaceDocument(std::move(document),path,false);rememberProject();return true;
}
void EditorWindow::openImage(){
    const auto path=QFileDialog::getOpenFileName(this,"Abrir imagem",{},"Imagens (*.png *.jpg *.jpeg *.webp *.psd)");
    if(path.isEmpty()||!confirmDiscard())return;
    QString error;QStringList warnings;
    auto doc=rebuild::Document::openImage(path,{},&error,&warnings);
    if(!doc){QMessageBox::warning(this,"Falha ao abrir",error);return;}
    if(adoptNewDocument(std::move(doc),true)&&!warnings.isEmpty())warn(warnings.join("\n"));
}
void EditorWindow::exportImage(){
    if(editor::exportDrawing(this,*ui->document,ui->path.isEmpty()?QStringLiteral("Sem título"):editor::GalleryPage::displayName(ui->path)))
        statusBar()->showMessage("Imagem exportada.",4000);
}
void EditorWindow::newProject(){
    const auto size=editor::chooseCanvasSize(this);
    if(!size||!confirmDiscard())return;
    try{adoptNewDocument(std::make_unique<rebuild::Document>(size->width(),size->height()),false);}
    catch(const std::exception &e){QMessageBox::warning(this,"Falha ao criar",QString::fromUtf8(e.what()));}
}
void EditorWindow::closeEvent(QCloseEvent *event){if(confirmDiscard())event->accept();else event->ignore();}
EditorWindow::~EditorWindow(){ui->canvas->setDocument(nullptr);}
