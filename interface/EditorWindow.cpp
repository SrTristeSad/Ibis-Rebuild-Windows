// SPDX-License-Identifier: GPL-3.0-only
#include "EditorWindow.h"
#include <rebuild/Document.h>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QVBoxLayout>
#include <functional>

namespace {
class Canvas final : public QWidget {
public:
    Canvas(rebuild::Document &doc, rebuild::Brush &brush) : doc(doc), brush(brush) {
        setFixedSize(doc.size());
        setCursor(Qt::CrossCursor);
    }
    void reload() { rendered = doc.projection(); update(); }
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.fillRect(rect(), QColor("#e6e6e6"));
        for (int y = 0; y < height(); y += 16)
            for (int x = 0; x < width(); x += 16)
                if ((x/16+y/16)%2) p.fillRect(x,y,16,16,QColor("#c6c6c6"));
        p.drawImage(0,0,rendered);
        // Gesture feedback only, never saved or used as the document's raster.
        if (!points.isEmpty()) {
            p.setRenderHint(QPainter::Antialiasing);
            QColor color = gesture.eraser ? QColor("#777777") : gesture.color;
            color.setAlphaF(gesture.opacity / 100.0 * 0.65);
            p.setPen(QPen(color,gesture.size,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
            if (points.size() == 1) p.drawPoint(points.first());
            else p.drawPolyline(points.constData(), points.size());
        }
    }
    void mousePressEvent(QMouseEvent *e) override {
        if (e->button() != Qt::LeftButton) return;
        gesture = brush;
        target = doc.activeLayer();
        points = {bounded(e->position())}; update();
    }
    void mouseMoveEvent(QMouseEvent *e) override {
        if (points.isEmpty() || !(e->buttons() & Qt::LeftButton)) return;
        points.append(bounded(e->position())); update();
    }
    void mouseReleaseEvent(QMouseEvent *e) override {
        if (points.isEmpty() || e->button() != Qt::LeftButton) return;
        points.append(bounded(e->position()));
        if (target == doc.activeLayer()) doc.stroke(points,gesture);
        points.clear(); reload();
    }
private:
    QPointF bounded(QPointF p) const {
        return {qBound(0.0,p.x(),width()-1.0),qBound(0.0,p.y(),height()-1.0)};
    }
    rebuild::Document &doc;
    rebuild::Brush &brush;
    rebuild::Brush gesture;
    QVector<QPointF> points;
    int target = -1;
    QImage rendered;
};
}
struct EditorWindow::Ui {
    rebuild::Document document{1024,768};
    rebuild::Brush brush;
    Canvas *canvas = nullptr;
    QListWidget *layers = nullptr;
    QCheckBox *visible = nullptr, *alpha = nullptr;
    QSlider *layerOpacity = nullptr;
    QComboBox *blend = nullptr;
    QPushButton *color = nullptr;
};
EditorWindow::EditorWindow() : ui(std::make_unique<Ui>()) {
    setWindowTitle(tr("Rebuild Studio"));
    resize(1200,850);
    auto *root = new QWidget;
    setCentralWidget(root);
    auto *outer = new QVBoxLayout(root);
    auto *toolbar = new QHBoxLayout;
    outer->addLayout(toolbar);
    auto *brush = new QPushButton(tr("Brush"));
    auto *eraser = new QPushButton(tr("Eraser"));
    brush->setCheckable(true); eraser->setCheckable(true);
    brush->setChecked(true);
    toolbar->addWidget(brush); toolbar->addWidget(eraser);
    connect(brush,&QPushButton::clicked,this,[this,brush,eraser]{
        ui->brush.eraser=false; brush->setChecked(true); eraser->setChecked(false);
    });
    connect(eraser,&QPushButton::clicked,this,[this,brush,eraser]{
        ui->brush.eraser=true; eraser->setChecked(true); brush->setChecked(false);
    });
    ui->color = new QPushButton(tr("Color"));
    ui->color->setStyleSheet("border-bottom: 4px solid black");
    toolbar->addWidget(ui->color);
    connect(ui->color,&QPushButton::clicked,this,[this]{
        auto c=QColorDialog::getColor(ui->brush.color,this);
        if (c.isValid()) { ui->brush.color=c; ui->color->setStyleSheet("border-bottom: 4px solid "+c.name()); }
    });
    auto *size = new QSpinBox; size->setRange(1,512); size->setValue(12); size->setSuffix(" px");
    toolbar->addWidget(new QLabel(tr("Size"))); toolbar->addWidget(size);
    connect(size,qOverload<int>(&QSpinBox::valueChanged),this,[this](int v){ui->brush.size=v;});
    auto *opacity = new QSpinBox; opacity->setRange(0,100); opacity->setValue(100); opacity->setSuffix("%");
    toolbar->addWidget(new QLabel(tr("Brush opacity"))); toolbar->addWidget(opacity);
    connect(opacity,qOverload<int>(&QSpinBox::valueChanged),this,[this](int v){ui->brush.opacity=v;});
    toolbar->addStretch();
    auto *save = new QPushButton(tr("Export PNG")); toolbar->addWidget(save);
    connect(save,&QPushButton::clicked,this,[this]{
        auto path=QFileDialog::getSaveFileName(this,tr("Export image"),QString(),"PNG (*.png)");
        if (path.isEmpty()) return;
        if (!path.endsWith(".png",Qt::CaseInsensitive)) path += ".png";
        if (!ui->document.exportPng(path)) QMessageBox::warning(this,tr("Export failed"),tr("Could not write image."));
    });

    auto *body = new QHBoxLayout; outer->addLayout(body,1);
    auto *scroll = new QScrollArea; scroll->setAlignment(Qt::AlignCenter);
    ui->canvas = new Canvas(ui->document,ui->brush); scroll->setWidget(ui->canvas); body->addWidget(scroll,1);
    auto *panel = new QWidget; panel->setFixedWidth(245);
    auto *controls = new QVBoxLayout(panel); body->addWidget(panel);
    controls->addWidget(new QLabel(tr("Layers")));
    ui->layers = new QListWidget; controls->addWidget(ui->layers,1);
    auto *add = new QPushButton(tr("Add paint layer")); controls->addWidget(add);
    ui->visible = new QCheckBox(tr("Visible")); controls->addWidget(ui->visible);
    ui->alpha = new QCheckBox(tr("Alpha lock")); controls->addWidget(ui->alpha);
    controls->addWidget(new QLabel(tr("Layer opacity")));
    ui->layerOpacity = new QSlider(Qt::Horizontal); ui->layerOpacity->setRange(0,100); controls->addWidget(ui->layerOpacity);
    ui->blend = new QComboBox; ui->blend->addItems(ui->document.blendModes()); controls->addWidget(ui->blend);
    connect(add,&QPushButton::clicked,this,[this]{
        ui->document.addLayer(tr("Paint layer %1").arg(ui->document.layers().size()+1)); refresh();
    });
    connect(ui->layers,&QListWidget::currentRowChanged,this,[this](int row){
        if (ui->document.selectLayer(ui->document.layers().size()-1-row)) refresh();
    });
    connect(ui->visible,&QCheckBox::toggled,this,[this](bool v){ui->document.setLayerVisible(ui->document.activeLayer(),v); refresh();});
    connect(ui->alpha,&QCheckBox::toggled,this,[this](bool v){ui->document.setLayerAlphaLocked(ui->document.activeLayer(),v); refresh();});
    connect(ui->layerOpacity,&QSlider::valueChanged,this,[this](int v){ui->document.setLayerOpacity(ui->document.activeLayer(),v); ui->canvas->reload();});
    connect(ui->blend,&QComboBox::currentTextChanged,this,[this](const QString &s){ui->document.setLayerBlend(ui->document.activeLayer(),s); ui->canvas->reload();});
    refresh();
}
void EditorWindow::refresh() {
    const QSignalBlocker l(ui->layers), v(ui->visible), a(ui->alpha), o(ui->layerOpacity), b(ui->blend);
    const auto layers=ui->document.layers();
    ui->layers->clear();
    for (int i=layers.size()-1;i>=0;--i) ui->layers->addItem(layers[i].name+(layers[i].visible ? "" : tr(" (hidden)")));
    const int index=ui->document.activeLayer();
    ui->layers->setCurrentRow(layers.size()-1-index);
    const auto &layer=layers[index];
    ui->visible->setChecked(layer.visible);
    ui->alpha->setChecked(layer.alphaLocked);
    ui->layerOpacity->setValue(layer.opacity);
    ui->blend->setCurrentText(layer.blend);
    ui->canvas->reload();
}
EditorWindow::~EditorWindow() = default;
